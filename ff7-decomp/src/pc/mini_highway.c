// Native build only: the hand-written GTE routines of the highway minigame
// that its C calls (asm/us/mini/highway/highway_gte.s, which config/us.yaml
// keeps as an asm segment). Each one follows its instructions with the PSY-Z
// GTE and writes the primitives through their members, since a native
// primitive tag is 4 bytes larger.
#include "mini/highway.h"
#include "../mini/highway/highway_private.h"
#include "mini_gte.h"
#ifdef N64
#include "mini_gte_fast.h"
#endif

extern s16 D_800B43C8[][2];

// The model triangles, depth-cued: the same routine as jet's JetDrawModelTris.
POLY_G3* func_800B3BFC(JetModelDrawArgs* args) {
    JetTriangle* tri = args->tris;
    POLY_G3* prim = args->prim;
    s32 n = args->model->triCount;

#ifdef N64
    MiniXform x;

    MiniXformLoad(&x);
    do {
        prim = MiniFastDrawG3(&x, tri, prim, args->ot, 0, 0x1000);
        tri++;
    } while (--n != 0);
#else
    do {
        prim = MiniGteDrawG3(tri, prim, args->ot, 0, 0x1000);
        tri++;
    } while (--n != 0);
#endif
    return prim;
}

// The model triangles that face the camera, with their colours as they are,
// all on the first ordering-table entry.
POLY_G3* func_800B3D28(JetModelDrawArgs* args) {
    JetTriangle* tri = args->tris;
    POLY_G3* prim = args->prim;
    s32 n = args->model->triCount;

    do {
        MiniGteLoadV(0, &tri->v0);
        gte_rtps();
        MiniGteLoadV(0, &tri->v1);
        gte_rtps();
        MiniGteLoadV(0, &tri->v2);
        gte_rtps();
        gte_nclip();
        if ((s32)Psyz_GteDataRead(GTE_MAC0) >= 0) {
            *(u32*)&prim->x0 = Psyz_GteDataRead(GTE_SXY0);
            *(u32*)&prim->x1 = Psyz_GteDataRead(GTE_SXY1);
            *(u32*)&prim->x2 = Psyz_GteDataRead(GTE_SXY2);
            *(u32*)&prim->r2 = *(u32*)&tri->c2;
            *(u32*)&prim->r1 = *(u32*)&tri->c1;
            *(u32*)&prim->r0 = *(u32*)&tri->c0;
            setlen(prim, 6);
            addPrim(args->ot, prim);
            prim++;
        }
        tri++;
    } while (--n != 0);
    return prim;
}

// One textured, semi-transparent triangle of a quad record: three corners,
// then the words of its texture coordinates, page and palette (0x1C to 0x24).
// It returns the next free primitive, or the same one when the triangle faces
// away (or, with depth, when its depth is 0 or less).
static POLY_FT3* HighwayDrawQuadTri(JetQuad* quad, POLY_FT3* prim, OT_TYPE* ot, s32 depth) {
    u32* words = (u32*)quad;
    s32 otz;

#ifdef N64
    MiniXform x;
    MiniVtx a;
    MiniVtx b;
    MiniVtx c;

    MiniXformLoad(&x);
    MiniRtp(&x, (SVECTOR*)&words[0], &a);
    MiniRtp(&x, (SVECTOR*)&words[2], &b);
    MiniRtp(&x, (SVECTOR*)&words[4], &c);
    if (MiniNclip(&a, &b, &c) < 0) {
        return prim;
    }
    otz = 0;
    if (depth) {
        otz = MiniAvsz3(&x, &a, &b, &c);
        if (otz <= 0) {
            return prim;
        }
    }
    prim->x0 = a.sx;
    prim->y0 = a.sy;
    prim->x1 = b.sx;
    prim->y1 = b.sy;
    prim->x2 = c.sx;
    prim->y2 = c.sy;
#else
    MiniGteLoadV(0, (SVECTOR*)&words[0]);
    MiniGteLoadV(1, (SVECTOR*)&words[2]);
    MiniGteLoadV(2, (SVECTOR*)&words[4]);
    gte_rtpt();
    gte_nclip();
    if ((s32)Psyz_GteDataRead(GTE_MAC0) < 0) {
        return prim;
    }
    gte_avsz3();
    otz = 0;
    if (depth) {
        otz = Psyz_GteDataRead(GTE_OTZ);
        if (otz <= 0) {
            return prim;
        }
    }
    *(u32*)&prim->x0 = Psyz_GteDataRead(GTE_SXY0);
    *(u32*)&prim->x1 = Psyz_GteDataRead(GTE_SXY1);
    *(u32*)&prim->x2 = Psyz_GteDataRead(GTE_SXY2);
#endif
    *(u32*)&prim->r0 = PS1_RGBA32(0x26808080);
    *(u32*)&prim->u0 = words[7];
    *(u32*)&prim->u1 = words[8];
    *(u32*)&prim->u2 = words[9];
    setlen(prim, 7);
    addPrim(&ot[otz], prim);
    return prim + 1;
}

