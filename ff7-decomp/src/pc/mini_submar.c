// N64 only: the submarine minigame's data keeps the PS1's byte order. main
// decompresses SUBMAR.BIN to its PS1 address at every launch, so the swaps
// below run exactly once per load, before the generated wrapper copies the
// primitives and fixes the pointers.
#ifdef N64
#include <game.h>
#include <assert.h>

static void Swap16(u32 from, u32 to) {
    u16* p;

    for (p = (u16*)from; p < (u16*)to; p++) {
        *p = __builtin_bswap16(*p);
    }
}

static void Swap32(u32 from, u32 to) {
    u32* p;

    for (p = (u32*)from; p < (u32*)to; p++) {
        *p = __builtin_bswap32(*p);
    }
}

// The file's primitives in PS1 layout, told apart by the length in the tag.
// Colours, codes and u, v are bytes.
static void SwapPrims(u32 a, u32 end) {
    s32 i;

    while (a < end) {
        Swap32(a, a + 4);
        switch (*(u32*)a >> 24) {
        case 0: // zeros: a primitive the game fills in
            a += 4;
            break;
        case 2: // DR_MODE: two command words
            Swap32(a + 4, a + 12);
            a += 12;
            break;
        case 3: // TILE: x, y, w, h
            Swap16(a + 8, a + 16);
            a += 16;
            break;
        case 4: // SPRT: x, y, then the clut, w, h
            Swap16(a + 8, a + 12);
            Swap16(a + 14, a + 20);
            a += 20;
            break;
        case 8: // POLY_G4
            for (i = 0; i < 4; i++) {
                Swap16(a + 8 + i * 8, a + 12 + i * 8);
            }
            a += 36;
            break;
        case 12: // POLY_GT4: x, y, then the clut, page or padding
            for (i = 0; i < 4; i++) {
                Swap16(a + 8 + i * 12, a + 12 + i * 12);
                Swap16(a + 14 + i * 12, a + 16 + i * 12);
            }
            a += 52;
            break;
        default:
            assert(!"submar: unknown primitive in the file");
        }
    }
}

// SubmarModel: vertices, faces, colours (bytes), face count
static void SwapModels(void) {
    u32* model = (u32*)0x800AEAA0;
    s32 i, j;

    Swap32(0x800AEAA0, 0x800AEAE0);
    for (i = 0; i < 4; i++) {
        s32 vertsDone = 0;
        s32 facesDone = 0;

        for (j = 0; j < i; j++) {
            vertsDone |= model[j * 4] == model[i * 4];
            facesDone |= model[j * 4 + 1] == model[i * 4 + 1];
        }
        if (!vertsDone) {
            // the faces follow the vertices
            Swap16(model[i * 4], model[i * 4 + 1]);
        }
        if (!facesDone) {
            // three vertex indices, read with shifts
            Swap32(model[i * 4 + 1], model[i * 4 + 1] + model[i * 4 + 3] * 4);
        }
    }
}

void N64_SubmarSwapData(void) {
    u32 a;

    Swap32(0x800AD330, 0x800AD380); // file sectors and sizes
    Swap16(0x800AD3B8, 0x800AD3EC); // frame numbers, screen offsets
    Swap32(0x800AD40C, 0x800AD440); // projection distance, three VECTORs
    Swap16(0x800AD440, 0x800AD458); // auto-repeat tables
    Swap16(0x800AD468, 0x800AD470);
    Swap32(0x800AD484, 0x800AD48C); // 0x800AD480 is a colour
    Swap16(0x800AD48C, 0x800AD890); // square root and fade tables
    Swap32(0x800AD8D4, 0x800AD8F4); // 0x800AD890 is the palette (colours)
    Swap16(0x800AD8F4, 0x800AD904);
    Swap32(0x800AD934, 0x800AD944);
    // Unk800AD95C
    Swap32(0x800AD95C, 0x800AD960);
    Swap16(0x800AD960, 0x800AD964);
    Swap32(0x800AD964, 0x800AD96C);
    Swap16(0x800AD96C, 0x800AD974);
    Swap32(0x800AD974, 0x800AD978);
    Swap16(0x800AD978, 0x800AD97C);
    SwapPrims(0x800AD97C, 0x800ADD10);
    Swap16(0x800ADD10, 0x800ADD1C);
    SwapPrims(0x800ADD1C, 0x800AE5A4);
    Swap32(0x800AE5A4, 0x800AE6F0); // primitive runs, probe offsets
    Swap16(0x800AE6F0, 0x800AE7E0);
    // Unk800AE7E0: one SVECTOR, then words
    for (a = 0x800AE7E0; a < 0x800AE8D0; a += 0x30) {
        Swap16(a, a + 8);
        Swap32(a + 8, a + 0x30);
    }
    // SubmarState
    Swap32(0x800AE8D0, 0x800AE8E4);
    Swap16(0x800AE8E4, 0x800AE922);
    Swap16(0x800AE92C, 0x800AE93C);
    Swap32(0x800AE93C, 0x800AE948);
    Swap16(0x800AE958, 0x800AE960);
    Swap32(0x800AE960, 0x800AE994);
    // 0x800AE994 and 0x800AE9E4 are colours
    Swap32(0x800AE9FC, 0x800AEA20);
    Swap16(0x800AEA20, 0x800AEA50); // the bubble's vertices
    Swap32(0x800AEA50, 0x800AEA70); // its faces; colours follow
    SwapModels();
}

// A level file (SubmarLevel): the grid is bytes
void N64_SubmarSwapLevel(void* level) {
    u32 base = (u32)level;
    u32 a;

    Swap32(base + 0x1000, base + 0x102C);
    // the start position, laid out as an object
    Swap32(base + 0x102C, base + 0x1040);
    Swap16(base + 0x1040, base + 0x1046);
    Swap32(base + 0x1048, base + 0x1054);
    for (a = base + 0x1054; a < base + 0x1294; a += 0x30) {
        Swap32(a, a + 0x14);
        Swap16(a + 0x14, a + 0x1A);
        Swap32(a + 0x1C, a + 0x30);
    }
}

// A TIM's headers; func_800A1444 tests the first halfword for 0x10
void N64_SubmarSwapTim(u32* tim) {
    u32 block = (u32)(tim + 2);

    Swap16((u32)tim, (u32)tim + 2);
    Swap32((u32)(tim + 1), (u32)(tim + 2));
    if (tim[1] & 8) {
        Swap32(block, block + 4);
        Swap16(block + 4, block + 12);
        if (*(u32*)block <= 4) {
            return;
        }
        block += *(u32*)block;
    }
    Swap32(block, block + 4);
    Swap16(block + 4, block + 12);
}
#endif
