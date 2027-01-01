// RSP backend for the 16 kHz mixer (rsp_psxspu.S), included by psyz_spu.c.
//
// The CPU walks each voice's control state (envelope, pitch counter, block
// order, loop flags) exactly as spu_voice_run_16000 does, without touching any
// sample, and queues what the RSP has to decode and mix on the high priority
// queue. The sample state of a voice (last block, ADPCM history, the two
// interpolation taps) lives in s_rsp_voice and only the RSP writes it.
#include <n64sys.h>
#include <rsp.h>
#include <rspq.h>
#include "../n64/psxspu_rsp.h"

#define RSP_MAX_GROUPS (SPU_ROUND / 8)
#define RSP_MAX_BLOCKS 64 // 11 samples per frame at most: 51 blocks a round

DEFINE_RSP_UCODE(rsp_psxspu);

#ifdef FF7_SPU_COMPARE
static void rsp_selftest(void);
#endif

static u8 s_rsp_voice[PSYZ_SPU_NUM_VOICES][64] __attribute__((aligned(16)));
static volatile u32 s_rsp_done[4] __attribute__((aligned(16)));
static u32 s_rsp_ticket;
static u32 s_rsp_ovl;

static int spu_rsp_ready(u32 ticket) {
    volatile u32* done = UncachedAddr(&s_rsp_done[0]);
    return (int32_t)(*done - ticket) >= 0;
}

static void spu_rsp_wait(u32 ticket) {
    if (spu_rsp_ready(ticket))
        return;
    rspq_flush();
    RSP_WAIT_LOOP(200) {
        if (spu_rsp_ready(ticket))
            break;
    }
}

// Nothing queued may still read SPU RAM or write voice state.
static void spu_rsp_idle(void) {
    if (s_rsp_ovl)
        spu_rsp_wait(s_rsp_ticket);
}

static void rsp_clear_voices(void) {
    memset(s_rsp_voice, 0, sizeof(s_rsp_voice));
    data_cache_hit_writeback_invalidate(s_rsp_voice, sizeof(s_rsp_voice));
}

void Psyz_SpuRspInit(void) {
    if (s_rsp_ovl)
        return;
    rspq_init();
    s_rsp_ovl = rspq_overlay_register(&rsp_psxspu);
    data_cache_hit_writeback_invalidate((void*)s_rsp_done, sizeof(s_rsp_done));
    rsp_clear_voices();
    data_cache_hit_writeback(spu.ram, sizeof(spu.ram));
#ifdef FF7_SPU_COMPARE
    rsp_selftest();
#endif
}

typedef struct {
    u16 env[RSP_MAX_GROUPS];
    u16 block[RSP_MAX_BLOCKS];
    unsigned nblocks;
} RspRound;

// spu_voice_consume without the samples: consume `steps` source samples,
// noting the blocks to decode. Returns how many were left when the voice ended,
// or 0.
static unsigned rsp_consume(VoiceState* vs, unsigned steps, RspRound* r) {
    while (steps) {
        unsigned idx = vs->sample_idx;
        unsigned take = ADPCM_BLOCK_SAMPLES - idx;
        if (!vs->needs_decode && take) {
            if (take > steps)
                take = steps;
            vs->sample_idx = (u8)(idx + take);
            steps -= take;
            continue;
        }
        if (idx >= ADPCM_BLOCK_SAMPLES) {
            if (!vs->needs_decode && (vs->block_flags & 0x01)) {
                if (!(vs->block_flags & 0x02)) {
                    vs->active = 0;
                    return steps;
                }
                vs->cur_addr = vs->repeat_addr;
            }
            vs->needs_decode = 1;
            vs->sample_idx = 0;
        }
        if (vs->needs_decode) {
            r->block[r->nblocks++] = (u16)(vs->cur_addr >> 3);
            vs->block_flags =
                spu.ram[(vs->cur_addr + 1) & (PSYZ_SPU_RAM_SIZE - 1)];
            if (vs->block_flags & 0x04)
                vs->repeat_addr = vs->cur_addr;
            vs->cur_addr = (vs->cur_addr + ADPCM_BLOCK_BYTES) &
                           (PSYZ_SPU_RAM_SIZE - 1);
            vs->needs_decode = 0;
        }
        vs->sample_idx++;
        steps--;
    }
    return 0;
}

