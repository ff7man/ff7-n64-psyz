// Battle model parts drawn by the RSP (rsp_btlmodel.S). Included by n64_gpu.c.
//
// func_800D29D4 asks N64_RspModelInfo about each part and queues it with
// N64_RspModelSubmit: a packet of code 0xF1 in the ordering table, holding the
// RSP command with the transform of that moment. The packet is executed when
// the table is drawn, so a part keeps its place among the other primitives.
// Parts are drawn with a Z-buffer, which hides surfaces within a part and
// between parts; nothing else reads or writes it.

#include <psyz/n64_rspmodel.h>
#include <libgte.h>
#include <psyz/gte_inline_n64.h>
#include "rsp_btlmodel.h"

#define RSPM_CODE 0xF1
#define RSPM_ARGS 16
#define RSPM_Z_ROWS 168 // rows of the battle view
#define RSPM_MODE_KEY 0x100000

DEFINE_RSP_UCODE(rsp_btlmodel);

static uint32_t s_rspm_ovl;
static int s_rspm_allow;
static void* s_rspm_z;
static int s_rspm_z_width;
static int s_rspm_z_clean; // the Z-buffer is cleared for this frame
static int s_rspm_idle;    // presents since the last part

static void N64_RspModelInit(void) {
    if (!s_rspm_ovl) {
        s_rspm_ovl = rspq_overlay_register(&rsp_btlmodel);
    }
}

void N64_RspModelAllow(int allow) { s_rspm_allow = allow; }

// ---- What is known about a part ----

typedef struct {
    const int* model;
    uint32_t vertexBytes;
    uint32_t counts[3]; // textured triangles, textured quads, Gouraud tri:quad
    int16_t center[3];  // mean of the vertices
    uint8_t opaque;     // every Gouraud face is plain 0x30 / 0x38
} N64RspPart;

#define RSPM_PARTS 256
static N64RspPart s_rspm_parts[RSPM_PARTS];

static const N64RspPart* RspModelPart(const int* model) {
    const uint32_t vertexBytes = (uint32_t)model[0];
    const uint32_t numVerts = vertexBytes >> 3;
    if ((vertexBytes & 7) || numVerts == 0 || numVerts > BTLM_MAX_VERTS) {
        return NULL;
    }
    const uint8_t* entry = (const uint8_t*)(model + 1) + vertexBytes;
    uint32_t counts[3];
    counts[0] = (uint16_t)*(const int16_t*)entry;
    entry += 4 + counts[0] * 16;
    counts[1] = *(const uint32_t*)entry;
    if (counts[0] > 2048 || counts[1] > 2048) {
        return NULL;
    }
    entry += 4 + counts[1] * 20;
    const uint32_t gt = (uint16_t)*(const int16_t*)entry;
    const uint8_t* tris = entry + 4;
    const uint8_t* quads = tris + gt * 20 + 4;
    const uint32_t gq = *(const uint32_t*)(quads - 4);
    if (gt > 2048 || gq > 2048) {
        return NULL;
    }
    counts[2] = (gt << 16) | gq;

    N64RspPart* p = &s_rspm_parts[((uintptr_t)model >> 2) % RSPM_PARTS];
    if (p->model == model && p->vertexBytes == vertexBytes && p->counts[0] == counts[0] &&
        p->counts[1] == counts[1] && p->counts[2] == counts[2]) {
        return p;
    }
    p->model = model;
    p->vertexBytes = vertexBytes;
    memcpy(p->counts, counts, sizeof(counts));
    const SVECTOR* sv = (const SVECTOR*)(model + 1);
    int32_t sum[3] = {0, 0, 0};
    for (uint32_t v = 0; v < numVerts; v++) {
        sum[0] += sv[v].vx;
        sum[1] += sv[v].vy;
        sum[2] += sv[v].vz;
    }
    for (int i = 0; i < 3; i++) {
        p->center[i] = (int16_t)(sum[i] / (int32_t)numVerts);
    }
    p->opaque = 1;
    for (uint32_t i = 0; i < gt; i++) {
        p->opaque &= (tris[i * 20 + 11] == 0x30);
    }
    for (uint32_t i = 0; i < gq; i++) {
        p->opaque &= (quads[i * 24 + 11] == 0x38);
    }
    return p;
}

