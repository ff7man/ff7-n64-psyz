#ifndef PSYZ_GTE_INLINE_N64_DEFS_H
#define PSYZ_GTE_INLINE_N64_DEFS_H

#include <libgte.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PsyzGteRegs {
    SVECTOR v0;
    SVECTOR v1;
    SVECTOR v2;
    CVECTOR rgbc;
    unsigned short otz;
    short ir0;
    short ir1;
    short ir2;
    short ir3;
    short sx0;
    short sy0;
    short sx1;
    short sy1;
    short sx2;
    short sy2;
    short sxp;
    short syp;
    unsigned short sz0;
    unsigned short sz1;
    unsigned short sz2;
    unsigned short sz3;
    int mac0;
    int mac1;
    int mac2;
    int mac3;
    unsigned int rgb0;
    unsigned int rgb1;
    unsigned int rgb2;
    unsigned int res1;
    MATRIX m;
    MATRIX l1;
    MATRIX l2;
    int ofx;
    int ofy;
    unsigned short h;
    short dqa;
    int dqb;
    short zsf3;
    short zsf4;
    unsigned int flag;
} PsyzGteRegs;

extern PsyzGteRegs g_psyz_gte;
extern const unsigned char g_psyz_unr_table[257];

void Psyz_GteRtv1tr(void);
void Psyz_GteRtv2tr(void);
void Psyz_GteRtirtr(void);
void Psyz_GteRtirSf0(void);
void Psyz_GteRtv0bk(void);
void Psyz_GteRtv1bk(void);
void Psyz_GteRtv2bk(void);
void Psyz_GteRtirbk(void);
void Psyz_GteLl(void);
void Psyz_GteLlv0(void);
void Psyz_GteLlv1(void);
void Psyz_GteLlv2(void);
void Psyz_GteLlir(void);
void Psyz_GteLlv0tr(void);
void Psyz_GteLlv1tr(void);
void Psyz_GteLlv2tr(void);
void Psyz_GteLlirtr(void);
void Psyz_GteLlv0bk(void);
void Psyz_GteLlv1bk(void);
void Psyz_GteLlv2bk(void);
void Psyz_GteLlirbk(void);
void Psyz_GteLc(void);
void Psyz_GteLcv0(void);
void Psyz_GteLcv1(void);
void Psyz_GteLcv2(void);
void Psyz_GteLcv0tr(void);
void Psyz_GteLcv1tr(void);
void Psyz_GteLcv2tr(void);
void Psyz_GteLcirtr(void);
void Psyz_GteLcv0bk(void);
void Psyz_GteLcv1bk(void);
void Psyz_GteLcv2bk(void);
void Psyz_GteLcirbk(void);
void Psyz_GteDpcl(void);
void Psyz_GteDpct(void);
void Psyz_GteIntpl(void);
void Psyz_GteSqr12(void);
void Psyz_GteSqr0(void);
void Psyz_GteNcs(void);
void Psyz_GteNct(void);
void Psyz_GteNcds(void);
void Psyz_GteNcdt(void);
void Psyz_GteNcct(void);
void Psyz_GteCdp(void);
void Psyz_GteCc(void);
void Psyz_GteOp0(void);
void Psyz_GteGpf12(void);
void Psyz_GteGpf0(void);
void Psyz_GteGpl12(void);
void Psyz_GteGpl0(void);

#define N64_GTE_PACK_XY(x, y) \
    ((((unsigned int)(unsigned short)(x)) << 16) | ((unsigned int)(unsigned short)(y)))

static inline void n64_gte_unpack_xy(unsigned int v, short* x, short* y) {
    *x = (short)((v >> 16) & 0xFFFF);
    *y = (short)(v & 0xFFFF);
}

