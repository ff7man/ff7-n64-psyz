#ifndef MINI_GTE_FAST_H
#define MINI_GTE_FAST_H
// N64: the transform, cull and depth cue of the minigames' model triangles
// without the GTE emulation's flags and register file. A scenery-heavy frame
// transforms a few thousand vertices, and the emulated path is the largest
// cost in it. The results are those of RTPS, NCLIP, AVSZ3 and DPCS. The GTE's
// result registers are left as they were: the callers read none of them.
#include <psyz/gte_inline_n64.h>

typedef struct {
    s32 m[3][3];
    long long t[3];
    s32 ofx, ofy, h, dqa, dqb, zsf3;
    s32 far[3];
} MiniXform;

typedef struct {
    s32 sx, sy, sz, div;
} MiniVtx;

static inline void MiniXformLoad(MiniXform* x) {
    s32 i;
    s32 j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            x->m[i][j] = g_psyz_gte.m.m[i][j];
        }
        x->t[i] = (long long)g_psyz_gte.m.t[i] << 12;
        x->far[i] = g_psyz_gte.l2.t[i];
    }
    x->ofx = g_psyz_gte.ofx;
    x->ofy = g_psyz_gte.ofy;
    x->h = g_psyz_gte.h;
    x->dqa = g_psyz_gte.dqa;
    x->dqb = g_psyz_gte.dqb;
    x->zsf3 = g_psyz_gte.zsf3;
}

static inline s32 MiniClamp(s32 v, s32 lo, s32 hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline void MiniRtp(const MiniXform* x, const SVECTOR* v, MiniVtx* out) {
    s32 vx = v->vx;
    s32 vy = v->vy;
    s32 vz = v->vz;
    s32 ir1 = (s32)((x->t[0] + x->m[0][0] * vx + (long long)(x->m[0][1] * vy) + x->m[0][2] * vz) >> 12);
    s32 ir2 = (s32)((x->t[1] + x->m[1][0] * vx + (long long)(x->m[1][1] * vy) + x->m[1][2] * vz) >> 12);
    s32 sz = (s32)((x->t[2] + x->m[2][0] * vx + (long long)(x->m[2][1] * vy) + x->m[2][2] * vz) >> 12);
    s32 div;

    ir1 = MiniClamp(ir1, -0x8000, 0x7FFF);
    ir2 = MiniClamp(ir2, -0x8000, 0x7FFF);
    sz = MiniClamp(sz, 0, 0xFFFF);
    div = (u32)x->h >= (u32)sz * 2 ? 0x1FFFF : n64_gte_divide_u16(x->h, sz);
    out->sz = sz;
    out->div = div;
    out->sx = MiniClamp(x->ofx + (s32)(((long long)div * ir1) >> 16), -0x400, 0x3FF);
    out->sy = MiniClamp(x->ofy + (s32)(((long long)div * ir2) >> 16), -0x400, 0x3FF);
}

// the fog amount (IR0) of a transformed vertex
static inline s32 MiniFog(const MiniXform* x, const MiniVtx* v) {
    return MiniClamp((s32)(((long long)v->div * x->dqa + x->dqb) >> 12), 0, 0x1000);
}

static inline s32 MiniNclip(const MiniVtx* a, const MiniVtx* b, const MiniVtx* c) {
    return a->sx * (b->sy - c->sy) + b->sx * (c->sy - a->sy) + c->sx * (a->sy - b->sy);
}

static inline s32 MiniAvsz3(const MiniXform* x, const MiniVtx* a, const MiniVtx* b, const MiniVtx* c) {
    return MiniClamp((x->zsf3 * (a->sz + b->sz + c->sz)) >> 12, 0, 0xFFFF);
}

// DPCS: three colour bytes towards the far colour; the code byte is kept
static inline void MiniDepthCue(const MiniXform* x, u8* out, const u8* in, s32 fog) {
    s32 i;

    for (i = 0; i < 3; i++) {
        s32 c = in[i];
        s32 d = MiniClamp(x->far[i] - (c << 4), -0x8000, 0x7FFF);

        out[i] = MiniClamp(((c << 16) + fog * d) >> 16, 0, 0xFF);
    }
    out[3] = in[3];
}

// MiniGteDrawG3 of mini_gte.h
static inline POLY_G3* MiniFastDrawG3(const MiniXform* x, const JetTriangle* tri, POLY_G3* prim, OT_TYPE* ot,
                                      s32 shift, s32 max) {
    MiniVtx a;
    MiniVtx b;
    MiniVtx c;
    s32 otz;

    MiniRtp(x, &tri->v0, &a);
    MiniRtp(x, &tri->v1, &b);
    MiniRtp(x, &tri->v2, &c);
    if (MiniNclip(&a, &b, &c) < 0) {
        return prim;
    }
    otz = MiniAvsz3(x, &a, &b, &c) >> shift;
    if (otz <= 0 || otz > max) {
        return prim;
    }
    prim->x0 = a.sx;
    prim->y0 = a.sy;
    prim->x1 = b.sx;
    prim->y1 = b.sy;
    prim->x2 = c.sx;
    prim->y2 = c.sy;
    MiniDepthCue(x, &prim->r0, (const u8*)&tri->c0, MiniFog(x, &a));
    MiniDepthCue(x, &prim->r1, (const u8*)&tri->c1, MiniFog(x, &b));
    MiniDepthCue(x, &prim->r2, (const u8*)&tri->c2, MiniFog(x, &c));
    setlen(prim, 6);
    addPrim(&ot[otz], prim);
    return prim + 1;
}

#endif
