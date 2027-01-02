#pragma GCC optimize("O3")
#include <dragonfs.h>
#include <video.h>
#include <h264.h>
#include <mpeg1.h>
#include <yuv.h>
#include <wav64.h>
#include <mixer.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <psyz.h>
#include <psyz/gpu.h>
#include <psyz/log.h>
#include <libgpu.h>
#include <surface.h>
#include <display.h>
#include <timer.h>
#include <exception.h>
#include <n64sys.h>
#include <rspq.h>
#include <rdpq.h>
#include <rdpq_attach.h>
#include <rdpq_mode.h>
#include <rdpq_rect.h>
#include <rdpq_tex.h>
#include <rdpq_tri.h>
#include "../draw.h"
#include "../internal.h"
typedef RECT PS1_RECT;
#include "../platform/rasterizer.h"
#include "n64.h"

// Match libdragon's rdpq_tracking_t bitfield layout (rdpq_internal.h)
typedef struct {
    uint32_t autosync : 17;
    bool mode_freeze : 1;
    uint8_t cycle_type_known : 2;
    uint8_t cycle_type_frozen : 2;
} n64_rdpq_tracking_t;
extern n64_rdpq_tracking_t rdpq_tracking;

static int s_display_inited = 0;
static int s_display_enabled = 0;
static int s_has_displayed = 0;
static int s_disp_x = 0;
static int s_disp_y = 0;
static int s_upper_disp_y = 240;
static int s_disp_w = 320;
static int s_disp_h = 240;
static int s_fb_w = 328;
static int s_x_pad = 4;
static int s_vsync_count = 0;
static uint32_t s_last_vsync_us = 0;
static PsyzAspectMode s_aspect_mode = PSYZ_ASPECT_DISPLAY;
static PsyzDitherMode s_dither_mode = PSYZ_DITHER_AUTO;

static surface_t* s_cur_fb = NULL;
static surface_t* s_last_fb = NULL;
static surface_t* s_prev_presented_fb = NULL;
static int s_prev_presented_disp_y = -1;
static int s_last_sprt_mode = -1;
// Last RGBA sent as the sprite prim colour. Wider than a colour so "unknown" cannot match opaque white.
#define SPRT_COL_UNKNOWN UINT64_MAX
static uint64_t s_last_sprt_col = SPRT_COL_UNKNOWN;
static const surface_t* s_last_surf = NULL;

static uint32_t s_mru_k1_hi = 0;
static uint32_t s_mru_k1_lo = 0;
static uint32_t s_mru_k2_hi = 0;
static uint32_t s_mru_k2_lo = 0;
static u32 s_mru_gen = 0;
static const surface_t* s_mru_surf = NULL;

// PS1 GPU state mirrored for rdpq
static int s_draw_ofs_x = 0;
static int s_draw_ofs_y = 0;
static int s_area_x0 = 0, s_area_y0 = 0;
static int s_area_x1 = 1023, s_area_y1 = 511;
static u16 s_cur_tpage = 0;
static u8 s_twin_and_x = 0xff, s_twin_and_y = 0xff;
static u8 s_twin_or_x = 0, s_twin_or_y = 0;
static u32 s_vram_gen = 1;
// Opaque 4/8bpp polygon textures stay paletted (CI4/CI8), which makes them 2-4x
// smaller in the texture pool. Only the polygon batcher asks for this. The
// switch is volatile so a debugger can turn it off to compare the picture.
static volatile int s_ci_enabled = 1;
static int s_tex_want_ci = 0;
static int s_mode_tlut = 0;

static u16 s_boot_bars[16];
static int s_boot_bar_max = 0;

static inline u16 Bgr555ToRgba5551(u16 c) {
    return (u16)(((c & 0x1F) << 11) | ((c & 0x03E0) << 1) | ((c >> 9) & 0x3E) | 1);
}

static inline u16 Rgba5551ToBgr555(u16 p) {
    return (u16)(((p >> 11) & 0x1F) | ((p >> 1) & 0x03E0) | ((p & 0x003E) << 9));
}

static inline int Sign11(int v) {
    v &= 0x7FF;
    return (v & 0x400) ? (v | ~0x7FF) : v;
}

static inline uint8_t ModTexByte(uint32_t c) {
    uint32_t m = (c & 0xFFu) << 1;
    return (uint8_t)(m > 255u ? 255u : m);
}

static void EnsureDisplay(void);
static void FlushSpriteBatch(void);
static void FlushPolyBatch(void);
static inline void FlushAllBatches(void);
static void MC_Setter(void);
static int MC_SetEvt(int kind, const uint32_t* canon, const uint32_t* act, int n);
static void MC_Break(int vram);
static void MC_FrameEnd(void);
static void MC_Free(void);
static void MC_Capture(int P);
static void ApplyPs1Scissor(void);
static int N64_BgCacheCmdHandler(const unsigned long* words, int avail, void* userdata);
#ifdef FF7_RSP_MODELS
static int N64_RspModelCmdHandler(const unsigned long* words, int avail, void* userdata);
static void RspModelFrameEnd(void);
#endif

static void DrawHex3x5(u16* dst, int stride, int x0, int y0, u32 val, u16 fg) {
    static const u16 font[16] = {
        0x7B6F, 0x2492, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249,
        0x7BEF, 0x7BC9, 0x7BE5, 0x6BEF, 0x724F, 0x6B6E, 0x79E7, 0x79E4
    };
    for (int d = 0; d < 8; d++) {
        u16 g = font[(val >> ((7 - d) * 4)) & 0xF];
        int gx = x0 + d * 8;
        for (int r = 0; r < 5; r++) {
            for (int c = 0; c < 3; c++) {
                if (g & (1 << (14 - (r * 3 + c)))) {
                    for (int sy = 0; sy < 2; sy++) {
                        for (int sx = 0; sx < 2; sx++) {
                            dst[(y0 + r * 2 + sy) * stride + (gx + c * 2 + sx)] = fg;
                        }
                    }
                }
            }
        }
    }
}

static void N64_ExceptionHandler(exception_t* exc) {
    surface_t* fb = s_cur_fb ? s_cur_fb : s_last_fb;
    if (!fb) {
        EnsureDisplay();
        fb = display_get();
    }
    if (fb && fb->buffer) {
        u16* dst = (u16*)UncachedAddr(fb->buffer);
        int stride = fb->stride / 2;
        for (int y = 0; y < fb->height; y++) {
            for (int x = 0; x < fb->width; x++) {
                dst[y * stride + x] = 0xF801; // Bright Red
            }
        }
        for (int step = 1; step <= s_boot_bar_max && step < 16; step++) {
            u16 col = s_boot_bars[step];
            if (!col) continue;
            int y0 = step * 10;
            for (int y = y0; y < y0 + 8 && y < fb->height; y++) {
                for (int x = 16; x < 140 && x < fb->width; x++) {
                    dst[y * stride + x] = col;
                }
            }
        }
        if (exc) {
            DrawHex3x5(dst, stride, 160, 20, (u32)exc->code, 0xFFFF);
            if (exc->regs) {
                DrawHex3x5(dst, stride, 160, 40, exc->regs->epc, 0xFFFF);
                DrawHex3x5(dst, stride, 160, 60, exc->regs->cr, 0xFFFF);
                DrawHex3x5(dst, stride, 160, 80, (u32)exc->regs->ra, 0xFFE1);
                DrawHex3x5(dst, stride, 160, 100, (u32)exc->regs->sp, 0x07FF);
            }
        }
        if (fb != s_last_fb) {
            display_show(fb);
        }
    }
    while (1) {}
}

void N64_InstallExceptionHandler(void) {
    EnsureDisplay();
    register_exception_handler(N64_ExceptionHandler);
}