static inline int n64_gte_clamp(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void n64_gte_push_rgb(int m1, int m2, int m3, unsigned int* flag) {
    int r = m1 >> 4;
    int g = m2 >> 4;
    int b = m3 >> 4;
    unsigned int f = 0;
    if ((unsigned int)r > 0xFFu) { f |= (1u << 21); r = r < 0 ? 0 : 0xFF; }
    if ((unsigned int)g > 0xFFu) { f |= (1u << 20); g = g < 0 ? 0 : 0xFF; }
    if ((unsigned int)b > 0xFFu) { f |= (1u << 19); b = b < 0 ? 0 : 0xFF; }
    *flag |= f;
    g_psyz_gte.rgb0 = g_psyz_gte.rgb1;
    g_psyz_gte.rgb1 = g_psyz_gte.rgb2;
    g_psyz_gte.rgb2 = (unsigned int)r | ((unsigned int)g << 8) |
                      ((unsigned int)b << 16) | ((unsigned int)g_psyz_gte.rgbc.cd << 24);
}

static inline void n64_gte_nclip_inline(void) {
    long long a = (long long)g_psyz_gte.sx0 * (g_psyz_gte.sy1 - g_psyz_gte.sy2) +
                  (long long)g_psyz_gte.sx1 * (g_psyz_gte.sy2 - g_psyz_gte.sy0);
    long long b = a + (long long)g_psyz_gte.sx2 * (g_psyz_gte.sy0 - g_psyz_gte.sy1);
    unsigned int f = 0;
    if (a != (int)a) f |= (a < 0) ? (1u << 15) : (1u << 16);
    if (b != (int)b) f |= (b < 0) ? (1u << 15) : (1u << 16);
    if (f) f |= (1u << 31);
    g_psyz_gte.flag = f;
    g_psyz_gte.mac0 = (int)b;
}

static inline void n64_gte_avsz3_inline(void) {
    int mac0 = (int)g_psyz_gte.zsf3 * ((int)g_psyz_gte.sz1 + (int)g_psyz_gte.sz2 + (int)g_psyz_gte.sz3);
    int otz = mac0 >> 12;
    unsigned int f = 0;
    if ((unsigned int)otz > 0xFFFFu) {
        f = (1u << 18) | (1u << 31);
        otz = otz < 0 ? 0 : 0xFFFF;
    }
    g_psyz_gte.mac0 = mac0;
    g_psyz_gte.otz = (unsigned short)otz;
    g_psyz_gte.flag = f;
}

static inline void n64_gte_avsz4_inline(void) {
    int mac0 = (int)g_psyz_gte.zsf4 * ((int)g_psyz_gte.sz0 + (int)g_psyz_gte.sz1 +
                                       (int)g_psyz_gte.sz2 + (int)g_psyz_gte.sz3);
    int otz = mac0 >> 12;
    unsigned int f = 0;
    if ((unsigned int)otz > 0xFFFFu) {
        f = (1u << 18) | (1u << 31);
        otz = otz < 0 ? 0 : 0xFFFF;
    }
    g_psyz_gte.mac0 = mac0;
    g_psyz_gte.otz = (unsigned short)otz;
    g_psyz_gte.flag = f;
}

static inline void n64_gte_gpl0_inline(void) {
    int ir0 = g_psyz_gte.ir0;
    long long v1 = (long long)g_psyz_gte.mac1 + (long long)ir0 * g_psyz_gte.ir1;
    long long v2 = (long long)g_psyz_gte.mac2 + (long long)ir0 * g_psyz_gte.ir2;
    long long v3 = (long long)g_psyz_gte.mac3 + (long long)ir0 * g_psyz_gte.ir3;
    int m1 = (int)v1, m2 = (int)v2, m3 = (int)v3;
    unsigned int f = 0;
    g_psyz_gte.mac1 = m1;
    g_psyz_gte.mac2 = m2;
    g_psyz_gte.mac3 = m3;
    if (m1 < -0x8000 || m1 > 0x7FFF) { f |= (1u << 24); m1 = m1 < -0x8000 ? -0x8000 : 0x7FFF; }
    if (m2 < -0x8000 || m2 > 0x7FFF) { f |= (1u << 23); m2 = m2 < -0x8000 ? -0x8000 : 0x7FFF; }
    if (m3 < -0x8000 || m3 > 0x7FFF) { f |= (1u << 22); m3 = m3 < -0x8000 ? -0x8000 : 0x7FFF; }
    g_psyz_gte.ir1 = (short)m1;
    g_psyz_gte.ir2 = (short)m2;
    g_psyz_gte.ir3 = (short)m3;
    n64_gte_push_rgb(g_psyz_gte.mac1, g_psyz_gte.mac2, g_psyz_gte.mac3, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_gpf_inline(int shift, int lm) {
    int ir0 = g_psyz_gte.ir0;
    int lo = lm ? 0 : -0x8000;
    int m1 = (ir0 * (int)g_psyz_gte.ir1) >> shift;
    int m2 = (ir0 * (int)g_psyz_gte.ir2) >> shift;
    int m3 = (ir0 * (int)g_psyz_gte.ir3) >> shift;
    unsigned int f = 0;
    g_psyz_gte.mac1 = m1;
    g_psyz_gte.mac2 = m2;
    g_psyz_gte.mac3 = m3;
    if (m1 < lo || m1 > 0x7FFF) { f |= (1u << 24); m1 = m1 < lo ? lo : 0x7FFF; }
    if (m2 < lo || m2 > 0x7FFF) { f |= (1u << 23); m2 = m2 < lo ? lo : 0x7FFF; }
    if (m3 < lo || m3 > 0x7FFF) { f |= (1u << 22); m3 = m3 < lo ? lo : 0x7FFF; }
    g_psyz_gte.ir1 = (short)m1;
    g_psyz_gte.ir2 = (short)m2;
    g_psyz_gte.ir3 = (short)m3;
    n64_gte_push_rgb(g_psyz_gte.mac1, g_psyz_gte.mac2, g_psyz_gte.mac3, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_matvec12_inline(
    const short (*m)[3], int vx, int vy, int vz, int t0, int t1, int t2, int lm, unsigned int* f) {
    int lo = lm ? 0 : -0x8000;
    long long a1 = (long long)t0 * 4096 + (long long)m[0][0] * vx + (long long)m[0][1] * vy + (long long)m[0][2] * vz;
    long long a2 = (long long)t1 * 4096 + (long long)m[1][0] * vx + (long long)m[1][1] * vy + (long long)m[1][2] * vz;
    long long a3 = (long long)t2 * 4096 + (long long)m[2][0] * vx + (long long)m[2][1] * vy + (long long)m[2][2] * vz;
    if ((unsigned long long)(a1 + (1LL << 43)) >> 44) *f |= (a1 < 0 ? (1u << 27) : (1u << 30));
    if ((unsigned long long)(a2 + (1LL << 43)) >> 44) *f |= (a2 < 0 ? (1u << 26) : (1u << 29));
    if ((unsigned long long)(a3 + (1LL << 43)) >> 44) *f |= (a3 < 0 ? (1u << 25) : (1u << 28));
    int m1 = (int)(a1 >> 12), m2 = (int)(a2 >> 12), m3 = (int)(a3 >> 12);
    g_psyz_gte.mac1 = m1;
    g_psyz_gte.mac2 = m2;
    g_psyz_gte.mac3 = m3;
    if (m1 < lo || m1 > 0x7FFF) { *f |= (1u << 24); m1 = m1 < lo ? lo : 0x7FFF; }
    if (m2 < lo || m2 > 0x7FFF) { *f |= (1u << 23); m2 = m2 < lo ? lo : 0x7FFF; }
    if (m3 < lo || m3 > 0x7FFF) { *f |= (1u << 22); m3 = m3 < lo ? lo : 0x7FFF; }
    g_psyz_gte.ir1 = (short)m1;
    g_psyz_gte.ir2 = (short)m2;
    g_psyz_gte.ir3 = (short)m3;
}

static inline void n64_gte_rtir_inline(void) {
    unsigned int f = 0;
    n64_gte_matvec12_inline(g_psyz_gte.m.m, g_psyz_gte.ir1, g_psyz_gte.ir2, g_psyz_gte.ir3, 0, 0, 0, 0, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_rt_inline(void) {
    unsigned int f = 0;
    n64_gte_matvec12_inline(g_psyz_gte.m.m, g_psyz_gte.v0.vx, g_psyz_gte.v0.vy, g_psyz_gte.v0.vz,
                            g_psyz_gte.m.t[0], g_psyz_gte.m.t[1], g_psyz_gte.m.t[2], 0, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_rtv0_inline(void) {
    unsigned int f = 0;
    n64_gte_matvec12_inline(g_psyz_gte.m.m, g_psyz_gte.v0.vx, g_psyz_gte.v0.vy, g_psyz_gte.v0.vz, 0, 0, 0, 0, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_llv0_inline(void) {
    unsigned int f = 0;
    n64_gte_matvec12_inline(g_psyz_gte.l1.m, g_psyz_gte.v0.vx, g_psyz_gte.v0.vy, g_psyz_gte.v0.vz, 0, 0, 0, 0, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_lcir_inline(void) {
    unsigned int f = 0;
    n64_gte_matvec12_inline(g_psyz_gte.l2.m, g_psyz_gte.ir1, g_psyz_gte.ir2, g_psyz_gte.ir3, 0, 0, 0, 0, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_nccs_inline(void) {
    unsigned int f = 0;
    n64_gte_matvec12_inline(g_psyz_gte.l1.m, g_psyz_gte.v0.vx, g_psyz_gte.v0.vy, g_psyz_gte.v0.vz, 0, 0, 0, 1, &f);
    n64_gte_matvec12_inline(g_psyz_gte.l2.m, g_psyz_gte.ir1, g_psyz_gte.ir2, g_psyz_gte.ir3,
                            g_psyz_gte.l1.t[0], g_psyz_gte.l1.t[1], g_psyz_gte.l1.t[2], 1, &f);
    int m1 = (((int)g_psyz_gte.rgbc.r << 4) * g_psyz_gte.ir1) >> 12;
    int m2 = (((int)g_psyz_gte.rgbc.g << 4) * g_psyz_gte.ir2) >> 12;
    int m3 = (((int)g_psyz_gte.rgbc.b << 4) * g_psyz_gte.ir3) >> 12;
    g_psyz_gte.mac1 = m1;
    g_psyz_gte.mac2 = m2;
    g_psyz_gte.mac3 = m3;
    if (m1 < 0 || m1 > 0x7FFF) { f |= (1u << 24); m1 = m1 < 0 ? 0 : 0x7FFF; }
    if (m2 < 0 || m2 > 0x7FFF) { f |= (1u << 23); m2 = m2 < 0 ? 0 : 0x7FFF; }
    if (m3 < 0 || m3 > 0x7FFF) { f |= (1u << 22); m3 = m3 < 0 ? 0 : 0x7FFF; }
    g_psyz_gte.ir1 = (short)m1;
    g_psyz_gte.ir2 = (short)m2;
    g_psyz_gte.ir3 = (short)m3;
    n64_gte_push_rgb(g_psyz_gte.mac1, g_psyz_gte.mac2, g_psyz_gte.mac3, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline unsigned int n64_gte_clz16(unsigned int x) {
    static const unsigned char clz8[256] = {
        8,7,6,6,5,5,5,5, 4,4,4,4,4,4,4,4,
        3,3,3,3,3,3,3,3, 3,3,3,3,3,3,3,3,
        2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2,
        1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,
        1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,
        0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0
    };
    return (x >= 0x100u) ? (unsigned int)clz8[(x >> 8) & 0xFFu] : (8u + (unsigned int)clz8[x & 0xFFu]);
}

static inline int n64_gte_divide_u16(unsigned int h, unsigned int sz3) {
    unsigned int dv_z = n64_gte_clz16(sz3);
    unsigned int dv_n = h << dv_z;
    unsigned int dv_d = sz3 << dv_z;
    unsigned int dv_u = (unsigned int)g_psyz_unr_table[(dv_d - 0x7FC0u) >> 7] + 0x101u;
    dv_d = (0x2000080u - dv_d * dv_u) >> 8;
    dv_d = (0x0000080u + dv_d * dv_u) >> 8;
    unsigned long long dv_r = ((unsigned long long)dv_n * dv_d + 0x8000ull) >> 16;
    return dv_r > 0x1FFFFu ? 0x1FFFF : (int)dv_r;
}

static inline void n64_gte_rtp_vtx(
    int x, int y, int z, unsigned int* f, int* out_div, short* out_sx, short* out_sy, unsigned short* out_sz) {
    const short (*m)[3] = g_psyz_gte.m.m;
    const int* t = g_psyz_gte.m.t;
    long long a1 = (long long)t[0] * 4096 + (long long)m[0][0] * x + (long long)m[0][1] * y + (long long)m[0][2] * z;
    long long a2 = (long long)t[1] * 4096 + (long long)m[1][0] * x + (long long)m[1][1] * y + (long long)m[1][2] * z;
    long long a3 = (long long)t[2] * 4096 + (long long)m[2][0] * x + (long long)m[2][1] * y + (long long)m[2][2] * z;
    if ((unsigned long long)(a1 + (1LL << 43)) >> 44) *f |= (a1 < 0 ? (1u << 27) : (1u << 30));
    if ((unsigned long long)(a2 + (1LL << 43)) >> 44) *f |= (a2 < 0 ? (1u << 26) : (1u << 29));
    if ((unsigned long long)(a3 + (1LL << 43)) >> 44) *f |= (a3 < 0 ? (1u << 25) : (1u << 28));
    int m1 = (int)(a1 >> 12), m2 = (int)(a2 >> 12), m3 = (int)(a3 >> 12);
    g_psyz_gte.mac1 = m1;
    g_psyz_gte.mac2 = m2;
    g_psyz_gte.mac3 = m3;
    int ir1 = m1, ir2 = m2, ir3 = m3;
    if (ir1 < -0x8000 || ir1 > 0x7FFF) { *f |= (1u << 24); ir1 = ir1 < -0x8000 ? -0x8000 : 0x7FFF; }
    if (ir2 < -0x8000 || ir2 > 0x7FFF) { *f |= (1u << 23); ir2 = ir2 < -0x8000 ? -0x8000 : 0x7FFF; }
    if (ir3 < -0x8000 || ir3 > 0x7FFF) { *f |= (1u << 22); ir3 = ir3 < -0x8000 ? -0x8000 : 0x7FFF; }
    g_psyz_gte.ir1 = (short)ir1;
    g_psyz_gte.ir2 = (short)ir2;
    g_psyz_gte.ir3 = (short)ir3;
    int sz = m3;
    if (sz < 0 || sz > 0xFFFF) { *f |= (1u << 18); sz = sz < 0 ? 0 : 0xFFFF; }
    int div;
    if ((unsigned int)g_psyz_gte.h >= (unsigned int)sz * 2u) {
        *f |= (1u << 17);
        div = 0x1FFFF;
    } else {
        div = n64_gte_divide_u16(g_psyz_gte.h, (unsigned int)sz);
    }
    int sx = g_psyz_gte.ofx + (int)(((long long)div * ir1) >> 16);
    int sy = g_psyz_gte.ofy + (int)(((long long)div * ir2) >> 16);
    if ((unsigned int)(sx + 0x8000) > 0xFFFFu) *f |= (sx < 0 ? (1u << 15) : (1u << 16));
    if (sx < -0x400 || sx > 0x3FF) { *f |= (1u << 14); sx = sx < -0x400 ? -0x400 : 0x3FF; }
    if ((unsigned int)(sy + 0x8000) > 0xFFFFu) *f |= (sy < 0 ? (1u << 15) : (1u << 16));
    if (sy < -0x400 || sy > 0x3FF) { *f |= (1u << 13); sy = sy < -0x400 ? -0x400 : 0x3FF; }
    *out_div = div;
    *out_sx = (short)sx;
    *out_sy = (short)sy;
    *out_sz = (unsigned short)sz;
}

static inline void n64_gte_rtp_depth(int div, unsigned int* f) {
    long long dq_m = (long long)div * g_psyz_gte.dqa + g_psyz_gte.dqb;
    if ((unsigned long long)(dq_m + 0x80000000LL) >> 32) *f |= (dq_m < 0 ? (1u << 15) : (1u << 16));
    g_psyz_gte.mac0 = (int)dq_m;
    if (dq_m < 0 || dq_m > 0x1000000) *f |= (1u << 12);
    int dq_ir = (int)(dq_m >> 12);
    g_psyz_gte.ir0 = (short)(dq_ir < 0 ? 0 : (dq_ir > 0x1000 ? 0x1000 : dq_ir));
}

static inline void n64_gte_rtps_inline(void) {
    unsigned int f = 0;
    int div;
    short sx, sy;
    unsigned short sz;
    n64_gte_rtp_vtx(g_psyz_gte.v0.vx, g_psyz_gte.v0.vy, g_psyz_gte.v0.vz, &f, &div, &sx, &sy, &sz);
    g_psyz_gte.sz0 = g_psyz_gte.sz1;
    g_psyz_gte.sz1 = g_psyz_gte.sz2;
    g_psyz_gte.sz2 = g_psyz_gte.sz3;
    g_psyz_gte.sz3 = sz;
    g_psyz_gte.sx0 = g_psyz_gte.sx1;
    g_psyz_gte.sy0 = g_psyz_gte.sy1;
    g_psyz_gte.sx1 = g_psyz_gte.sx2;
    g_psyz_gte.sy1 = g_psyz_gte.sy2;
    g_psyz_gte.sx2 = sx;
    g_psyz_gte.sy2 = sy;
    g_psyz_gte.sxp = sx;
    g_psyz_gte.syp = sy;
    n64_gte_rtp_depth(div, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

static inline void n64_gte_rtpt_inline(void) {
    unsigned int f = 0;
    int div;
    short sx, sy;
    unsigned short sz;
    g_psyz_gte.sz0 = g_psyz_gte.sz3;
    n64_gte_rtp_vtx(g_psyz_gte.v0.vx, g_psyz_gte.v0.vy, g_psyz_gte.v0.vz, &f, &div, &sx, &sy, &sz);
    g_psyz_gte.sz1 = sz;
    g_psyz_gte.sx0 = sx;
    g_psyz_gte.sy0 = sy;
    n64_gte_rtp_vtx(g_psyz_gte.v1.vx, g_psyz_gte.v1.vy, g_psyz_gte.v1.vz, &f, &div, &sx, &sy, &sz);
    g_psyz_gte.sz2 = sz;
    g_psyz_gte.sx1 = sx;
    g_psyz_gte.sy1 = sy;
    n64_gte_rtp_vtx(g_psyz_gte.v2.vx, g_psyz_gte.v2.vy, g_psyz_gte.v2.vz, &f, &div, &sx, &sy, &sz);
    g_psyz_gte.sz3 = sz;
    g_psyz_gte.sx2 = sx;
    g_psyz_gte.sy2 = sy;
    g_psyz_gte.sxp = sx;
    g_psyz_gte.syp = sy;
    n64_gte_rtp_depth(div, &f);
    if (f & 0x7F87E000u) f |= (1u << 31);
    g_psyz_gte.flag = f;
}

#ifdef __cplusplus
}
#endif

#endif /* PSYZ_GTE_INLINE_N64_DEFS_H */

/* Macro overrides (re-applied cleanly after libgte.h / inline_c.h / inline_o.h) */
#ifndef PSYZ_LIBGTE_IMPL

/* Matrix & control register loads */
#undef gte_SetGeomScreen
#define gte_SetGeomScreen(r0) (g_psyz_gte.h = (unsigned short)(r0))

#undef gte_SetGeomOffset
#define gte_SetGeomOffset(x, y) (g_psyz_gte.ofx = (short)(x), g_psyz_gte.ofy = (short)(y))

#undef gte_SetRotMatrix
#define gte_SetRotMatrix(r0) do { \
    const MATRIX* m_ = (const MATRIX*)(r0); \
    g_psyz_gte.m.m[0][0] = m_->m[0][0]; g_psyz_gte.m.m[0][1] = m_->m[0][1]; g_psyz_gte.m.m[0][2] = m_->m[0][2]; \
    g_psyz_gte.m.m[1][0] = m_->m[1][0]; g_psyz_gte.m.m[1][1] = m_->m[1][1]; g_psyz_gte.m.m[1][2] = m_->m[1][2]; \
    g_psyz_gte.m.m[2][0] = m_->m[2][0]; g_psyz_gte.m.m[2][1] = m_->m[2][1]; g_psyz_gte.m.m[2][2] = m_->m[2][2]; \
} while (0)

#undef gte_SetTransMatrix
#define gte_SetTransMatrix(r0) do { \
    const MATRIX* m_ = (const MATRIX*)(r0); \
    g_psyz_gte.m.t[0] = m_->t[0]; g_psyz_gte.m.t[1] = m_->t[1]; g_psyz_gte.m.t[2] = m_->t[2]; \
} while (0)

#undef gte_SetTransVector
#define gte_SetTransVector(r0) do { \
    const VECTOR* v_ = (const VECTOR*)(r0); \
    g_psyz_gte.m.t[0] = v_->vx; g_psyz_gte.m.t[1] = v_->vy; g_psyz_gte.m.t[2] = v_->vz; \
} while (0)

#undef gte_SetLightMatrix
#define gte_SetLightMatrix(r0) do { \
    const MATRIX* m_ = (const MATRIX*)(r0); \
    g_psyz_gte.l1.m[0][0] = m_->m[0][0]; g_psyz_gte.l1.m[0][1] = m_->m[0][1]; g_psyz_gte.l1.m[0][2] = m_->m[0][2]; \
    g_psyz_gte.l1.m[1][0] = m_->m[1][0]; g_psyz_gte.l1.m[1][1] = m_->m[1][1]; g_psyz_gte.l1.m[1][2] = m_->m[1][2]; \
    g_psyz_gte.l1.m[2][0] = m_->m[2][0]; g_psyz_gte.l1.m[2][1] = m_->m[2][1]; g_psyz_gte.l1.m[2][2] = m_->m[2][2]; \
} while (0)

#undef gte_SetColorMatrix
#define gte_SetColorMatrix(r0) do { \
    const MATRIX* m_ = (const MATRIX*)(r0); \
    g_psyz_gte.l2.m[0][0] = m_->m[0][0]; g_psyz_gte.l2.m[0][1] = m_->m[0][1]; g_psyz_gte.l2.m[0][2] = m_->m[0][2]; \
    g_psyz_gte.l2.m[1][0] = m_->m[1][0]; g_psyz_gte.l2.m[1][1] = m_->m[1][1]; g_psyz_gte.l2.m[1][2] = m_->m[1][2]; \
    g_psyz_gte.l2.m[2][0] = m_->m[2][0]; g_psyz_gte.l2.m[2][1] = m_->m[2][1]; g_psyz_gte.l2.m[2][2] = m_->m[2][2]; \
} while (0)

#undef gte_SetFarColor
#define gte_SetFarColor(r, g, b) do { \
    g_psyz_gte.l2.t[0] = (int)((r) * 16); \
    g_psyz_gte.l2.t[1] = (int)((g) * 16); \
    g_psyz_gte.l2.t[2] = (int)((b) * 16); \
} while (0)

#undef gte_ldfcdir
#define gte_ldfcdir(r0, r1, r2) do { \
    g_psyz_gte.l2.t[0] = (int)(r0); \
    g_psyz_gte.l2.t[1] = (int)(r1); \
    g_psyz_gte.l2.t[2] = (int)(r2); \
} while (0)

#undef gte_ldRFC
#define gte_ldRFC(r0) (g_psyz_gte.l2.t[0] = (int)(r0))
#undef gte_ldGFC
#define gte_ldGFC(r0) (g_psyz_gte.l2.t[1] = (int)(r0))
#undef gte_ldBFC
#define gte_ldBFC(r0) (g_psyz_gte.l2.t[2] = (int)(r0))

#undef gte_ldtr
#define gte_ldtr(x, y, z) (g_psyz_gte.m.t[0] = (int)(x), g_psyz_gte.m.t[1] = (int)(y), g_psyz_gte.m.t[2] = (int)(z))
#undef gte_ldtx
#define gte_ldtx(x) (g_psyz_gte.m.t[0] = (int)(x))
#undef gte_ldty
#define gte_ldty(y) (g_psyz_gte.m.t[1] = (int)(y))
#undef gte_ldtz
#define gte_ldtz(z) (g_psyz_gte.m.t[2] = (int)(z))

/* Big-endian safe row loads (4 consecutive shorts from SVECTOR/array) */
#undef gte_ldsvllrow0
#define gte_ldsvllrow0(r0) do { \
    const short* s_ = (const short*)(r0); \
    g_psyz_gte.l1.m[0][0] = s_[0]; g_psyz_gte.l1.m[0][1] = s_[1]; \
    g_psyz_gte.l1.m[0][2] = s_[2]; g_psyz_gte.l1.m[1][0] = s_[3]; \
} while (0)

#undef gte_ldsvrtrow0
#define gte_ldsvrtrow0(r0) do { \
    const short* s_ = (const short*)(r0); \
    g_psyz_gte.m.m[0][0] = s_[0]; g_psyz_gte.m.m[0][1] = s_[1]; \
    g_psyz_gte.m.m[0][2] = s_[2]; g_psyz_gte.m.m[1][0] = s_[3]; \
} while (0)

/* Vector loads & stores (all big-endian safe) */
#undef gte_ldv0
#define gte_ldv0(r0) do { \
    const SVECTOR* v_ = (const SVECTOR*)(r0); \
    g_psyz_gte.v0.vx = v_->vx; g_psyz_gte.v0.vy = v_->vy; g_psyz_gte.v0.vz = v_->vz; \
} while (0)

#undef gte_ldv1
#define gte_ldv1(r0) do { \
    const SVECTOR* v_ = (const SVECTOR*)(r0); \
    g_psyz_gte.v1.vx = v_->vx; g_psyz_gte.v1.vy = v_->vy; g_psyz_gte.v1.vz = v_->vz; \
} while (0)

#undef gte_ldv2
#define gte_ldv2(r0) do { \
    const SVECTOR* v_ = (const SVECTOR*)(r0); \
    g_psyz_gte.v2.vx = v_->vx; g_psyz_gte.v2.vy = v_->vy; g_psyz_gte.v2.vz = v_->vz; \
} while (0)

#undef gte_ldv3
#define gte_ldv3(r0, r1, r2) do { \
    const SVECTOR* a_ = (const SVECTOR*)(r0); \
    const SVECTOR* b_ = (const SVECTOR*)(r1); \
    const SVECTOR* c_ = (const SVECTOR*)(r2); \
    g_psyz_gte.v0.vx = a_->vx; g_psyz_gte.v0.vy = a_->vy; g_psyz_gte.v0.vz = a_->vz; \
    g_psyz_gte.v1.vx = b_->vx; g_psyz_gte.v1.vy = b_->vy; g_psyz_gte.v1.vz = b_->vz; \
    g_psyz_gte.v2.vx = c_->vx; g_psyz_gte.v2.vy = c_->vy; g_psyz_gte.v2.vz = c_->vz; \
} while (0)

#undef gte_ldv01c
#define gte_ldv01c(r0) do { \
    const SVECTOR* v_ = (const SVECTOR*)(r0); \
    g_psyz_gte.v0.vx = v_[0].vx; g_psyz_gte.v0.vy = v_[0].vy; g_psyz_gte.v0.vz = v_[0].vz; \
    g_psyz_gte.v1.vx = v_[1].vx; g_psyz_gte.v1.vy = v_[1].vy; g_psyz_gte.v1.vz = v_[1].vz; \
} while (0)

#undef gte_ldv3c
#define gte_ldv3c(r0) do { \
    const SVECTOR* v_ = (const SVECTOR*)(r0); \
    g_psyz_gte.v0.vx = v_[0].vx; g_psyz_gte.v0.vy = v_[0].vy; g_psyz_gte.v0.vz = v_[0].vz; \
    g_psyz_gte.v1.vx = v_[1].vx; g_psyz_gte.v1.vy = v_[1].vy; g_psyz_gte.v1.vz = v_[1].vz; \
    g_psyz_gte.v2.vx = v_[2].vx; g_psyz_gte.v2.vy = v_[2].vy; g_psyz_gte.v2.vz = v_[2].vz; \
} while (0)

#undef gte_ldv3_lw
#define gte_ldv3_lw(r0, a, b, c) do { \
    const unsigned char* base_ = (const unsigned char*)(r0); \
    const SVECTOR* va_ = (const SVECTOR*)(base_ + (a)); \
    const SVECTOR* vb_ = (const SVECTOR*)(base_ + (b)); \
    const SVECTOR* vc_ = (const SVECTOR*)(base_ + (c)); \
    g_psyz_gte.v0.vx = va_->vx; g_psyz_gte.v0.vy = va_->vy; g_psyz_gte.v0.vz = va_->vz; \
    g_psyz_gte.v1.vx = vb_->vx; g_psyz_gte.v1.vy = vb_->vy; g_psyz_gte.v1.vz = vb_->vz; \
    g_psyz_gte.v2.vx = vc_->vx; g_psyz_gte.v2.vy = vc_->vy; g_psyz_gte.v2.vz = vc_->vz; \
} while (0)

// Callers pass MATRIX.t (bone offsets) as a VECTOR. may_alias stops GCC from assuming the two never
// overlap, which made it use stale values and drop field model animation movement.
#ifndef N64_GTE_ALIAS_INT
#define N64_GTE_ALIAS_INT
typedef int __attribute__((may_alias)) n64_gte_alias_int;
#endif

#undef gte_ldlv0
#define gte_ldlv0(r0) do { \
    const n64_gte_alias_int* v_ = (const n64_gte_alias_int*)(r0); \
    g_psyz_gte.v0.vx = (short)v_[0]; g_psyz_gte.v0.vy = (short)v_[1]; g_psyz_gte.v0.vz = (short)v_[2]; \
} while (0)

#undef gte_stlvl
#define gte_stlvl(r0) do { \
    n64_gte_alias_int* v_ = (n64_gte_alias_int*)(r0); \
    v_[0] = g_psyz_gte.ir1; v_[1] = g_psyz_gte.ir2; v_[2] = g_psyz_gte.ir3; \
} while (0)

