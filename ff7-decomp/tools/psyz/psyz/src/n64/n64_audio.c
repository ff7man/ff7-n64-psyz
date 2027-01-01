#pragma GCC optimize("O3")
#include <psyz.h>
#include <psyz/log.h>
#include <audio.h>
#include <mixer.h>
#include <wav64.h>
#include <string.h>
#include "../../decomp/src/libspu/libspu_private.h"
#include "n64.h"

static int s_audio_inited = 0;
static volatile int s_audio_paused = 0;
static volatile int s_audio_ff = 0;
static int s_audio_pumping = 0;
static float s_movie_cd_vol_l = 1.0f;
static float s_movie_cd_vol_r = 1.0f;
static short s_audio_stage[512 * 2] __attribute__((aligned(16)));
static short s_mixer_stage[512 * 2] __attribute__((aligned(16)));

int Psyz_AudioInit(void) {
    if (s_audio_inited) {
        return 0;
    }
    Psyz_SpuInit();
    audio_init(16000, 4);
    mixer_init(2);
    mixer_ch_set_limits(0, 16, 32000, 0);
    mixer_ch_set_limits(1, 16, 32000, 0);
    __wav64_init_compression_lvl2();
    s_audio_inited = 1;
    INFOF("N64 audio initialized (16000 Hz + RSP mixer/ULC)");
    return 0;
}

void Psyz_AudioDestroy(void) {
    if (!s_audio_inited) {
        return;
    }
    mixer_close();
    audio_close();
    s_audio_inited = 0;
}

void Psyz_AudioLock(void) {}
void Psyz_AudioUnlock(void) {}
void Psyz_AudioPause(void) { s_audio_paused = 1; }
void Psyz_AudioUnpause(void) { s_audio_paused = 0; }

void N64_SetAudioFastForward(int on) {
    s_audio_ff = on ? 1 : 0;
    if (on && s_audio_inited && mixer_ch_playing(0)) {
        mixer_ch_stop(0);
    }
}

void N64_SetMovieCdVolScale(int vol_l, int vol_r) {
    float fl = (vol_l > 0) ? ((float)vol_l / 128.0f) : 1.0f;
    float fr = (vol_r > 0) ? ((float)vol_r / 128.0f) : 1.0f;
    if (fl > 1.5f) fl = 1.5f;
    if (fr > 1.5f) fr = 1.5f;
    s_movie_cd_vol_l = fl;
    s_movie_cd_vol_r = fr;
}

void N64_AudioPump(void) {
    if (!s_audio_inited || s_audio_pumping || s_audio_ff) {
        return;
    }
    s_audio_pumping = 1;
    int nframes = audio_get_buffer_length();
    if (nframes > 512) nframes = 512;
    // Cap to at most 2 buffers per pump call so audio mixing can never starve gameplay
    for (int b = 0; b < 2 && audio_can_write(); b++) {
        short* buf = audio_write_begin();
        if (!buf) {
            break;
        }
        uint32_t* dst32 = (uint32_t*)buf;
        if (s_audio_paused) {
            for (int i = 0; i < nframes; i++) {
                dst32[i] = 0;
            }
        } else {
            Psyz_SpuPullSamples(s_audio_stage, nframes);
            if (mixer_ch_playing(0)) {
                float vl = ((float)(_spu_RXX->rxx.cd_vol.left & 0x7FFF) / 32767.0f) * s_movie_cd_vol_l;
                float vr = ((float)(_spu_RXX->rxx.cd_vol.right & 0x7FFF) / 32767.0f) * s_movie_cd_vol_r;
                if (vl < 0.0f) vl = 0.0f; else if (vl > 1.0f) vl = 1.0f;
                if (vr < 0.0f) vr = 0.0f; else if (vr > 1.0f) vr = 1.0f;
                mixer_ch_set_vol(0, vl, vr);
                mixer_poll(s_mixer_stage, nframes);
                int nsamples = nframes * 2;
                for (int i = 0; i < nsamples; i++) {
                    int sum = (int)s_audio_stage[i] + (int)s_mixer_stage[i];
                    if (sum < -32768) sum = -32768;
                    else if (sum > 32767) sum = 32767;
                    buf[i] = (short)sum;
                }
            } else {
                const uint32_t* src32 = (const uint32_t*)s_audio_stage;
                for (int i = 0; i < nframes; i++) {
                    dst32[i] = src32[i];
                }
            }
        }
        audio_write_end();
    }
    s_audio_pumping = 0;
}
