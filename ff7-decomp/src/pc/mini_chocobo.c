// N64: the chocobo overlay and its CHOCOBO.DAT pieces keep their PS1 byte
// order. Swap what the race reads as halfwords or words; pixels, palettes,
// colours, texture coordinates and the sound data stay as they are.
#ifdef N64
#include <game.h>
#include <assert.h>
#include "mini/chocobo.h"

extern u8 D_800B1250[], D_800B1254[], D_800B12E8[], D_800B1348[], D_800B1350[], D_800B1358[], D_800B135C[];
extern u8 D_800B13A0[], D_800B13B4[], D_800B1448[], D_800B1460[], D_800B14A0[], D_800B14A8[], D_800B14AC[];
extern u8 D_800B14B0[], D_800B14CC[], D_800B14E4[], D_800B15A4[];

static void Swap16(void* p, s32 count) {
    u16* h = p;

    for (; count > 0; count--, h++) {
        *h = __builtin_bswap16(*h);
    }
}

static void Swap32(void* p, s32 count) {
    u32* w = p;

    for (; count > 0; count--, w++) {
        *w = __builtin_bswap32(*w);
    }
}

// the halfwords [from, to) of each of the records
static void SwapRecords(u8* p, s32 count, s32 size, s32 from, s32 to) {
    for (; count > 0; count--, p += size) {
        Swap16(p + from, (to - from) / 2);
    }
}

// The tables in the overlay's file, which is decompressed again at every launch.
void N64_ChocoboSwapOverlay(void) {
    static s32 done; // in the overlay's bss

    if (done) {
        return;
    }
    done = 1;
    // where the rotation for a model's parts goes: the scratchpad
    *(void**)D_800B1250 = getScratchAddr(0);
    Swap32(D_800B1254, 1);
    Swap16(D_800B12E8, 0x60 / 2); // class stats
    Swap16(D_800B1348, 4);
    Swap16(D_800B1350, 4);
    Swap32(D_800B1358, 1);
    Swap16(D_800B135C, 0x14 / 2); // camera views
    Swap32(D_800B13A0, 5);
    Swap32(D_800B13B4, 7);
    Swap32(D_800B1448, 6);
    Swap32(D_800B1460, 16);
    Swap16(D_800B14A0, 4);
    Swap32(D_800B14A8, 1);
    Swap32(D_800B14AC, 1);
    Swap32(D_800B14B0, 1);
    Swap32(D_800B14CC, 6);
    Swap16(D_800B14E4, 15 * 4); // bet slots
    Swap32(D_800B15A4, 1);
}

// ChocoboTrack at 0x80110000: the header's words, then the tables in the file's
// order (segPrims, prims, segments, quads, triangles, ..., sounds).
static void SwapTrack(u8* end) {
    u32* h = (u32*)0x80110000;
    u16 nTris;
    s32 i;

    for (i = 0; i < 18; i++) {
        if (i != 9) {
            Swap32(&h[i], 1);
        }
    }
    Swap16(&h[9], 1);
    nTris = *(u16*)&h[9];
    Swap16((void*)h[7], (h[8] - h[7]) / 2);
    Swap32((void*)h[8], (h[2] - h[8]) / 4);
    SwapRecords((u8*)h[2], h[0], 0x18, 0, 0x10);                   // segments
    SwapRecords((u8*)h[4], (h[6] - h[4]) / 0x28, 0x28, 0, 0x20);   // quads
    SwapRecords((u8*)h[6], (h[10] - h[6]) / 0x1C, 0x1C, 0, 0x18);  // track triangles
    SwapRecords((u8*)h[10], nTris, 0x24, 0, 0x18);                 // scenery triangles
    SwapRecords((u8*)h[12], (h[14] - h[12]) / 0x16, 0x16, 0, 0xE); // sprites
    SwapRecords((u8*)h[14], (h[16] - h[14]) / 0x14, 0x14, 2, 0x14); // events
    SwapRecords((u8*)h[16], h[15], 0x10, 0, 0xC);                  // nodes
    SwapRecords((u8*)h[17], (end - (u8*)h[17]) / 0x10, 0x10, 0, 0xE); // sounds
}