#undef gte_stlvnl
#define gte_stlvnl(r0) do { \
    n64_gte_alias_int* v_ = (n64_gte_alias_int*)(r0); \
    v_[0] = g_psyz_gte.mac1; v_[1] = g_psyz_gte.mac2; v_[2] = g_psyz_gte.mac3; \
} while (0)

#undef gte_stlvnl_m
#define gte_stlvnl_m(r0) gte_stlvnl(r0)

#undef gte_stsv
#define gte_stsv(r0) do { \
    SVECTOR* sv_ = (SVECTOR*)(r0); \
    sv_->vx = g_psyz_gte.ir1; sv_->vy = g_psyz_gte.ir2; sv_->vz = g_psyz_gte.ir3; \
} while (0)

#undef gte_ldclmv
#define gte_ldclmv(r0) do { \
    const short* s_ = (const short*)(r0); \
    g_psyz_gte.ir1 = s_[0]; g_psyz_gte.ir2 = s_[3]; g_psyz_gte.ir3 = s_[6]; \
} while (0)

#undef gte_stclmv
#define gte_stclmv(r0) do { \
    short* s_ = (short*)(r0); \
    s_[0] = g_psyz_gte.ir1; s_[3] = g_psyz_gte.ir2; s_[6] = g_psyz_gte.ir3; \
} while (0)

