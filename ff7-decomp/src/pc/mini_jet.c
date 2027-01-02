// Native build only: the hand-written GTE routines of the jet minigame
// (src/mini/jet/jet_gte.s), which the PS1 build assembles into the overlay's
// .data. They stay assembly there; here each one follows its instructions with
// the PSY-Z GTE, register by register, and writes the primitives through their
// members, since a native primitive tag is 4 bytes larger.
#include "mini/jet.h"
#include "../mini/jet/jet_private.h"
#include "mini_gte.h"

// A screen position as jet.c reads it: x in the low half, y in the high one.
// The big-endian GTE packs x high, as a primitive's x and y members lie.
static u_long ReadPs1XY(s32 reg) {
    u32 xy = Psyz_GteDataRead(reg);
#ifdef N64
    xy = (xy >> 16) | (xy << 16);
#endif
    return xy;
}

void JetProject3Points(SVECTOR* points, u_long* screen) {
    MiniGteLoadV(0, &points[0]);
    MiniGteLoadV(1, &points[1]);
    MiniGteLoadV(2, &points[2]);
    gte_rtpt();
    screen[0] = ReadPs1XY(GTE_SXY0);
    screen[1] = ReadPs1XY(GTE_SXY1);
    screen[2] = ReadPs1XY(GTE_SXY2);
}

// Five points: the second RTPT stores two of its three results.
void JetProject6Points(SVECTOR* points, u_long* screen) {
    JetProject3Points(points, screen);
    MiniGteLoadV(0, &points[3]);
    MiniGteLoadV(1, &points[4]);
    MiniGteLoadV(2, &points[5]);
    gte_rtpt();
    screen[3] = ReadPs1XY(GTE_SXY0);
    screen[4] = ReadPs1XY(GTE_SXY1);
}

static void* JetDrawModel(JetModelDrawArgs* args, s32 shift) {
    JetTriangle* tri = args->tris;
    POLY_G3* prim = args->prim;
    s32 n = args->model->triCount;

    // the PS1 loop tests the count after the first triangle
    do {
        prim = MiniGteDrawG3(tri, prim, args->ot, shift, 0x1000);
        tri++;
    } while (--n != 0);
    return prim;
}

void* JetDrawModelTris(JetModelDrawArgs* args) { return JetDrawModel(args, 0); }

// The same with the depth divided by 16: the UI models sit in front of the scene.
void* JetDrawModelTrisUI(JetModelDrawArgs* args) { return JetDrawModel(args, 4); }

POLY_G3* JetDrawTriangle(JetTriangle* arg0, POLY_G3* arg1, OT_TYPE* arg2, JetTriangle* arg3) {
    return MiniGteDrawG3(arg0, arg1, arg2, 0, 0xFA0);
}

// One quad of the track: left[0], right[1] and left[8], then right[9] for the
// fourth corner, textured and depth-cued grey.
POLY_FT4* JetDrawTrackQuad(SVECTOR* arg0, POLY_FT4* arg1, OT_TYPE* arg2, SVECTOR* arg3) {
    s32 otz;

    MiniGteLoadV(0, &arg0[0]);
    MiniGteLoadV(1, &arg3[1]);
    MiniGteLoadV(2, &arg0[8]);
    gte_rtpt();
    gte_avsz3();
    otz = Psyz_GteDataRead(GTE_OTZ);
    if (otz <= 0 || otz > 0xFA0) {
        return arg1;
    }
    *(u32*)&arg1->x0 = Psyz_GteDataRead(GTE_SXY0);
    *(u32*)&arg1->x1 = Psyz_GteDataRead(GTE_SXY1);
    *(u32*)&arg1->x2 = Psyz_GteDataRead(GTE_SXY2);
    MiniGteLoadV(0, &arg3[9]);
    gte_rtps();
    *(u32*)&arg1->x3 = Psyz_GteDataRead(GTE_SXY2);
    Psyz_GteDataWrite(GTE_RGBC, PS1_RGBA32(0x808080));
    gte_dpcs();
    *(u32*)&arg1->r0 = Psyz_GteDataRead(GTE_RGB2);
    arg1->code = 0x2C;
    // u, v and the clut, tpage or padding halfword
    *(u32*)&arg1->u0 = PS1_UVCLUT32(0x78010000);
    *(u32*)&arg1->u1 = PS1_UVCLUT32(0x2C001F);
    *(u32*)&arg1->u2 = PS1_UVCLUT32(0x1F00);
    *(u32*)&arg1->u3 = PS1_UVCLUT32(0x1F1F);
    setlen(arg1, 9);
    addPrim(&arg2[otz], arg1);
    return arg1 + 1;
}

#ifdef N64
// The disc files keep their PS1 byte order (TEX.BIN's TIM headers are read by
// ReadTIM, which takes that order). main loads them again at every launch.
static void Swap16(const void* from, const void* to) {
    u16* p;

    for (p = (u16*)from; p < (const u16*)to; p++) {
        *p = __builtin_bswap16(*p);
    }
}

static void Swap32(const void* from, const void* to) {
    u32* p;

    for (p = (u32*)from; p < (const u32*)to; p++) {
        *p = __builtin_bswap32(*p);
    }
}

// TEXADR.BIN: ten TIM pointers
void N64_JetSwapTexAdr(u_long** tims) { Swap32(tims, tims + 10); }

// XBINADR.BIN and the streams of XBIN2.BIN, which lie in the order of the
// pointers. The music and the spawn counts are bytes; there are no quads.
void N64_JetSwapXbin(JetXbinAdr* adr) {
    JetObjectSpawn* spawn;
    JetTriangle* tri;

    Swap32(adr, adr + 1);
    // model info, the track add and remove lists, the track's paths
    Swap16(adr->modelInfo, adr->trackPathOffsets);
    Swap32(adr->trackPathOffsets, adr->trackRotations);
    // rotations, the triangle add and remove lists
    Swap16(adr->trackRotations, adr->triangles);
    for (tri = adr->triangles; tri < (JetTriangle*)adr->objectPaths; tri++) {
        Swap16(tri, &tri->c0);
    }
    Swap16(adr->objectPaths, adr->objectPathOffsets);
    Swap32(adr->objectPathOffsets, adr->spawns);
    for (spawn = adr->spawns; spawn < (JetObjectSpawn*)adr->spawnCounts; spawn++) {
        Swap16(spawn, &spawn->pathIndex);
        Swap32(&spawn->pathIndex, spawn + 1);
    }
}
#endif