static void EnsureDisplay(void) {
    if (s_display_inited) {
        return;
    }
    timer_init();
    // Preallocate 376x240 triple-buffered (3 buffers) so menus & transitions run unlocked up to 60 FPS
    // without snapping down to 30 FPS whenever a frame slightly exceeds 16.67 ms!
    display_init((resolution_t){.width = 376, .height = 240, .interlaced = INTERLACE_OFF},
                 DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    s_fb_w = 328;
    s_x_pad = 4;
    display_change((resolution_t){.width = 328, .height = 240, .interlaced = INTERLACE_OFF},
                   DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();
    video_register_codec(&h264_codec);
    video_register_codec(&mpeg1_codec);
    yuv_init();
    SoftwareRasterizer_Reset();
    Psyz_GpuRegisterCommandHandler(0xF0, N64_BgCacheCmdHandler, NULL);
#ifdef FF7_RSP_MODELS
    Psyz_GpuRegisterCommandHandler(0xF1, N64_RspModelCmdHandler, NULL);
#endif
    s_display_inited = 1;
    s_last_vsync_us = (uint32_t)TICKS_TO_US(timer_ticks());
}

static video_t* s_movie_vid = NULL;

static void SyncDisplayResolution(void) {
    if (s_movie_vid) {
        return;
    }
    int want_fb_w = (s_disp_w > 320 && s_disp_w <= 400) ? 376 : 328;
    int want_x_pad = (want_fb_w == 376) ? 6 : 4;
    if (want_fb_w != s_fb_w) {
        FlushAllBatches();
        rspq_wait();
        display_change((resolution_t){.width = want_fb_w, .height = 240, .interlaced = INTERLACE_OFF},
                       DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
        s_fb_w = want_fb_w;
        s_x_pad = want_x_pad;
        s_prev_presented_fb = NULL;
        s_prev_presented_disp_y = -1;
    }
}

static inline void EnsureWhiteTile6(void) {
}

static uint32_t s_prof_wait_us = 0;

static void EnsureRdpAttached(void) {
    EnsureDisplay();
    if (!s_cur_fb) {
        SyncDisplayResolution();
        uint32_t wt0 = (uint32_t)TICKS_TO_US(timer_ticks());
        s_cur_fb = display_get();
        s_prof_wait_us += (uint32_t)TICKS_TO_US(timer_ticks()) - wt0;
        if (!s_cur_fb) return;
        s_last_fb = s_cur_fb;
        rdpq_attach(s_cur_fb, NULL);
        rdpq_set_scissor(0, 0, s_cur_fb->width, s_cur_fb->height);
        if (s_prev_presented_fb && s_prev_presented_fb != s_cur_fb &&
            s_disp_y == s_prev_presented_disp_y && s_prev_presented_fb->width == s_cur_fb->width) {
            rdpq_set_mode_copy(false);
            rdpq_tex_blit(s_prev_presented_fb, 0, 0, NULL);
        } else {
            rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
            rdpq_fill_rectangle(0, 0, s_cur_fb->width, s_cur_fb->height);
        }
        ApplyPs1Scissor();
        s_last_sprt_mode = -1;
        s_last_sprt_col = SPRT_COL_UNKNOWN;
        s_last_surf = NULL;
    }
}

void N64_BootBar(int step, u16 rgba5551) {
    MC_Break(16);
    EnsureDisplay();
    if (step > 0 && step < 16) {
        s_boot_bars[step] = rgba5551;
        if (step > s_boot_bar_max) s_boot_bar_max = step;
    }
    if (s_cur_fb) {
        FlushAllBatches();
        rdpq_detach_show();
        s_cur_fb = NULL;
    }
    surface_t* fb = display_get();
    if (!fb) return;
    s_last_fb = fb;
    rdpq_attach(fb, NULL);
    rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
    rdpq_fill_rectangle(0, 0, fb->width, fb->height);
    rdpq_detach_show();
}

// ---- Pre-assembled 320x240 Field Background Cache & 398 KB Unified Texture Pool ----
// Low RDRAM 0x8000B000..0x80062800 (150 KB BG cache + 200 KB tex pool = 350 KB) + 48 KB high RDRAM.
// When Field BG / Swirl is inactive (100% of Battle, Menus, Title, World Map), the texture pool
// borrows 0x8000B000..0x80030800 seamlessly so Battle's entire ~250 KB texture set stays cached!
#define TEX_CACHE_SLOTS      1024
#define BG_CACHE_BYTES       (320 * 240 * sizeof(uint16_t))
#define TEX_POOL_LO_BYTES    (194 * 1024)
#define TEX_POOL_LOW_TOTAL   (BG_CACHE_BYTES + TEX_POOL_LO_BYTES)
#define TEX_POOL_BYTES       TEX_POOL_LOW_TOTAL
#define MOVIE_ARENA_BG_CAP   0x4ED00u // 315.25 KB (fits 3 YUV420 320x224 DPB frames, leaving 29 KB tex pool)
#define TILE0_MAX_TMEM       4096

static uint16_t* const s_bg_cache = (uint16_t*)0x8000C800u;
static surface_t s_bg_surf;
static int s_bg_valid = 0;
static int s_swirl_tex_ready = 0;
static int s_swirl_sub_inited = 0;
static surface_t s_swirl_sub_surfs[10][7];
static int s_bg_ofs_x = 0x7FFFFFFF;
static int s_bg_ofs_y = 0x7FFFFFFF;
static uint32_t s_bg_vram_ver = 0;
static uint32_t s_bg_dirty_ver = 1;
static uint32_t s_bg_vis_hash = 0;
static uint16_t s_bg_map_id = 0xFFFF;
static int16_t s_bg_min_depth = -1;
static u16 s_bg_end_tpage = 0;
static uint16_t s_bg_dirty_cluts = 0;

static void ReclaimBgCacheFromTexPool(void);

void N64_InvalidateFieldBgCache(void) {
    ReclaimBgCacheFromTexPool();
    s_bg_dirty_ver++;
    s_bg_valid = 0;
    s_bg_dirty_cluts = 0;
    s_swirl_tex_ready = 0;
}

typedef struct {
    u16 tpage;
    u16 clut;
    u16 u0, v0, w, h;
    u32 twin_key;
    u32 gen;
    u32 pool_epoch;
    u32 alloc_cap;
    uint16_t* alloc_buf;
    surface_t surf;
    uint16_t* pal; // CI formats only
} N64TexEntry;
_Static_assert(sizeof(N64TexEntry) <= 48, "s_tex_cache has 48 KB");

static uint8_t* const s_tex_pool_base = (uint8_t*)0x8000C800u;
static uint32_t s_tex_pool_used = BG_CACHE_BYTES;
static uint32_t s_pool_epoch = 1;
static int s_pool_in_bg = 0;
static int s_movie_arena_active = 0;
static int s_movie_arena_use_bg = 0;
// Located in unused low RDRAM 0x80063000..0x8006F000 (between 0x80062FA6 and 0x800707BC)
static N64TexEntry* const s_tex_cache = (N64TexEntry*)0x80063000u;

void N64_InvalidateTexPoolAndBgCache(void) {
    FlushAllBatches();
    rspq_wait();
    s_tex_pool_used = BG_CACHE_BYTES;
    s_vram_gen++;
    s_pool_epoch++;
    s_pool_in_bg = 0;
    s_bg_dirty_ver++;
    s_bg_valid = 0;
    s_bg_dirty_cluts = 0;
    s_swirl_tex_ready = 0;
}

static void ReclaimBgCacheFromTexPool(void) {
    if (s_pool_in_bg) {
        FlushAllBatches();
        rspq_wait();
        s_tex_pool_used = BG_CACHE_BYTES;
        s_vram_gen++;
        s_pool_epoch++;
        s_pool_in_bg = 0;
    } else if (s_tex_pool_used < BG_CACHE_BYTES) {
        s_tex_pool_used = BG_CACHE_BYTES;
    }
}

static uint32_t s_prof_decode_us = 0;
static uint32_t s_prof_misses = 0;
static uint32_t s_prof_waits = 0;
static uint32_t s_prof_prims = 0;
static uint32_t s_prof_prim_us = 0;

// VRAM 64x256 "cells" (16 columns x 2 rows) read by the textured prims of a draw event
static uint32_t s_mc_used_ev = 0;
static inline uint32_t MC_CellMask(u16 tpage, u16 clut) {
    int depth = (tpage >> 7) & 3;
    int ncell = depth == 0 ? 1 : (depth == 1 ? 2 : 4);
    int col = tpage & 0xF, row = (tpage >> 4) & 1;
    uint32_t m = 0;
    for (int i = 0; i < ncell && col + i < 16; i++) m |= 1u << (col + i + 16 * row);
    if (depth < 2) {
        int cx = ((clut & 0x3F) * 16) >> 6, cy = ((clut >> 6) & 511) >> 8;
        int n = depth == 0 ? 1 : 4;
        for (int i = 0; i < n && cx + i < 16; i++) m |= 1u << (cx + i + 16 * (cy & 1));
    }
    return m;
}
static inline uint32_t MC_RectMask(int rx, int ry, int rw, int rh) {
    if (rw <= 0 || rh <= 0) return 0;
    int c0 = rx < 0 ? 0 : (rx >> 6), c1 = (rx + rw - 1) >> 6;
    int r0 = ry < 0 ? 0 : (ry >> 8), r1 = (ry + rh - 1) >> 8;
    if (c1 > 15) c1 = 15;
    if (r1 > 1) r1 = 1;
    uint32_t m = 0;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) m |= 1u << (c + 16 * r);
    return m;
}
static void MC_VramWrite(int rx, int ry, int rw, int rh, int id);

static uint32_t s_bg_page_mask = 0;

static inline uint32_t BgVramRectPageMask(int rx, int ry, int rw, int rh) {
    if (rw <= 0 || rh <= 0) return 0;
    int c0 = rx < 0 ? 0 : (rx >> 6), c1 = (rx + rw - 1) >> 6;
    int r0 = ry < 0 ? 0 : (ry >> 8), r1 = (ry + rh - 1) >> 8;
    if (c1 > 15) c1 = 15;
    if (r1 > 1) r1 = 1;
    uint32_t m = 0;
    for (int r = r0; r <= r1; r++) {
        for (int c = c0; c <= c1; c++) {
            m |= (1u << (c + 16 * r));
        }
    }
    return m;
}

static inline uint32_t BgTpageMask(u16 tpage) {
    int depth = (tpage >> 7) & 3;
    int ncell = (depth == 0) ? 1 : ((depth == 1) ? 2 : 4);
    int col = tpage & 0xF;
    int row = (tpage >> 4) & 1;
    uint32_t m = 0;
    for (int i = 0; i < ncell && col + i < 16; i++) {
        m |= (1u << (col + i + 16 * row));
    }
    return m;
}

static void CiInvalidate(int rx, int ry, int rx1, int ry1);

static void InvalidateVramRect(int rx, int ry, int rw, int rh) {
    if (rw <= 0 || rh <= 0) return;
    int rx1 = rx + rw;
    int ry1 = ry + rh;
    // Only invalidate full BG cache when a VRAM write touches an actual Field BG texture page (e.g. MIM load / type 3 anim),
    // never when Kawai eye/mouth blink textures write into 3D character face pages (768..831, 256..479)!
    if (s_bg_valid && (BgVramRectPageMask(rx, ry, rw, rh) & s_bg_page_mask) != 0) {
        s_bg_dirty_ver++;
        s_bg_valid = 0;
    }
    // Field BG 4bpp & 8bpp CLUTs live at x=0..255, y=480..495; mark individual CLUT rows dirty for incremental patching
    if (ry < 496 && ry1 > 480 && rx < 256 && rx1 > 0) {
        int cy0 = ry < 480 ? 480 : ry;
        int cy1 = ry1 > 496 ? 496 : ry1;
        for (int cy = cy0; cy < cy1; cy++) {
            s_bg_dirty_cluts |= (uint16_t)(1u << (cy - 480));
        }
    }
    CiInvalidate(rx, ry, rx1, ry1);
    for (int i = 0; i < TEX_CACHE_SLOTS; i++) {
        N64TexEntry* e = &s_tex_cache[i];
        if (e->gen != s_vram_gen) continue;
        int cy = (e->clut >> 6) & 511;
        if (cy >= ry && cy < ry1) {
            int cx = (e->clut & 0x3F) * 16;
            int cw = ((e->tpage >> 7) & 3) == 0 ? 16 : 256;
            if (cx < rx1 && cx + cw > rx) {
                e->gen = 0;
                e->twin_key = (u32)s_vsync_count;
                s_mru_surf = NULL;
                continue;
            }
        }
        int ew = e->w & 0x3FF;
        int ty = ((e->tpage >> 4) & 1) * 256 + (e->v0 & 0xFF);
        int ty1 = ty + e->h;
        if (ty < ry1 && ty1 > ry) {
            int tx = (e->tpage & 0xF) * 64;
            int depth = (e->tpage >> 7) & 3;
            int ux0 = tx + (depth == 0 ? (e->u0 >> 2) : (depth == 1 ? (e->u0 >> 1) : e->u0));
            int ux1 = ux0 + (depth == 0 ? ((ew + 3) >> 2) : (depth == 1 ? ((ew + 1) >> 1) : ew)) + 1;
            if (ux0 < rx1 && ux1 > rx) {
                e->gen = 0;
                e->twin_key = (u32)s_vsync_count;
                s_mru_surf = NULL;
            }
        }
    }
}

static inline uint32_t Bgr555ToAdditiveRgba32(u16 c) {
    uint32_t rgb = c & 0x7FFFu;
    if (!rgb) return 0u; // Both 0x0000 and 0x8000 (PS1 STP black) add zero light
    uint32_t r5 = rgb & 31u;
    uint32_t g5 = (rgb >> 5) & 31u;
    uint32_t b5 = (rgb >> 10) & 31u;
    uint32_t r8 = (r5 << 3) | (r5 >> 2);
    uint32_t g8 = (g5 << 3) | (g5 >> 2);
    uint32_t b8 = (b5 << 3) | (b5 >> 2);
    uint32_t tmax = r8;
    if (g8 > tmax) tmax = g8;
    if (b8 > tmax) tmax = b8;
    uint32_t nr = (r8 * 255u) / tmax;
    uint32_t ng = (g8 * 255u) / tmax;
    uint32_t nb = (b8 * 255u) / tmax;
    return (nr << 24) | (ng << 16) | (nb << 8) | tmax;
}

// PS1 semi-transparency texture decode modes:
//   0: Opaque / non-semi FMT_RGBA16 (texel==0 -> alpha 0, else alpha 1)
//   1: Additive ABR 1 (B + F) & ABR 3 (B + 0.25F) -> FMT_RGBA32 luminance-normalized
//   2: Subtractive ABR 2 (B - F, used by all FF7 hand cursors & shadows) -> FMT_RGBA32 honoring PS1 STP bit 15:
//        texel == 0x0000          -> transparent (0,0,0,0)
//        (texel & 0x8000) == 0    -> 100% opaque RGB (r8,g8,b8,255)  [white cursor glove & outline!]
//        (texel & 0x8000) != 0    -> darken shadow   (0,0,0,max(2,max(r8,g8,b8)))
//   3: Half-blend ABR 0 (0.5B + 0.5F) -> FMT_RGBA32 honoring PS1 STP bit 15:
//        texel == 0x0000          -> transparent (0,0,0,0)
//        (texel & 0x8000) == 0    -> 100% opaque RGB (r8,g8,b8,255)
//        (texel & 0x8000) != 0    -> 50% blend   RGB (r8,g8,b8,128)
static inline uint32_t Bgr555ToStpRgba32(u16 c, int tex_mode) {
    if (!c) return 0u;
    if (tex_mode == 1) {
        return Bgr555ToAdditiveRgba32(c);
    }
    uint32_t r5 = c & 31u;
    uint32_t g5 = (c >> 5) & 31u;
    uint32_t b5 = (c >> 10) & 31u;
    uint32_t r8 = (r5 << 3) | (r5 >> 2);
    uint32_t g8 = (g5 << 3) | (g5 >> 2);
    uint32_t b8 = (b5 << 3) | (b5 >> 2);
    if (!(c & 0x8000u)) {
        return (r8 << 24) | (g8 << 16) | (b8 << 8) | 255u;
    }
    if (tex_mode == 2) {
        uint32_t tmax = r8;
        if (g8 > tmax) tmax = g8;
        if (b8 > tmax) tmax = b8;
        if (tmax < 2u) tmax = 2u;
        return tmax;
    }
    return (r8 << 24) | (g8 << 16) | (b8 << 8) | 128u;
}

// ---- Shared index pages ----
// A scene can ask for so many overlapping tiles of one indexed texture page that
// their copies overflow the pool every frame (battle 310: 167 KB of tiles from a
// 64 KB page). A page that did so gets one copy of its indices instead, filled
// in 16x16 blocks as tiles need them; its tiles point into it and share
// palettes. Other pages keep one copy per tile.
#define CI_PAGES 6
#define CI_PALS 12
typedef struct {
    uint8_t* data;
    uint32_t epoch; // s_pool_epoch when made, 0 when free
    uint32_t done[8];
    uint8_t key;
} N64CiPage;
typedef struct {
    uint16_t* data;
    uint32_t epoch;
    u16 clut, count;
} N64CiPal;
static N64CiPage s_ci_page[CI_PAGES];
static N64CiPal s_ci_pal[CI_PALS];
static uint32_t s_ci_demand[64]; // bytes of tiles converted since the last wipe
static uint64_t s_ci_paged;      // pages that get a shared copy
static uint32_t s_ci_epoch;
volatile int g_n64_ci_pages = 1; // 0 off, 1 after an overflow, 2 always (testing)

// page number and depth
static inline int CiPageKey(u16 tp) { return (tp & 0x1F) | (((tp >> 7) & 1) << 5); }
static inline uint32_t CiPageBytes(int key) { return (key & 32) ? 0x10000u : 0x8000u; }

static void TexPoolWipe(uint32_t min_start) {
    FlushAllBatches();
    rspq_wait();
    s_prof_waits++;
    // what was asked for since the last wipe decides which pages are shared
    if (s_ci_epoch != s_pool_epoch) {
        s_ci_paged = 0;
        memset(s_ci_demand, 0, sizeof(s_ci_demand));
    }
    for (int k = 0; k < 64; k++) {
        if (s_ci_demand[k] >= CiPageBytes(k)) s_ci_paged |= 1ull << k;
        s_ci_demand[k] = 0;
    }
    s_tex_pool_used = min_start;
    s_vram_gen++;
    s_pool_epoch++;
    s_pool_in_bg = 0;
    s_ci_epoch = s_pool_epoch;
}

static uint8_t* TexPoolTake(uint32_t bytes) {
    if (s_tex_pool_used < BG_CACHE_BYTES) {
        s_pool_in_bg = 1;
    }
    uint8_t* p = s_tex_pool_base + s_tex_pool_used;
    s_tex_pool_used += bytes;
    return p;
}

// Room for `bytes` more, wiping the pool if needed
static void TexPoolReserve(uint32_t bytes) {
    uint32_t min_start = (s_movie_arena_active && s_movie_arena_use_bg)
                             ? MOVIE_ARENA_BG_CAP
                             : ((s_bg_valid || s_swirl_tex_ready) ? BG_CACHE_BYTES : 0u);
    if (s_tex_pool_used < min_start) {
        s_tex_pool_used = min_start;
    }
    if (s_tex_pool_used + bytes > TEX_POOL_BYTES) {
        TexPoolWipe(min_start);
    }
}

// Drops the copies a VRAM write touches. Tiles outside the written rectangle keep
// using the old memory, which stays as it is until the pool is wiped.
static void CiInvalidate(int rx, int ry, int rx1, int ry1) {
    for (int i = 0; i < CI_PAGES; i++) {
        N64CiPage* p = &s_ci_page[i];
        if (p->epoch != s_pool_epoch) continue;
        const int x = (p->key & 0xF) * 64, y = ((p->key >> 4) & 1) * 256;
        const int w = (p->key & 32) ? 128 : 64;
        if (x < rx1 && x + w > rx && y < ry1 && y + 256 > ry) {
            p->epoch = 0;
            // it is being written: do not share it again
            s_ci_paged &= ~(1ull << p->key);
        }
    }
    for (int i = 0; i < CI_PALS; i++) {
        N64CiPal* p = &s_ci_pal[i];
        if (p->epoch != s_pool_epoch) continue;
        const int x = (p->clut & 0x3F) * 16, y = (p->clut >> 6) & 511;
        if (x < rx1 && x + p->count > rx && y >= ry && y < ry1) p->epoch = 0;
    }
}

static void CiConvertPalette(uint16_t* pal, u16 clut, int count) {
    const u16* row = &SoftwareRasterizer_GetVram()[((clut >> 6) & 511) * VRAM_W];
    const int x = (clut & 0x3F) * 16;
    for (int i = 0; i < count; i++) {
        u16 t = row[(x + i) & 1023];
        pal[i] = t ? Bgr555ToRgba5551(t) : 0;
    }
    data_cache_hit_writeback(pal, count * 2);
}

// The indices of one 16x16 block in N64 order
static void CiConvertBlock(uint8_t* page, int key, int bx, int by) {
    const u16* vram = SoftwareRasterizer_GetVram();
    const int tx = (key & 0xF) * 64, ty = ((key >> 4) & 1) * 256;
    const int words = (key & 32) ? 8 : 4; // per block row
    for (int v = by * 16; v < by * 16 + 16; v++) {
        const u16* src = &vram[((ty + v) & 511) * VRAM_W];
        u16* dst = (u16*)(page + v * words * 32) + bx * words;
        for (int i = 0; i < words; i++) {
            u16 t = src[(tx + bx * words + i) & 1023];
            if (!(key & 32)) t = (u16)(((t & 0x0F0F) << 4) | ((t >> 4) & 0x0F0F));
            dst[i] = (u16)((t << 8) | (t >> 8));
        }
        data_cache_hit_writeback(dst, words * 2);
    }
}

// A tile as a window into the shared copy of its page, with a shared palette
static int CiSharedTile(N64TexEntry* e, u16 tp, u16 clut, int u0, int v0, int w, int h) {
    const int key = CiPageKey(tp);
    const int count = (key & 32) ? 256 : 16;
    const int stride = (key & 32) ? 256 : 128;
    // the movie arena leaves too little of the pool
    if (s_movie_arena_active) return 0;
    N64CiPage *page, *free_page;
    N64CiPal *pal, *free_pal;
    // make room for what is missing; a wipe in doing so loses the rest too
    for (int pass = 0; pass < 2; pass++) {
        page = free_page = NULL;
        for (int i = 0; i < CI_PAGES; i++) {
            if (s_ci_page[i].epoch != s_pool_epoch) free_page = &s_ci_page[i];
            else if (s_ci_page[i].key == key) page = &s_ci_page[i];
        }
        pal = free_pal = NULL;
        for (int i = 0; i < CI_PALS; i++) {
            if (s_ci_pal[i].epoch != s_pool_epoch) free_pal = &s_ci_pal[i];
            else if (s_ci_pal[i].clut == clut && s_ci_pal[i].count == count) pal = &s_ci_pal[i];
        }
        const uint32_t need = (page ? 0 : CiPageBytes(key)) + (pal ? 0 : (uint32_t)(count * 2 + 15) & ~15u);
        const uint32_t epoch = s_pool_epoch;
        if (need) TexPoolReserve(need);
        if (epoch == s_pool_epoch) break;
    }
    if ((!page && !free_page) || (!pal && !free_pal)) return 0;
    if (!page) {
        page = free_page;
        page->data = TexPoolTake(CiPageBytes(key));
        page->epoch = s_pool_epoch;
        page->key = (uint8_t)key;
        memset(page->done, 0, sizeof(page->done));
    }
    if (!pal) {
        pal = free_pal;
        pal->data = (uint16_t*)TexPoolTake((count * 2 + 15) & ~15);
        pal->epoch = s_pool_epoch;
        pal->clut = clut;
        pal->count = (u16)count;
        CiConvertPalette(pal->data, clut, count);
    }
    for (int by = v0 >> 4; by <= (v0 + h - 1) >> 4; by++) {
        for (int bx = u0 >> 4; bx <= (u0 + w - 1) >> 4; bx++) {
            const int bit = by * 16 + bx;
            if (!(page->done[bit >> 5] & (1u << (bit & 31)))) {
                CiConvertBlock(page->data, key, bx, by);
                page->done[bit >> 5] |= 1u << (bit & 31);
            }
        }
    }
    e->surf = surface_make(page->data + v0 * stride + ((key & 32) ? u0 : u0 / 2),
                           (key & 32) ? FMT_CI8 : FMT_CI4, (uint16_t)w, (uint16_t)h, (uint16_t)stride);
    e->pal = pal->data;
    // the entry owns no memory of its own
    e->alloc_buf = NULL;
    e->alloc_cap = 0;
    return 1;
}

static const surface_t* GetPs1TexSurfaceScaled(u16 tpage, u16 clut, int u0, int v0, int w, int h, int shrink, int tex_mode) {
    s_mc_used_ev |= MC_CellMask(tpage, clut);
    if (w <= 0) w = 1;
    if (h <= 0) h = 1;
    if (w > 256) w = 256;
    if (h > 256) h = 256;
    if (shrink < 1) shrink = 1;
    int is_32bit = (tex_mode != 0);
    u16 tp = (u16)((tpage & 0x1FF) | ((tex_mode & 3) << 9));
    if (!is_32bit && s_swirl_tex_ready && shrink == 1 && w == 32 && h == 32 && ((tp >> 7) & 3) == 2 && ((tp >> 4) & 1) == 0) {
        int sx0 = (tp & 0xF) * 64 + u0;
        int sy0 = v0 - 8;
        if ((sx0 & 31) == 0 && (sy0 & 31) == 0 && sx0 >= 0 && sx0 < 320 && sy0 >= 0 && sy0 < 224) {
            return &s_swirl_sub_surfs[sx0 >> 5][sy0 >> 5];
        }
    }
    u16 w_key = (u16)((w & 0x3FF) | ((shrink == 2) ? 0x4000 : ((shrink == 4) ? 0x8000 : ((shrink > 4) ? 0xC000 : 0))));
    u32 twin_key = ((u32)s_twin_and_x << 24) | ((u32)s_twin_and_y << 16) | ((u32)s_twin_or_x << 8) | (u32)s_twin_or_y;

    // CI textures share TMEM with their palette, so only 2KB of texels fit.
    int ci = 0, ci_stride = 0;
    if (s_tex_want_ci && s_ci_enabled && !is_32bit) {
        int depth = (tpage >> 7) & 3;
        int cw = (w + shrink - 1) / shrink;
        int ch = (h + shrink - 1) / shrink;
        if (depth < 2) {
            ci_stride = ((depth == 0 ? (cw + 1) / 2 : cw) + 7) & ~7;
            if (ci_stride * ch <= 2048) {
                ci = depth == 0 ? 16 : 256;
                tp |= 0x800;
            }
        }
    }
    // can this tile be a window into a shared page? (rows must start 8-byte aligned)
    int shared = 0;
    if (ci && g_n64_ci_pages && shrink == 1 && s_twin_and_x == 0xFF && s_twin_and_y == 0xFF &&
        s_twin_or_x == 0 && s_twin_or_y == 0 && u0 >= 0 && v0 >= 0 && u0 + w <= 256 && v0 + h <= 256 &&
        (u0 & (ci == 256 ? 7 : 15)) == 0) {
        shared = g_n64_ci_pages > 1 ||
                 (s_ci_epoch == s_pool_epoch && ((s_ci_paged >> CiPageKey(tp)) & 1));
        if (shared) tp |= 0x1000;
    }

    uint32_t cur_k1_hi = ((uint32_t)tp << 16) | (uint32_t)clut;
    uint32_t cur_k1_lo = ((uint32_t)(u16)u0 << 16) | (uint32_t)(u16)v0;
    uint32_t cur_k2_hi = ((uint32_t)w_key << 16) | (uint32_t)(u16)h;
    uint32_t cur_k2_lo = twin_key;
    if (s_mru_gen == s_vram_gen && s_mru_surf &&
        s_mru_k1_hi == cur_k1_hi && s_mru_k1_lo == cur_k1_lo &&
        s_mru_k2_hi == cur_k2_hi && s_mru_k2_lo == cur_k2_lo) {
        return s_mru_surf;
    }

    uint32_t h1 = ((uint32_t)tp * 2654435761u) ^ ((uint32_t)clut * 2246822519u) ^
                  ((uint32_t)u0 * 3266489917u) ^ ((uint32_t)v0 * 668265263u) ^
                  ((uint32_t)w_key * 374761393u) ^ ((uint32_t)h * 2654435761u) ^
                  (twin_key * 1597334677u);
    uint32_t hash = h1 ^ (h1 >> 16);

    int dw = (w + shrink - 1) / shrink;
    int dh = (h + shrink - 1) / shrink;
    if (dw <= 0) dw = 1;
    if (dh <= 0) dh = 1;

    int stride_px = (dw + 3) & ~3;
    int pix_bytes = is_32bit ? 4 : 2;
    uint32_t bytes = (uint32_t)(stride_px * dh * pix_bytes);
    if (ci) {
        bytes = (uint32_t)(ci_stride * dh + ci * 2); // indices, then palette
    }
    uint32_t alloc_bytes = (bytes + 15) & ~15u;
    if (alloc_bytes > TEX_POOL_LO_BYTES) {
        return NULL;
    }

    static int s_tex_cache_zeroed = 0;
    if (!s_tex_cache_zeroed) {
        memset(s_tex_cache, 0, TEX_CACHE_SLOTS * sizeof(N64TexEntry));
        s_tex_cache_zeroed = 1;
    }
    N64TexEntry* e = NULL;
    N64TexEntry* reusable_e = NULL;
    for (int probe = 0; probe < 16; probe++) {
        N64TexEntry* cand = &s_tex_cache[(hash + (uint32_t)probe) & (TEX_CACHE_SLOTS - 1)];
        if (cand->gen == s_vram_gen && cand->tpage == tp && cand->clut == clut &&
            cand->u0 == (u16)u0 && cand->v0 == (u16)v0 && cand->w == w_key && cand->h == (u16)h &&
            cand->twin_key == twin_key) {
            s_mru_k1_hi = cur_k1_hi;
            s_mru_k1_lo = cur_k1_lo;
            s_mru_k2_hi = cur_k2_hi;
            s_mru_k2_lo = cur_k2_lo;
            s_mru_gen = s_vram_gen;
            s_mru_surf = &cand->surf;
            return &cand->surf;
        }
        if (cand->gen != s_vram_gen) {
            if (!reusable_e && cand->pool_epoch == s_pool_epoch && cand->alloc_buf != NULL &&
                cand->alloc_cap >= alloc_bytes &&
                (cand->gen != 0 || cand->twin_key + 1u < (u32)s_vsync_count)) {
                reusable_e = cand;
            }
            if (!e) {
                e = cand;
            }
        }
    }
    if (reusable_e) e = reusable_e;
    if (!e) e = &s_tex_cache[hash & (TEX_CACHE_SLOTS - 1)];

    uint16_t* dst = NULL;
    if (ci) {
        if (s_ci_epoch != s_pool_epoch) {
            s_ci_paged = 0;
            memset(s_ci_demand, 0, sizeof(s_ci_demand));
            s_ci_epoch = s_pool_epoch;
        }
        s_ci_demand[CiPageKey(tp)] += alloc_bytes;
        if (shared && CiSharedTile(e, tp, clut, u0, v0, dw, dh)) {
            s_prof_misses++;
            e->pool_epoch = s_pool_epoch;
            goto filled;
        }
    }
    if (e->gen != s_vram_gen && e->pool_epoch == s_pool_epoch && e->alloc_buf != NULL &&
        e->alloc_cap >= alloc_bytes &&
        (e->gen != 0 || e->twin_key + 1u < (u32)s_vsync_count)) {
        dst = e->alloc_buf;
    } else {
        TexPoolReserve(alloc_bytes);
        dst = (uint16_t*)TexPoolTake(alloc_bytes);
        e->pool_epoch = s_pool_epoch;
        e->alloc_buf = dst;
        e->alloc_cap = alloc_bytes;
    }
    s_prof_misses++;
    uint32_t dec_t0 = (uint32_t)TICKS_TO_US(timer_ticks());

    const u16* vram = SoftwareRasterizer_GetVram();
    int tx = (tp & 0xF) * 64;
    int ty_base = ((tp >> 4) & 1) * 256;
    int depth = (tp >> 7) & 3;
    int cx_base = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 511;
    const u16* clut_row = &vram[cy * VRAM_W];

    if (ci) {
        for (int py = 0; py < dh; py++) {
            int vv = ((v0 + py * shrink) & s_twin_and_y) | s_twin_or_y;
            const u16* vrow = &vram[((ty_base + (vv & 0xFF)) & 511) * VRAM_W];
            uint8_t* drow = (uint8_t*)dst + py * ci_stride;
            if (ci == 256) {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    drow[px] = (uint8_t)(vrow[(tx + (uu >> 1)) & 1023] >> ((uu & 1) * 8));
                }
            } else {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    int idx = (vrow[(tx + (uu >> 2)) & 1023] >> ((uu & 3) * 4)) & 15;
                    if (px & 1) {
                        drow[px >> 1] |= (uint8_t)idx;
                    } else {
                        drow[px >> 1] = (uint8_t)(idx << 4);
                    }
                }
            }
        }
        u16* pal = (u16*)((uint8_t*)dst + ci_stride * dh);
        e->pal = pal;
        for (int i = 0; i < ci; i++) {
            u16 t = clut_row[(cx_base + i) & 1023];
            pal[i] = t ? Bgr555ToRgba5551(t) : 0;
        }
    } else if (is_32bit) {
        uint32_t* dst32 = (uint32_t*)dst;
        for (int py = 0; py < dh; py++) {
            int vv = ((v0 + py * shrink) & s_twin_and_y) | s_twin_or_y;
            int ty = (ty_base + (vv & 0xFF)) & 511;
            const u16* vrow = &vram[ty * VRAM_W];
            uint32_t* drow = &dst32[py * stride_px];
            if (depth == 0) {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 2)) & 1023];
                    int idx = (packed >> ((uu & 3) * 4)) & 15;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    drow[px] = texel ? Bgr555ToStpRgba32(texel, tex_mode) : 0u;
                }
            } else if (depth == 1) {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 1)) & 1023];
                    int idx = (packed >> ((uu & 1) * 8)) & 255;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    drow[px] = texel ? Bgr555ToStpRgba32(texel, tex_mode) : 0u;
                }
            } else {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    u16 texel = vrow[(tx + uu) & 1023];
                    drow[px] = texel ? Bgr555ToStpRgba32(texel, tex_mode) : 0u;
                }
            }
        }
    } else if (shrink == 1 && s_twin_and_x == 0xFF && s_twin_and_y == 0xFF && s_twin_or_x == 0 && s_twin_or_y == 0) {
        u16 clut16[16];
        if (depth == 0) {
            for (int ci = 0; ci < 16; ci++) {
                u16 t = clut_row[(cx_base + ci) & 1023];
                clut16[ci] = t ? Bgr555ToRgba5551(t) : 0;
            }
        }
        for (int py = 0; py < dh; py++) {
            int ty = (ty_base + ((v0 + py) & 0xFF)) & 511;
            const u16* vrow = &vram[ty * VRAM_W];
            u16* drow = &dst[py * stride_px];
            if (depth == 0) {
                for (int px = 0; px < dw; px++) {
                    int uu = (u0 + px) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 2)) & 1023];
                    drow[px] = clut16[(packed >> ((uu & 3) * 4)) & 15];
                }
            } else if (depth == 1) {
                for (int px = 0; px < dw; px++) {
                    int uu = (u0 + px) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 1)) & 1023];
                    int idx = (packed >> ((uu & 1) * 8)) & 255;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    drow[px] = texel ? Bgr555ToRgba5551(texel) : 0;
                }
            } else {
                for (int px = 0; px < dw; px++) {
                    int uu = (u0 + px) & 0xFF;
                    u16 texel = vrow[(tx + uu) & 1023];
                    drow[px] = texel ? Bgr555ToRgba5551(texel) : 0;
                }
            }
        }
    } else {
        for (int py = 0; py < dh; py++) {
            int vv = ((v0 + py * shrink) & s_twin_and_y) | s_twin_or_y;
            int ty = (ty_base + (vv & 0xFF)) & 511;
            const u16* vrow = &vram[ty * VRAM_W];
            u16* drow = &dst[py * stride_px];
            if (depth == 0) {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 2)) & 1023];
                    int idx = (packed >> ((uu & 3) * 4)) & 15;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    drow[px] = texel ? Bgr555ToRgba5551(texel) : 0;
                }
            } else if (depth == 1) {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 1)) & 1023];
                    int idx = (packed >> ((uu & 1) * 8)) & 255;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    drow[px] = texel ? Bgr555ToRgba5551(texel) : 0;
                }
            } else {
                for (int px = 0; px < dw; px++) {
                    int uu = (((u0 + px * shrink) & s_twin_and_x) | s_twin_or_x) & 0xFF;
                    u16 texel = vrow[(tx + uu) & 1023];
                    drow[px] = texel ? Bgr555ToRgba5551(texel) : 0;
                }
            }
        }
    }
    data_cache_hit_writeback(dst, bytes);
    s_prof_decode_us += (uint32_t)TICKS_TO_US(timer_ticks()) - dec_t0;

    if (ci) {
        e->surf = surface_make(dst, ci == 256 ? FMT_CI8 : FMT_CI4, (uint16_t)dw, (uint16_t)dh, (uint16_t)ci_stride);
    } else {
        e->surf = surface_make(dst, is_32bit ? FMT_RGBA32 : FMT_RGBA16, (uint16_t)dw, (uint16_t)dh, (uint16_t)(stride_px * pix_bytes));
    }
filled:
    e->tpage = tp;
    e->clut = clut;
    e->u0 = (u16)u0;
    e->v0 = (u16)v0;
    e->w = w_key;
    e->h = (u16)h;
    e->twin_key = twin_key;
    e->gen = s_vram_gen;
    s_mru_k1_hi = cur_k1_hi;
    s_mru_k1_lo = cur_k1_lo;
    s_mru_k2_hi = cur_k2_hi;
    s_mru_k2_lo = cur_k2_lo;
    s_mru_gen = s_vram_gen;
    s_mru_surf = &e->surf;
    return &e->surf;
}

static inline const surface_t* GetPs1TexSurface(u16 tpage, u16 clut, int u0, int v0, int w, int h, int tex_mode) {
    return GetPs1TexSurfaceScaled(tpage, clut, u0, v0, w, h, 1, tex_mode);
}

static inline int GetPs1TexMode(int semi, int eff_abr) {
    if (!semi) return 0;
    if (s_swirl_tex_ready && (eff_abr == 0 || eff_abr == 3)) return 0;
    if (eff_abr == 1) return 1;
    if (eff_abr == 3) return 1;
    if (eff_abr == 2) return 2;
    return 3; // eff_abr == 0
}

// Field & Swirl use disp.y = 232 for upper buffer; Battle & Menus use disp.y = 240!
static inline int ActiveBufferBaseY(void) {
    return (s_area_y0 >= 200) ? s_upper_disp_y : 0;
}

static inline int IsUnscaledWidthMode(void) {
    return (s_disp_w <= 0 || s_disp_w == 320 || (s_disp_w > 320 && s_disp_w <= 400));
}

static inline float MapX(int psx_x) {
    if (IsUnscaledWidthMode()) {
        return (float)(psx_x - s_disp_x + s_x_pad);
    }
    return (float)s_x_pad + (float)(psx_x - s_disp_x) * (320.0f / (float)s_disp_w);
}

static inline float MapY(int psx_y) {
    float sy = (float)(psx_y - ActiveBufferBaseY());
    if (s_disp_h > 0 && s_disp_h != 240) {
        sy = sy * (240.0f / (float)s_disp_h);
    }
    return sy;
}

static inline int MapX_Q2(int psx_x) {
    if (IsUnscaledWidthMode()) {
        return (psx_x - s_disp_x + s_x_pad) << 2;
    }
    return (s_x_pad << 2) + ((psx_x - s_disp_x) * 1280) / s_disp_w;
}

static inline int MapY_Q2(int psx_y) {
    if (s_disp_h == 240 || s_disp_h <= 0) {
        return (psx_y - ActiveBufferBaseY()) << 2;
    }
    return ((psx_y - ActiveBufferBaseY()) * 960) / s_disp_h;
}