#undef gte_ldlvl
#define gte_ldlvl(r0) do { \
    const int* v_ = (const int*)(r0); \
    g_psyz_gte.ir1 = (short)v_[0]; g_psyz_gte.ir2 = (short)v_[1]; g_psyz_gte.ir3 = (short)v_[2]; \
} while (0)

#undef gte_ldlvl_3
#define gte_ldlvl_3(r0) gte_ldlvl(r0)

#undef gte_ldsv
#define gte_ldsv(r0) do { \
    const short* v_ = (const short*)(r0); \
    g_psyz_gte.ir1 = v_[0]; g_psyz_gte.ir2 = v_[1]; g_psyz_gte.ir3 = v_[2]; \
} while (0)

#undef gte_ldcv
#define gte_ldcv(r0) do { \
    const unsigned char* c_ = (const unsigned char*)(r0); \
    g_psyz_gte.ir1 = (short)c_[0]; g_psyz_gte.ir2 = (short)c_[1]; g_psyz_gte.ir3 = (short)c_[2]; \
} while (0)

/* IR / MAC / OTZ / FLAG / DP direct register loads & stores */
#undef gte_lddp
#define gte_lddp(r0) (g_psyz_gte.ir0 = (short)(r0))
#undef gte_lddp0
#define gte_lddp0() (g_psyz_gte.ir0 = 0)
#undef gte_stdp
#define gte_stdp(r0) (*(int*)(r0) = (int)g_psyz_gte.ir0)