// The Z-buffer lives in the upper part of the world map's model packet buffer.
// Battle keeps its two render buffers (g_db, 65 KB) at the start of it and uses
// nothing above them; the world map builds its packets again after a battle.
extern uint8_t g_WmSetModelPackets[]; // 181695 bytes (stubs_world.c)
#define RSPM_Z_OFFSET (68 * 1024)
#define RSPM_Z_AVAIL (181695 - RSPM_Z_OFFSET - 64)
static int s_rspm_z_stale; // the CPU may have lines of it in the data cache

static int RspModelZBuffer(void) {
    const int width = s_fb_w;
    if (width * 2 * RSPM_Z_ROWS > RSPM_Z_AVAIL) {
        return 0;
    }
    if (!s_rspm_z || s_rspm_z_width != width) {
        s_rspm_z = (void*)(((uintptr_t)g_WmSetModelPackets + RSPM_Z_OFFSET + 63) & ~63u);
        s_rspm_z_width = width;
        s_rspm_z_clean = 0;
        s_rspm_z_stale = 1;
    }
    return 1;
}

static void RspModelFrameEnd(void) {
    s_rspm_z_clean = 0;
    // after a frame without parts the game may have written there
    if (s_rspm_idle > 1) {
        s_rspm_z_stale = 1;
    }
    if (s_rspm_z && ++s_rspm_idle > 120) {
        s_rspm_z = NULL;
        // parts may be other ones in the next battle
        memset(s_rspm_parts, 0, sizeof(s_rspm_parts));
    }
}

int N64_RspModelInfo(const int* model, int flags, int color, int* textured, int center[3]) {
    // MODEL_SEMI_TRANS and MODEL_PRIM_TPAGE; a colour blend needs the CPU
    if (!s_rspm_allow || (flags & (0x8 | 0x40)) || (color & 0xFFFF) || !s_display_enabled ||
        !IsUnscaledWidthMode() || s_disp_h != 240) {
        return 0;
    }
    const N64RspPart* p = RspModelPart(model);
    if (!p || !p->opaque || !p->counts[2] || !RspModelZBuffer()) {
        return 0;
    }
    *textured = (p->counts[0] | p->counts[1]) != 0;
    for (int i = 0; i < 3; i++) {
        center[i] = p->center[i];
    }
    return 1;
}

// The command for one part, with the transform now in the GTE
static void RspModelArgs(uint32_t* w, const int* model, int flags, int flipped) {
    const uint8_t* vertices = (const uint8_t*)(model + 1);
    const uint32_t vertexBytes = (uint32_t)model[0];
    const uint8_t* entry = vertices + vertexBytes;
    entry += 4 + (uint16_t)*(const int16_t*)entry * 16;
    entry += 4 + *(const uint32_t*)entry * 20;
    const uint32_t gt = (uint16_t)*(const int16_t*)entry;
    entry += 4;
    const uint32_t gq = *(const uint32_t*)(entry + gt * 20);
    const uint8_t* end = entry + gt * 20 + 4 + gq * 24;
    // the RSP reads the model from RDRAM
    data_cache_hit_writeback(vertices, (uint32_t)(end - vertices));

    const MATRIX* m = &g_psyz_gte.m;
    w[0] = vertexBytes >> 3;
    w[1] = PhysicalAddr(vertices);
    w[2] = ((uint32_t)(uint16_t)m->m[0][0] << 16) | (uint16_t)m->m[1][0];
    w[3] = ((uint32_t)(uint16_t)m->m[2][0] << 16) | (uint16_t)m->m[0][1];
    w[4] = ((uint32_t)(uint16_t)m->m[1][1] << 16) | (uint16_t)m->m[2][1];
    w[5] = ((uint32_t)(uint16_t)m->m[0][2] << 16) | (uint16_t)m->m[1][2];
    w[6] = ((uint32_t)(uint16_t)m->m[2][2] << 16) | (uint16_t)g_psyz_gte.h;
    w[7] = (uint32_t)m->t[0];
    w[8] = (uint32_t)m->t[1];
    w[9] = (uint32_t)m->t[2];
    w[10] = ((uint32_t)(uint16_t)g_psyz_gte.ofx << 16) | (uint16_t)g_psyz_gte.ofy;
    w[11] = 0;
    w[12] = PhysicalAddr(entry);
    w[13] = (gt << 16) | gq;
    w[14] = ((flags & 0x20) ? BTLM_NO_CULL : 0) | (flipped ? BTLM_FLIPPED : 0); // MODEL_NO_CULL
    w[15] = 0;
}