static void ApplyPs1Scissor(void) {
    if (!s_cur_fb) return;
    int x0 = MapX_Q2(s_area_x0) >> 2;
    int y0 = MapY_Q2(s_area_y0) >> 2;
    int x1 = MapX_Q2(s_area_x1 + 1) >> 2;
    int y1 = MapY_Q2(s_area_y1 + 1) >> 2;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)s_cur_fb->width) x1 = (int)s_cur_fb->width;
    if (y1 > (int)s_cur_fb->height) y1 = (int)s_cur_fb->height;
    if (x0 < x1 && y0 < y1) {
        rdpq_set_scissor(x0, y0, x1, y1);
    }
}

void Draw_Reset(void) {
    MC_Break(12);
    EnsureDisplay();
    FlushAllBatches();
    software_rasterizer.reset();
    s_draw_ofs_x = 0;
    s_draw_ofs_y = 0;
    s_area_x0 = 0; s_area_y0 = 0;
    s_area_x1 = 1023; s_area_y1 = 511;
    s_cur_tpage = 0;
    s_twin_and_x = s_twin_and_y = 0xff;
    s_twin_or_x = s_twin_or_y = 0;
    s_swirl_tex_ready = 0;
}

void Draw_DisplayEnable(unsigned int on) {
    MC_Setter();
    s_display_enabled = (on != 0);
    if (s_display_enabled) s_has_displayed = 1;
}

void Draw_DisplayArea(unsigned int x, unsigned int y) {
    MC_Setter();
    s_disp_x = (int)x;
    s_disp_y = (int)y;
    if (s_disp_y >= 200) {
        s_upper_disp_y = s_disp_y;
    }
}

void Draw_DisplayHorizontalRange(unsigned int start, unsigned int end) { (void)start; (void)end; }
void Draw_DisplayVerticalRange(unsigned int start, unsigned int end) { (void)start; (void)end; }

void Draw_SetDisplayMode(DisplayMode* mode) {
    MC_Setter();
    static const int widths[4] = {256, 320, 512, 640};
    if (!mode) return;
    if (mode->horizontal_resolution_368) {
        s_disp_w = 368;
    } else {
        s_disp_w = widths[mode->horizontal_resolution & 3];
    }
    s_disp_h = mode->vertical_resolution ? 480 : 240;
}

static void SetTexWin_Impl(unsigned int mask_x, unsigned int mask_y, unsigned int off_x, unsigned int off_y) {
    mask_x &= 31; mask_y &= 31;
    u8 na_x = (u8)~(mask_x * 8);
    u8 na_y = (u8)~(mask_y * 8);
    u8 no_x = (u8)((off_x & mask_x) * 8);
    u8 no_y = (u8)((off_y & mask_y) * 8);
    // Only flush if a poly batch is pending or if we are leaving/changing an active non-default texture window;
    // Actually, s_twin_* is ONLY ever read inside GetPs1TexSurfaceScaled (which runs synchronously inside Draw_PushPrim_Impl
    // BEFORE pushing into s_sprt_batch or s_poly_batch!). Neither FlushSpriteBatch nor FlushPolyBatch ever touches s_twin_*!
    s_twin_and_x = na_x;
    s_twin_and_y = na_y;
    s_twin_or_x = no_x;
    s_twin_or_y = no_y;
}
static void SetAreaStart_Impl(int x, int y) {
    if (s_area_x0 != x || s_area_y0 != y) {
        FlushAllBatches();
        s_area_x0 = x;
        s_area_y0 = y;
        ApplyPs1Scissor();
    }
}
static void SetAreaEnd_Impl(int x, int y) {
    if (s_area_x1 != x || s_area_y1 != y) {
        FlushAllBatches();
        s_area_x1 = x;
        s_area_y1 = y;
        ApplyPs1Scissor();
    }
}
// Setter events (kinds 2..6) are part of the frame-cache event stream
static void MC_ExecSetter(int kind, const uint32_t* w) {
    switch (kind) {
    case 2: s_cur_tpage = (u16)w[0]; break;
    case 3: SetTexWin_Impl(w[0], w[1], w[2], w[3]); break;
    case 4: SetAreaStart_Impl((int)w[0], (int)w[1]); break;
    case 5: SetAreaEnd_Impl((int)w[0], (int)w[1]); break;
    case 6: s_draw_ofs_x = Sign11((int)w[0]); s_draw_ofs_y = Sign11((int)w[1]); break;
    default: break;
    }
}

static inline uint32_t MC_CanonY(uint32_t y) {
    if (y >= (uint32_t)s_upper_disp_y && y < 512u) {
        int dy = (s_disp_w > 320 && s_disp_w <= 400 && y >= 240u) ? 232 : s_upper_disp_y;
        return y - (uint32_t)dy;
    }
    return y;
}

void Draw_SetTexpageMode(ParamDrawTexpageMode* p) {
    if (!p) return;
    uint32_t w[1] = {(u16)(p->tex_x | (p->tex_y << 4) | (p->semi_transparency << 5) |
                           (p->bpp << 7) | (p->dither << 9) | (p->dfe << 10))};
    if (MC_SetEvt(2, w, w, 1)) return;
    MC_ExecSetter(2, w);
}

void Draw_SetTextureWindow(unsigned int mask_x, unsigned int mask_y,
                           unsigned int off_x, unsigned int off_y) {
    uint32_t w[4] = {mask_x, mask_y, off_x, off_y};
    if (MC_SetEvt(3, w, w, 4)) return;
    MC_ExecSetter(3, w);
}

void Draw_SetAreaStart(int x, int y) {
    uint32_t a[2] = {(uint32_t)x, (uint32_t)y};
    uint32_t c[2] = {(uint32_t)x, MC_CanonY((uint32_t)y)};
    if (MC_SetEvt(4, c, a, 2)) return;
    MC_ExecSetter(4, a);
}
void Draw_SetAreaEnd(int x, int y) {
    uint32_t a[2] = {(uint32_t)x, (uint32_t)y};
    uint32_t c[2] = {(uint32_t)x, MC_CanonY((uint32_t)y)};
    if (MC_SetEvt(5, c, a, 2)) return;
    MC_ExecSetter(5, a);
}
void Draw_SetOffset(int x, int y) {
    uint32_t a[2] = {(uint32_t)x, (uint32_t)y};
    uint32_t c[2] = {(uint32_t)x, MC_CanonY((uint32_t)y)};
    if (MC_SetEvt(6, c, a, 2)) return;
    MC_ExecSetter(6, a);
}
void Draw_SetMask(int bit0, int bit1) { (void)bit0; (void)bit1; }

static void Draw_ClearImage_Impl(RECT* rect, u_char r, u_char g, u_char b) {
    if (!rect || rect->w <= 0 || rect->h <= 0) return;
    FlushAllBatches();
    if (s_display_enabled && rect->x == 0 && rect->w >= 256 && rect->y >= 0 && rect->y + rect->h <= 480) {
        if (rect->y >= ActiveBufferBaseY() && rect->y < ActiveBufferBaseY() + 248) {
            EnsureRdpAttached();
            if (s_cur_fb) {
                int x0 = MapX_Q2(rect->x) >> 2;
                int y0 = MapY_Q2(rect->y) >> 2;
                int x1 = MapX_Q2(rect->x + rect->w) >> 2;
                int y1 = MapY_Q2(rect->y + rect->h) >> 2;
                if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
                if (x1 > (int)s_cur_fb->width) x1 = (int)s_cur_fb->width;
                if (y1 > (int)s_cur_fb->height) y1 = (int)s_cur_fb->height;
                if (x0 < x1 && y0 < y1) {
                    s_last_sprt_mode = -1;
                    s_last_surf = NULL;
                    rdpq_set_scissor(0, 0, s_cur_fb->width, s_cur_fb->height);
                    rdpq_set_mode_fill(RGBA32(r, g, b, 255));
                    rdpq_fill_rectangle(x0, y0, x1, y1);
                    ApplyPs1Scissor();
                }
            }
        }
        return;
    }
    software_rasterizer.clear_image((PS1_RECT*)rect, r, g, b);
    InvalidateVramRect(rect->x, rect->y, rect->w, rect->h);
}

static void SyncLastFbToVram(int dst_y, int h, int fb_y0) {
    if (!s_last_fb || !s_last_fb->buffer || h <= 0) return;
    FlushAllBatches();
    rspq_wait();
    data_cache_hit_invalidate(s_last_fb->buffer, s_last_fb->height * s_last_fb->stride);
    const u16* src = (const u16*)s_last_fb->buffer;
    int sstride = s_last_fb->stride / 2;
    u16* vram = (u16*)SoftwareRasterizer_GetVram();
    int avail_w = (int)s_last_fb->width - s_x_pad;
    int w = (avail_w < 320) ? avail_w : 320;
    if (w <= 0) return;
    for (int row = 0; row < h; row++) {
        int fy = fb_y0 + row;
        int vy = dst_y + row;
        if (fy < 0 || fy >= (int)s_last_fb->height || vy < 0 || vy >= VRAM_H) continue;
        const u32* srow32 = (const u32*)&src[fy * sstride + s_x_pad];
        u32* drow32 = (u32*)&vram[vy * VRAM_W];
        int pairs = w >> 1;
        for (int p = 0; p < pairs; p++) {
            u32 sp = srow32[p];
            u16 hi = (u16)(0x8000u | Rgba5551ToBgr555((u16)(sp >> 16)));
            u16 lo = (u16)(0x8000u | Rgba5551ToBgr555((u16)sp));
            drow32[p] = ((u32)hi << 16) | lo;
        }
    }
}

void Draw_LoadImage(RECT* rect, u_long* p) {
    if (!rect) {
        MC_Break(13);
        FlushAllBatches();
        software_rasterizer.load_image((PS1_RECT*)rect, p);
        return;
    }
    // The game re-sends unchanged palettes and textures (battle re-uploads 30 CLUT rows every frame),
    // so compare first and invalidate only what differs. Framebuffer areas can be stale in VRAM, so
    // apart from tiny uploads only rects outside them are compared.
    int rx = rect->x, ry = rect->y, rw = rect->w, rh = rect->h;
    if (rw > 0 && rh > 0 && rx >= 0 && rx + rw <= VRAM_W && ry >= 0 && ry + rh <= VRAM_H &&
        ((rw <= 256 && rh <= 4) || ((rx >= 320 || ry >= 480) && rw * rh <= 16384))) {
        const u16* vram = SoftwareRasterizer_GetVram();
        const u16* src = (const u16*)p;
        int min_dx = rw, max_dx = -1, min_dy = rh, max_dy = -1;
        for (int dy = 0; dy < rh; dy++, src += rw) {
            const u16* cur = &vram[(ry + dy) * VRAM_W + rx];
            // VRAM holds the texels byte-swapped (see the rasterizer's load_image)
            int first = 0, last = rw - 1;
            while (first < rw && cur[first] == __builtin_bswap16(src[first])) first++;
            if (first == rw) {
                continue;
            }
            while (cur[last] == __builtin_bswap16(src[last])) last--;
            if (first < min_dx) min_dx = first;
            if (last > max_dx) max_dx = last;
            if (min_dy == rh) min_dy = dy;
            max_dy = dy;
        }
        if (max_dx < 0) {
            return; // Identical VRAM upload: skip flush & cache invalidation
        }
        int cx = rx + min_dx;
        int cy = ry + min_dy;
        int cw = max_dx - min_dx + 1;
        int ch = max_dy - min_dy + 1;
        MC_VramWrite(cx, cy, cw, ch, 13);
        FlushAllBatches();
        if (cy < 240) {
            s_swirl_tex_ready = 0;
        }
        software_rasterizer.load_image((PS1_RECT*)rect, p);
        InvalidateVramRect(cx, cy, cw, ch);
        return;
    }
    MC_VramWrite(rect->x, rect->y, rect->w, rect->h, 13);
    FlushAllBatches();
    if (rect->y < 240) {
        s_swirl_tex_ready = 0;
    }
    software_rasterizer.load_image((PS1_RECT*)rect, p);
    InvalidateVramRect(rect->x, rect->y, rect->w, rect->h);
}

void Draw_StoreImage(RECT* rect, u_long* p) {
    MC_Break(14);
    FlushAllBatches();
    if (rect && rect->x == 0 && rect->w == 320 && rect->y == 240) {
        SyncLastFbToVram(240, 224, 8);
    }
    software_rasterizer.store_image((PS1_RECT*)rect, p);
}

void Draw_MoveImage(RECT* rect, unsigned int x, unsigned int y) {
    if (rect) MC_VramWrite((int)x, (int)y, rect->w, rect->h, 15); else MC_Break(15);
    FlushAllBatches();
    if (rect && rect->x == 0 && rect->w == 320 && x == 0 && rect->y == 240 && y == 8) {
        if (s_last_fb && s_last_fb->buffer) {
            ReclaimBgCacheFromTexPool();
            rspq_wait();
            data_cache_hit_invalidate(s_last_fb->buffer, s_last_fb->height * s_last_fb->stride);
            if (!s_swirl_sub_inited) {
                for (int c = 0; c < 10; c++) {
                    for (int r = 0; r < 7; r++) {
                        s_swirl_sub_surfs[c][r] =
                            surface_make(&s_bg_cache[(8 + r * 32) * 320 + c * 32], FMT_RGBA16, 32, 32, 640);
                    }
                }
                s_swirl_sub_inited = 1;
            }
            const uint16_t* src16 = (const uint16_t*)s_last_fb->buffer;
            int sstride = s_last_fb->stride / 2;
            int copy_x0 = ((int)s_last_fb->width >= 320 + s_x_pad) ? s_x_pad : 0;
            for (int row = 0; row < 240 && row < (int)s_last_fb->height; row++) {
                const uint32_t* srow32 = (const uint32_t*)&src16[row * sstride + copy_x0];
                uint32_t* drow32 = (uint32_t*)&s_bg_cache[row * 320];
                for (int i = 0; i < 160; i++) {
                    drow32[i] = srow32[i] | 0x00010001u;
                }
            }
            data_cache_hit_writeback(s_bg_cache, BG_CACHE_BYTES);
            s_bg_valid = 0;
            s_bg_dirty_ver++;
            s_swirl_tex_ready = 1;
            s_last_surf = NULL;
        }
        // Preserve feedback framebuffer across Frame 1 of SysBattleSwirlRender even when D_80075DEC == 1
        s_prev_presented_disp_y = s_disp_y;
        return;
    }
    software_rasterizer.move_image((PS1_RECT*)rect, x, y);
    if (rect) InvalidateVramRect((int)x, (int)y, rect->w, rect->h);
}

void Draw_PutDispEnv(DISPENV* disp) {
    if (!disp) return;
    MC_Setter();
    s_disp_x = disp->disp.x;
    s_disp_y = disp->disp.y;
    if (s_disp_y >= 200) {
        s_upper_disp_y = s_disp_y;
    }
    if (disp->disp.w > 0) s_disp_w = disp->disp.w;
    if (disp->disp.h > 0) s_disp_h = disp->disp.h;
}

static uint32_t s_prof_t_reset = 0;
static uint32_t s_prof_t_flush = 0;

void Draw_ResetBuffer(void) {
    s_prof_t_reset = (uint32_t)TICKS_TO_US(timer_ticks());
}
void Draw_FlushBuffer(void) {
    FlushAllBatches();
    s_prof_t_flush = (uint32_t)TICKS_TO_US(timer_ticks());
    if (s_prof_t_reset) {
        s_prof_prim_us += (s_prof_t_flush - s_prof_t_reset);
        s_prof_t_reset = 0;
    }
}
int Draw_ExequeSync(void) { return 0; }

// Authentic 1-cycle Hardware RDP blenders for all 4 PS1 semi-transparency ABR modes:
//   ABR 0: 0.50*B + 0.50*F
//   ABR 1: 1.00*B + 1.00*F
//   ABR 2: 1.00*B - 1.00*F (approximated as 0.56*B shadow/darken in 1-cycle)
//   ABR 3: 1.00*B + 0.25*F
static void SetRdpBlender(bool semi, int abr) {
    if (!semi) {
        rdpq_mode_blender(0);
        return;
    }
    switch (abr & 3) {
    case 0:
        if (s_swirl_tex_ready) {
            // FMT_RGBA16 swirl sub-surfaces have alpha=1, so use FOG_ALPHA=128 for PS1 50/50 average blend
            rdpq_set_fog_color(RGBA32(0, 0, 0, 128));
            rdpq_mode_blender(RDPQ_BLENDER((IN_RGB, FOG_ALPHA, MEMORY_RGB, INV_MUX_ALPHA)));
        } else {
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        }
        break;
    case 1:
    case 2:
        // Per-texel STP (ABR 0 & 2) and luminance-normalized additive (ABR 1) all use IN_ALPHA!
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        break;
    case 3:
        if (s_swirl_tex_ready) {
            // Avoid N64 RDP 5-bit blender adder wrap in multi-frame swirl feedback loop
            rdpq_set_fog_color(RGBA32(0, 0, 0, 144));
            rdpq_mode_blender(RDPQ_BLENDER((IN_RGB, FOG_ALPHA, MEMORY_RGB, INV_MUX_ALPHA)));
        } else {
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        }
        break;
    }
}

static void SetRdpStdModeCached(int combiner_id, int alpha_cmp, bool semi, int abr) {
    int eff_abr = semi ? (abr & 3) : 0;
    int swirl_bit = (semi && (eff_abr == 0 || eff_abr == 3) && s_swirl_tex_ready) ? 0x800 : 0;
    int key = 0x400 | swirl_bit | (combiner_id << 5) | (alpha_cmp << 4) | ((semi ? 1 : 0) << 3) | eff_abr;
    key |= s_mode_tlut << 12;
    if (s_last_sprt_mode == key) {
        return;
    }
    rdpq_set_mode_standard();
    switch (combiner_id) {
    case 0: rdpq_mode_combiner(RDPQ_COMBINER_TEX); break;
    case 1: rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT); break;
    case 2: rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE); break;
    case 3: rdpq_mode_combiner(RDPQ_COMBINER_SHADE); break;
    default: rdpq_mode_combiner(RDPQ_COMBINER_FLAT); break;
    }
    if (alpha_cmp) {
        rdpq_mode_alphacompare(1);
    }
    if (s_mode_tlut) {
        rdpq_mode_tlut(TLUT_RGBA16);
    }
    SetRdpBlender(semi, eff_abr);
    s_last_sprt_mode = key;
    s_last_sprt_col = SPRT_COL_UNKNOWN;
}

// ---- 2D Sprite Batcher (20x15 screen-cell dependency tracking) ----
typedef struct {
    const surface_t* surf;
    u32 col;
    short x0, y0, x1, y1;
    uint8_t s0, t0;
    uint8_t raw_tex;
} N64SprtBatchEntry;

#define SPRT_BATCH_MAX 256
static N64SprtBatchEntry s_sprt_batch[SPRT_BATCH_MAX];
static int s_sprt_batch_len = 0;

static inline void FastUploadTile0(const surface_t* surf) {
    static const rdpq_tileparms_t kClampParms = {
        .s = { .clamp = true },
        .t = { .clamp = true },
    };
    tex_format_t fmt = surface_get_format(surf);
    int w = surf->width;
    int h = surf->height;
    if (fmt == FMT_CI4 || fmt == FMT_CI8) {
        rdpq_tex_upload(TILE0, surf, NULL);
        // CI surfaces only come from the texture cache
        const N64TexEntry* e = (const N64TexEntry*)((const uint8_t*)surf - offsetof(N64TexEntry, surf));
        rdpq_tex_upload_tlut(e->pal, 0,
                             fmt == FMT_CI8 ? 256 : 16);
        return;
    }
    if ((fmt == FMT_RGBA16 || fmt == FMT_RGBA32) && (w & 3) == 0 &&
        surf->stride == (uint16_t)(w * (fmt == FMT_RGBA32 ? 4 : 2))) {
        int tmem_pitch = w * 2;
        rdpq_set_texture_image_raw(0, PhysicalAddr(surf->buffer), fmt, w, h);
        rdpq_set_tile(TILE1, fmt, 0, 0, NULL);
        rdpq_set_tile(TILE0, fmt, 0, tmem_pitch, &kClampParms);
        rdpq_load_block(TILE1, 0, 0, w * h, (fmt == FMT_RGBA32) ? (w * 4) : tmem_pitch);
        rdpq_set_tile_size_fx(TILE0, 0, 0, w << 2, h << 2);
        return;
    }
    rdpq_tex_upload(TILE0, surf, NULL);
}

static void FlushSpriteBatch(void) {
    int n = s_sprt_batch_len;
    if (n <= 0) return;
    s_sprt_batch_len = 0;
    for (int i = 0; i < n;) {
        const surface_t* surf = s_sprt_batch[i].surf;
        if (!surf) { i++; continue; }
        uint8_t raw_i = s_sprt_batch[i].raw_tex;
        SetRdpStdModeCached(raw_i ? 0 : 1, 1, false, 0);
        if (s_last_surf != surf) {
            FastUploadTile0(surf);
            s_last_surf = surf;
        }
        uint32_t occ[15] = {0};
        int has_blocked = 0;
        int next_i = n;
        for (int j = i; j < n; j++) {
            N64SprtBatchEntry* b = &s_sprt_batch[j];
            if (!b->surf) continue;
            int c0 = b->x0 < 0 ? 0 : (b->x0 >> 4);
            int c1 = (b->x1 - 1) < 0 ? -1 : ((b->x1 - 1) >> 4);
            int r0 = b->y0 < 0 ? 0 : (b->y0 >> 4);
            int r1 = (b->y1 - 1) >= 240 ? 14 : ((b->y1 - 1) >> 4);
            if (c0 > 24) c0 = 24;
            if (c1 > 24) c1 = 24;
            if (r0 > 14) r0 = 14;
            if (r1 < 0) r1 = 0;
            uint32_t xmask = (c1 >= c0) ? ((2u << c1) - (1u << c0)) : 0u;

            if (b->surf != surf || b->raw_tex != raw_i) {
                if (j < next_i) next_i = j;
                has_blocked = 1;
                for (int r = r0; r <= r1; r++) occ[r] |= xmask;
                continue;
            }
            if (has_blocked) {
                uint32_t hit = 0;
                for (int r = r0; r <= r1; r++) hit |= (occ[r] & xmask);
                if (hit) {
                    if (j < next_i) next_i = j;
                    for (int r = r0; r <= r1; r++) occ[r] |= xmask;
                    continue;
                }
            }
            u32 rgba = (b->col << 8) | 0xFFu;
            if (!raw_i && rgba != s_last_sprt_col) {
                rdpq_set_prim_color(RGBA32((b->col >> 16) & 0xFF, (b->col >> 8) & 0xFF, b->col & 0xFF, 255));
                s_last_sprt_col = rgba;
            }
            rdpq_texture_rectangle(TILE0, b->x0, b->y0, b->x1, b->y1, (float)b->s0, (float)b->t0);
            b->surf = NULL;
        }
        i = next_i;
    }
}

// ---- 3D Polygon TMEM Texture Batcher & Pure-Integer RSP Triangle Emitter ----
// All 3D polygons (F3/F4/G3/G4/FT3/FT4/GT3/GT4) share ONE combiner (TEX_SHADE + alphacompare(1)),
// using TILE0 for textured polygons and permanent 8-byte white TILE6 (TMEM 0xFF8) for untextured polygons!
typedef struct {
    const surface_t* surf; // NULL => untextured (uses permanent white TILE6, preserving TILE0!)
    uint32_t xmask;        // 24-column 16x16 screen-cell occupancy bitmask
    int16_t x_q2[4], y_q2[4];
    uint32_t rgba[4];
    uint32_t st[4];
    uint8_t r0, r1;     // 15-row 16x16 screen-cell bounds (0..14)
    uint8_t count;      // 3 or 4, 0 when emitted
    uint8_t mode_key;   // bit 2: semi, bits 0..1: abr
} N64PolyBatchEntry;

#define POLY_BATCH_MAX 256
static N64PolyBatchEntry s_poly_batch[POLY_BATCH_MAX];
static int s_poly_batch_len = 0;