#undef gte_ldIR1
#define gte_ldIR1(r0) (g_psyz_gte.ir1 = (short)(r0))
#undef gte_ldIR2
#define gte_ldIR2(r0) (g_psyz_gte.ir2 = (short)(r0))
#undef gte_ldIR3
#define gte_ldIR3(r0) (g_psyz_gte.ir3 = (short)(r0))
#undef gte_ldIR1_m
#define gte_ldIR1_m(r0) (g_psyz_gte.ir1 = (short)(r0))
#undef gte_ldIR3_m
#define gte_ldIR3_m(r0) (g_psyz_gte.ir3 = (short)(r0))

#undef gte_stIR1
#define gte_stIR1(r0) ((r0) = (int)g_psyz_gte.ir1)
#undef gte_stIR2
#define gte_stIR2(r0) ((r0) = (int)g_psyz_gte.ir2)
#undef gte_stIR3
#define gte_stIR3(r0) ((r0) = (int)g_psyz_gte.ir3)
#undef gte_readIR1
#define gte_readIR1(r0) ((r0) = (int)g_psyz_gte.ir1)
#undef gte_readIR2
#define gte_readIR2(r0) ((r0) = (int)g_psyz_gte.ir2)
#undef gte_readIR3
#define gte_readIR3(r0) ((r0) = (int)g_psyz_gte.ir3)

#undef gte_stIR_sh
#define gte_stIR_sh(r0, a, b, c) do { \
    unsigned char* p_ = (unsigned char*)(r0); \
    *(short*)(p_ + (a)) = g_psyz_gte.ir1; \
    *(short*)(p_ + (b)) = g_psyz_gte.ir2; \
    *(short*)(p_ + (c)) = g_psyz_gte.ir3; \
} while (0)

#undef gte_stIR_shm
#define gte_stIR_shm(a, b, c) do { \
    (a) = g_psyz_gte.ir1; (b) = g_psyz_gte.ir2; (c) = g_psyz_gte.ir3; \
} while (0)

#undef gte_ldMAC1
#define gte_ldMAC1(r0) (g_psyz_gte.mac1 = (int)(r0))
#undef gte_ldMAC2
#define gte_ldMAC2(r0) (g_psyz_gte.mac2 = (int)(r0))
#undef gte_ldMAC3
#define gte_ldMAC3(r0) (g_psyz_gte.mac3 = (int)(r0))

#undef gte_stMAC0
#define gte_stMAC0(r0) ((r0) = g_psyz_gte.mac0)
#undef gte_stMAC1
#define gte_stMAC1(r0) ((r0) = g_psyz_gte.mac1)
#undef gte_stMAC2
#define gte_stMAC2(r0) ((r0) = g_psyz_gte.mac2)
#undef gte_stMAC3
#define gte_stMAC3(r0) ((r0) = g_psyz_gte.mac3)
#undef gte_readMAC0
#define gte_readMAC0(r0) ((r0) = g_psyz_gte.mac0)
#undef gte_readMAC1
#define gte_readMAC1(r0) ((r0) = g_psyz_gte.mac1)
#undef gte_readMAC2
#define gte_readMAC2(r0) ((r0) = g_psyz_gte.mac2)
#undef gte_readMAC3
#define gte_readMAC3(r0) ((r0) = g_psyz_gte.mac3)

#undef gte_stMAC_ldTR
#define gte_stMAC_ldTR() do { \
    g_psyz_gte.m.t[0] = g_psyz_gte.mac1; \
    g_psyz_gte.m.t[1] = g_psyz_gte.mac2; \
    g_psyz_gte.m.t[2] = g_psyz_gte.mac3; \
} while (0)

#undef gte_stopz
#define gte_stopz(r0) (*(int*)(r0) = g_psyz_gte.mac0)
#undef gte_stotz
#define gte_stotz(r0) (*(unsigned int*)(r0) = (unsigned int)g_psyz_gte.otz)
#undef gte_stOTZ
#define gte_stOTZ(r0) ((r0) = (unsigned int)g_psyz_gte.otz)
#undef gte_stszotz
#define gte_stszotz(r0) (*(unsigned int*)(r0) = (unsigned int)((int)g_psyz_gte.sz3 >> 2))
#undef gte_stflg
#define gte_stflg(r0) (*(int*)(r0) = (int)g_psyz_gte.flag)
#undef gte_readflg
#define gte_readflg(r0) ((r0) = (int)g_psyz_gte.flag)
#undef gte_stFLAG
#define gte_stFLAG(r0) ((r0) = g_psyz_gte.flag)