POLY_FT3* func_800B3EC0(JetQuad* quad, POLY_FT3* prim, OT_TYPE* ot) { return HighwayDrawQuadTri(quad, prim, ot, 0); }

POLY_FT3* func_800B404C(JetQuad* quad, POLY_FT3* prim, OT_TYPE* ot) { return HighwayDrawQuadTri(quad, prim, ot, 1); }

// csqrt of main's Psy-Q code (asm/us/main/psxsdk/libgte/cor_05.s): the square
// root of a 20.12 number by hyperbolic CORDIC, step for step. csqrt_1 takes
// the input scaled into its range and runs steps 1 to 6, step 4 twice.
static s32 PsyqCsqrtSteps(s32 a) {
    s32 x[7];
    s32 y[7];
    s32 x3;
    s32 j;

    x[0] = a + 0x5D50AD;
    y[0] = a - 0x5D50AD;
    for (j = 1; j < 7; j++) {
        if (j == 4) {
            x3 = x[3];
            if (y[3] >= 0) {
                x[3] = x3 - (y[3] >> 4);
                y[3] = y[3] - (x3 >> 4);
            } else {
                x[3] = x3 + (y[3] >> 4);
                y[3] = y[3] + (x3 >> 4);
            }
        }
        if (y[j - 1] >= 0) {
            x[j] = x[j - 1] - (y[j - 1] >> j);
            y[j] = y[j - 1] - (x[j - 1] >> j);
        } else {
            x[j] = x[j - 1] + (y[j - 1] >> j);
            y[j] = y[j - 1] + (x[j - 1] >> j);
        }
    }
    return x[6];
}

long PsyqCsqrt(long a) {
    s32 value = a;
    s32 shift;

    if (value == 0) {
        return 0;
    }
    // Lzc: the count of leading bits equal to the sign bit, from the GTE
    Psyz_GteDataWrite(30, value);
    shift = 8 - (s32)Psyz_GteDataRead(31);
    if (shift >= 0) {
        shift >>= 1;
        value >>= shift * 2;
    } else {
        shift = (shift >> 1) + 1;
        value = (u32)value << -(shift * 2);
    }
    shift -= 6;
    if (shift >= 0) {
        return (u32)PsyqCsqrtSteps(value) << shift;
    }
    return PsyqCsqrtSteps(value) >> -shift;
}

#ifdef N64
// The disc files keep their PS1 byte order: swap what highway reads as
// halfwords or words. main loads the overlay and the assets again at every
// launch, so this runs exactly once per load.
static void Swap16(u32 from, u32 to) {
    u16* p;

    for (p = (u16*)from; p < (u16*)to; p++) {
        *p = __builtin_bswap16(*p);
    }
}

static void Swap32(void* p) { *(u32*)p = __builtin_bswap32(*(u32*)p); }

// the meshes and animations that several models share are swapped once
#define SWAP_SEEN 2048

static s32 SwapOnce(void** seen, s32* count, void* data) {
    s32 i;

    for (i = 0; i < *count; i++) {
        if (seen[i] == data) {
            return 0;
        }
    }
    assert(*count < SWAP_SEEN);
    seen[(*count)++] = data;
    return 1;
}