// meshes and animations that several models share are swapped once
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

static void SwapPart(u8* part, void** seen, s32* seenCount) {
    static const u8 polySize[8] = {24, 20, 12, 12, 8, 8, 16, 20}; // GT4 GT3 FT4 FT3 F3 F4 G3 G4
    u16 polygons;
    u16 textures;
    u16 textureFlags;
    u8* verts;
    u32* poly;
    s32 type;
    s32 n;

    Swap16(part + 0xE, 5);
    Swap32(part + 0x18, 2);
    polygons = *(u16*)(part + 0xE);
    textures = *(u16*)(part + 0x12);
    textureFlags = *(u16*)(part + 0x14);
    verts = *(u8**)(part + 0x18);
    if (!SwapOnce(seen, seenCount, verts)) {
        return;
    }
    Swap32(verts, 1);
    Swap16(verts + 4, part[2] * 4);
    // of each polygon, the vertex indices and (textured) texture coordinate
    // indices; the colours between them are bytes
    poly = (u32*)(verts + polygons);
    for (type = 0; type < 8; type++) {
        for (n = part[4 + type]; n > 0; n--, poly = (u32*)((u8*)poly + polySize[type])) {
            Swap32(poly, 1);
            if (type < 4) {
                Swap32((u8*)poly + polySize[type] - 4, 1);
            }
        }
    }
    if (textureFlags > textures) {
        Swap32(verts + textures, (textureFlags - textures) / 4);
    }
}

// as the field's models (N64_SwapPartAndAnimHeaders, field_model.c)
static void SwapAnim(u8* anim, void** seen, s32* seenCount) {
    u8* data;

    Swap16(anim, 1);
    Swap16(anim + 6, 3);
    Swap32(anim + 0xC, 1);
    data = *(u8**)(anim + 0xC);
    if (!data || !SwapOnce(seen, seenCount, data)) {
        return;
    }
    Swap32(data, 1);
    Swap16(data + *(u16*)(anim + 6), *(u16*)anim * anim[3]);
    Swap16(data + *(u16*)(anim + 8), anim[4]);
}

// ChocoboModels at 0x80190000.
static void SwapModels(void) {
    static void* seen[SWAP_SEEN]; // in the overlay's bss
    u8* header = (u8*)0x80190000;
    s32 seenCount = 0;
    u8* model;
    u8* data;
    s32 m;
    s32 i;

    Swap32(header + 4, 1);
    model = *(u8**)(header + 4);
    for (m = 0; m < header[0]; m++, model += 0x24) {
        Swap32(model + 8, 3);
        Swap16(model + 0x16, 3);
        Swap32(model + 0x1C, 2);
        data = *(u8**)(model + 0x1C);
        if (SwapOnce(seen, &seenCount, data)) {
            for (i = 0; i < model[2]; i++) {
                Swap16(data + i * 4, 1); // bone lengths
            }
        }
        for (i = 0; i < model[3]; i++) {
            u8* part = data + *(u16*)(model + 0x18) + i * 0x20;

            if (SwapOnce(seen, &seenCount, part)) {
                SwapPart(part, seen, &seenCount);
            }
        }
        for (i = 0; i < model[4]; i++) {
            u8* anim = data + *(u16*)(model + 0x1A) + i * 0x10;

            if (SwapOnce(seen, &seenCount, anim)) {
                SwapAnim(anim, seen, &seenCount);
            }
        }
    }
}

// After ChocoboLoadTrackData's loads; trackSize is the track file's size.
void N64_ChocoboSwapAssets(s32 trackSize) {
    SwapTrack((u8*)0x80110000 + trackSize);
    SwapModels();
}
#endif