/* Screen XY & SZ FIFO loads/stores */
#undef gte_stsxy
#define gte_stsxy(r0) (*(unsigned int*)(r0) = N64_GTE_PACK_XY(g_psyz_gte.sxp, g_psyz_gte.syp))
#undef gte_stsxy2
#define gte_stsxy2(r0) (*(unsigned int*)(r0) = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2))
#undef gte_stsxy3
#define gte_stsxy3(r0, r1, r2) do { \
    *(unsigned int*)(r0) = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0); \
    *(unsigned int*)(r1) = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1); \
    *(unsigned int*)(r2) = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2); \
} while (0)
#undef gte_stsxy01c
#define gte_stsxy01c(r0) do { \
    unsigned int* o_ = (unsigned int*)(r0); \
    o_[0] = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0); \
    o_[1] = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1); \
} while (0)
#undef gte_stsxy3_g3
#define gte_stsxy3_g3(r0) do { \
    POLY_G3* p_ = (POLY_G3*)(r0); \
    p_->x0 = g_psyz_gte.sx0; p_->y0 = g_psyz_gte.sy0; \
    p_->x1 = g_psyz_gte.sx1; p_->y1 = g_psyz_gte.sy1; \
    p_->x2 = g_psyz_gte.sx2; p_->y2 = g_psyz_gte.sy2; \
} while (0)
#undef gte_stsxy3_gt3
#define gte_stsxy3_gt3(r0) do { \
    POLY_GT3* p_ = (POLY_GT3*)(r0); \
    p_->x0 = g_psyz_gte.sx0; p_->y0 = g_psyz_gte.sy0; \
    p_->x1 = g_psyz_gte.sx1; p_->y1 = g_psyz_gte.sy1; \
    p_->x2 = g_psyz_gte.sx2; p_->y2 = g_psyz_gte.sy2; \
} while (0)
#undef gte_stsxy3_f3
#define gte_stsxy3_f3(r0) do { \
    *(unsigned int*)&(r0)->x0 = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0); \
    *(unsigned int*)&(r0)->x1 = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1); \
    *(unsigned int*)&(r0)->x2 = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2); \
} while (0)
#undef gte_stsxy0_g3
#define gte_stsxy0_g3(r0) (*(unsigned int*)&(r0)->x0 = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0))
#undef gte_stsxy12_g3
#define gte_stsxy12_g3(r0) do { \
    *(unsigned int*)&(r0)->x1 = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1); \
    *(unsigned int*)&(r0)->x2 = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2); \
} while (0)
#undef gte_stsxy3_sw
#define gte_stsxy3_sw(r0, a) do { \
    unsigned int* sxy_ = (unsigned int*)((unsigned char*)(r0) + (a)); \
    sxy_[0] = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0); \
    sxy_[1] = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1); \
    sxy_[2] = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2); \
} while (0)
// The depth is a halfword followed by two flag bytes: it goes in the high half, which clears them
#undef gte_stsxyz3c
#define gte_stsxyz3c(r0) do { \
    unsigned int* sc_ = (unsigned int*)(r0); \
    sc_[0] = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0); sc_[1] = (unsigned int)g_psyz_gte.sz1 << 16; \
    sc_[2] = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1); sc_[3] = (unsigned int)g_psyz_gte.sz2 << 16; \
    sc_[4] = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2); sc_[5] = (unsigned int)g_psyz_gte.sz3 << 16; \
} while (0)

#undef gte_stSXY0
#define gte_stSXY0(r0) ((r0) = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0))
#undef gte_stSXY1
#define gte_stSXY1(r0) ((r0) = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1))
#undef gte_stSXY2
#define gte_stSXY2(r0) ((r0) = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2))
#undef gte_readSXY0
#define gte_readSXY0(r0) ((r0) = N64_GTE_PACK_XY(g_psyz_gte.sx0, g_psyz_gte.sy0))
#undef gte_readSXY1
#define gte_readSXY1(r0) ((r0) = N64_GTE_PACK_XY(g_psyz_gte.sx1, g_psyz_gte.sy1))
#undef gte_readSXY2
#define gte_readSXY2(r0) ((r0) = N64_GTE_PACK_XY(g_psyz_gte.sx2, g_psyz_gte.sy2))

#undef gte_ldsxy3
#define gte_ldsxy3(r1, r2, r3) do { \
    n64_gte_unpack_xy((unsigned int)(r1), &g_psyz_gte.sx0, &g_psyz_gte.sy0); \
    n64_gte_unpack_xy((unsigned int)(r2), &g_psyz_gte.sx1, &g_psyz_gte.sy1); \
    n64_gte_unpack_xy((unsigned int)(r3), &g_psyz_gte.sx2, &g_psyz_gte.sy2); \
} while (0)
#undef gte_ldSXY2
#define gte_ldSXY2(r0) n64_gte_unpack_xy((unsigned int)(r0), &g_psyz_gte.sx2, &g_psyz_gte.sy2)
#undef gte_ldSXYP
#define gte_ldSXYP(r0) do { \
    short nx_, ny_; \
    n64_gte_unpack_xy((unsigned int)(r0), &nx_, &ny_); \
    g_psyz_gte.sx0 = g_psyz_gte.sx1; g_psyz_gte.sy0 = g_psyz_gte.sy1; \
    g_psyz_gte.sx1 = g_psyz_gte.sx2; g_psyz_gte.sy1 = g_psyz_gte.sy2; \
    g_psyz_gte.sx2 = nx_; g_psyz_gte.sy2 = ny_; \
    g_psyz_gte.sxp = nx_; g_psyz_gte.syp = ny_; \
} while (0)

#undef gte_ldsz3
#define gte_ldsz3(a, b, c) (g_psyz_gte.sz1 = (unsigned short)(a), g_psyz_gte.sz2 = (unsigned short)(b), g_psyz_gte.sz3 = (unsigned short)(c))
#undef gte_ldsz4
#define gte_ldsz4(a, b, c, d) (g_psyz_gte.sz0 = (unsigned short)(a), g_psyz_gte.sz1 = (unsigned short)(b), g_psyz_gte.sz2 = (unsigned short)(c), g_psyz_gte.sz3 = (unsigned short)(d))
#undef gte_ldSZ0
#define gte_ldSZ0(r0) (g_psyz_gte.sz0 = (unsigned short)(r0))
#undef gte_ldSZ3
#define gte_ldSZ3(r0) (g_psyz_gte.sz3 = (unsigned short)(r0))

#undef gte_stsz
#define gte_stsz(r0) (*(unsigned int*)(r0) = g_psyz_gte.sz3)
#undef gte_stsz3
#define gte_stsz3(r0, r1, r2) do { \
    *(unsigned int*)(r0) = g_psyz_gte.sz1; \
    *(unsigned int*)(r1) = g_psyz_gte.sz2; \
    *(unsigned int*)(r2) = g_psyz_gte.sz3; \
} while (0)
#undef gte_stsz4
#define gte_stsz4(r0, r1, r2, r3) do { \
    *(unsigned int*)(r0) = g_psyz_gte.sz0; \
    *(unsigned int*)(r1) = g_psyz_gte.sz1; \
    *(unsigned int*)(r2) = g_psyz_gte.sz2; \
    *(unsigned int*)(r3) = g_psyz_gte.sz3; \
} while (0)
#undef gte_stsz3c
#define gte_stsz3c(r0) do { \
    unsigned int* o_ = (unsigned int*)(r0); \
    o_[0] = g_psyz_gte.sz1; o_[1] = g_psyz_gte.sz2; o_[2] = g_psyz_gte.sz3; \
} while (0)
#undef gte_stsz4c
#define gte_stsz4c(r0) do { \
    unsigned int* o_ = (unsigned int*)(r0); \
    o_[0] = g_psyz_gte.sz0; o_[1] = g_psyz_gte.sz1; o_[2] = g_psyz_gte.sz2; o_[3] = g_psyz_gte.sz3; \
} while (0)
#undef gte_stSZ1
#define gte_stSZ1(r0) ((r0) = g_psyz_gte.sz1)
#undef gte_stSZ2
#define gte_stSZ2(r0) ((r0) = g_psyz_gte.sz2)
#undef gte_stSZ3
#define gte_stSZ3(r0) ((r0) = g_psyz_gte.sz3)
#undef gte_readSZ1
#define gte_readSZ1(r0) ((r0) = g_psyz_gte.sz1)
#undef gte_readSZ2
#define gte_readSZ2(r0) ((r0) = g_psyz_gte.sz2)
#undef gte_readSZ3
#define gte_readSZ3(r0) ((r0) = g_psyz_gte.sz3)