// H_KAWAI.BIN: field-format models whose pointers are PS1 addresses of the
// file at 0x801A0000 (as N64_SwapPartAndAnimHeaders, field_model.c).
static void SwapKawaiModels(void) {
    HighwayKawaiHeader* header = (HighwayKawaiHeader*)0x801A0000;
    FieldModelEntry* model;
    FieldModelPart* part;
    FieldModelAnimation* anim;
    static void* seen[SWAP_SEEN]; // in the overlay's bss
    s32 seenCount = 0;
    u32* poly;
    s32 m;
    u32 i;
    u32 n;

    Swap32(&header->models);
    for (m = 0; m < header->count; m++) {
        model = &header->models[m];
        Swap32(&model->translationX);
        Swap32(&model->translationY);
        Swap32(&model->translationZ);
        model->scale = __builtin_bswap16(model->scale);
        model->partsOffset = __builtin_bswap16(model->partsOffset);
        model->animationOffset = __builtin_bswap16(model->animationOffset);
        Swap32(&model->modelData);
        Swap32(&model->partMatrices);
        for (i = 0; i < model->boneCount; i++) {
            u16* length = (u16*)(model->modelData + i * 4);
            if (SwapOnce(seen, &seenCount, length)) {
                *length = __builtin_bswap16(*length);
            }
        }
        part = (FieldModelPart*)(model->modelData + model->partsOffset);
        for (i = 0; i < model->partCount; i++, part++) {
            if (!SwapOnce(seen, &seenCount, part)) {
                continue;
            }
            part->polygonsOffset = __builtin_bswap16(part->polygonsOffset);
            part->texCoordsOffset = __builtin_bswap16(part->texCoordsOffset);
            part->texturesOffset = __builtin_bswap16(part->texturesOffset);
            part->textureFlagsOffset = __builtin_bswap16(part->textureFlagsOffset);
            part->packetBufferSize = __builtin_bswap16(part->packetBufferSize);
            Swap32(&part->data);
            Swap32(&part->packets);
            if (!part->data || !SwapOnce(seen, &seenCount, part->data)) {
                continue;
            }
            Swap32(part->data);
            Swap16((u32)part->data + 4, (u32)part->data + 4 + part->vertexCount * 8);
            for (n = 0; n < part->textureCount; n++) {
                Swap32((u32*)(part->data + part->texturesOffset) + n);
            }
            // of each polygon, the vertex and texture coordinate indices;
            // the colours between them are bytes
            poly = (u32*)(part->data + part->polygonsOffset);
            for (n = 0; n < part->polyGT4Count; n++, poly += 6) {
                Swap32(&poly[0]);
                Swap32(&poly[5]);
            }
            for (n = 0; n < part->polyGT3Count; n++, poly += 5) {
                Swap32(&poly[0]);
                Swap32(&poly[4]);
            }
            for (n = 0; n < part->polyFT4Count + part->polyFT3Count; n++, poly += 3) {
                Swap32(&poly[0]);
                Swap32(&poly[2]);
            }
            for (n = 0; n < part->polyF3Count + part->polyF4Count; n++, poly += 2) {
                Swap32(&poly[0]);
            }
            for (n = 0; n < part->polyG3Count; n++, poly += 4) {
                Swap32(&poly[0]);
            }
            for (n = 0; n < part->polyG4Count; n++, poly += 5) {
                Swap32(&poly[0]);
            }
        }
        anim = (FieldModelAnimation*)(model->modelData + model->animationOffset);
        for (i = 0; i < model->animationCount; i++, anim++) {
            if (!SwapOnce(seen, &seenCount, anim)) {
                continue;
            }
            anim->frameCount = __builtin_bswap16(anim->frameCount);
            anim->translationOffset = __builtin_bswap16(anim->translationOffset);
            anim->staticTranslationsOffset = __builtin_bswap16(anim->staticTranslationsOffset);
            anim->rotationOffset = __builtin_bswap16(anim->rotationOffset);
            Swap32(&anim->data);
            if (!anim->data || !SwapOnce(seen, &seenCount, anim->data)) {
                continue;
            }
            Swap32(anim->data);
            Swap16((u32)anim->data + anim->translationOffset,
                   (u32)anim->data + anim->translationOffset + anim->frameCount * anim->translationCount * 2);
            Swap16((u32)anim->data + anim->staticTranslationsOffset,
                   (u32)anim->data + anim->staticTranslationsOffset + anim->staticTranslationCount * 2);
        }
    }
}

// H_XBIN.BIN at 0x80120000 (the addresses of highway.c's tables). The music
// at its start is read as bytes by akao.c, and the prop patterns are bytes.
static void SwapXbin(void) {
    static const u32 propScripts[2][2] = {{0x80191160, 0x80192F9C}, {0x80194384, 0x80195FB0}};
    static const u32 commands[2][2] = {{0x80192F9C, 0x801932C0}, {0x80195FB0, 0x801962BC}};
    static const u32 events[2][2] = {{0x801933D0, 0x80193460}, {0x801963CC, 0x80196454}};
    s32* lengths = (s32*)0x80196454;
    s32* offsets = (s32*)0x8019647C;
    u32 pathEnd = 0;
    u32 a;
    s32 i;

    // model info, then the triangles' vertices
    Swap16(0x8012200C, 0x80123104);
    for (a = 0x80123104; a < 0x8018D1CC; a += 36) {
        Swap16(a, a + 24);
    }
    // quads: the vertices, and the palette and page halfwords
    for (a = 0x8018D1CC; a < 0x8019023C; a += 40) {
        Swap16(a, a + 24);
        Swap16(a + 30, a + 32);
        Swap16(a + 34, a + 36);
    }
    for (i = 0; i < 2; i++) {
        Swap16(propScripts[i][0], propScripts[i][1]);
        for (a = commands[i][0]; a < commands[i][1]; a += 12) {
            Swap16(a + 2, a + 12);
        }
        for (a = events[i][0]; a < events[i][1]; a += 4) {
            Swap32((void*)a);
        }
    }
    for (i = 0; i < 10; i++) {
        Swap32(&lengths[i]);
        Swap32(&offsets[i]);
        if (offsets[i] + lengths[i] * 8 > pathEnd) {
            pathEnd = offsets[i] + lengths[i] * 8;
        }
    }
    Swap16(0x801964A4, 0x801964A4 + pathEnd);
}

void N64_HighwaySwapData(void) {
    // sine and cosine by byte angle, in the overlay's own data
    Swap16((u32)D_800B43C8, (u32)D_800B43C8 + 256 * 4);
    SwapKawaiModels();
    SwapXbin();
}
#endif