static inline void EmitRspTri(int tile, uint32_t tri_cmd,
                              int x0_q2, int y0_q2, uint32_t c0, uint32_t st0,
                              int x1_q2, int y1_q2, uint32_t c1, uint32_t st1,
                              int x2_q2, int y2_q2, uint32_t c2, uint32_t st2) {
    int dx1 = x1_q2 - x0_q2, dy1 = y1_q2 - y0_q2;
    int dx2 = x2_q2 - x0_q2, dy2 = y2_q2 - y0_q2;
    if (dx1 * dy2 == dy1 * dx2) return;

    rdpq_tracking.autosync |= (tri_cmd == RDPQ_CMD_TRI_SHADE_TEX)
                                  ? (AUTOSYNC_PIPE | AUTOSYNC_TILE(tile) | AUTOSYNC_TMEM(0))
                                  : AUTOSYNC_PIPE;
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 0,
               ((uint32_t)(uint16_t)x0_q2 << 16) | (uint16_t)y0_q2, 0, c0, st0, 0x00010000u, 0x00010000u);
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 32,
               ((uint32_t)(uint16_t)x1_q2 << 16) | (uint16_t)y1_q2, 0, c1, st1, 0x00010000u, 0x00010000u);
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 64,
               ((uint32_t)(uint16_t)x2_q2 << 16) | (uint16_t)y2_q2, 0, c2, st2, 0x00010000u, 0x00010000u);
    rdpq_write(20, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE,
               0xC000u | (tri_cmd << 8) | ((uint32_t)tile & 7u));
}

static inline void EmitRspQuad(int tile, uint32_t tri_cmd,
                               int x0_q2, int y0_q2, uint32_t c0, uint32_t st0,
                               int x1_q2, int y1_q2, uint32_t c1, uint32_t st1,
                               int x2_q2, int y2_q2, uint32_t c2, uint32_t st2,
                               int x3_q2, int y3_q2, uint32_t c3, uint32_t st3) {
    int dx1 = x1_q2 - x0_q2, dy1 = y1_q2 - y0_q2;
    int dx2 = x2_q2 - x0_q2, dy2 = y2_q2 - y0_q2;
    int area0 = (dx1 * dy2 != dy1 * dx2);
    int dx3 = x3_q2 - x1_q2, dy3 = y3_q2 - y1_q2;
    int dx4 = x2_q2 - x1_q2, dy4 = y2_q2 - y1_q2;
    int area1 = (dx3 * dy4 != dy3 * dx4);
    if (!area0 && !area1) return;

    if (area0 && area1) {
        // Upload shared vertices 1 & 2 into slots 32 & 64 ONCE and overwrite only slot 0 for the second triangle!
        rdpq_tracking.autosync |= (tri_cmd == RDPQ_CMD_TRI_SHADE_TEX)
                                      ? (AUTOSYNC_PIPE | AUTOSYNC_TILE(tile) | AUTOSYNC_TMEM(0))
                                      : AUTOSYNC_PIPE;
        uint32_t cmd_arg = 0xC000u | (tri_cmd << 8) | ((uint32_t)tile & 7u);
        rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 0,
                   ((uint32_t)(uint16_t)x0_q2 << 16) | (uint16_t)y0_q2, 0, c0, st0, 0x00010000u, 0x00010000u);
        rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 32,
                   ((uint32_t)(uint16_t)x1_q2 << 16) | (uint16_t)y1_q2, 0, c1, st1, 0x00010000u, 0x00010000u);
        rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 64,
                   ((uint32_t)(uint16_t)x2_q2 << 16) | (uint16_t)y2_q2, 0, c2, st2, 0x00010000u, 0x00010000u);
        rdpq_write(20, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, cmd_arg);
        rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 0,
                   ((uint32_t)(uint16_t)x3_q2 << 16) | (uint16_t)y3_q2, 0, c3, st3, 0x00010000u, 0x00010000u);
        rdpq_write(20, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, cmd_arg);
    } else if (area0) {
        EmitRspTri(tile, tri_cmd, x0_q2, y0_q2, c0, st0, x1_q2, y1_q2, c1, st1, x2_q2, y2_q2, c2, st2);
    } else {
        EmitRspTri(tile, tri_cmd, x1_q2, y1_q2, c1, st1, x3_q2, y3_q2, c3, st3, x2_q2, y2_q2, c2, st2);
    }
}

static inline void SetPolyTexMode(const surface_t* surf, bool semi, int abr) {
    tex_format_t fmt = surface_get_format(surf);
    s_mode_tlut = (fmt == FMT_CI4 || fmt == FMT_CI8);
    SetRdpStdModeCached(2, 1, semi, abr);
    s_mode_tlut = 0;
}

static void FlushPolyBatch(void) {
    int n = s_poly_batch_len;
    if (n <= 0) return;
    s_poly_batch_len = 0;

    uint8_t live[POLY_BATCH_MAX];
    int nlive = n;
    for (int k = 0; k < n; k++) {
        live[k] = (uint8_t)k;
    }

    int pass = 0;
    while (nlive > 0) {
        // After 10 non-overlapping texture coalescing passes, emit any remaining occluded polygons in exact order
        // so depth-layered scenes never spend O(N^2) scanning tiny blocked pockets!
        if (pass >= 10) {
            for (int k = 0; k < nlive; k++) {
                N64PolyBatchEntry* p = &s_poly_batch[live[k]];
                const surface_t* surf = p->surf;
                uint8_t mkey = p->mode_key;
                bool semi = (mkey & 4) != 0;
                int abr = mkey & 3;
                int tile;
                uint32_t tri_cmd;
                if (surf) {
                    SetPolyTexMode(surf, semi, abr);
                    if (s_last_surf != surf) {
                        FastUploadTile0(surf);
                        s_last_surf = surf;
                    }
                    tile = TILE0;
                    tri_cmd = RDPQ_CMD_TRI_SHADE_TEX;
                } else {
                    SetRdpStdModeCached(3, 0, semi, abr);
                    tile = TILE0;
                    tri_cmd = RDPQ_CMD_TRI_SHADE;
                }
                if (p->count == 4) {
                    EmitRspQuad(tile, tri_cmd,
                                p->x_q2[0], p->y_q2[0], p->rgba[0], p->st[0],
                                p->x_q2[1], p->y_q2[1], p->rgba[1], p->st[1],
                                p->x_q2[2], p->y_q2[2], p->rgba[2], p->st[2],
                                p->x_q2[3], p->y_q2[3], p->rgba[3], p->st[3]);
                } else {
                    EmitRspTri(tile, tri_cmd,
                               p->x_q2[0], p->y_q2[0], p->rgba[0], p->st[0],
                               p->x_q2[1], p->y_q2[1], p->rgba[1], p->st[1],
                               p->x_q2[2], p->y_q2[2], p->rgba[2], p->st[2]);
                }
            }
            break;
        }
        pass++;

        N64PolyBatchEntry* first = &s_poly_batch[live[0]];
        const surface_t* target_surf = first->surf;
        uint8_t target_mode = first->mode_key;
        bool semi = (target_mode & 4) != 0;
        int abr = target_mode & 3;

        int tile;
        uint32_t tri_cmd;
        if (target_surf) {
            SetPolyTexMode(target_surf, semi, abr);
            if (s_last_surf != target_surf) {
                FastUploadTile0(target_surf);
                s_last_surf = target_surf;
            }
            tile = TILE0;
            tri_cmd = RDPQ_CMD_TRI_SHADE_TEX;
        } else {
            SetRdpStdModeCached(3, 0, semi, abr);
            tile = TILE0;
            tri_cmd = RDPQ_CMD_TRI_SHADE;
        }

        uint32_t blocked_occ[15] = {0};
        uint32_t blocked_union = 0;
        int next_nlive = 0;
        for (int k = 0; k < nlive; k++) {
            uint8_t idx = live[k];
            N64PolyBatchEntry* p = &s_poly_batch[idx];
            uint32_t xmask = p->xmask;
            int r0 = p->r0, r1 = p->r1;
            if (p->surf != target_surf || p->mode_key != target_mode) {
                blocked_union |= xmask;
                for (int r = r0; r <= r1; r++) blocked_occ[r] |= xmask;
                live[next_nlive++] = idx;
                continue;
            }
            if (blocked_union & xmask) {
                uint32_t hit = blocked_occ[r0] & xmask;
                for (int r = r0 + 1; r <= r1; r++) hit |= (blocked_occ[r] & xmask);
                if (hit) {
                    for (int r = r0; r <= r1; r++) blocked_occ[r] |= xmask;
                    live[next_nlive++] = idx;
                    continue;
                }
            }
            if (p->count == 4) {
                EmitRspQuad(tile, tri_cmd,
                            p->x_q2[0], p->y_q2[0], p->rgba[0], p->st[0],
                            p->x_q2[1], p->y_q2[1], p->rgba[1], p->st[1],
                            p->x_q2[2], p->y_q2[2], p->rgba[2], p->st[2],
                            p->x_q2[3], p->y_q2[3], p->rgba[3], p->st[3]);
            } else {
                EmitRspTri(tile, tri_cmd,
                           p->x_q2[0], p->y_q2[0], p->rgba[0], p->st[0],
                           p->x_q2[1], p->y_q2[1], p->rgba[1], p->st[1],
                           p->x_q2[2], p->y_q2[2], p->rgba[2], p->st[2]);
            }
        }
        nlive = next_nlive;
    }
}

static inline void FlushAllBatches(void) {
    if (s_sprt_batch_len) FlushSpriteBatch();
    if (s_poly_batch_len) FlushPolyBatch();
}

static int Draw_PushPrim_Full(u_long* words, int max_len);
#ifdef FF7_CHECK_FAST
volatile uint32_t g_fast_checked, g_fast_bad;
#endif

#ifdef FF7_RSP_POLYS
// Those polygons can go to the RSP whole (rsp_shpoly.S), which does the rest of
// the work below and draws them at once, after any polygons still queued. Clear
// the switch to use the CPU path.
DEFINE_RSP_UCODE(rsp_shpoly);
static uint32_t s_shpoly_ovl;
volatile int g_n64_rsp_polys = 1;

static inline __attribute__((always_inline)) void RspShadedPoly(const u_long* w, int quad, uint32_t offset) {
    if (!s_shpoly_ovl) {
        s_shpoly_ovl = rspq_overlay_register(&rsp_shpoly);
    }
    rdpq_tracking.autosync |= AUTOSYNC_PIPE;
    if (quad) {
        rspq_write(s_shpoly_ovl, 1, 0, offset, w[1], w[3], w[5], w[7], w[0], w[2], w[4], w[6]);
    } else {
        rspq_write(s_shpoly_ovl, 0, 0, offset, w[1], w[3], w[5], w[0], w[2], w[4]);
    }
}
#endif