/* RGB loads & stores (Big-Endian safe: memory is {r, g, b, cd}, rgb0..2 holds r|g<<8|b<<16|cd<<24) */
#undef gte_ldrgb
#define gte_ldrgb(r0) (*(unsigned int*)&g_psyz_gte.rgbc = *(const unsigned int*)(r0))
#undef gte_ldrgb3
#define gte_ldrgb3(r0, r1, r2) do { \
    unsigned int c2_ = *(const unsigned int*)(r2); \
    g_psyz_gte.rgb0 = __builtin_bswap32(*(const unsigned int*)(r0)); \
    g_psyz_gte.rgb1 = __builtin_bswap32(*(const unsigned int*)(r1)); \
    g_psyz_gte.rgb2 = __builtin_bswap32(c2_); \
    *(unsigned int*)&g_psyz_gte.rgbc = c2_; \
} while (0)
#undef gte_ldrgb3c
#define gte_ldrgb3c(r0) do { \
    const CVECTOR* cv_ = (const CVECTOR*)(r0); \
    gte_ldrgb3(&cv_[0], &cv_[1], &cv_[2]); \
} while (0)

#undef gte_strgb
#define gte_strgb(r0) (*(unsigned int*)(r0) = __builtin_bswap32(g_psyz_gte.rgb2))
#undef gte_strgb_m
#define gte_strgb_m(r0) (*(unsigned int*)(r0) = __builtin_bswap32(g_psyz_gte.rgb2))
#undef gte_strgb_0
#define gte_strgb_0(r0) (*(unsigned int*)(r0) = __builtin_bswap32(g_psyz_gte.rgb0))
#undef gte_strgb_1
#define gte_strgb_1(r0) (*(unsigned int*)(r0) = __builtin_bswap32(g_psyz_gte.rgb1))
#undef gte_stRGB2
#define gte_stRGB2(r0) ((r0) = __builtin_bswap32(g_psyz_gte.rgb2))
#undef gte_readRGB2
#define gte_readRGB2(r0) ((r0) = __builtin_bswap32(g_psyz_gte.rgb2))

#undef gte_strgb3
#define gte_strgb3(r0, r1, r2) do { \
    *(unsigned int*)(r0) = __builtin_bswap32(g_psyz_gte.rgb0); \
    *(unsigned int*)(r1) = __builtin_bswap32(g_psyz_gte.rgb1); \
    *(unsigned int*)(r2) = __builtin_bswap32(g_psyz_gte.rgb2); \
} while (0)
#undef gte_strgb3_g3
#define gte_strgb3_g3(r0) do { \
    POLY_G3* p_ = (POLY_G3*)(r0); \
    *(unsigned int*)&p_->r0 = __builtin_bswap32(g_psyz_gte.rgb0); \
    *(unsigned int*)&p_->r1 = __builtin_bswap32(g_psyz_gte.rgb1); \
    *(unsigned int*)&p_->r2 = __builtin_bswap32(g_psyz_gte.rgb2); \
} while (0)
#undef gte_strgb3_gt3
#define gte_strgb3_gt3(r0) do { \
    POLY_GT3* p_ = (POLY_GT3*)(r0); \
    *(unsigned int*)&p_->r0 = __builtin_bswap32(g_psyz_gte.rgb0); \
    *(unsigned int*)&p_->r1 = __builtin_bswap32(g_psyz_gte.rgb1); \
    *(unsigned int*)&p_->r2 = __builtin_bswap32(g_psyz_gte.rgb2); \
} while (0)
#undef gte_strgb3_g4
#define gte_strgb3_g4(r0) do { \
    POLY_G4* p_ = (POLY_G4*)(r0); \
    *(unsigned int*)&p_->r0 = __builtin_bswap32(g_psyz_gte.rgb0); \
    *(unsigned int*)&p_->r1 = __builtin_bswap32(g_psyz_gte.rgb1); \
    *(unsigned int*)&p_->r2 = __builtin_bswap32(g_psyz_gte.rgb2); \
} while (0)
#undef gte_strgb3_gt4
#define gte_strgb3_gt4(r0) do { \
    POLY_GT4* p_ = (POLY_GT4*)(r0); \
    *(unsigned int*)&p_->r0 = __builtin_bswap32(g_psyz_gte.rgb0); \
    *(unsigned int*)&p_->r1 = __builtin_bswap32(g_psyz_gte.rgb1); \
    *(unsigned int*)&p_->r2 = __builtin_bswap32(g_psyz_gte.rgb2); \
} while (0)

/* GTE_WORK_* and GTE_KAWAI_* Big-Endian safe inline overrides */
#undef GTE_WORK_LDRT01
#define GTE_WORK_LDRT01(r12, r13, r14, r15) do { \
    unsigned int w0_ = (unsigned int)(r12), w1_ = (unsigned int)(r13); \
    unsigned int w2_ = (unsigned int)(r14), w3_ = (unsigned int)(r15); \
    g_psyz_gte.m.m[0][0] = (short)(w0_ >> 16); g_psyz_gte.m.m[0][1] = (short)w0_; g_psyz_gte.m.m[0][2] = (short)(w1_ >> 16); \
    g_psyz_gte.m.m[1][0] = (short)(w2_ >> 16); g_psyz_gte.m.m[1][1] = (short)w2_; g_psyz_gte.m.m[1][2] = (short)(w3_ >> 16); \
} while (0)

#undef GTE_WORK_LDRT2
#define GTE_WORK_LDRT2(r1) do { \
    const SVECTOR* sv2_ = &((const SVECTOR*)(r1))[2]; \
    g_psyz_gte.m.m[2][0] = sv2_->vx; g_psyz_gte.m.m[2][1] = sv2_->vy; g_psyz_gte.m.m[2][2] = sv2_->vz; \
} while (0)

#undef GTE_WORK_LDIRRGB
#define GTE_WORK_LDIRRGB(r1) do { \
    unsigned int c_ = (unsigned int)(r1); \
    g_psyz_gte.ir1 = (short)((c_ >> 24) & 0xFF); \
    g_psyz_gte.ir2 = (short)((c_ >> 16) & 0xFF); \
    g_psyz_gte.ir3 = (short)((c_ >> 8) & 0xFF); \
} while (0)

#undef GTE_KAWAI_PRELOAD_V0
#define GTE_KAWAI_PRELOAD_V0(v) do { \
    const SVECTOR* kv_ = (const SVECTOR*)(v); \
    kawaiNextVertex[0] = ((unsigned int)(unsigned short)kv_->vx) | (((unsigned int)(unsigned short)kv_->vy) << 16); \
    kawaiNextVertex[1] = (unsigned int)(unsigned short)kv_->vz; \
} while (0)

#undef GTE_KAWAI_LOAD_PRELOADED_V0
#define GTE_KAWAI_LOAD_PRELOADED_V0() do { \
    g_psyz_gte.v0.vx = (short)(kawaiNextVertex[0] & 0xFFFF); \
    g_psyz_gte.v0.vy = (short)(kawaiNextVertex[0] >> 16); \
    g_psyz_gte.v0.vz = (short)(kawaiNextVertex[1] & 0xFFFF); \
} while (0)

#undef GTE_KAWAI_STORE_MAC2
#define GTE_KAWAI_STORE_MAC2(p) (*(int*)(p) = g_psyz_gte.mac2)
#undef GTE_KAWAI_STORE_MAC3
#define GTE_KAWAI_STORE_MAC3(p) (*(int*)(p) = g_psyz_gte.mac3)
#undef GTE_KAWAI_LOAD_IR_COLOR
#define GTE_KAWAI_LOAD_IR_COLOR(c) GTE_WORK_LDIRRGB(c)
#undef GTE_KAWAI_LOAD_COLOR_OFFSETS3
#define GTE_KAWAI_LOAD_COLOR_OFFSETS3(r, g, b) (g_psyz_gte.mac1 = (int)(r), g_psyz_gte.mac2 = (int)(g), g_psyz_gte.mac3 = (int)(b))