static void rsp_voice(
    int v, unsigned sinc, int vol_l, int vol_r, int audible, int chunk) {
    VoiceState* vs = &spu.voice[v];
    RspRound r;
    r.nblocks = 0;
    unsigned flags = 0;
    if (vs->needs_decode)
        flags = SPU_VOICE_RESET;
    else if (vs->sample_idx < ADPCM_BLOCK_SAMPLES)
        flags = SPU_VOICE_PARTIAL | (vs->sample_idx << 3);

    unsigned start = vs->spos;
    unsigned spos = start;
    int frames = 0, groups = 0;
    for (int i = 0; i < chunk && vs->active; i += 8) {
        int n = chunk - i < 8 ? chunk - i : 8;
        spu_voice_envelope_step_22(vs);
        int env = (vs->env_state == ADSR_OFF) ? 0 : vs->env_vol;
        if (!vs->active)
            n = 1;
        if (!audible)
            env = 0;
        r.env[groups++] = (u16)env;

        unsigned last = spos + sinc * (unsigned)(n - 1);
        unsigned left = rsp_consume(vs, last >> 16, &r);
        if (left) {
            // the voice ended: an audible group stops at that sample
            if (env) {
                unsigned need = (((last >> 16) - left + 1) << 16);
                n = need > spos ? (need - spos + sinc - 1) / sinc + 1 : 1;
            }
            last = 0;
        }
        spos = (last & 0xFFFFu) + sinc;
        frames += n;
    }
    vs->spos = spos;
    if (!frames)
        return;

    unsigned env_words = (unsigned)(groups + 1) / 2;
    unsigned block_words = (r.nblocks + 1) / 2;
    unsigned words = 6 + env_words + block_words;
    int size = words <= 16 ? 16 : words <= 24 ? 24 : words <= 32 ? 32 : 48;
    int cmd = SPU_CMD_VOICE + (size == 16 ? 0 : size == 24 ? 1 : size == 32 ? 2 : 3);
    if (groups & 1)
        r.env[groups] = 0;
    if (r.nblocks & 1)
        r.block[r.nblocks] = 0;

    rspq_write_t w = rspq_write_begin(s_rsp_ovl, cmd, size);
    rspq_write_arg(
        &w, (flags << 16) | ((unsigned)frames << 8) | r.nblocks);
    rspq_write_arg(&w, start);
    rspq_write_arg(&w, sinc);
    rspq_write_arg(&w, ((unsigned)vol_l << 16) | (vol_r & 0xFFFF));
    rspq_write_arg(&w, PhysicalAddr(s_rsp_voice[v]));
    rspq_write_arg(&w, PhysicalAddr(spu.ram));
    for (unsigned k = 0; k < env_words; k++)
        rspq_write_arg(
            &w, ((unsigned)r.env[k * 2] << 16) | r.env[k * 2 + 1]);
    for (unsigned k = 0; k < block_words; k++)
        rspq_write_arg(
            &w, ((unsigned)r.block[k * 2] << 16) | r.block[k * 2 + 1]);
    for (int k = words; k < size; k++)
        rspq_write_arg(&w, 0);
    rspq_write_end(&w);
}