// Opaque Gouraud polygons without a texture (codes 0x30/0x38) are about three quarters of a
// battle frame's polygons. This queues exactly what Draw_PushPrim_Full would for them, without
// the work only textured or blended polygons need. Returns 0 to fall back to the full path.
static inline __attribute__((always_inline)) int PushShadedPoly(const u_long* words, int max_len) {
    const int count = (words[0] & 0x08) ? 4 : 3;
    const int used = count * 2;
    const int base_x = s_draw_ofs_x - s_disp_x + s_x_pad;
    const int base_y = s_draw_ofs_y - ActiveBufferBaseY();
    // the offsets are limited so the results always fit the RSP's range without clamping
    if (max_len < used || !s_display_enabled || !IsUnscaledWidthMode() || s_disp_h != 240 ||
        (unsigned)(base_x + 1000) > 2000u || (unsigned)(base_y + 1000) > 2000u) {
        return 0;
    }
#if defined(FF7_RSP_POLYS) && !defined(FF7_CHECK_FAST)
    if (g_n64_rsp_polys) {
        EnsureRdpAttached();
        if (!s_cur_fb) return used;
        if (s_sprt_batch_len) FlushSpriteBatch();
        if (s_poly_batch_len) FlushPolyBatch();
        SetRdpStdModeCached(3, 0, false, 0);
        RspShadedPoly(words, count == 4,
                      ((uint32_t)(uint16_t)base_x << 16) | (uint16_t)base_y);
        return used;
    }
#endif
    int px[4], py[4];
    int x0, x1, y0, y1;
    for (int i = 0; i < count; i++) {
        const uint32_t xy = words[1 + i * 2];
        const int x = (int32_t)(xy << 5) >> 21;
        const int y = (int32_t)(xy << 21) >> 21;
        px[i] = x;
        py[i] = y;
        if (i == 0) {
            x0 = x1 = x;
            y0 = y1 = y;
        } else {
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    if (x1 - x0 > 1023 || y1 - y0 > 511) {
        return used;
    }
    x0 += base_x;
    x1 += base_x;
    y0 += base_y;
    y1 += base_y;
    if (x1 <= 0 || x0 >= s_fb_w || y1 <= 0 || y0 >= 240) {
        return used;
    }

    EnsureRdpAttached();
    if (!s_cur_fb) return used;
    if (s_sprt_batch_len) FlushSpriteBatch();
    if (s_poly_batch_len >= POLY_BATCH_MAX) {
        FlushPolyBatch();
    }
    N64PolyBatchEntry* p = &s_poly_batch[s_poly_batch_len++];
    p->surf = NULL;
    p->count = (uint8_t)count;
    p->mode_key = 0;

    // 16x16 screen cells covered; x1 and y1 are positive here
    int c0 = x0 <= 0 ? 0 : (x0 >> 4);
    int c1 = (x1 * 4 - 1) >> 6;
    int r0 = y0 <= 0 ? 0 : (y0 >> 4);
    int r1 = (y1 * 4 - 1) >> 6;
    if (c0 > 24) c0 = 24;
    if (c1 > 24) c1 = 24;
    if (c1 < c0) c1 = c0;
    if (r0 > 14) r0 = 14;
    if (r1 > 14) r1 = 14;
    if (r1 < r0) r1 = r0;
    p->xmask = (2u << c1) - (1u << c0);
    p->r0 = (uint8_t)r0;
    p->r1 = (uint8_t)r1;

    for (int i = 0; i < count; i++) {
        p->x_q2[i] = (int16_t)((px[i] + base_x) << 2);
        p->y_q2[i] = (int16_t)((py[i] + base_y) << 2);
        p->st[i] = 0;
        p->rgba[i] = words[i * 2] | 0xFFu;
    }
    return used;
}

static int Draw_PushPrim_Impl(u_long* words, int max_len) {
    if (max_len > 0 && (words[0] & 0xF7) == 0x30) {
#ifdef FF7_CHECK_FAST
        const int len0 = s_poly_batch_len;
        const int used = PushShadedPoly(words, max_len);
        if (used) {
            const int pushed = s_poly_batch_len != len0;
            N64PolyBatchEntry a;
            if (pushed) a = s_poly_batch[--s_poly_batch_len];
            const int len1 = s_poly_batch_len;
            const int used2 = Draw_PushPrim_Full(words, max_len);
            const int pushed2 = s_poly_batch_len != len1;
            int bad = used != used2 || pushed != pushed2;
            if (!bad && pushed) {
                const N64PolyBatchEntry* b = &s_poly_batch[s_poly_batch_len - 1];
                bad = a.surf != b->surf || a.xmask != b->xmask || a.r0 != b->r0 || a.r1 != b->r1 ||
                      a.count != b->count || a.mode_key != b->mode_key;
                for (int i = 0; i < a.count; i++) {
                    bad |= a.x_q2[i] != b->x_q2[i] || a.y_q2[i] != b->y_q2[i] ||
                           a.rgba[i] != b->rgba[i] || a.st[i] != b->st[i];
                }
            }
            g_fast_checked++;
            g_fast_bad += bad;
            return used2;
        }
#else
        const int used = PushShadedPoly(words, max_len);
        if (used) return used;
#endif
    }
    return Draw_PushPrim_Full(words, max_len);
}

static int Draw_PushPrim_Full(u_long* words, int max_len) {
    if (max_len <= 0) return 0;
    int code = (int)(words[0] & 0xFF);
    int textured = (code & 0x04) != 0;
    int gouraud = (code & 0x10) != 0;
    int semi = (code & 0x02) != 0;
    int raw_texture = textured && (code & 1);
    int line = (code & 0x40) && !(code & 0x20);
    int at = 1;
    if (!(code & 0x40) && (code & 0x20)) {
        int count = (code & 0x08) ? 4 : 3;
        int required = 1 + count * (1 + textured) + (count - 1) * gouraud;
        if (max_len < required) return max_len;

        int ix_q2[4], iy_q2[4], iu[4], iv[4];
        u32 vc[4];
        u16 clut = 0;
        u16 tpage = s_cur_tpage;
        u32 color = words[0];

        const int direct_unscaled = (IsUnscaledWidthMode() && s_disp_h == 240);
        const int base_x = s_draw_ofs_x - s_disp_x + s_x_pad;
        const int base_y = s_draw_ofs_y - ActiveBufferBaseY();
        int raw_px[4], raw_py[4];
        for (int i = 0; i < count && at < max_len; i++) {
            u32 xy = words[at++];
            int px = Sign11(xy >> 16);
            int py = Sign11(xy);
            raw_px[i] = px;
            raw_py[i] = py;
            if (direct_unscaled) {
                ix_q2[i] = (px + base_x) << 2;
                iy_q2[i] = (py + base_y) << 2;
            } else {
                ix_q2[i] = MapX_Q2(px + s_draw_ofs_x);
                iy_q2[i] = MapY_Q2(py + s_draw_ofs_y);
            }
            vc[i] = color;
            iu[i] = 0;
            iv[i] = 0;
            if (textured && at < max_len) {
                u32 uv = words[at++];
                iu[i] = (int)((uv >> 24) & 0xFF);
                iv[i] = (int)((uv >> 16) & 0xFF);
                if (i == 0) clut = uv & 0xFFFF;
                else if (i == 1) tpage = uv & 0xFFFF;
            }
            if (gouraud && i + 1 < count && at < max_len) {
                color = words[at++];
            }
        }
        if (textured) s_cur_tpage = tpage & 0x1FF;
        if (!s_display_enabled) return at;

        // Authentic PS1 hardware 1023x511 polygon span cull: prevents off-screen 11-bit wrapped
        // vertices (e.g. menu slide-in window at x=736 + w=300 => 1036 -> -1012) from stretching across screen!
        int pmin_x = raw_px[0], pmax_x = raw_px[0];
        int pmin_y = raw_py[0], pmax_y = raw_py[0];
        for (int i = 1; i < count; i++) {
            if (raw_px[i] < pmin_x) pmin_x = raw_px[i];
            if (raw_px[i] > pmax_x) pmax_x = raw_px[i];
            if (raw_py[i] < pmin_y) pmin_y = raw_py[i];
            if (raw_py[i] > pmax_y) pmax_y = raw_py[i];
        }
        if ((pmax_x - pmin_x) > 1023 || (pmax_y - pmin_y) > 511) {
            return at;
        }

        // Trivial screen-bounds cull before touching RDP/textures
        int xmin_q2 = ix_q2[0], xmax_q2 = ix_q2[0];
        int ymin_q2 = iy_q2[0], ymax_q2 = iy_q2[0];
        for (int i = 1; i < count; i++) {
            if (ix_q2[i] < xmin_q2) xmin_q2 = ix_q2[i];
            if (ix_q2[i] > xmax_q2) xmax_q2 = ix_q2[i];
            if (iy_q2[i] < ymin_q2) ymin_q2 = iy_q2[i];
            if (iy_q2[i] > ymax_q2) ymax_q2 = iy_q2[i];
        }
        if (xmax_q2 <= 0 || xmin_q2 >= (s_fb_w << 2) || ymax_q2 <= 0 || ymin_q2 >= (240 << 2)) {
            return at;
        }
        // Clamp extreme coordinates to RSP s13.2 safe range [-2048*4, 2047*4]
        for (int i = 0; i < count; i++) {
            if (ix_q2[i] < -8192) ix_q2[i] = -8192;
            else if (ix_q2[i] > 8188) ix_q2[i] = 8188;
            if (iy_q2[i] < -8192) iy_q2[i] = -8192;
            else if (iy_q2[i] > 8188) iy_q2[i] = 8188;
        }

        EnsureRdpAttached();
        if (!s_cur_fb) return at;
        if (s_sprt_batch_len) FlushSpriteBatch();

        int abr = (tpage >> 5) & 3;
        int eff_abr = abr & 3;
        int tex_mode = GetPs1TexMode(semi, eff_abr);
        int is_32bit = (tex_mode != 0);
        int is_add = (tex_mode == 1);
        const surface_t* surf = NULL;
        uint32_t st_packed[4] = {0, 0, 0, 0};

        if (textured) {
            int umin = 255, vmin = 255, umax = 0, vmax = 0;
            for (int i = 0; i < count; i++) {
                if (iu[i] < umin) umin = iu[i];
                if (iu[i] > umax) umax = iu[i];
                if (iv[i] < vmin) vmin = iv[i];
                if (iv[i] > vmax) vmax = iv[i];
            }
            // Axis-aligned quad fast path via rdpq_tex_blit for >4KB textures (e.g. Title Buster Sword)
            if (count == 4 && ix_q2[0] == ix_q2[2] && iy_q2[0] == iy_q2[1] &&
                ix_q2[1] == ix_q2[3] && iy_q2[2] == iy_q2[3] &&
                ix_q2[1] > ix_q2[0] && iy_q2[2] > iy_q2[0]) {
                int qtw = (umax > umin) ? (umax - umin) : 1;
                int qth = (vmax > vmin) ? (vmax - vmin) : 1;
                int q_tmem = (is_32bit ? 2 : 1) * (((qtw * 2 + 7) & ~7) * qth);
                if (q_tmem > (is_32bit ? 4096 : TILE0_MAX_TMEM)) {
                    if (s_poly_batch_len) FlushPolyBatch();
                    const surface_t* qsurf = GetPs1TexSurface(tpage, clut, umin, vmin, qtw, qth, tex_mode);
                    if (!qsurf && is_32bit) {
                        // Too big for a 32-bit decode (e.g. 255x239 intro backdrop): draw opaque 16-bit instead
                        qsurf = GetPs1TexSurface(tpage, clut, umin, vmin, qtw, qth, 0);
                        semi = 0;
                    }
                    if (!qsurf) return at;
                    int use_flat = (!raw_texture || is_add) ? 1 : 0;
                    SetRdpStdModeCached(use_flat, 1, semi, abr);
                    if (use_flat) {
                        uint8_t mr = raw_texture ? 255 : ModTexByte(vc[0] >> 24);
                        uint8_t mg = raw_texture ? 255 : ModTexByte(vc[0] >> 16);
                        uint8_t mb = raw_texture ? 255 : ModTexByte(vc[0] >> 8);
                        uint8_t ma = 255;
                        if (is_add) {
                            uint8_t cm = mr; if (mg > cm) cm = mg; if (mb > cm) cm = mb;
                            if (cm == 0) return at;
                            mr = (uint8_t)(((uint32_t)mr * 255u) / cm);
                            mg = (uint8_t)(((uint32_t)mg * 255u) / cm);
                            mb = (uint8_t)(((uint32_t)mb * 255u) / cm);
                            ma = (uint8_t)(((uint32_t)cm * (eff_abr == 1 ? 200u : 72u)) >> 8);
                        }
                        u32 col = ((u32)mr << 24) | ((u32)mg << 16) | ((u32)mb << 8) | ma;
                        if (col != s_last_sprt_col) {
                            rdpq_set_prim_color(RGBA32(mr, mg, mb, ma));
                            s_last_sprt_col = col;
                        }
                    }
                    s_last_surf = NULL;
                    float fx0 = (float)ix_q2[0] * 0.25f, fy0 = (float)iy_q2[0] * 0.25f;
                    float fx1 = (float)ix_q2[1] * 0.25f, fy1 = (float)iy_q2[2] * 0.25f;
                    rdpq_blitparms_t bp = {
                        .scale_x = (fx1 - fx0) / (float)qtw,
                        .scale_y = (fy1 - fy0) / (float)qth,
                    };
                    rdpq_tex_blit(qsurf, fx0, fy0, &bp);
                    return at;
                }
            }

            int tw = umax - umin + 1;
            int th = vmax - vmin + 1;
            int tmem_mult = is_32bit ? 2 : 1;
            int tmem_max = is_32bit ? 4096 : TILE0_MAX_TMEM;
            if (s_swirl_tex_ready && !is_32bit && tw == 32 && th == 32 &&
                ((tpage >> 7) & 3) == 2 && ((tpage >> 4) & 1) == 0) {
                // Preserve exact 32x32 swirl cell bounds so GetPs1TexSurfaceScaled hits s_swirl_sub_surfs[c][r]
            } else if (s_twin_and_x == 0xFF && s_twin_and_y == 0xFF) {
                if (!is_32bit) {
                    // Try wider 4KB-fitting sub-page atlases FIRST so adjacent Battle stage & model polygons
                    // coalesce into 4x fewer TMEM surfaces instead of fragmenting into 32x16 micro-tiles!
                    int su2 = umin & ~31;
                    int sv2 = vmin & ~15;
                    if (su2 > 192) su2 = 192;
                    if (sv2 > 224) sv2 = 224;
                    if (umax < su2 + 64 && vmax < sv2 + 32) {
                        umin = su2;
                        vmin = sv2;
                        tw = 64;
                        th = 32; // 64*32*2 = 4096 <= 4096 bytes (shrink=1)
                    } else {
                        int su3 = umin & ~15;
                        int sv3 = vmin & ~31;
                        if (su3 > 224) su3 = 224;
                        if (sv3 > 192) sv3 = 192;
                        if (umax < su3 + 32 && vmax < sv3 + 64) {
                            umin = su3;
                            vmin = sv3;
                            tw = 32;
                            th = 64; // 32*64*2 = 4096 <= 4096 bytes (shrink=1)
                        } else {
                            int su4 = umin & ~15;
                            int sv4 = vmin & ~7;
                            if (su4 > 208) su4 = 208;
                            if (sv4 > 214) sv4 = 214;
                            if (umax < su4 + 48 && vmax < sv4 + 42) {
                                umin = su4;
                                vmin = sv4;
                                tw = 48;
                                th = 42; // 48*42*2 = 4032 <= 4088 bytes (shrink=1)
                            } else if ((((tw * 2 + 7) & ~7) * th) > tmem_max) {
                                // Already requires shrink >= 2: snap to shared sub-page tiles so Battle stages
                                // share cached surfaces and batch TMEM uploads without overflowing s_tex_pool!
                                int su5 = umin & ~63;
                                int sv5 = vmin & ~31;
                                if (su5 > 128) su5 = 128;
                                if (sv5 > 196) sv5 = 196;
                                if (umax < su5 + 128 && vmax < sv5 + 60) {
                                    umin = su5; vmin = sv5; tw = 128; th = 60;
                                } else {
                                    int su6 = umin & ~31;
                                    int sv6 = vmin & ~31;
                                    if (su6 > 160) su6 = 160;
                                    if (sv6 > 172) sv6 = 172;
                                    if (umax < su6 + 96 && vmax < sv6 + 84) {
                                        umin = su6; vmin = sv6; tw = 96; th = 84;
                                    } else {
                                        int su7 = umin & ~63;
                                        int sv7 = vmin & ~63;
                                        if (su7 > 128) su7 = 128;
                                        if (sv7 > 136) sv7 = 136;
                                        if (umax < su7 + 128 && vmax < sv7 + 120) {
                                            umin = su7; vmin = sv7; tw = 128; th = 120;
                                        } else {
                                            umin = 0; vmin = 0; tw = 256; th = 256;
                                        }
                                    }
                                }
                            }
                        }
                    }
                } else {
                    int su1 = umin & ~15;
                    int sv1 = vmin & ~7;
                    if (su1 > 224) su1 = 224;
                    if (sv1 > 240) sv1 = 240;
                    if (umax < su1 + 32 && vmax < sv1 + 16) {
                        umin = su1;
                        vmin = sv1;
                        tw = 32;
                        th = 16;
                    } else if ((tmem_mult * (((tw * 2 + 7) & ~7) * th)) > tmem_max) {
                        int su5 = umin & ~63;
                        int sv5 = vmin & ~63;
                        if (su5 > 192) su5 = 192;
                        if (sv5 > 192) sv5 = 192;
                        if (umax < su5 + 64 && vmax < sv5 + 64) {
                            umin = su5; vmin = sv5; tw = 64; th = 64;
                        } else {
                            int su6 = umin & ~63;
                            int sv6 = vmin & ~63;
                            if (su6 > 128) su6 = 128;
                            if (sv6 > 128) sv6 = 128;
                            if (umax < su6 + 128 && vmax < sv6 + 128) {
                                umin = su6; vmin = sv6; tw = 128; th = 128;
                            } else {
                                umin = 0; vmin = 0; tw = 256; th = 256;
                            }
                        }
                    }
                }
            }
            int shrink = 1;
            int shrink_shift = 0;
            int stw = tw, sth = th;
            while ((tmem_mult * (((stw * 2 + 7) & ~7) * sth)) > tmem_max) {
                shrink <<= 1;
                shrink_shift++;
                stw = (tw + shrink - 1) / shrink;
                sth = (th + shrink - 1) / shrink;
            }
            s_tex_want_ci = 1;
            surf = GetPs1TexSurfaceScaled(tpage, clut, umin, vmin, tw, th, shrink, tex_mode);
            s_tex_want_ci = 0;
            if (!surf) return at;
            int uv_shift = 5 - shrink_shift;
            if (uv_shift < 0) uv_shift = 0;
            for (int i = 0; i < count; i++) {
                int s_fx = (iu[i] - umin) << uv_shift;
                int t_fx = (iv[i] - vmin) << uv_shift;
                st_packed[i] = ((uint32_t)(uint16_t)s_fx << 16) | (uint16_t)t_fx;
            }
        }

        if (s_poly_batch_len >= POLY_BATCH_MAX) {
            FlushPolyBatch();
        }
        N64PolyBatchEntry* p = &s_poly_batch[s_poly_batch_len++];
        p->surf = surf;
        p->count = (uint8_t)count;
        p->mode_key = (uint8_t)(semi ? (4 | (abr & 3)) : 0);

        int c0 = xmin_q2 <= 0 ? 0 : (xmin_q2 >> 6);
        int c1 = (xmax_q2 - 1) <= 0 ? 0 : ((xmax_q2 - 1) >> 6);
        int r0 = ymin_q2 <= 0 ? 0 : (ymin_q2 >> 6);
        int r1 = (ymax_q2 - 1) <= 0 ? 0 : ((ymax_q2 - 1) >> 6);
        if (c0 > 24) c0 = 24;
        if (c1 > 24) c1 = 24;
        if (c1 < c0) c1 = c0;
        if (r0 > 14) r0 = 14;
        if (r1 > 14) r1 = 14;
        if (r1 < r0) r1 = r0;
        p->xmask = (2u << c1) - (1u << c0);
        p->r0 = (uint8_t)r0;
        p->r1 = (uint8_t)r1;

        for (int i = 0; i < count; i++) {
            p->x_q2[i] = (int16_t)ix_q2[i];
            p->y_q2[i] = (int16_t)iy_q2[i];
            p->st[i] = st_packed[i];
            uint8_t mr, mg, mb, ma = 0xFFu;
            if (raw_texture) {
                mr = mg = mb = 0xFFu;
            } else if (textured) {
                mr = ModTexByte(vc[i] >> 24);
                mg = ModTexByte(vc[i] >> 16);
                mb = ModTexByte(vc[i] >> 8);
            } else {
                mr = (uint8_t)(vc[i] >> 24);
                mg = (uint8_t)(vc[i] >> 16);
                mb = (uint8_t)(vc[i] >> 8);
            }
            if (is_add) {
                uint8_t vmax = mr;
                if (mg > vmax) vmax = mg;
                if (mb > vmax) vmax = mb;
                if (vmax == 0) {
                    mr = mg = mb = 0;
                    ma = 0;
                } else {
                    mr = (uint8_t)(((uint32_t)mr * 255u) / vmax);
                    mg = (uint8_t)(((uint32_t)mg * 255u) / vmax);
                    mb = (uint8_t)(((uint32_t)mb * 255u) / vmax);
                    uint32_t scale = (eff_abr == 1) ? 200u : 72u;
                    ma = (uint8_t)(((uint32_t)vmax * scale) >> 8);
                }
            } else if (!textured && semi) {
                if (eff_abr == 2) {
                    uint8_t vmax = mr;
                    if (mg > vmax) vmax = mg;
                    if (mb > vmax) vmax = mb;
                    mr = mg = mb = 0;
                    ma = vmax;
                } else if (eff_abr == 0) {
                    ma = 128;
                }
            }
            p->rgba[i] = ((uint32_t)mr << 24) | ((uint32_t)mg << 16) | ((uint32_t)mb << 8) | ma;
        }
        return at;
    }

    if (line) {
        int points = ((code >> 2) & 3) + 1;
        bool padding = points != 1;
        if (points == 1) points = 2;
        int required = 1 + points + (points - 1) * gouraud + padding;
        if (max_len < required) return max_len;
        at += points + (points - 1) * gouraud + padding;
        return at;
    }

    if ((code & 0x60) == 0x60) {
        int required = 2 + textured + ((code & 0x18) == 0);
        if (max_len < required) return max_len;
        u32 xy = words[at++];
        int ox = Sign11(xy >> 16) + s_draw_ofs_x;
        int oy = Sign11(xy) + s_draw_ofs_y;
        uint8_t cr = (words[0] >> 24) & 0xFF;
        uint8_t cg = (words[0] >> 16) & 0xFF;
        uint8_t cb = (words[0] >> 8) & 0xFF;
        u16 clut = 0;
        int u = 0, v = 0;
        if (textured && at < max_len) {
            u32 uv = words[at++];
            u = (uv >> 24) & 0xFF;
            v = (uv >> 16) & 0xFF;
            clut = uv & 0xFFFF;
        }
        int w, h;
        switch (code & ~3) {
        case 0x60:
        case 0x64:
            w = (short)(words[at] >> 16);
            h = (short)(words[at++] & 0xFFFF);
            break;
        case 0x68:
        case 0x6c:
            w = h = 1;
            break;
        case 0x70:
        case 0x74:
            w = h = 8;
            break;
        default:
            w = h = 16;
            break;
        }
        if (!s_display_enabled || w <= 0 || h <= 0) return at;
        EnsureRdpAttached();
        if (!s_cur_fb) return at;
        if (s_poly_batch_len) FlushPolyBatch();

        float x0 = MapX(ox), y0 = MapY(oy);
        float x1 = MapX(ox + w), y1 = MapY(oy + h);
        int abr = (s_cur_tpage >> 5) & 3;

        if (!textured) {
            if (s_sprt_batch_len) FlushSpriteBatch();
            s_last_sprt_mode = -1;
            s_last_surf = NULL;
            if (semi) {
                if (abr == 2 && cr == 0 && cg == 0 && cb == 0) {
                    return at; // TitleDoFade at 0: no-op
                }
                if (abr == 2) {
                    uint8_t a = cr;
                    rdpq_set_mode_standard();
                    rdpq_set_prim_color(RGBA32(0, 0, 0, a));
                    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                    rdpq_fill_rectangle((int)x0, (int)y0, (int)x1, (int)y1);
                    return at;
                }
                if (abr == 1 || abr == 3) {
                    uint8_t vmax = cr;
                    if (cg > vmax) vmax = cg;
                    if (cb > vmax) vmax = cb;
                    if (vmax == 0) return at;
                    uint8_t nr = (uint8_t)(((uint32_t)cr * 255u) / vmax);
                    uint8_t ng = (uint8_t)(((uint32_t)cg * 255u) / vmax);
                    uint8_t nb = (uint8_t)(((uint32_t)cb * 255u) / vmax);
                    uint8_t a = (abr == 3) ? (uint8_t)(vmax >> 2) : (uint8_t)(((uint32_t)vmax * 184u) >> 8);
                    rdpq_set_mode_standard();
                    rdpq_set_prim_color(RGBA32(nr, ng, nb, a));
                    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                    rdpq_fill_rectangle((int)x0, (int)y0, (int)x1, (int)y1);
                    return at;
                }
                rdpq_set_mode_standard();
                rdpq_set_prim_color(RGBA32(cr, cg, cb, 128));
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                SetRdpBlender(true, abr);
                rdpq_fill_rectangle((int)x0, (int)y0, (int)x1, (int)y1);
                return at;
            }
            rdpq_set_mode_fill(RGBA32(cr, cg, cb, 255));
            rdpq_fill_rectangle((int)x0, (int)y0, (int)x1, (int)y1);
            return at;
        }

        int eff_abr = abr & 3;
        int tex_mode = GetPs1TexMode(semi, eff_abr);
        int is_32bit = (tex_mode != 0);
        int is_add = (tex_mode == 1);
        u32 col = 0;
        if (!raw_texture) {
            uint8_t mr = ModTexByte(cr);
            uint8_t mg = ModTexByte(cg);
            uint8_t mb = ModTexByte(cb);
            col = ((u32)mr << 16) | ((u32)mg << 8) | (u32)mb;
        }

        // Split wide/tall SPRTs (>256 px, such as w=356 menu window borders) into <=256-px chunks
        for (int cy_off = 0; cy_off < h; cy_off += 256) {
            int ch = (h - cy_off > 256) ? 256 : (h - cy_off);
            int cv = (v + cy_off) & 0xFF;
            for (int cx_off = 0; cx_off < w; cx_off += 256) {
                int cw = (w - cx_off > 256) ? 256 : (w - cx_off);
                int cu = (u + cx_off) & 0xFF;
                float cx0 = MapX(ox + cx_off), cy0 = MapY(oy + cy_off);
                float cx1 = MapX(ox + cx_off + cw), cy1 = MapY(oy + cy_off + ch);
                int unscaled = ((int)(cx1 - cx0) == cw && (int)(cy1 - cy0) == ch);
                int u_req = cu, v_req = cv, w_req = cw, h_req = ch;
                float s0 = 0.0f, t0 = 0.0f;
                if (unscaled && cw <= 16 && ch <= 16 && s_twin_and_x == 0xFF && s_twin_and_y == 0xFF) {
                    int snapped = 0;
                    // Snap to 84x24 ONLY on FF7's 4bpp UI font page (tx=960, ty=256 => depth=0, col=15, row=1)
                    // AND only for 12x12 font glyphs (v < 224). Window corners at v=224..239 stay untouched!
                    if (!semi && !is_32bit && cv + ch <= 216 &&
                        ((s_cur_tpage >> 7) & 3) == 0 && (s_cur_tpage & 0x1F) == 0x1F) {
                        int ub84 = (cu / 84) * 84;
                        if (ub84 > 168) ub84 = 168;
                        int vb24 = (cv / 24) * 24;
                        if (cu >= ub84 && cu + cw <= ub84 + 84 && cv >= vb24 && cv + ch <= vb24 + 24) {
                            s0 = (float)(cu - ub84);
                            t0 = (float)(cv - vb24);
                            u_req = ub84;
                            v_req = vb24;
                            w_req = 84;
                            h_req = 24;
                            snapped = 1;
                        }
                    }
                    if (!snapped) {
                        int ub = cu & ~31;
                        int vb = cv & ~15;
                        if ((cu - ub) + cw <= 32 && (cv - vb) + ch <= 16) {
                            s0 = (float)(cu - ub);
                            t0 = (float)(cv - vb);
                            u_req = ub;
                            v_req = vb;
                            w_req = 32;
                            h_req = 16;
                        }
                    }
                }
                const surface_t* surf = GetPs1TexSurface(s_cur_tpage, clut, u_req, v_req, w_req, h_req, tex_mode);
                if (!surf) continue;
                if (unscaled && !semi && (((w_req * 2 + 7) & ~7) * h_req <= TILE0_MAX_TMEM)) {
                    int ix0 = (int)cx0, iy0 = (int)cy0, ix1 = (int)cx1, iy1 = (int)cy1;
                    if (ix1 > 0 && ix0 < (int)s_cur_fb->width && iy1 > 0 && iy0 < 240) {
                        if (s_sprt_batch_len >= SPRT_BATCH_MAX) {
                            FlushSpriteBatch();
                        }
                        N64SprtBatchEntry* b = &s_sprt_batch[s_sprt_batch_len++];
                        b->surf = surf;
                        b->col = col;
                        b->x0 = (short)ix0;
                        b->y0 = (short)iy0;
                        b->x1 = (short)ix1;
                        b->y1 = (short)iy1;
                        b->s0 = (uint8_t)s0;
                        b->t0 = (uint8_t)t0;
                        b->raw_tex = (uint8_t)(raw_texture ? 1 : 0);
                    }
                    continue;
                }
                if (s_sprt_batch_len) FlushSpriteBatch();
                int sprt_comb = (!raw_texture || is_add) ? 1 : 0;
                SetRdpStdModeCached(sprt_comb, 1, semi, abr);
                if (sprt_comb) {
                    uint8_t mr = raw_texture ? 255 : (uint8_t)((col >> 16) & 0xFF);
                    uint8_t mg = raw_texture ? 255 : (uint8_t)((col >> 8) & 0xFF);
                    uint8_t mb = raw_texture ? 255 : (uint8_t)(col & 0xFF);
                    uint8_t ma = 255;
                    if (is_add) {
                        uint8_t cm = mr; if (mg > cm) cm = mg; if (mb > cm) cm = mb;
                        if (cm == 0) continue;
                        mr = (uint8_t)(((uint32_t)mr * 255u) / cm);
                        mg = (uint8_t)(((uint32_t)mg * 255u) / cm);
                        mb = (uint8_t)(((uint32_t)mb * 255u) / cm);
                        ma = (uint8_t)(((uint32_t)cm * (eff_abr == 1 ? 200u : 72u)) >> 8);
                    }
                    u32 pcol = ((u32)mr << 24) | ((u32)mg << 16) | ((u32)mb << 8) | ma;
                    if (pcol != s_last_sprt_col) {
                        rdpq_set_prim_color(RGBA32(mr, mg, mb, ma));
                        s_last_sprt_col = pcol;
                    }
                }
                int sprt_tmem = (is_32bit ? 2 : 1) * (((w_req * 2 + 7) & ~7) * h_req);
                if (unscaled) {
                    if (sprt_tmem <= (is_32bit ? 4096 : TILE0_MAX_TMEM)) {
                        if (s_last_surf != surf) {
                            FastUploadTile0(surf);
                            s_last_surf = surf;
                        }
                        rdpq_texture_rectangle(TILE0, (int)cx0, (int)cy0, (int)cx1, (int)cy1, s0, t0);
                    } else {
                        s_last_surf = NULL;
                        rdpq_tex_blit(surf, cx0, cy0, NULL);
                    }
                } else {
                    s_last_surf = NULL;
                    rdpq_blitparms_t bp = {
                        .scale_x = (cx1 - cx0) / (float)cw,
                        .scale_y = (cy1 - cy0) / (float)ch,
                    };
                    rdpq_tex_blit(surf, cx0, cy0, &bp);
                }
            }
        }
        return at;
    }

    return 1;
}

typedef struct {
    const int16_t* l1_data;
    const int16_t* l2_data;
    const SPRT_16* bg1;
    const void* bgAnim;
    const DR_MODE* bgDm;
    const uint8_t* vis;
    int32_t dm_offset;
    int16_t src_vx;
    int16_t src_vy;
    int16_t min_bg_depth;
    uint16_t map_id;
    uint32_t vis_hash;
} N64BgCacheDesc;

typedef struct {
    int16_t x0, y0;
    uint8_t u0, v0;
    uint16_t clut;
    uint16_t tpage;
} N64BgCachedTile;

#define BG_DRAW_LIST_CAP 2048
static N64BgCachedTile s_bg_draw_list[BG_DRAW_LIST_CAP];
static int s_bg_draw_list_len = 0;
static uint16_t s_bg_cell_cluts[15][20];
static uint8_t s_bg_prev_vis[64];
static uint64_t s_bg_cell_groups[15][20];

static void BlitBgTile16RectToCache(const u16* vram, u16 cur_tpage, u16 clut, int u0, int v0,
                                    int sx, int sy, int px0, int px1, int py0, int py1) {
    int tx = (cur_tpage & 0xF) * 64;
    int ty_base = ((cur_tpage >> 4) & 1) * 256;
    int depth = (cur_tpage >> 7) & 3;
    int cx_base = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 511;
    const u16* clut_row = &vram[cy * VRAM_W];

    for (int py = py0; py < py1; py++) {
        int vv = (v0 + py) & 0xFF;
        const u16* vrow = &vram[((ty_base + vv) & 511) * VRAM_W];
        uint16_t* drow = &s_bg_cache[(sy + py) * 320 + sx];
        if (depth == 0) {
            if (px0 == 0 && px1 == 16 && (u0 & 3) == 0 && tx + (u0 >> 2) + 4 <= 1024 && cx_base + 16 <= 1024) {
                const u16* s16p = &vrow[tx + (u0 >> 2)];
                const u16* clp = &clut_row[cx_base];
                for (int w4 = 0; w4 < 4; w4++) {
                    u16 packed = s16p[w4];
                    u16 t0 = clp[packed & 15];
                    u16 t1 = clp[(packed >> 4) & 15];
                    u16 t2 = clp[(packed >> 8) & 15];
                    u16 t3 = clp[(packed >> 12) & 15];
                    if (t0) drow[w4 * 4 + 0] = Bgr555ToRgba5551(t0);
                    if (t1) drow[w4 * 4 + 1] = Bgr555ToRgba5551(t1);
                    if (t2) drow[w4 * 4 + 2] = Bgr555ToRgba5551(t2);
                    if (t3) drow[w4 * 4 + 3] = Bgr555ToRgba5551(t3);
                }
            } else {
                for (int px = px0; px < px1; px++) {
                    int uu = (u0 + px) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 2)) & 1023];
                    int idx = (packed >> ((uu & 3) * 4)) & 15;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    if (texel) drow[px] = Bgr555ToRgba5551(texel);
                }
            }
        } else if (depth == 1) {
            if (px0 == 0 && px1 == 16 && (u0 & 1) == 0 && tx + (u0 >> 1) + 8 <= 1024 && cx_base + 256 <= 1024) {
                const u16* s16p = &vrow[tx + (u0 >> 1)];
                const u16* clp = &clut_row[cx_base];
                for (int w2 = 0; w2 < 8; w2++) {
                    u16 packed = s16p[w2];
                    u16 t0 = clp[packed & 0xFF];
                    u16 t1 = clp[packed >> 8];
                    if (t0) drow[w2 * 2] = Bgr555ToRgba5551(t0);
                    if (t1) drow[w2 * 2 + 1] = Bgr555ToRgba5551(t1);
                }
            } else {
                for (int px = px0; px < px1; px++) {
                    int uu = (u0 + px) & 0xFF;
                    u16 packed = vrow[(tx + (uu >> 1)) & 1023];
                    int idx = (packed >> ((uu & 1) * 8)) & 255;
                    u16 texel = clut_row[(cx_base + idx) & 1023];
                    if (texel) drow[px] = Bgr555ToRgba5551(texel);
                }
            }
        } else {
            for (int px = px0; px < px1; px++) {
                int uu = (u0 + px) & 0xFF;
                u16 texel = vrow[(tx + uu) & 1023];
                if (texel) drow[px] = Bgr555ToRgba5551(texel);
            }
        }
    }
}