/* Compact compute ops inlined everywhere */
#undef gte_nclip
#define gte_nclip() n64_gte_nclip_inline()
#undef gte_nclip_b
#define gte_nclip_b() n64_gte_nclip_inline()
#undef gte_avsz3
#define gte_avsz3() n64_gte_avsz3_inline()
#undef gte_avsz3_b
#define gte_avsz3_b() n64_gte_avsz3_inline()
#undef gte_avsz4
#define gte_avsz4() n64_gte_avsz4_inline()
#undef gte_gpl0
#define gte_gpl0() n64_gte_gpl0_inline()
#undef GTE_KAWAI_GPL0_B
#define GTE_KAWAI_GPL0_B() n64_gte_gpl0_inline()
#undef GTE_KAWAI_GPL0_1
#define GTE_KAWAI_GPL0_1() n64_gte_gpl0_inline()
#undef GTE_KAWAI_GPL0_SPLIT
#define GTE_KAWAI_GPL0_SPLIT() n64_gte_gpl0_inline()
#undef GTE_KAWAI_GPL0_SPLIT1
#define GTE_KAWAI_GPL0_SPLIT1() n64_gte_gpl0_inline()
#undef gte_gpf0
#define gte_gpf0() n64_gte_gpf_inline(0, 0)
#undef gte_gpf0_b
#define gte_gpf0_b() n64_gte_gpf_inline(0, 0)
#undef gte_gpf12
#define gte_gpf12() n64_gte_gpf_inline(12, 0)
#undef gte_gpf12_b
#define gte_gpf12_b() n64_gte_gpf_inline(12, 0)
#undef gte_gpf12_nop
#define gte_gpf12_nop() n64_gte_gpf_inline(12, 0)

/* Direct non-switch calls for remaining GTE commands (eliminates Psyz_GteCommand everywhere) */
#undef gte_rtv1
#define gte_rtv1() Psyz_GteRtv1()
#undef gte_rtv1_b
#define gte_rtv1_b() Psyz_GteRtv1()
#undef gte_rtv2
#define gte_rtv2() Psyz_GteRtv2()
#undef gte_rtv2_b
#define gte_rtv2_b() Psyz_GteRtv2()
#undef gte_rtv0_b
#define gte_rtv0_b() gte_rtv0()
#undef gte_rtv0tr
#define gte_rtv0tr() gte_rt()
#undef GTE_KAWAI_RTV0TR_B
#define GTE_KAWAI_RTV0TR_B() gte_rt()
#undef gte_rtv1tr
#define gte_rtv1tr() Psyz_GteRtv1tr()
#undef gte_rtv2tr
#define gte_rtv2tr() Psyz_GteRtv2tr()
#undef gte_rtirtr
#define gte_rtirtr() Psyz_GteRtirtr()
#undef gte_rtir_sf0
#define gte_rtir_sf0() Psyz_GteRtirSf0()
#undef gte_rtv0bk
#define gte_rtv0bk() Psyz_GteRtv0bk()
#undef gte_rtv1bk
#define gte_rtv1bk() Psyz_GteRtv1bk()
#undef gte_rtv2bk
#define gte_rtv2bk() Psyz_GteRtv2bk()
#undef gte_rtirbk
#define gte_rtirbk() Psyz_GteRtirbk()
#undef gte_ll
#define gte_ll() Psyz_GteLl()
#undef gte_llv0
#define gte_llv0() Psyz_GteLlv0()
#undef gte_llv0_b
#define gte_llv0_b() gte_llv0()
#undef gte_llv0_nop
#define gte_llv0_nop() gte_llv0()
#undef gte_llv1
#define gte_llv1() Psyz_GteLlv1()
#undef gte_llv1_b
#define gte_llv1_b() Psyz_GteLlv1()
#undef gte_llv2
#define gte_llv2() Psyz_GteLlv2()
#undef gte_llv2_b
#define gte_llv2_b() Psyz_GteLlv2()
#undef gte_llir
#define gte_llir() Psyz_GteLlir()
#undef gte_llv0tr
#define gte_llv0tr() Psyz_GteLlv0tr()
#undef gte_llv1tr
#define gte_llv1tr() Psyz_GteLlv1tr()
#undef gte_llv2tr
#define gte_llv2tr() Psyz_GteLlv2tr()
#undef gte_llirtr
#define gte_llirtr() Psyz_GteLlirtr()
#undef gte_llv0bk
#define gte_llv0bk() Psyz_GteLlv0bk()
#undef gte_llv1bk
#define gte_llv1bk() Psyz_GteLlv1bk()
#undef gte_llv2bk
#define gte_llv2bk() Psyz_GteLlv2bk()
#undef gte_llirbk
#define gte_llirbk() Psyz_GteLlirbk()
#undef gte_lc
#define gte_lc() Psyz_GteLc()
#undef gte_lcv0
#define gte_lcv0() Psyz_GteLcv0()
#undef gte_lcv1
#define gte_lcv1() Psyz_GteLcv1()
#undef gte_lcv2
#define gte_lcv2() Psyz_GteLcv2()
#undef gte_lcv0tr
#define gte_lcv0tr() Psyz_GteLcv0tr()
#undef gte_lcv1tr
#define gte_lcv1tr() Psyz_GteLcv1tr()
#undef gte_lcv2tr
#define gte_lcv2tr() Psyz_GteLcv2tr()
#undef gte_lcirtr
#define gte_lcirtr() Psyz_GteLcirtr()
#undef gte_lcv0bk
#define gte_lcv0bk() Psyz_GteLcv0bk()
#undef gte_lcv1bk
#define gte_lcv1bk() Psyz_GteLcv1bk()
#undef gte_lcv2bk
#define gte_lcv2bk() Psyz_GteLcv2bk()
#undef gte_lcirbk
#define gte_lcirbk() Psyz_GteLcirbk()
#undef gte_dpcl
#define gte_dpcl() Psyz_GteDpcl()
#undef gte_dpcl_b
#define gte_dpcl_b() Psyz_GteDpcl()
#undef gte_dpct
#define gte_dpct() Psyz_GteDpct()
#undef gte_intpl
#define gte_intpl() Psyz_GteIntpl()
#undef gte_sqr12
#define gte_sqr12() Psyz_GteSqr12()
#undef gte_sqr0
#define gte_sqr0() Psyz_GteSqr0()
#undef gte_ncs
#define gte_ncs() Psyz_GteNcs()
#undef gte_nct
#define gte_nct() Psyz_GteNct()
#undef gte_ncds
#define gte_ncds() Psyz_GteNcds()
#undef gte_ncdt
#define gte_ncdt() Psyz_GteNcdt()
#undef gte_ncct
#define gte_ncct() Psyz_GteNcct()
#undef gte_cdp
#define gte_cdp() Psyz_GteCdp()
#undef gte_cc
#define gte_cc() Psyz_GteCc()
#undef gte_op0
#define gte_op0() Psyz_GteOp0()
#undef gte_op12
#define gte_op12() Psyz_GteOp12()
#undef gte_gpl12
#define gte_gpl12() Psyz_GteGpl12()
#undef gte_rtpt_b
#define gte_rtpt_b() gte_rtpt()
#undef gte_rtps_nop
#define gte_rtps_nop() gte_rtps()

/* Hot-file full compute inlining (enabled via #define N64_GTE_INLINE_COMPUTE) */
#ifdef N64_GTE_INLINE_COMPUTE
#undef gte_rtir
#define gte_rtir() n64_gte_rtir_inline()
#undef gte_rt
#define gte_rt() n64_gte_rt_inline()
#undef gte_rtv0
#define gte_rtv0() n64_gte_rtv0_inline()
#undef gte_llv0
#define gte_llv0() n64_gte_llv0_inline()
#undef gte_lcir
#define gte_lcir() n64_gte_lcir_inline()
#undef gte_nccs
#define gte_nccs() n64_gte_nccs_inline()
#undef gte_rtps
#define gte_rtps() n64_gte_rtps_inline()
#undef gte_rtpt
#define gte_rtpt() n64_gte_rtpt_inline()
#endif

#endif /* !PSYZ_LIBGTE_IMPL */