// Queue one chunk of `chunk` frames (even, at most 512) into `out` (16-byte
// aligned). Returns the ticket that Psyz_SpuRspReady/Wait take.
unsigned Psyz_SpuRspQueue(short* out, int chunk) {
    SPU_RXX* rxx = (SPU_RXX*)&_spu_RXX->rxx;
    int cd = 0;
    size_t bytes = (size_t)chunk * 2 * sizeof(short);
    data_cache_hit_writeback_invalidate(out, (bytes + 15) & ~15u);

    if (!spu.initialized) {
        memset(UncachedAddr(out), 0, bytes);
        return s_rsp_ticket;
    }
    Psyz_SpuRspInit();

    unsigned short spucnt = rxx->spucnt;
    if ((spucnt & SPU_CTRL_MASK_CD_AUDIO_ENABLE) &&
        (rxx->cd_vol.left || rxx->cd_vol.right)) {
        // the CD contribution goes to the output buffer; Begin loads it
        cd = spu_cd_16000(
            out, chunk, rxx->cd_vol.left, rxx->cd_vol.right);
        data_cache_hit_writeback_invalidate(out, (bytes + 15) & ~15u);
    }
#ifdef FF7_SPU_COMPARE
    s_cmp_cd_on = cd;
    if (cd)
        memcpy(s_cmp_cd, out, bytes);
#endif

    unsigned mask = 0;
    unsigned sinc[PSYZ_SPU_NUM_VOICES];
    for (int v = 0; v < PSYZ_SPU_NUM_VOICES; v++) {
        VoiceState* vs = &spu.voice[v];
        if (!vs->active)
            continue;
        if (vs->env_state == ADSR_OFF && !vs->delay_ticks) {
            vs->active = 0;
            rxx->voice[v].volumex = 0;
            continue;
        }
        unsigned pitch = rxx->voice[v].pitch & 0x3FFFu;
        sinc[v] = pitch ? (pitch * 44u + (pitch >> 3)) : 3u;
        vs->sinc = sinc[v];
        mask |= 1u << v;
    }

    int mvl = clamp15(rxx->main_vol.left);
    int mvr = clamp15(rxx->main_vol.right);

    if (!mask && !cd) {
        memset(UncachedAddr(out), 0, bytes);
    } else {
        u32 ticket = ++s_rsp_ticket;
        rspq_highpri_begin();
        for (int pos = 0; pos < chunk; pos += SPU_ROUND) {
            int n = chunk - pos < SPU_ROUND ? chunk - pos : SPU_ROUND;
            int end = pos + n == chunk;
            rspq_write(s_rsp_ovl, SPU_CMD_BEGIN, 0,
                       cd ? PhysicalAddr(out + pos * 2) : 0);
            for (unsigned m = mask; m; m &= m - 1) {
                int v = __builtin_ctz(m);
                VoiceState* vs = &spu.voice[v];
                if (!vs->active)
                    continue;
                int vol_l = 0, vol_r = 0;
                if (spucnt & SPU_CTRL_MASK_MUTE_SPU) {
                    vol_l = voice_vol(rxx->voice[v].volume.left);
                    vol_r = voice_vol(rxx->voice[v].volume.right);
                }
                rsp_voice(v, sinc[v], vol_l, vol_r, vol_l || vol_r, n);
                rxx->voice[v].volumex = (unsigned short)(
                    (vs->env_state == ADSR_OFF) ? 0 : vs->env_vol);
            }
            rspq_write(s_rsp_ovl, SPU_CMD_FLUSH, n,
                       ((unsigned)mvl << 16) | (mvr & 0xFFFF),
                       PhysicalAddr(out + pos * 2),
                       end ? PhysicalAddr((void*)s_rsp_done) : 0, ticket);
        }
        rspq_highpri_end();
        rspq_flush();
    }

    unsigned prev_pos = spu.capture_pos;
    unsigned adv = (unsigned)(chunk * 6);
    spu.capture_pos = (prev_pos + adv) & 0x3FF;
    if (((prev_pos ^ spu.capture_pos) & 0x200) || adv >= 0x200) {
        rxx->spustat ^= 1u << 11;
    }
    return s_rsp_ticket;
}

int Psyz_SpuRspReady(unsigned ticket) { return spu_rsp_ready(ticket); }
void Psyz_SpuRspWait(unsigned ticket) { spu_rsp_wait(ticket); }

#ifdef FF7_SPU_COMPARE
// Debug: run the C mixer and the RSP on the same voice state and count the
// samples and the voice state that differ.
static VoiceState s_cmp_before[PSYZ_SPU_NUM_VOICES];
static VoiceState s_cmp_walk[PSYZ_SPU_NUM_VOICES];
static short s_cmp_c[512 * 2];
static short s_cmp_rsp[512 * 2] __attribute__((aligned(16)));
static struct {
    unsigned chunks, audible, samples, nonzero, bad_samples, max_err,
        bad_state, voices, keyons;
    unsigned long long t_c, t_queue, t_done;
} s_cmp;

static void rsp_report(const char* tag) {
    unsigned n = s_cmp.chunks ? s_cmp.chunks : 1;
    INFOF("[SPUCMP] %s chunks %u audible %u samples %u nonzero %u "
          "mismatch %u maxerr %u badstate %u voicechunks %u keyons %u "
          "us/chunk: c %u rspqueue %u rspdone %u",
          tag, s_cmp.chunks, s_cmp.audible, s_cmp.samples, s_cmp.nonzero,
          s_cmp.bad_samples, s_cmp.max_err, s_cmp.bad_state, s_cmp.voices,
          s_cmp.keyons, (unsigned)TICKS_TO_US(s_cmp.t_c / n),
          (unsigned)TICKS_TO_US(s_cmp.t_queue / n),
          (unsigned)TICKS_TO_US(s_cmp.t_done / n));
}

static int s_cmp_fuzzing;