static void RecordBgTile16Only(const u16* vram, u16 cur_tpage, const SPRT_16* sp, int grp, int eff_ofs_x, int eff_ofs_y, int do_blit) {
    int sx = Sign11(sp->x0) + eff_ofs_x;
    int sy = Sign11(sp->y0) + eff_ofs_y;
    // Authentic PS1 Field clip is y=[8, 232) (224 lines; top 8 and bottom 8 lines are masked out)!
    if (sx <= -16 || sx >= 320 || sy <= -8 || sy >= 232) return;

    int py0 = (sy < 8) ? (8 - sy) : 0;
    int py1 = (sy + 16 > 232) ? (232 - sy) : 16;
    int px0 = (sx < 0) ? -sx : 0;
    int px1 = (sx + 16 > 320) ? (320 - sx) : 16;
    s_bg_page_mask |= BgTpageMask(cur_tpage);
    if (do_blit) {
        BlitBgTile16RectToCache(vram, cur_tpage, sp->clut, sp->u0, sp->v0, sx, sy, px0, px1, py0, py1);
    }

    if (s_bg_draw_list_len < BG_DRAW_LIST_CAP) {
        N64BgCachedTile* t = &s_bg_draw_list[s_bg_draw_list_len++];
        t->x0 = sp->x0;
        t->y0 = sp->y0;
        t->u0 = sp->u0;
        t->v0 = sp->v0;
        t->clut = sp->clut;
        t->tpage = cur_tpage;
    } else {
        s_bg_draw_list_len = BG_DRAW_LIST_CAP + 1;
    }

    int c0 = (sx + px0) >> 4;
    int c1 = (sx + px1 - 1) >> 4;
    int r0 = (sy + py0) >> 4;
    int r1 = (sy + py1 - 1) >> 4;
    if (grp > 0 && grp < 64) {
        uint64_t gbit = (1ULL << grp);
        for (int r = r0; r <= r1; r++) {
            for (int c = c0; c <= c1; c++) {
                s_bg_cell_groups[r][c] |= gbit;
            }
        }
    }

    int depth = (cur_tpage >> 7) & 3;
    int cy = (sp->clut >> 6) & 511;
    int cx_base = (sp->clut & 0x3F) * 16;
    if ((depth == 0 || depth == 1) && cy >= 480 && cy < 496 && cx_base == 0) {
        uint16_t cbit = (uint16_t)(1u << (cy - 480));
        for (int r = r0; r <= r1; r++) {
            for (int c = c0; c <= c1; c++) {
                s_bg_cell_cluts[r][c] |= cbit;
            }
        }
    }
}

static uint32_t s_l2_sort_keys[1536];
static void MC_SetFieldSkip(void);

static void BuildBgDrawList(const N64BgCacheDesc* desc, const u16* vram, int eff_ofs_x, int eff_ofs_y, int do_blit) {
    s_bg_draw_list_len = 0;
    s_bg_page_mask = 0;
    memset(s_bg_cell_cluts, 0, sizeof(s_bg_cell_cluts));
    memset(s_bg_cell_groups, 0, sizeof(s_bg_cell_groups));

    u16 cur_tpage = s_cur_tpage;
    if (desc->l1_data && desc->bg1 && desc->bgDm) {
        const int16_t* d = desc->l1_data;
        int n_rec = 0;
        while (d[0] != 0x7FFF) {
            n_rec++;
            d += 3;
        }
        for (int ri = n_rec - 1; ri >= 0; ri--) {
            const int16_t* rec = &desc->l1_data[ri * 3];
            int32_t type = rec[0];
            if (type == 0x7FFE) {
                const DR_MODE* dm = &desc->bgDm[rec[1]];
                for (int k = 0; k < 2; k++) {
                    u32 w = dm->code[k];
                    if (((w >> 24) & 0xFF) == 0xE1) {
                        cur_tpage = (u16)(w & 0x1FF);
                    }
                }
            } else if (desc->src_vy - 256 < type && type < desc->src_vy) {
                int16_t start_idx = rec[1];
                int16_t cnt = rec[2];
                for (int16_t idx = (int16_t)(start_idx + cnt - 1); cnt != 0; idx--, cnt--) {
                    if (desc->src_vx - 336 < desc->bg1[idx].x0 && desc->bg1[idx].x0 < desc->src_vx) {
                        RecordBgTile16Only(vram, cur_tpage, &desc->bg1[idx], 0, eff_ofs_x, eff_ofs_y, do_blit);
                    }
                }
            }
        }
    }
    s_bg_end_tpage = cur_tpage;

    if (desc->l2_data && desc->bg1 && desc->bgAnim && desc->bgDm && desc->vis) {
        int l2_n = 0;
        const int16_t* d = desc->l2_data;
        const uint8_t* animBytes = (const uint8_t*)desc->bgAnim;
        while (1) {
            int32_t type = d[0];
            if (type == 0x7FFF) break;
            if (desc->src_vy - 256 < type && type < desc->src_vy) {
                for (int16_t idx = d[1], cnt = d[2]; cnt != 0; idx++, cnt--) {
                    if (desc->src_vx - 336 < desc->bg1[idx].x0 && desc->bg1[idx].x0 < desc->src_vx) {
                        uint8_t param = animBytes[idx * 2];
                        uint8_t state = animBytes[idx * 2 + 1];
                        int grp = param & 0x3F;
                        if (!(param & 0x80)) {
                            int depth = desc->bg1[idx].r0 + (desc->bg1[idx].g0 << 8);
                            if (depth >= desc->min_bg_depth) {
                                // Record ALL group cells (both currently visible and hidden variants) so when vis[grp] toggles,
                                // both retiring and incoming tile cells are marked in s_bg_cell_groups!
                                if (grp > 0 && grp < 64) {
                                    int sx = Sign11(desc->bg1[idx].x0) + eff_ofs_x;
                                    int sy = Sign11(desc->bg1[idx].y0) + eff_ofs_y;
                                    if (sx > -16 && sx < 320 && sy > -8 && sy < 232) {
                                        int py0 = (sy < 8) ? (8 - sy) : 0;
                                        int py1 = (sy + 16 > 232) ? (232 - sy) : 16;
                                        int px0 = (sx < 0) ? -sx : 0;
                                        int px1 = (sx + 16 > 320) ? (320 - sx) : 16;
                                        int c0 = (sx + px0) >> 4;
                                        int c1 = (sx + px1 - 1) >> 4;
                                        int r0 = (sy + py0) >> 4;
                                        int r1 = (sy + py1 - 1) >> 4;
                                        uint64_t gbit = (1ULL << grp);
                                        for (int r = r0; r <= r1; r++) {
                                            for (int c = c0; c <= c1; c++) {
                                                s_bg_cell_groups[r][c] |= gbit;
                                            }
                                        }
                                    }
                                }
                                if ((!grp || (desc->vis[grp] & state)) && l2_n < 1536) {
                                    s_l2_sort_keys[l2_n++] = ((uint32_t)(depth & 0xFFFF) << 16) | (uint16_t)idx;
                                }
                            }
                        }
                    }
                }
            }
            d += 3;
        }
        static const int gaps[6] = {301, 132, 57, 23, 10, 1};
        for (int gi = 0; gi < 6; gi++) {
            int gap = gaps[gi];
            for (int i = gap; i < l2_n; i++) {
                uint32_t kv = s_l2_sort_keys[i];
                int j = i;
                while (j >= gap && s_l2_sort_keys[j - gap] < kv) {
                    s_l2_sort_keys[j] = s_l2_sort_keys[j - gap];
                    j -= gap;
                }
                s_l2_sort_keys[j] = kv;
            }
        }
        for (int i = 0; i < l2_n; i++) {
            int idx = (int)(s_l2_sort_keys[i] & 0xFFFFu);
            u16 tp = (u16)(desc->bgDm[idx - desc->dm_offset].code[0] & 0x1FF);
            int grp = animBytes[idx * 2] & 0x3F;
            RecordBgTile16Only(vram, tp, &desc->bg1[idx], grp, eff_ofs_x, eff_ofs_y, do_blit);
        }
    }
    if (desc->vis) {
        memcpy(s_bg_prev_vis, desc->vis, 64);
    }
}

static void PatchBgDirtyCells(const u16* vram, const uint32_t dirty_cells[15], int min_r, int max_r, int eff_ofs_x, int eff_ofs_y) {
    for (int r = min_r; r <= max_r; r++) {
        uint32_t m = dirty_cells[r];
        if (!m) continue;
        for (int c = 0; c < 20; c++) {
            if (m & (1u << c)) {
                int y_base = r * 16;
                int y0 = (y_base < 8) ? 8 : y_base;
                int y1 = (y_base + 16 > 232) ? 232 : (y_base + 16);
                int x_base = c * 16;
                for (int py = y0; py < y1; py++) {
                    memset(&s_bg_cache[py * 320 + x_base], 0, 16 * sizeof(uint16_t));
                }
            }
        }
    }
    for (int ti = 0; ti < s_bg_draw_list_len; ti++) {
        const N64BgCachedTile* t = &s_bg_draw_list[ti];
        int sx = Sign11(t->x0) + eff_ofs_x;
        int sy = Sign11(t->y0) + eff_ofs_y;
        int py0 = (sy < 8) ? (8 - sy) : 0;
        int py1 = (sy + 16 > 232) ? (232 - sy) : 16;
        int px0 = (sx < 0) ? -sx : 0;
        int px1 = (sx + 16 > 320) ? (320 - sx) : 16;
        if (py0 >= py1 || px0 >= px1) continue;
        int c0 = (sx + px0) >> 4;
        int c1 = (sx + px1 - 1) >> 4;
        int r0 = (sy + py0) >> 4;
        int r1 = (sy + py1 - 1) >> 4;
        uint32_t cmask = (2u << c1) - (1u << c0);
        uint32_t hit = 0;
        for (int r = r0; r <= r1; r++) {
            hit |= (dirty_cells[r] & cmask);
        }
        if (!hit) continue;
        for (int r = r0; r <= r1; r++) {
            uint32_t rm = dirty_cells[r] & cmask;
            if (!rm) continue;
            int cell_y0 = r * 16 - sy;
            int cell_y1 = cell_y0 + 16;
            if (cell_y0 < py0) cell_y0 = py0;
            if (cell_y1 > py1) cell_y1 = py1;
            for (int c = c0; c <= c1; c++) {
                if (!(rm & (1u << c))) continue;
                int cell_x0 = c * 16 - sx;
                int cell_x1 = cell_x0 + 16;
                if (cell_x0 < px0) cell_x0 = px0;
                if (cell_x1 > px1) cell_x1 = px1;
                if (cell_x0 < cell_x1 && cell_y0 < cell_y1) {
                    BlitBgTile16RectToCache(vram, t->tpage, t->clut, t->u0, t->v0,
                                            sx, sy, cell_x0, cell_x1, cell_y0, cell_y1);
                }
            }
        }
    }
}

#ifdef FF7_RSP_MODELS
#include "n64_rspmodel.inc"
#endif

static int N64_BgCacheCmdHandler(const unsigned long* words, int avail, void* userdata) {
    (void)userdata;
    MC_Break(19);
    MC_SetFieldSkip();
    if (avail < 2) return avail > 0 ? avail : 1;
    const N64BgCacheDesc* desc = (const N64BgCacheDesc*)words[1];
    if (!desc) return 2;

    if (!s_display_enabled) return 2;
    EnsureRdpAttached();
    if (!s_cur_fb) return 2;
    FlushAllBatches();
    s_swirl_tex_ready = 0;

    int eff_ofs_x = s_draw_ofs_x - s_disp_x;
    int eff_ofs_y = s_draw_ofs_y - ActiveBufferBaseY();

    int same_map_vram = (s_bg_valid && s_bg_vram_ver == s_bg_dirty_ver &&
                         s_bg_map_id == desc->map_id && s_bg_min_depth == desc->min_bg_depth);
    int vis_changed = same_map_vram && (s_bg_vis_hash != desc->vis_hash) && desc->vis != NULL;
    uint64_t changed_grp_mask = 0;
    if (vis_changed) {
        for (int g = 1; g < 64; g++) {
            if (desc->vis[g] != s_bg_prev_vis[g]) {
                changed_grp_mask |= (1ULL << g);
            }
        }
    }
    int dx = same_map_vram ? (eff_ofs_x - s_bg_ofs_x) : 9999;
    int dy = same_map_vram ? (eff_ofs_y - s_bg_ofs_y) : 9999;
    int can_scroll = same_map_vram && (dx != 0 || dy != 0) &&
                     dx >= -64 && dx <= 64 && dy >= -48 && dy <= 48;
    int need_full = !same_map_vram || (!can_scroll && (dx != 0 || dy != 0));
    if (!need_full && (can_scroll || vis_changed || s_bg_dirty_cluts != 0) && s_bg_draw_list_len > BG_DRAW_LIST_CAP) {
        need_full = 1;
    }

    if (need_full) {
        uint32_t dec_t0 = (uint32_t)TICKS_TO_US(timer_ticks());
        ReclaimBgCacheFromTexPool();
        if (s_bg_valid) {
            rspq_wait();
        }
        memset(s_bg_cache, 0, BG_CACHE_BYTES);
        s_bg_dirty_cluts = 0;
        const u16* vram = SoftwareRasterizer_GetVram();
        BuildBgDrawList(desc, vram, eff_ofs_x, eff_ofs_y, 1);
        data_cache_hit_writeback(s_bg_cache, BG_CACHE_BYTES);
        s_bg_surf = surface_make(s_bg_cache, FMT_RGBA16, 320, 240, 320 * 2);
        s_bg_ofs_x = eff_ofs_x;
        s_bg_ofs_y = eff_ofs_y;
        s_bg_vram_ver = s_bg_dirty_ver;
        s_bg_vis_hash = desc->vis_hash;
        s_bg_map_id = desc->map_id;
        s_bg_min_depth = desc->min_bg_depth;
        s_bg_valid = 1;
        s_prof_decode_us += (uint32_t)TICKS_TO_US(timer_ticks()) - dec_t0;
    } else if (can_scroll) {
        uint32_t dec_t0 = (uint32_t)TICKS_TO_US(timer_ticks());
        rspq_wait();
        // Shift existing 320x240 background pixels by (dx, dy) in RDRAM (<0.2ms) instead of
        // re-decoding all ~400 VRAM tiles (43ms) on every camera scroll step!
        int y_start = (dy > 0) ? 231 : 8;
        int y_end = (dy > 0) ? 7 : 232;
        int y_step = (dy > 0) ? -1 : 1;
        int dst_x0 = (dx > 0) ? dx : 0;
        int src_x0 = (dx > 0) ? 0 : -dx;
        int copy_w = 320 - (dx > 0 ? dx : -dx);
        for (int y = y_start; y != y_end; y += y_step) {
            int src_y = y - dy;
            uint16_t* drow = &s_bg_cache[y * 320];
            if (src_y >= 8 && src_y < 232 && copy_w > 0) {
                memmove(&drow[dst_x0], &s_bg_cache[src_y * 320 + src_x0], (size_t)copy_w * sizeof(uint16_t));
            }
        }
        // Save old group cell map before BuildBgDrawList refreshes it so retiring group cells are patched too!
        uint64_t prev_cell_groups[15][20];
        if (changed_grp_mask) {
            memcpy(prev_cell_groups, s_bg_cell_groups, sizeof(prev_cell_groups));
        }
        uint32_t vis_dirty_cells[15] = {0};
        int has_vis_dirty = 0;
        const u16* vram = SoftwareRasterizer_GetVram();
        BuildBgDrawList(desc, vram, eff_ofs_x, eff_ofs_y, 0);
        if (s_bg_draw_list_len > BG_DRAW_LIST_CAP) {
            memset(s_bg_cache, 0, BG_CACHE_BYTES);
            BuildBgDrawList(desc, vram, eff_ofs_x, eff_ofs_y, 1);
            s_bg_dirty_cluts = 0;
        } else {
            uint16_t dirty = s_bg_dirty_cluts;
            s_bg_dirty_cluts = 0;
            // Clear and redraw ONLY the newly uncovered pixel strips inside active Field y=[8, 232)!
            int ux0 = (dx > 0) ? 0 : (320 + dx);
            int ux1 = (dx > 0) ? dx : 320;
            int uy0 = (dy > 0) ? 8 : (232 + dy);
            int uy1 = (dy > 0) ? (8 + dy) : 232;
            if (uy0 < 8) uy0 = 8;
            if (uy1 > 232) uy1 = 232;
            if (dy != 0) {
                for (int y = uy0; y < uy1; y++) {
                    memset(&s_bg_cache[y * 320], 0, 320 * sizeof(uint16_t));
                }
            }
            if (dx != 0) {
                int y_lo = (dy > 0) ? uy1 : 8;
                int y_hi = (dy < 0) ? uy0 : 232;
                int xw = ux1 - ux0;
                for (int y = y_lo; y < y_hi; y++) {
                    memset(&s_bg_cache[y * 320 + ux0], 0, (size_t)xw * sizeof(uint16_t));
                }
            }
            for (int ti = 0; ti < s_bg_draw_list_len; ti++) {
                const N64BgCachedTile* t = &s_bg_draw_list[ti];
                int sx = Sign11(t->x0) + eff_ofs_x;
                int sy = Sign11(t->y0) + eff_ofs_y;
                int py0 = (sy < 8) ? (8 - sy) : 0;
                int py1 = (sy + 16 > 232) ? (232 - sy) : 16;
                int px0 = (sx < 0) ? -sx : 0;
                int px1 = (sx + 16 > 320) ? (320 - sx) : 16;
                if (py0 >= py1 || px0 >= px1) continue;
                if (dy != 0) {
                    int ry0 = (uy0 - sy > py0) ? (uy0 - sy) : py0;
                    int ry1 = (uy1 - sy < py1) ? (uy1 - sy) : py1;
                    if (ry0 < ry1) {
                        BlitBgTile16RectToCache(vram, t->tpage, t->clut, t->u0, t->v0, sx, sy, px0, px1, ry0, ry1);
                    }
                }
                if (dx != 0) {
                    int y_lo = (dy > 0) ? uy1 : 8;
                    int y_hi = (dy < 0) ? uy0 : 232;
                    int ry0 = (y_lo - sy > py0) ? (y_lo - sy) : py0;
                    int ry1 = (y_hi - sy < py1) ? (y_hi - sy) : py1;
                    int rx0 = (ux0 - sx > px0) ? (ux0 - sx) : px0;
                    int rx1 = (ux1 - sx < px1) ? (ux1 - sx) : px1;
                    if (rx0 < rx1 && ry0 < ry1) {
                        BlitBgTile16RectToCache(vram, t->tpage, t->clut, t->u0, t->v0, sx, sy, rx0, rx1, ry0, ry1);
                    }
                }
            }
            if (dirty || changed_grp_mask) {
                int min_r = 15, max_r = -1;
                for (int r = 0; r < 15; r++) {
                    uint32_t row_mask = 0;
                    for (int c = 0; c < 20; c++) {
                        if ((dirty && (s_bg_cell_cluts[r][c] & dirty)) ||
                            (changed_grp_mask && ((s_bg_cell_groups[r][c] | prev_cell_groups[r][c]) & changed_grp_mask))) {
                            row_mask |= (1u << c);
                        }
                    }
                    vis_dirty_cells[r] = row_mask;
                    if (row_mask) {
                        has_vis_dirty = 1;
                        if (r < min_r) min_r = r;
                        if (r > max_r) max_r = r;
                    }
                }
                if (has_vis_dirty) {
                    PatchBgDirtyCells(vram, vis_dirty_cells, min_r, max_r, eff_ofs_x, eff_ofs_y);
                }
            }
        }
        data_cache_hit_writeback(s_bg_cache, BG_CACHE_BYTES);
        s_bg_surf = surface_make(s_bg_cache, FMT_RGBA16, 320, 240, 320 * 2);
        s_bg_ofs_x = eff_ofs_x;
        s_bg_ofs_y = eff_ofs_y;
        s_bg_vis_hash = desc->vis_hash;
        s_prof_decode_us += (uint32_t)TICKS_TO_US(timer_ticks()) - dec_t0;
    } else if (vis_changed || s_bg_dirty_cluts != 0) {
        uint16_t dirty = s_bg_dirty_cluts;
        s_bg_dirty_cluts = 0;
        uint64_t prev_cell_groups[15][20];
        if (changed_grp_mask) {
            memcpy(prev_cell_groups, s_bg_cell_groups, sizeof(prev_cell_groups));
        }
        const u16* vram = SoftwareRasterizer_GetVram();
        if (vis_changed) {
            BuildBgDrawList(desc, vram, eff_ofs_x, eff_ofs_y, 0);
            s_bg_vis_hash = desc->vis_hash;
        }
        if (s_bg_draw_list_len > BG_DRAW_LIST_CAP) {
            uint32_t dec_t0 = (uint32_t)TICKS_TO_US(timer_ticks());
            rspq_wait();
            memset(s_bg_cache, 0, BG_CACHE_BYTES);
            BuildBgDrawList(desc, vram, eff_ofs_x, eff_ofs_y, 1);
            data_cache_hit_writeback(s_bg_cache, BG_CACHE_BYTES);
            s_prof_decode_us += (uint32_t)TICKS_TO_US(timer_ticks()) - dec_t0;
        } else {
            uint32_t dirty_cells[15] = {0};
            int min_r = 15, max_r = -1;
            for (int r = 0; r < 15; r++) {
                uint32_t row_mask = 0;
                for (int c = 0; c < 20; c++) {
                    if ((dirty && (s_bg_cell_cluts[r][c] & dirty)) ||
                        (changed_grp_mask && ((s_bg_cell_groups[r][c] | prev_cell_groups[r][c]) & changed_grp_mask))) {
                        row_mask |= (1u << c);
                    }
                }
                dirty_cells[r] = row_mask;
                if (row_mask) {
                    if (r < min_r) min_r = r;
                    if (r > max_r) max_r = r;
                }
            }
            if (max_r >= min_r) {
                uint32_t dec_t0 = (uint32_t)TICKS_TO_US(timer_ticks());
                rspq_wait();
                PatchBgDirtyCells(vram, dirty_cells, min_r, max_r, eff_ofs_x, eff_ofs_y);
                int wb_y0 = min_r * 16;
                int wb_rows = (max_r - min_r + 1) * 16;
                data_cache_hit_writeback(&s_bg_cache[wb_y0 * 320], (size_t)(wb_rows * 320 * sizeof(uint16_t)));
                s_prof_decode_us += (uint32_t)TICKS_TO_US(timer_ticks()) - dec_t0;
            }
        }
    }

    s_cur_tpage = s_bg_end_tpage;
    s_last_sprt_mode = -1;
    s_last_surf = NULL;
    rdpq_set_mode_copy(true);
    rdpq_tex_blit(&s_bg_surf, (float)s_x_pad, 0.0f, NULL);
    s_prof_prims++;
    return 2;
}


// ---- Static-prefix frame cache ----
// Menus redraw the same windows every frame. When the first P draw events of a frame (full-screen clear +
// window chrome) are identical to the previous frame, the framebuffer after those P events is saved once and
// later frames blit it in one copy instead of re-submitting hundreds of primitives. Every frame's events are
// still compared word-for-word, so a changed window colour / fade just replays the skipped events and draws
// normally. FF7 double-buffers by shifting draw area/offset/clear by 240 lines, so those Y values are
// compared in canonical (buffer-independent) form.
#ifndef MC_FORCE_OFF
#define MC_FORCE_OFF 0
#endif
#define MC_MAX_EV 640
#define MC_MIN_P  12

typedef struct {
    uint16_t tpage;
    uint8_t tw[4];
    int16_t v[13];
} MCState;

typedef struct {
    uint8_t type;   // 0 prim words, 1 full-screen clear, 2..6 setter kinds
    uint8_t len;
    uint16_t pad;
    int consumed;
    uint32_t w[12];     // canonical (buffer independent) words
    uint32_t act[4];    // actual args of the frame that recorded it (setters / clear rect)
    uint32_t cum;       // VRAM cells read by this and all earlier events of the frame
} MCEvent;

static struct {
    MCEvent *ref, *cur, *snap;
    uint32_t (*cact)[4];
    int ref_n, cur_n, snap_n;
    int ev_idx, lcp, rec_closed;
    int matching, m;
    int snap_valid, snap_fbw;
    uint8_t* snap_fb;
    surface_t snap_surf;
    MCState st0_ref, st0_cur, snap_st0, snap_post;
    int arm_P, last_P, stable, cooldown, disabled, replaying, cap_pending, cap_P, field_skip;
    uint32_t cum, dirty, snap_cum;
    uint32_t hits, diverges, captures;
} mc;

static void MC_SetFieldSkip(void) {
    mc.field_skip = 3;
}

static const int mc_yfld[5] = {1, 3, 5, 7, 10};

static void MC_GetState(MCState* o) {
    memset(o, 0, sizeof(*o));
    o->tpage = s_cur_tpage;
    o->tw[0] = s_twin_and_x; o->tw[1] = s_twin_and_y; o->tw[2] = s_twin_or_x; o->tw[3] = s_twin_or_y;
    o->v[0] = (int16_t)s_area_x0; o->v[1] = (int16_t)s_area_y0; o->v[2] = (int16_t)s_area_x1; o->v[3] = (int16_t)s_area_y1;
    o->v[4] = (int16_t)s_draw_ofs_x; o->v[5] = (int16_t)s_draw_ofs_y;
    o->v[6] = (int16_t)s_disp_x; o->v[7] = (int16_t)s_disp_y; o->v[8] = (int16_t)s_disp_w; o->v[9] = (int16_t)s_disp_h;
    o->v[10] = (int16_t)s_upper_disp_y; o->v[11] = (int16_t)s_x_pad; o->v[12] = (int16_t)s_display_enabled;
}