static void RspModelWrite(const uint32_t* w) {
    rspq_write(s_rspm_ovl, 0, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7],
               w[8], w[9], w[10], w[11], w[12], w[13], w[14], w[15]);
}

void* N64_RspModelSubmit(const int* model, int flags, int flipped, unsigned long* bucket,
                         void* prim, int* faces) {
    uint32_t* pkt = prim;
    N64_RspModelInit();
    RspModelArgs(pkt + 4, model, flags, flipped);
    *faces = (int)((pkt[4 + 13] >> 16) + (pkt[4 + 13] & 0xFFFF) * 2);
    // the tag of this port is two words, link and length
    pkt[2] = (uint32_t)RSPM_CODE << 24;
    pkt[3] = (uint32_t)(pkt + 4);
    setlen(pkt, 2);
    addPrim(bucket, pkt);
    return pkt + 4 + RSPM_ARGS;
}

// Clears the Z-buffer rows the battle view can reach
static void RspModelClearZ(void) {
    const surface_t z = surface_make_linear(s_rspm_z, FMT_RGBA16, s_rspm_z_width, RSPM_Z_ROWS);
    if (s_rspm_z_stale) {
        // no dirty cache line may be written back over the depth values
        data_cache_hit_writeback_invalidate(s_rspm_z, s_rspm_z_width * 2 * RSPM_Z_ROWS);
        s_rspm_z_stale = 0;
    }
    rdpq_set_color_image(&z);
    rdpq_set_mode_fill(color_from_packed16(ZBUF_MAX));
    rdpq_fill_rectangle(0, 0, s_rspm_z_width, RSPM_Z_ROWS);
    rdpq_set_color_image(s_cur_fb);
    rdpq_set_z_image(&z);
    ApplyPs1Scissor();
    s_rspm_z_clean = 1;
    s_last_sprt_mode = -1;
}

static int N64_RspModelCmdHandler(const unsigned long* words, int avail, void* userdata) {
    (void)userdata;
    if (avail < 2) return avail > 0 ? avail : 1;
    const uint32_t* args = (const uint32_t*)words[1];
    MC_Break(19);
    const int base_x = s_draw_ofs_x - s_disp_x + s_x_pad;
    const int base_y = s_draw_ofs_y - ActiveBufferBaseY();
    if (!s_display_enabled || !IsUnscaledWidthMode() || s_disp_h != 240 ||
        (unsigned)(base_x + 1000) > 2000u || (unsigned)(base_y + 1000) > 2000u) {
        return 2;
    }
    EnsureRdpAttached();
    if (!s_cur_fb || !s_rspm_z || s_rspm_z_width != s_cur_fb->width) return 2;
    FlushAllBatches();
    s_rspm_idle = 0;
    // a drawing area taller than the Z-buffer gets no depth test
    const int zbuf = (MapY_Q2(s_area_y1 + 1) >> 2) <= RSPM_Z_ROWS;
    if (zbuf && !s_rspm_z_clean) {
        RspModelClearZ();
    }
    if (s_last_sprt_mode != (RSPM_MODE_KEY | zbuf)) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        rdpq_mode_zbuf(zbuf, zbuf);
        s_last_sprt_mode = RSPM_MODE_KEY | zbuf;
        s_last_sprt_col = SPRT_COL_UNKNOWN;
        s_last_surf = NULL;
    }
    uint32_t w[RSPM_ARGS];
    memcpy(w, args, sizeof(w));
    w[11] = ((uint32_t)(uint16_t)base_x << 16) | (uint16_t)base_y;
    if (zbuf) w[14] |= BTLM_ZBUF;
    rdpq_tracking.autosync |= AUTOSYNC_PIPE;
    RspModelWrite(w);
    return 2;
}

#ifdef FF7_RSP_MODELS_CHECK
#include "n64_rspmodel_check.inc"
#endif