static void rsp_compare(short* out, int chunk) {
    SPU_RXX* rxx = (SPU_RXX*)&_spu_RXX->rxx;
    u16 capture = spu.capture_pos;
    u16 stat = rxx->spustat;

    memcpy(s_cmp_before, spu.voice, sizeof(spu.voice));
    for (int v = 0; v < PSYZ_SPU_NUM_VOICES; v++) {
        if (spu.voice[v].active) {
            s_cmp.voices++;
            s_cmp.keyons += spu.voice[v].needs_decode;
        }
    }
    u32 t0 = TICKS_READ();
    unsigned ticket = Psyz_SpuRspQueue(s_cmp_rsp, chunk);
    u32 t1 = TICKS_READ();
    spu_rsp_wait(ticket);
    u32 t2 = TICKS_READ();
    s_cmp.t_queue += TICKS_DISTANCE(t0, t1);
    s_cmp.t_done += TICKS_DISTANCE(t0, t2);
    data_cache_hit_invalidate(s_cmp_rsp, sizeof(s_cmp_rsp));
    memcpy(s_cmp_walk, spu.voice, sizeof(spu.voice));

    // CD audio is not compared: it is the same code for both and pulling it
    // twice would consume the stream.
    memcpy(spu.voice, s_cmp_before, sizeof(spu.voice));
    spu.capture_pos = capture;
    rxx->spustat = stat;
    t0 = TICKS_READ();
    spu_pull_chunk_16000(s_cmp_c, chunk);
    s_cmp.t_c += TICKS_DISTANCE(t0, TICKS_READ());

    s_cmp.chunks++;
    int audible = 0;
    for (int i = 0; i < chunk * 2; i++) {
        int d = s_cmp_c[i] - s_cmp_rsp[i];
        s_cmp.samples++;
        if (s_cmp_c[i]) {
            s_cmp.nonzero++;
            audible = 1;
        }
        if (d) {
            unsigned e = d < 0 ? -d : d;
            s_cmp.bad_samples++;
            if (e > s_cmp.max_err)
                s_cmp.max_err = e;
        }
    }
    s_cmp.audible += audible;

    for (int v = 0; v < PSYZ_SPU_NUM_VOICES; v++) {
        const VoiceState* c = &spu.voice[v];
        const VoiceState* w = &s_cmp_walk[v];
        if (!s_cmp_before[v].active)
            continue;
        int bad = c->cur_addr != w->cur_addr ||
                  c->repeat_addr != w->repeat_addr || c->spos != w->spos ||
                  c->active != w->active || c->env_vol != w->env_vol ||
                  c->env_state != w->env_state ||
                  c->env_counter != w->env_counter ||
                  c->delay_ticks != w->delay_ticks ||
                  c->needs_decode != w->needs_decode ||
                  (c->active && (c->sample_idx != w->sample_idx ||
                                 c->block_flags != w->block_flags));
        // the sample state the RSP left behind
        short* r = (short*)UncachedAddr(s_rsp_voice[v]);
        bad |= c->gwin[(c->gpos + 2) & 3] != r[30] ||
               c->gwin[(c->gpos + 3) & 3] != r[31];
        if (c->active && !c->needs_decode) {
            bad |= c->hist1 != r[28] || c->hist2 != r[29] ||
                   memcmp(c->samples, r, sizeof(c->samples)) != 0;
        }
        s_cmp.bad_state += bad;
    }

    if (!s_cmp_fuzzing && !(s_cmp.chunks & 127)) {
        rsp_report("game");
    }
    memcpy(out, s_cmp_c, (size_t)chunk * 2 * sizeof(short));
}

// Random voices over random ADPCM data: every filter and shift, loop and end
// flags, the wrap at the end of SPU RAM, extreme pitches and volumes, every
// ADSR mode, key-off, mute, odd chunk sizes.
#define FUZZ_BYTES 0x4000

static unsigned s_fuzz = 0x2545F491;
static unsigned fuzz(void) {
    s_fuzz ^= s_fuzz << 13;
    s_fuzz ^= s_fuzz >> 17;
    s_fuzz ^= s_fuzz << 5;
    return s_fuzz;
}