static void MC_SetState(const MCState* o) {
    s_cur_tpage = o->tpage;
    s_twin_and_x = o->tw[0]; s_twin_and_y = o->tw[1]; s_twin_or_x = o->tw[2]; s_twin_or_y = o->tw[3];
    s_area_x0 = o->v[0]; s_area_y0 = o->v[1]; s_area_x1 = o->v[2]; s_area_y1 = o->v[3];
    s_draw_ofs_x = o->v[4]; s_draw_ofs_y = o->v[5];
    s_disp_x = o->v[6]; s_disp_y = o->v[7]; s_disp_w = o->v[8]; s_disp_h = o->v[9];
    s_upper_disp_y = o->v[10]; s_x_pad = o->v[11]; s_display_enabled = o->v[12];
}

// Equal except for the double-buffer Y shift (0 or +-240) of the Y-valued fields
static int MC_StateEq(const MCState* a, const MCState* b) {
    if (a->tpage != b->tpage || memcmp(a->tw, b->tw, 4) != 0) return 0;
    for (int i = 0; i < 13; i++) {
        int isy = 0;
        for (int k = 0; k < 5; k++) if (mc_yfld[k] == i) isy = 1;
        int d = a->v[i] - b->v[i];
        if (isy) { if (d != 0 && d != 240 && d != -240 && d != 232 && d != -232) return 0; }
        else if (d != 0) return 0;
    }
    return 1;
}

static int Draw_PushPrim_Impl(u_long* words, int max_len);

static void MC_Free(void) {
    free(mc.ref); free(mc.cur); free(mc.snap); free(mc.snap_fb); free(mc.cact);
    mc.ref = mc.cur = mc.snap = NULL;
    mc.cact = NULL;
    mc.snap_fb = NULL;
    mc.snap_valid = mc.matching = 0;
    mc.ref_n = mc.cur_n = mc.snap_n = 0;
    mc.arm_P = mc.last_P = mc.stable = 0;
    mc.ev_idx = mc.lcp = mc.rec_closed = mc.m = 0;
    mc.cap_pending = 0;
}

static void MC_Replay(const MCEvent* ev, int n) {
    mc.replaying = 1;
    for (int j = 0; j < n; j++) {
        if (ev[j].type == 0) {
            uint32_t tmp[12];
            memcpy(tmp, ev[j].w, sizeof(tmp));
            Draw_PushPrim_Impl((u_long*)tmp, ev[j].consumed);
        } else if (ev[j].type >= 2) {
            MC_ExecSetter(ev[j].type, ev[j].act);
        } else {
            RECT rc = {(short)ev[j].act[0], (short)ev[j].act[1], (short)ev[j].act[2], (short)ev[j].act[3]};
            Draw_ClearImage_Impl(&rc, (u_char)(ev[j].w[2] >> 16), (u_char)(ev[j].w[2] >> 8), (u_char)ev[j].w[2]);
        }
    }
    mc.replaying = 0;
}

// Leave matching mode: draw the events that were skipped so far, then continue drawing normally.
static void MC_Diverge(void) {
    int n = mc.m;
    mc.matching = 0;
    mc.snap_valid = 0;
    mc.cooldown = 4;
    mc.ref_n = 0;
    mc.diverges++;
    for (int j = 0; j < n; j++) {
        mc.cur[j] = mc.snap[j];
        if (mc.cur[j].type >= 1) memcpy(mc.cur[j].act, mc.cact[j], sizeof(mc.cur[j].act));
    }
    mc.cur_n = n;
    mc.ev_idx = n;
    mc.lcp = 0;
    mc.cum = n ? mc.cur[n - 1].cum : 0;
    MC_Replay(mc.cur, n);
}

static void MC_Break(int vram) {
    if (mc.disabled || mc.replaying) return;
    if (mc.cap_pending) { mc.cap_pending = 0; MC_Capture(mc.cap_P); }
    if (mc.matching) {
        if (mc.m > 0 && mc.m < mc.snap_n) {
            MC_Diverge();
        } else if (mc.m == 0) {
            mc.matching = 0;
            mc.snap_valid = 0;
        }
    }
    mc.rec_closed = 1;
    if (vram) {
        mc.snap_valid = 0;
        mc.matching = 0;
        mc.ref_n = 0;
        mc.arm_P = mc.last_P = mc.stable = 0;
    }
}

static void MC_Setter(void) {
    if (mc.disabled || mc.replaying) return;
    if (mc.ev_idx > 0) MC_Break(0);
}

static void MC_VramWrite(int rx, int ry, int rw, int rh, int id) {
    if (mc.disabled || mc.replaying) return;
    uint32_t m = MC_RectMask(rx, ry, rw, rh);
    uint32_t pre = mc.snap_valid ? mc.snap_cum : mc.cum;
    if (m & pre) {
        MC_Break(id);
        return;
    }
    mc.dirty |= m;
}

static int MC_Alloc(void) {
    if (MC_FORCE_OFF) { mc.disabled = 1; return 0; }
    if (!mc.cur) {
        mc.cur = (MCEvent*)malloc(sizeof(MCEvent) * MC_MAX_EV);
        mc.ref = (MCEvent*)malloc(sizeof(MCEvent) * MC_MAX_EV);
        mc.cact = (uint32_t(*)[4])malloc(sizeof(uint32_t) * 4 * MC_MAX_EV);
        if (!mc.cur || !mc.ref || !mc.cact) {
            MC_Free();
            mc.disabled = 1;
            return 0;
        }
    }
    return 1;
}

static void MC_Capture(int P) {
    if (!s_cur_fb) return;
    if (!mc.snap) mc.snap = (MCEvent*)malloc(sizeof(MCEvent) * MC_MAX_EV);
    size_t bytes = (size_t)s_cur_fb->stride * s_cur_fb->height;
    if (!mc.snap_fb) mc.snap_fb = (uint8_t*)memalign(64, bytes);
    if (!mc.snap || !mc.snap_fb) {
        MC_Free();
        mc.disabled = 1;
        INFOF("[MC] out of memory, frame cache disabled");
        return;
    }
    FlushAllBatches();
    rspq_wait();
    data_cache_hit_invalidate(s_cur_fb->buffer, bytes);
    memcpy(mc.snap_fb, s_cur_fb->buffer, bytes);
    data_cache_hit_writeback(mc.snap_fb, bytes);
    mc.snap_surf = surface_make(mc.snap_fb, FMT_RGBA16, s_cur_fb->width, s_cur_fb->height, s_cur_fb->stride);
    memcpy(mc.snap, mc.cur, (size_t)P * sizeof(MCEvent));
    mc.snap_n = P;
    mc.snap_cum = mc.cur[P - 1].cum;
    mc.snap_st0 = mc.st0_cur;
    MC_GetState(&mc.snap_post);
    mc.snap_fbw = (int)s_cur_fb->width;
    mc.snap_valid = 1;
    mc.arm_P = 0;
    mc.captures++;
    s_last_sprt_mode = -1;
    s_last_surf = NULL;
}

static void MC_Complete(void) {
    EnsureRdpAttached();
    if (!s_cur_fb || (int)s_cur_fb->width != mc.snap_fbw) {
        MC_Diverge();
        return;
    }
    FlushAllBatches();
    rdpq_set_scissor(0, 0, s_cur_fb->width, s_cur_fb->height);
    rdpq_set_mode_copy(false);
    rdpq_tex_blit(&mc.snap_surf, 0, 0, NULL);
    {
        // Re-apply this frame's own setter args (draw area/offset differ between the two draw buffers),
        // then take the texture page / window left behind by the skipped prims from the snapshot.
        for (int j = 0; j < mc.snap_n; j++) {
            if (mc.snap[j].type >= 2) MC_ExecSetter(mc.snap[j].type, mc.cact[j]);
        }
        s_cur_tpage = mc.snap_post.tpage;
        s_twin_and_x = mc.snap_post.tw[0]; s_twin_and_y = mc.snap_post.tw[1];
        s_twin_or_x = mc.snap_post.tw[2]; s_twin_or_y = mc.snap_post.tw[3];
    }
    ApplyPs1Scissor();
    s_last_sprt_mode = -1;
    s_last_sprt_col = SPRT_COL_UNKNOWN;
    s_last_surf = NULL;
    mc.matching = 0;
    mc.hits++;
    mc.ev_idx = mc.snap_n;
}

// First event of a frame while a snapshot is valid: make sure the frame setup still matches
static int MC_BeginMatch(void) {
    int want = (s_disp_w > 320 && s_disp_w <= 400) ? 376 : 328;
    MCState now;
    MC_GetState(&now);
    mc.st0_cur = now;
    if (s_movie_vid || want != mc.snap_fbw || !MC_StateEq(&now, &mc.snap_st0)) {
        mc.matching = 0;
        mc.snap_valid = 0;
        return 0;
    }
    return 1;
}

static void MC_Record(int type, const uint32_t* canon, int len, const uint32_t* act, int consumed, uint32_t used) {
    if (mc.snap_valid || mc.rec_closed) return;
    if (used & mc.dirty) { mc.rec_closed = 1; return; }
    if (len <= 0 || len > 12 || consumed < 0 || consumed > 12 || mc.cur_n >= MC_MAX_EV) {
        mc.rec_closed = 1;
        return;
    }
    MCEvent* e = &mc.cur[mc.cur_n];
    e->type = (uint8_t)type;
    e->len = (uint8_t)len;
    e->pad = 0;
    e->consumed = consumed;
    mc.cum |= used;
    e->cum = mc.cum;
    memcpy(e->w, canon, (size_t)len * 4);
    memset(e->act, 0, sizeof(e->act));
    if (act) memcpy(e->act, act, sizeof(e->act));
    if (mc.lcp == mc.cur_n && mc.cur_n < mc.ref_n) {
        const MCEvent* q = &mc.ref[mc.cur_n];
        if (q->type == e->type && q->len == e->len && q->consumed == e->consumed &&
            memcmp(q->w, e->w, (size_t)len * 4) == 0 &&
            (mc.cur_n > 0 || MC_StateEq(&mc.st0_ref, &mc.st0_cur))) {
            mc.lcp++;
        }
    }
    mc.cur_n++;
    mc.ev_idx = mc.cur_n;
}

// Run (or skip) one draw event. type 0: prim words; type 1: full-screen clear
static int MC_Run(int type, const uint32_t* w, int len, u_long* words, int max_len, RECT* rect, u_char r, u_char g, u_char b) {
    int consumed;
    if (mc.field_skip > 0 && !mc.snap_valid && !mc.matching) goto plain;
    if (mc.cap_pending) { mc.cap_pending = 0; MC_Capture(mc.cap_P); }
    if (!mc.cur && !MC_Alloc()) goto plain;
    if (mc.matching) {
        if (mc.m == 0 && !MC_BeginMatch()) goto plain_record;
        const MCEvent* s = &mc.snap[mc.m];
        int same = 0;
        if (s->type == type) {
            if (type == 0) same = s->consumed <= max_len && memcmp(w, s->w, (size_t)s->consumed * 4) == 0;
            else same = s->len == len && memcmp(w, s->w, (size_t)len * 4) == 0;
        }
        if (same) {
            if (type == 1) {
                mc.cact[mc.m][0] = (uint32_t)rect->x; mc.cact[mc.m][1] = (uint32_t)rect->y;
                mc.cact[mc.m][2] = (uint32_t)rect->w; mc.cact[mc.m][3] = (uint32_t)rect->h;
            }
            mc.m++;
            consumed = s->consumed;
            if (mc.m == mc.snap_n) MC_Complete();
            return consumed;
        }
        MC_Diverge();
    }
plain_record:;
    if (mc.ev_idx == 0 && !mc.snap_valid) MC_GetState(&mc.st0_cur);
    if (type == 0) {
        s_mc_used_ev = 0;
        consumed = Draw_PushPrim_Impl(words, max_len);
        MC_Record(0, w, consumed, NULL, consumed, s_mc_used_ev);
    } else {
        uint32_t act[4] = {(uint32_t)rect->x, (uint32_t)rect->y, (uint32_t)rect->w, (uint32_t)rect->h};
        Draw_ClearImage_Impl(rect, r, g, b);
        consumed = 0;
        MC_Record(1, w, len, act, 0, 0);
    }
    if (mc.arm_P && mc.cur_n == mc.arm_P && mc.lcp == mc.arm_P && !mc.snap_valid) MC_Capture(mc.arm_P);
    return consumed;
plain:
    if (type == 0) return Draw_PushPrim_Impl(words, max_len);
    Draw_ClearImage_Impl(rect, r, g, b);
    return 0;
}

// Setter commands: returns 1 when the event was matched against the cached prefix and must NOT execute
static int MC_SetEvt(int kind, const uint32_t* canon, const uint32_t* act, int n) {
    if (mc.disabled || mc.replaying) return 0;
    if (mc.field_skip > 0 && !mc.snap_valid && !mc.matching) return 0;
    if (mc.cap_pending) { mc.cap_pending = 0; MC_Capture(mc.cap_P); }
    if (!mc.cur && !MC_Alloc()) return 0;
    if (mc.matching) {
        if (mc.m == 0 && !MC_BeginMatch()) goto record;
        const MCEvent* s = &mc.snap[mc.m];
        if (s->type == kind && s->len == n && memcmp(canon, s->w, (size_t)n * 4) == 0) {
            memset(mc.cact[mc.m], 0, sizeof(mc.cact[mc.m]));
            memcpy(mc.cact[mc.m], act, (size_t)n * 4);
            mc.m++;
            if (mc.m == mc.snap_n) MC_Complete();
            return 1;
        }
        MC_Diverge();
    }
record:
    if (mc.ev_idx == 0 && !mc.snap_valid) MC_GetState(&mc.st0_cur);
    if (mc.snap_valid || mc.rec_closed) return 0;
    {
        uint32_t a4[4] = {0, 0, 0, 0};
        memcpy(a4, act, (size_t)n * 4);
        MC_Record(kind, canon, n, a4, 0, 0);
        if (mc.arm_P && mc.cur_n == mc.arm_P && mc.lcp == mc.arm_P) { mc.cap_pending = 1; mc.cap_P = mc.arm_P; }
    }
    return 0;
}

static void MC_FrameEnd(void) {
    if (mc.disabled || mc.replaying) return;
    if (mc.field_skip > 0) mc.field_skip--;
    if (mc.cap_pending) { mc.cap_pending = 0; MC_Capture(mc.cap_P); }
    if (mc.matching && mc.m > 0 && mc.m < mc.snap_n) MC_Diverge();
    // presents without any drawing (game runs below the display rate) must not disturb the cached frames
    if (mc.cur_n == 0 && mc.m == 0 && mc.ev_idx == 0) { mc.rec_closed = 0; mc.cum = 0; mc.dirty = 0; return; }
    if (!mc.snap_valid && mc.cur) {
        int P = mc.lcp;
        int has_clear = 0;
        for (int i = 0; i < P && i < 8; i++) if (mc.cur[i].type == 1) has_clear = 1;
        if (mc.cooldown > 0) mc.cooldown--;
        if (!mc.rec_closed && mc.cur_n > 0 && P >= MC_MIN_P && has_clear && mc.cooldown == 0 && P <= mc.cur_n) {
            if (P == mc.last_P) mc.stable++; else { mc.last_P = P; mc.stable = 1; }
            mc.arm_P = (mc.stable >= 2) ? P : 0;
        } else if (P < MC_MIN_P || mc.cur_n == 0) {
            mc.arm_P = 0;
            mc.stable = 0;
            mc.last_P = 0;
        }
        MCEvent* t = mc.ref; mc.ref = mc.cur; mc.cur = t;
        mc.ref_n = mc.cur_n;
        mc.st0_ref = mc.st0_cur;
    } else if (mc.snap_valid) {
        mc.ref_n = 0;
    }
    mc.cur_n = 0;
    mc.ev_idx = 0;
    mc.lcp = 0;
    mc.rec_closed = 0;
    mc.cum = 0;
    mc.dirty = 0;
    mc.m = 0;
    mc.matching = mc.snap_valid;
}

void Draw_ClearImage(RECT* rect, u_char r, u_char g, u_char b) {
    if (!rect || rect->w <= 0 || rect->h <= 0) return;
    int fast = s_display_enabled && rect->x == 0 && rect->w >= 256 && rect->y >= 0 && rect->y + rect->h <= 480 &&
               rect->y >= ActiveBufferBaseY() && rect->y < ActiveBufferBaseY() + 248;
    if (mc.disabled || mc.replaying) {
        Draw_ClearImage_Impl(rect, r, g, b);
        return;
    }
    // while matching, live draw state is stale (setters were skipped): trust the event comparison instead
    if (!fast && !mc.matching) {
        MC_VramWrite(rect->x, rect->y, rect->w, rect->h, 20);
        Draw_ClearImage_Impl(rect, r, g, b);
        return;
    }
    uint32_t w[3] = {((uint32_t)(uint16_t)rect->x << 16) | (uint16_t)MC_CanonY((uint32_t)(uint16_t)rect->y),
                     ((uint32_t)(uint16_t)rect->w << 16) | (uint16_t)rect->h,
                     ((uint32_t)r << 16) | ((uint32_t)g << 8) | b};
    MC_Run(1, w, 3, NULL, 0, rect, r, g, b);
}

int Draw_PushPrim(u_long* words, int max_len) {
    s_prof_prims++;
    if (mc.disabled || mc.replaying || max_len <= 0 ||
        (mc.field_skip > 0 && !mc.snap_valid && !mc.matching)) {
        return Draw_PushPrim_Impl(words, max_len);
    }
    uint32_t code = (uint32_t)(words[0] & 0xFF);
    if (code == 0x01 || code == 0x02 || (code >= 0x80 && code <= 0xDF) || code >= 0xF0) {
        MC_Break(21);
        return Draw_PushPrim_Impl(words, max_len);
    }
    return MC_Run(0, (const uint32_t*)words, 0, words, max_len, NULL, 0, 0, 0);
}

#ifdef FF7_PROFILE
void N64_ProfFrame(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
#endif

static void PresentFrame(void) {
    EnsureDisplay();
    MC_FrameEnd();
    if (!s_display_enabled) {
        s_prev_presented_fb = NULL;
        s_prev_presented_disp_y = -1;
        if (s_cur_fb) {
            FlushAllBatches();
            rdpq_detach_show();
            s_cur_fb = NULL;
        }
        if (!s_has_displayed) {
            N64_BootBar(0, 0);
        } else {
            surface_t* fb = display_get();
            if (fb) {
                rdpq_attach(fb, NULL);
                rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
                rdpq_fill_rectangle(0, 0, fb->width, fb->height);
                rdpq_detach_show();
            }
        }
        return;
    }
    if (s_cur_fb) {
        FlushAllBatches();
        s_prev_presented_fb = s_cur_fb;
        s_prev_presented_disp_y = s_disp_y;
#ifdef FF7_RSP_MODELS
        RspModelFrameEnd();
#endif
        rdpq_detach_show();
        s_cur_fb = NULL;
#ifdef FF7_PROFILE
        N64_ProfFrame(s_prof_wait_us, s_prof_prim_us, s_prof_decode_us, s_prof_prims, s_prof_misses);
#endif
        s_prof_prim_us = 0;
        s_prof_decode_us = 0;
        s_prof_wait_us = 0;
        s_prof_misses = 0;
        s_prof_waits = 0;
        s_prof_prims = 0;
    }
}

// ---- Exact Multi-VBlank Wall-Clock Pacing (VSync(2) 30 FPS Field / VSync(4) 15 FPS Battle) ----
static uint32_t s_vsync_prev_end_us = 0;
static uint32_t s_vsync_cur_anchor_us = 0;
static uint32_t s_last_field_tick_us = 33333u;
static uint32_t s_last_menu_frame_us = 16667u;
static uint32_t s_prev_menu_vsync_us = 0;
static int s_vsync_cur_total = 1;
static int s_vsync_cur_step = 1;

int N64_GetFieldDialogStepScale(void) {
    if (s_last_field_tick_us <= 46000u) return 1;
    if (s_last_field_tick_us <= 80000u) return 2;
    if (s_last_field_tick_us <= 115000u) return 3;
    return 4;
}

int N64_GetMenuAnimStepScale(void) {
    if (s_last_menu_frame_us <= 23000u) return 1;
    if (s_last_menu_frame_us <= 40000u) return 2;
    if (s_last_menu_frame_us <= 58000u) return 3;
    return 4;
}

void N64_VSyncBegin(int total_steps) {
    EnsureDisplay();
    if (total_steps >= 4) {
        // Battle calls VSync(4) right after finishing ~34 ms of 3D OT construction while displaying the PREVIOUS frame,
        // then draws the new 3D frame inside VSync's Step 1 callback!
        // Skip wasted MC frame-cache recording and anchor VSync(4)'s 66.7ms budget so we don't double-sleep after
        // the 34ms CPU build + 35ms GPU draw!
        if (mc.snap_valid || mc.matching) {
            MC_Break(19);
        }
        mc.field_skip = total_steps + 2;
    }
    uint32_t now = (uint32_t)TICKS_TO_US(timer_ticks());
    if (s_vsync_prev_end_us == 0 || (now - s_vsync_prev_end_us) > 500000u) {
        s_vsync_cur_anchor_us = now;
        if (total_steps == 2) s_last_field_tick_us = 33333u;
    } else if (total_steps >= 4) {
        // Battle's 66.67ms (15 FPS) tick budget starts when the previous VSync(4) ended (including CPU OT build)!
        // In VSync(4), step 1 runs BEFORE the callback draws the new frame, and steps 2..4 run AFTER the callback;
        // shifting the anchor by -16667us makes step 4 target exactly (s_vsync_prev_end_us + 66668us) = true 15.0 FPS!
        s_vsync_cur_anchor_us = s_vsync_prev_end_us - 16667u;
    } else {
        s_vsync_cur_anchor_us = s_vsync_prev_end_us;
    }
    s_vsync_cur_total = total_steps > 0 ? total_steps : 1;
    s_vsync_cur_step = 1;
}

void N64_VSyncStepBegin(int step_index) {
    s_vsync_cur_step = step_index > 0 ? step_index : 1;
}

void N64_VSyncEnd(void) {
    uint32_t now = (uint32_t)TICKS_TO_US(timer_ticks());
    if (s_vsync_cur_total == 2 && s_vsync_cur_anchor_us != 0) {
        uint32_t dt = now - s_vsync_cur_anchor_us;
        if (dt >= 25000u && dt <= 300000u) {
            s_last_field_tick_us = (s_last_field_tick_us + dt) >> 1;
        }
    }
    s_vsync_prev_end_us = now;
}

void N64_VSyncResetAnchor(void) {
    uint32_t now = (uint32_t)TICKS_TO_US(timer_ticks());
    s_vsync_prev_end_us = now;
    s_vsync_cur_anchor_us = now;
    s_last_vsync_us = now;
}

// ---- Pepasoft-Style RSP H.264 + YUV + WAV64 Cutscene Driver ----
extern void* __real_malloc_uncached(size_t size);
extern void __real_free_uncached(void* ptr);
extern uint8_t g_WmSetModelPackets[];
extern uint32_t NativeFieldModelSpillUsed(void); // src/pc/stubs_field.c

#define N64_MOVIE_NUM_REGIONS 5

typedef struct {
    uintptr_t base;
    uint32_t cap;
    uint32_t used;
    int enabled;
} N64MovieUncachedRegion;

static N64MovieUncachedRegion s_movie_regions[N64_MOVIE_NUM_REGIONS];

static void N64_MovieArenaBegin(int mode, void* movie_buf) {
    MC_Break(18);
    MC_Free();
    uintptr_t mb = (uintptr_t)movie_buf;
    s_movie_regions[0] = (N64MovieUncachedRegion){0};
    s_movie_regions[1] = (N64MovieUncachedRegion){0};
    if (mb == 0x801A0000u) {
        // ending.c uses 0x801F0000..0x80200000 for prims
        s_movie_regions[1] = (N64MovieUncachedRegion){ .base = 0x801A0000u, .cap = 0x50000u, .used = 0, .enabled = 1 };
    } else if (mode == 0 && mb >= 0x80128000u && mb < 0x801B0000u) {
        // Full-screen movie: no Kawai 3D character rendering runs during playback,
        // so mb..0x80200000 is one contiguous region (fits 4+ DPB frames on MD1STIN).
        uintptr_t r0_base = (mb + 63u) & ~63u;
        s_movie_regions[0] = (N64MovieUncachedRegion){
            .base = r0_base,
            .cap = (uint32_t)(0x80200000u - r0_base),
            .used = 0,
            .enabled = 1,
        };
    } else {
        if (mb >= 0x80128000u && mb < 0x801AF800u) {
            uintptr_t r0_base = (mb + 63u) & ~63u;
            if (r0_base < 0x801AF800u) {
                s_movie_regions[0] = (N64MovieUncachedRegion){
                    .base = r0_base,
                    .cap = (uint32_t)(0x801AF800u - r0_base),
                    .used = 0,
                    .enabled = 1,
                };
            }
        }
        s_movie_regions[1] = (N64MovieUncachedRegion){ .base = 0x801B0000u, .cap = 0x50000u, .used = 0, .enabled = 1 };
    }
    s_movie_regions[2] = (N64MovieUncachedRegion){ .base = 0x8000C800u, .cap = MOVIE_ARENA_BG_CAP, .used = 0, .enabled = (mode == 0) };
    // g_WmSetModelPackets (181.7 KB) belongs to Battle & World Map; Field and Ending do not use it,
    uintptr_t wm_base = ((uintptr_t)g_WmSetModelPackets + 63u) & ~63u;
    // but for the packets of a field with many models (stubs_field.c)
    const uint32_t spill = (NativeFieldModelSpillUsed() + 63u) & ~63u;
    s_movie_regions[3] = (N64MovieUncachedRegion){
        .base = wm_base + spill, .cap = spill < 176u * 1024u ? 176u * 1024u - spill : 0, .used = 0, .enabled = 1
    };
    // 0x800A0000..0x80114000 (464 KB = 4 DPB frames) is PS1 overlay RAM unused by native Field C code
    // (Ending uses 0x800D0000+, leaving 0x800A0000..0x800D0000 = 192 KB free there too).
    s_movie_regions[4] = (N64MovieUncachedRegion){
        .base = 0x800A0000u,
        .cap = (mb == 0x801A0000u) ? 0x30000u : 0x74000u,
        .used = 0,
        .enabled = 1,
    };
    s_movie_arena_use_bg = (mode == 0);
    s_movie_arena_active = 1;
    if (s_movie_arena_use_bg) {
        FlushAllBatches();
        rspq_wait();
        if (s_tex_pool_used < MOVIE_ARENA_BG_CAP) {
            s_tex_pool_used = MOVIE_ARENA_BG_CAP;
        }
        s_vram_gen++;
        s_pool_epoch++;
        s_pool_in_bg = 0;
        s_bg_valid = 0;
        s_bg_dirty_ver++;
        s_swirl_tex_ready = 0;
    }
}

static void N64_MovieArenaEnd(void) {
    if (!s_movie_arena_active) {
        return;
    }
    for (int r = 0; r < N64_MOVIE_NUM_REGIONS; r++) {
        if (s_movie_regions[r].enabled && s_movie_regions[r].used > 0) {
            data_cache_hit_invalidate((void*)s_movie_regions[r].base, s_movie_regions[r].used);
            s_movie_regions[r].used = 0;
        }
    }
    s_movie_arena_active = 0;
    s_movie_arena_use_bg = 0;
}

void* __wrap_malloc_uncached(size_t size) {
    if (s_movie_arena_active && size >= 32768u) {
        uint32_t aligned_sz = (uint32_t)((size + 63u) & ~63u);
        for (int r = 0; r < N64_MOVIE_NUM_REGIONS; r++) {
            if (r == 3) continue; // region 3 is reserved for cached movie mallocs
            N64MovieUncachedRegion* reg = &s_movie_regions[r];
            if (reg->enabled && reg->used + aligned_sz <= reg->cap) {
                void* cached_p = (void*)(reg->base + reg->used);
                reg->used += aligned_sz;
                data_cache_hit_writeback_invalidate(cached_p, aligned_sz);
                return UncachedAddr(cached_p);
            }
        }
    }
    return __real_malloc_uncached(size);
}

// Large cached allocations made while a movie is open (h264_t + bitstream buffer,
// macroblock storage) come from region 3 (g_WmSetModelPackets, unused by Field),
// so they never exhaust the small newlib heap.
extern void* __real_malloc(size_t size);
extern void __real_free(void* ptr);

void* __wrap_malloc(size_t size) {
    if (s_movie_arena_active && size >= 128u) {
        N64MovieUncachedRegion* reg = &s_movie_regions[3];
        uint32_t aligned_sz = (uint32_t)((size + 63u) & ~63u);
        if (reg->enabled && reg->used + aligned_sz <= reg->cap) {
            void* p = (void*)(reg->base + reg->used);
            reg->used += aligned_sz;
            return p;
        }
    }
    // While a movie is open, pad what goes to the newlib heap. gopher64's MI repeat mode writes up to
    // 7 bytes past a sys_hw_memset whose length is not a multiple of 8, and the h264 decoder clears
    // a 68-byte heap block that way: it zeroed the size of the heap's top chunk.
    return __real_malloc(s_movie_arena_active ? size + 8 : size);
}

// wav64_open and the mixer's playback buffer are allocated with memalign, which
// would otherwise land on the nearly full newlib heap. Only the movie soundtrack
// is redirected to region 3, or to region 4 when that one is full (h264 leaves
// too little of it for the mixer buffer): N64_MovieStop releases both before the
// arena ends.
static int s_movie_wav_opening = 0;
static int s_movie_mixer_buf = 0;
extern void* __real_memalign(size_t align, size_t size);

void* __wrap_memalign(size_t align, size_t size) {
    if (s_movie_wav_opening && s_movie_arena_active && align <= 64u) {
        uint32_t aligned_sz = (uint32_t)((size + 63u) & ~63u);
        for (int r = 3; r <= 4; r++) {
            N64MovieUncachedRegion* reg = &s_movie_regions[r];
            if (reg->enabled && reg->used + aligned_sz <= reg->cap) {
                void* p = (void*)(reg->base + reg->used);
                reg->used += aligned_sz;
                return p;
            }
        }
    }
    return __real_memalign(align, size);
}

void __wrap_free(void* ptr) {
    if (!ptr) {
        return;
    }
    uintptr_t a = (uintptr_t)ptr;
    for (int r = 3; r <= 4; r++) {
        const N64MovieUncachedRegion* reg = &s_movie_regions[r];
        if (reg->base != 0 && a >= reg->base && a < reg->base + reg->cap) {
            return;
        }
    }
    __real_free(ptr);
}

void __wrap_free_uncached(void* ptr) {
    if (!ptr) {
        return;
    }
    uintptr_t cached_addr = ((uintptr_t)ptr & 0x1FFFFFFFu) | 0x80000000u;
    for (int r = 0; r < N64_MOVIE_NUM_REGIONS; r++) {
        const N64MovieUncachedRegion* reg = &s_movie_regions[r];
        if (reg->base != 0 && cached_addr >= reg->base && cached_addr < reg->base + reg->cap) {
            return;
        }
    }
    __real_free_uncached(ptr);
}

static video_info_t s_movie_info;
static yuv_blitter_t s_movie_blitter;
static int s_movie_blitter_valid = 0;
static int s_movie_blitter_w = 0;
static int s_movie_blitter_h = 0;
static wav64_t s_movie_wav;
static int s_movie_has_wav = 0;
static int s_movie_wav_playing = 0;
static int s_movie_cam_fd = -1;
static int s_movie_cam_frames = 0;
static int s_movie_id = -1;
static int s_movie_mode = 0;
static int s_movie_cur_frame = 0;
static int s_movie_base = 0; // frames of the movie that were skipped (tail clip playback)
static int s_movie_total_frames = 0;
static int s_movie_playing = 0;
static uint64_t s_movie_start_us = 0;

extern void N64_SetMovieCdVolScale(int vol_l, int vol_r);
extern unsigned N64_AudioQueuedUs(void);

int N64_MovieIsPlaying(void) {
    return s_movie_playing && s_movie_vid != NULL;
}

int N64_MovieCurFrame(void) {
    return s_movie_cur_frame;
}

int N64_MovieTotalFrames(void) {
    return s_movie_total_frames;
}

void N64_MovieLoadCameraFrame(int idx0, void* cam_dst) {
    if (s_movie_cam_fd < 0 || !cam_dst || s_movie_cam_frames <= 0) {
        return;
    }
    idx0 -= s_movie_base;
    if (idx0 < 0) idx0 = 0;
    if (idx0 >= s_movie_cam_frames) idx0 = s_movie_cam_frames - 1;
    N64_DataSeek(s_movie_cam_fd, idx0 * 40);
    N64_DataRead(cam_dst, 40, s_movie_cam_fd);
}

void N64_MovieCloseCam(void) {
    if (s_movie_cam_fd >= 0) {
        N64_DataClose(s_movie_cam_fd);
        s_movie_cam_fd = -1;
    }
    s_movie_cam_frames = 0;
}

static void N64_BlitCurrentMovieFrame(void) {
    MC_Break(17);
    if (!s_movie_vid || !s_display_enabled) {
        return;
    }
    FlushAllBatches();
    EnsureRdpAttached();
    if (!s_cur_fb) {
        return;
    }
    if (!s_movie_blitter_valid || s_movie_blitter_w != (int)s_cur_fb->width ||
        s_movie_blitter_h != (int)s_cur_fb->height) {
        if (s_movie_blitter_valid) {
            rspq_wait();
            yuv_blitter_free(&s_movie_blitter);
        }
        s_movie_blitter_w = (int)s_cur_fb->width;
        s_movie_blitter_h = (int)s_cur_fb->height;
        s_movie_blitter = yuv_blitter_new_fmv(
            s_movie_info.width, s_movie_info.height,
            s_movie_blitter_w, s_movie_blitter_h,
            &(yuv_fmv_parms_t){
                .cs = &s_movie_info.colorspace,
                .halign = YUV_ALIGN_CENTER,
                .valign = YUV_ALIGN_CENTER,
                .zoom = YUV_ZOOM_NONE,
                .bkg_color = RGBA32(0, 0, 0, 255),
                .enable_dithering = false,
            });
        s_movie_blitter_valid = 1;
    }
    yuv_frame_t yf = video_get_frame(s_movie_vid);
    rdpq_set_scissor(0, 0, s_cur_fb->width, s_cur_fb->height);
    yuv_blitter_run(&s_movie_blitter, &yf);
    s_last_sprt_mode = -1;
    s_last_sprt_col = SPRT_COL_UNKNOWN;
    s_last_surf = NULL;
    ApplyPs1Scissor();
}

// Changing a channel's limits is how the mixer frees its buffer; the second
// call restores the normal limits.
static void N64_MovieReleaseMixerBuf(void) {
    if (s_movie_mixer_buf) {
        mixer_ch_set_limits(0, 16, 32000, 1 << 20);
        mixer_ch_set_limits(0, 16, 32000, 0);
        s_movie_mixer_buf = 0;
    }
}

void N64_MovieStop(int keep_cam) {
    if (s_movie_blitter_valid || s_movie_vid || s_movie_has_wav) {
        FlushAllBatches();
        rspq_wait();
    }
    if (s_movie_wav_playing) {
        mixer_ch_stop(0);
        s_movie_wav_playing = 0;
    }
    if (s_movie_has_wav) {
        wav64_close(&s_movie_wav);
        s_movie_has_wav = 0;
    }
    N64_MovieReleaseMixerBuf();
    if (s_movie_blitter_valid) {
        yuv_blitter_free(&s_movie_blitter);
        s_movie_blitter_valid = 0;
    }
    if (s_movie_vid) {
        video_close(s_movie_vid);
        s_movie_vid = NULL;
    }
    N64_MovieArenaEnd();
    if (!keep_cam) {
        N64_MovieCloseCam();
    }
    s_movie_playing = 0;
}

int N64_MovieOpen(int movie_id, int total_frames, int mode, int vol_l, int vol_r, void* cam_dst, void* movie_buf) {
    EnsureDisplay();
    N64_MovieStop(0);
    if (mode == 0) {
        s_disp_w = 320;
    }
    SyncDisplayResolution();

    char dfs_vid[32], dfs_wav[32], rom_wav[36], dfs_cam[32];
    // MPEG-1 if the data has it: it decodes in less than half the time of H.264,
    // which the long movies need to keep 15 fps.
    snprintf(dfs_vid, sizeof(dfs_vid), "/movie/m%03d.m1v", movie_id);
    int tfd = N64_DataOpen(dfs_vid);
    if (tfd < 0) {
        snprintf(dfs_vid, sizeof(dfs_vid), "/movie/m%03d.h264", movie_id);
        tfd = N64_DataOpen(dfs_vid);
    }
    if (tfd < 0) {
        INFOF("[N64-MOVIE] m%03d not in DFS, skipping", movie_id);
        return 0;
    }
    N64_DataClose(tfd);

    N64_InvalidateFieldBgCache();
    FlushAllBatches();
    rspq_wait();
    N64_MovieArenaBegin(mode, movie_buf);

    s_movie_vid = video_open(N64_DataPath(dfs_vid), &(video_parms_t){ .buffered_pics = 0 });
    if (!s_movie_vid) {
        N64_MovieArenaEnd();
        WARNF("[N64-MOVIE] video_open failed for %s", dfs_vid);
        return 0;
    }
    s_movie_info = video_get_info(s_movie_vid);
    if (!video_next_frame(s_movie_vid)) {
        video_close(s_movie_vid);
        s_movie_vid = NULL;
        N64_MovieArenaEnd();
        return 0;
    }

    snprintf(dfs_cam, sizeof(dfs_cam), "/movie/m%03d.cam", movie_id);
    s_movie_cam_fd = N64_DataOpen(dfs_cam);
    if (s_movie_cam_fd >= 0) {
        s_movie_cam_frames = N64_DataSize(s_movie_cam_fd) / 40;
        N64_MovieLoadCameraFrame(0, cam_dst);
    }

    N64_SetMovieCdVolScale(vol_l, vol_r);
    snprintf(dfs_wav, sizeof(dfs_wav), "/movie/m%03d.wav64", movie_id);
    int wfd = N64_DataOpen(dfs_wav);
    if (wfd >= 0) {
        N64_DataClose(wfd);
        Psyz_AudioInit();
        snprintf(rom_wav, sizeof(rom_wav), "/movie/m%03d.wav64", movie_id);
        s_movie_wav_opening = 1;
        wav64_open(&s_movie_wav, N64_DataPath(rom_wav));
        s_movie_wav_opening = 0;
        wav64_set_loop(&s_movie_wav, mode == 2);
        s_movie_has_wav = 1;
    }

    s_movie_id = movie_id;
    s_movie_mode = mode;
    s_movie_total_frames = (total_frames > 0) ? total_frames : (s_movie_cam_frames > 0 ? s_movie_cam_frames : 1);
    s_movie_cur_frame = 0;
    s_movie_base = 0;
    s_movie_playing = 0;
    INFOF("[N64-MOVIE] opened m%03d (%dx%d, frames=%d, cam=%d, wav=%d)",
          movie_id, s_movie_info.width, s_movie_info.height,
          s_movie_total_frames, s_movie_cam_frames, s_movie_has_wav);
    return 1;
}

int N64_MovieStartPlay(void* cam_dst) {
    if (!s_movie_vid) {
        return 0;
    }
    s_movie_cur_frame = 1;
    s_movie_playing = 1;
    s_movie_start_us = (uint64_t)TICKS_TO_US(timer_ticks());
    N64_MovieLoadCameraFrame(0, cam_dst);
    if (s_movie_has_wav) {
        Psyz_AudioInit();
        s_movie_wav_opening = 1;
        wav64_play(&s_movie_wav, 0);
        s_movie_wav_opening = 0;
        s_movie_mixer_buf = 1;
        s_movie_wav_playing = 1;
        N64_AudioPump();
    }
    N64_VSyncResetAnchor();
    INFOF("[N64-MOVIE] start play m%03d", s_movie_id);
    return 1;
}

// Movies that ship a short "tail" clip (m%03dt.*) starting at their last keyframe near the end.
int N64_MovieTailStart(void) {
    if (!s_movie_vid || s_movie_base != 0 || s_movie_id != 53 || N64_CdDisc() != 1) return 0;
    return 1584;
}

int N64_MovieSwitchToTail(void) {
    char path[40];
    int tail = N64_MovieTailStart();
    if (!tail) return 0;
    snprintf(path, sizeof(path), "/movie/m%03dt.h264", s_movie_id);
    int tfd = N64_DataOpen(path);
    if (tfd < 0) return 0;
    N64_DataClose(tfd);
    FlushAllBatches();
    rspq_wait();
    if (s_movie_wav_playing) {
        mixer_ch_stop(0);
        s_movie_wav_playing = 0;
    }
    if (s_movie_has_wav) {
        wav64_close(&s_movie_wav);
        s_movie_has_wav = 0;
    }
    N64_MovieReleaseMixerBuf(); // before its region is reused below
    video_close(s_movie_vid);
    s_movie_vid = NULL;
    for (int r = 0; r < N64_MOVIE_NUM_REGIONS; r++) {
        if (s_movie_regions[r].enabled && s_movie_regions[r].used > 0) {
            data_cache_hit_invalidate((void*)s_movie_regions[r].base, s_movie_regions[r].used);
            s_movie_regions[r].used = 0;
        }
    }
    N64_MovieCloseCam();
    snprintf(path, sizeof(path), "/movie/m%03dt.h264", s_movie_id);
    s_movie_vid = video_open(N64_DataPath(path), &(video_parms_t){ .buffered_pics = 0 });
    if (!s_movie_vid || !video_next_frame(s_movie_vid)) {
        WARNF("[N64-MOVIE] tail clip failed");
        if (s_movie_vid) { video_close(s_movie_vid); s_movie_vid = NULL; }
        return 0;
    }
    snprintf(path, sizeof(path), "/movie/m%03dt.cam", s_movie_id);
    s_movie_cam_fd = N64_DataOpen(path);
    s_movie_cam_frames = s_movie_cam_fd >= 0 ? N64_DataSize(s_movie_cam_fd) / 40 : 0;
    s_movie_base = tail;
    s_movie_cur_frame = tail + 1;
    s_movie_start_us = (uint64_t)TICKS_TO_US(timer_ticks());
    INFOF("[N64-MOVIE] playing tail of m%03d from frame %d", s_movie_id, tail);
    return 1;
}

int N64_MovieStepAndBlit(void* cam_dst, u32* out_frame_count) {
    if (!s_movie_vid || !s_movie_playing) {
        return 0;
    }
    uint64_t now_us = (uint64_t)TICKS_TO_US(timer_ticks());
    uint64_t elapsed_us = (now_us >= s_movie_start_us) ? (now_us - s_movie_start_us) : 0ULL;
    if (s_movie_wav_playing && s_movie_mode != 2) {
        // Slave video to the audio clock so slow decoding drops frames instead of drifting.
        double apos = mixer_ch_get_pos(0);
        if (apos > 0.0) {
            elapsed_us = (uint64_t)(apos * 1000000.0 / 32000.0);
            // apos is where the mixer has got to; the speaker is behind it
            uint64_t ahead_us = N64_AudioQueuedUs();
            elapsed_us = (elapsed_us > ahead_us) ? elapsed_us - ahead_us : 0;
        }
    }
    int target_frame = s_movie_base + 1 + (int)((elapsed_us * 15ULL) / 1000000ULL);
    if (target_frame > s_movie_cur_frame + 8) {
        target_frame = s_movie_cur_frame + 8;
    }

    while (s_movie_cur_frame < target_frame) {
        if (s_movie_cur_frame >= s_movie_total_frames || !video_next_frame(s_movie_vid)) {
            if (s_movie_mode == 2) {
                video_rewind(s_movie_vid);
                if (!video_next_frame(s_movie_vid)) {
                    N64_BlitCurrentMovieFrame();
                    *out_frame_count = (u32)s_movie_total_frames;
                    return 0;
                }
                s_movie_cur_frame = 1;
                s_movie_start_us = now_us;
                break;
            }
            N64_BlitCurrentMovieFrame();
            N64_MovieLoadCameraFrame(s_movie_total_frames - 1, cam_dst);
            *out_frame_count = (u32)s_movie_total_frames;
            INFOF("[N64-MOVIE] finished m%03d (%d frames)", s_movie_id, s_movie_total_frames);
            return 0;
        }
        s_movie_cur_frame++;
        N64_AudioPump();
    }

    *out_frame_count = (u32)s_movie_cur_frame;
    N64_MovieLoadCameraFrame(s_movie_cur_frame - 1, cam_dst);
    N64_BlitCurrentMovieFrame();
    N64_AudioPump();
    return 1;
}

int N64_ShouldSkipSubVBlankDraw(void) {
    if (s_vsync_cur_total >= 4 && s_vsync_cur_step > 1) {
        uint32_t now = (uint32_t)TICKS_TO_US(timer_ticks());
        uint32_t deadline = s_vsync_cur_anchor_us + (uint32_t)s_vsync_cur_step * 16667u;
        if ((int32_t)(deadline - now) <= 2000) {
            return 1;
        }
    }
    return 0;
}

int Psyz_VideoVSync(int mode) {
    EnsureDisplay();
    if (mode < 0) {
        return s_vsync_count;
    }
    if (mode == 1) {
        uint32_t now = (uint32_t)TICKS_TO_US(timer_ticks());
        return (int)((now - s_last_vsync_us) * 262 / 16667);
    }
    PresentFrame();
    N64_AudioPump();
    s_vsync_count++;
    uint32_t now = (uint32_t)TICKS_TO_US(timer_ticks());
    if (s_vsync_cur_anchor_us != 0) {
        uint32_t target_us = s_vsync_cur_anchor_us + (uint32_t)s_vsync_cur_step * 16667u;
        int32_t rem = (int32_t)(target_us - now);
        if (rem > 0 && rem <= 100000) {
            uint32_t wt0 = now;
            while ((int32_t)(target_us - (uint32_t)TICKS_TO_US(timer_ticks())) > 0) {
                Psyz_KernelPoll();
                if ((int32_t)(target_us - (uint32_t)TICKS_TO_US(timer_ticks())) > 2000) {
                    N64_AudioPump();
                }
            }
            now = (uint32_t)TICKS_TO_US(timer_ticks());
            s_prof_wait_us += (now - wt0);
        }
    }
    if (mode == 0 && s_vsync_cur_total == 1) {
        if (s_prev_menu_vsync_us != 0) {
            uint32_t mdt = now - s_prev_menu_vsync_us;
            if (mdt >= 12000u && mdt <= 150000u) {
                s_last_menu_frame_us = (s_last_menu_frame_us + mdt) >> 1;
            }
        }
        s_prev_menu_vsync_us = now;
    }
    int hblanks = (int)((now - s_last_vsync_us) * 262 / 16667);
    s_last_vsync_us = now;
    return hblanks > 0 ? hblanks : 1;
}

int Psyz_VideoSetAspectMode(PsyzAspectMode mode) { s_aspect_mode = mode; return 0; }
PsyzAspectMode Psyz_VideoGetAspectMode(void) { return s_aspect_mode; }
int Psyz_VideoSetDitheringMode(PsyzDitherMode mode) { s_dither_mode = mode; return 0; }
PsyzDitherMode Psyz_VideoGetDitheringMode(void) { return s_dither_mode; }
PsyzSize Psyz_VideoGetDisplaySize(void) { return (PsyzSize){320, 240}; }
void Psyz_VideoSetDrawArea(PsyzRect rect) { (void)rect; }

int Psyz_VideoStats(PsyzVideoStats* stats) {
    if (!stats) return -1;
    memset(stats, 0, sizeof(*stats));
    return 0;
}