static void rsp_selftest(void) {
    SPU_RXX* rxx = (SPU_RXX*)&_spu_RXX->rxx;
    u8* saved = malloc(FUZZ_BYTES + 16 + sizeof(SPU_RXX));
    static short out[512 * 2];
    if (!saved) {
        INFOF("[SPUCMP] no memory for the self test");
        return;
    }
    u8* top = &spu.ram[PSYZ_SPU_RAM_SIZE - 16];
    memcpy(saved, spu.ram, FUZZ_BYTES);
    memcpy(saved + FUZZ_BYTES, top, 16);
    memcpy(saved + FUZZ_BYTES + 16, rxx, sizeof(SPU_RXX));
    s_cmp_fuzzing = 1;

    for (int iter = 0; iter < 3000; iter++) {
        if (!(iter % 50)) { // new data
            spu_rsp_idle();
            for (int a = 0; a < FUZZ_BYTES + 16; a++) {
                u8* p = a < FUZZ_BYTES ? &spu.ram[a] : &top[a - FUZZ_BYTES];
                unsigned r = fuzz();
                if ((a & 15) == 1) {
                    static const u8 flags[16] = {0, 0, 0, 0, 0, 0, 0, 0,
                                                 1, 3, 3, 4, 4, 2, 7, 6};
                    *p = flags[r & 15];
                } else {
                    *p = (u8)r;
                }
            }
            data_cache_hit_writeback(spu.ram, FUZZ_BYTES);
            data_cache_hit_writeback(top, 16);
        }
        int keys = fuzz() % 5;
        for (int k = 0; k < keys; k++) {
            int v = fuzz() % PSYZ_SPU_NUM_VOICES;
            volatile SPU_VOICE_REG* reg = &rxx->voice[v];
            reg->addr = (fuzz() % 8) ? fuzz() % (FUZZ_BYTES / 8 - 2) : 0xFFFF;
            reg->loop_addr = fuzz() % (FUZZ_BYTES / 8 - 2);
            reg->adsr[0] = fuzz();
            reg->adsr[1] = fuzz();
            reg->pitch = (fuzz() % 4) ? fuzz() % 0x2000 : fuzz();
            reg->volume.left = (fuzz() % 6) ? fuzz() : 0x3FFF;
            reg->volume.right = (fuzz() % 6) ? fuzz() : 0;
            spu_key_on_voice(v);
        }
        if (!(fuzz() % 3))
            spu.voice[fuzz() % PSYZ_SPU_NUM_VOICES].key_off = 1;
        if (!(fuzz() % 4))
            rxx->voice[fuzz() % PSYZ_SPU_NUM_VOICES].pitch = fuzz();
        rxx->main_vol.left = fuzz();
        rxx->main_vol.right = (fuzz() & 1) ? 0x3FFF : fuzz();
        rxx->spucnt = (fuzz() % 16) ? SPU_CTRL_MASK_MUTE_SPU : 0;
        if (!(fuzz() % 4)) { // CD audio on top of the voices
            for (int k = 0; k < CD_RING_FRAMES * 2; k++)
                spu.cd_ring[k] = (short)fuzz();
            spu.cd_ring_read = fuzz() % CD_RING_FRAMES;
            spu.cd_ring_count = fuzz() % (CD_RING_FRAMES + 1);
            rxx->cd_vol.left = fuzz() & 0x7FFF;
            rxx->cd_vol.right = (fuzz() & 1) ? 0x7FFF : fuzz() & 0x7FFF;
            rxx->spucnt |= SPU_CTRL_MASK_CD_AUDIO_ENABLE;
        }
        // blocks flagged as loop start only point inside the fuzz region
        // because addresses advance from it; restart voices that stray
        for (int v = 0; v < PSYZ_SPU_NUM_VOICES; v++) {
            if (spu.voice[v].cur_addr >= FUZZ_BYTES &&
                spu.voice[v].cur_addr < PSYZ_SPU_RAM_SIZE - 16)
                spu.voice[v].active = 0;
        }
        int chunk = (fuzz() % 4) ? 320 : 2 + 2 * (int)(fuzz() % 256);
        rsp_compare(out, chunk);
        if (!((iter + 1) % 500))
            rsp_report("fuzz");
    }

    spu_rsp_idle();
    s_cmp_fuzzing = 0;
    memcpy(spu.ram, saved, FUZZ_BYTES);
    memcpy(top, saved + FUZZ_BYTES, 16);
    memcpy(rxx, saved + FUZZ_BYTES + 16, sizeof(SPU_RXX));
    data_cache_hit_writeback(spu.ram, FUZZ_BYTES);
    data_cache_hit_writeback(top, 16);
    memset(spu.voice, 0, sizeof(spu.voice));
    spu.cd_ring_read = spu.cd_ring_count = 0;
    spu.capture_pos = 0;
    rsp_clear_voices();
    memset(&s_cmp, 0, sizeof(s_cmp));
    free(saved);
}
#endif
