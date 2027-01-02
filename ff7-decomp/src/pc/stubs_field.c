// Native build only: definitions for what the field overlay still takes from
// assembly on the PS1. Drafted from a failed link by a local script, then
// edited by hand. When a function here is matched in C and its file is in
// the native list in CMakeLists.txt, delete its stub.
#include <game.h>
#include "../field/field_private.h"
#include <stdint.h>
#include <stdlib.h>

// Data. Four objects have a type that is private to one C file. They get plain
// storage of the same size here; none of those types holds a pointer.
u8 D_80070788;                      // game.h
s8 D_800716C8;                      // field_opcodes.c
s8 D_80071A58;                      // field_main.c
u8 D_80071C0C;                      // field_entity.c
u8 D_80071C20;                      // field_battle.c
u8 D_80071E24;                      // game.h
u8* D_80075E10;                     // field_private.h
FieldModelLoaderHeader* D_8007E770; // game.h
s16 D_8007E774;                     // field_battle.c
OT_TYPE D_8007E7A0[2];              // field_loop.c
FieldScriptHeader** D_8007EB64;     // field_main.c
s8 D_8007EBCC;                      // game.h
s8 D_8007EBDC;                      // game.h
u8 D_8007EBE0;                      // game.h
FieldCamera** D_80083578;           // field_private.h
s8 D_80095DCC;                      // game.h
s32 D_800965E4;                     // field_loop.c
u8 D_80099FFC;                      // game.h
FieldWalkmesh** D_8009A044;         // field_private.h
s8 D_8009A048[16];                  // field_main.c
s32 D_8009A060;                     // field_loop.c
s32 D_8009A064;                     // game.h
u8 D_8009D824;                      // game.h
u8 D_8009FE8C;                      // game.h
s32 D_800E48EC;                     // field_bg.c
u16 D_80113F28;                     // field_entity.c
DRAWENV D_80113F2C[2];              // field_private.h
DRAWENV D_80113FE4[2];              // field_bg.c
DRAWENV D_8011409C[2];              // field_bg.c
DRAWENV D_80114154[2];              // field_bg.c
DRAWENV D_8011420C[2];              // field_bg.c
s16 D_801142C8;                     // field_private.h
u16 D_8011446C;                     // field_arrow.c
s32 D_80114478;                     // field_loop.c
s32 D_8011447C;                     // field_loop.c
u8 D_80114498[48];                  // field_private.h
s16 D_801144CC;                     // field_entity.c
s16 D_801144D4;                     // field_opcodes.c
u8 D_801144D8;                      // field_camera.c
u8 SavedScriptIds[48][8];           // field_private.h
s32 g_CameraCenterX;                // field_private.h
s32 g_CameraCenterY;                // field_private.h
s16 g_CameraScrollCurrentStep;      // field_bg.c
s16 g_CameraScrollEnabled;          // field_private.h
s16 g_CameraScrollNumSteps;         // field_bg.c
s16 g_CameraScrollStartX;           // field_bg.c
s16 g_CameraScrollStartY;           // field_bg.c
s16 g_CameraScrollTargetX;          // field_bg.c
s16 g_CameraScrollTargetY;          // field_bg.c
s16 g_CameraScrollX;                // field_private.h
s16 g_CameraScrollY;                // field_private.h
// g_CharIdToEntity: defined in char_id_to_entity.c with the PS1's 16 bytes.
u8 g_CharacterLock;                   // game.h
u8 g_CurrentEntity;                   // game.h
u8 g_DebugLevel;                      // game.h
char g_DebugMessageBuffer[0x20];      // field_private.h
char g_DebugText[0x20];               // field_private.h
u8 g_EntityForSplitJoin;              // field_event.c
u8 g_EntitySplitJoinState[48];        // game.h
u8 g_EntityToLine[48];                // game.h
u8 g_EntityToModel[48];               // game.h
s16 g_FieldBg16SpriteCount;           // field_bg.c
s16 g_FieldBgAnimatedDrawModeCount;   // field_bg.c
void* g_FieldBgLayer3;                // field_bg.c, FieldBgTile*
DVECTOR g_FieldBgSourceOffsets[3];    // field_bg.c, FieldBgSourceOffsets
s16 g_FieldBgSpriteToDrawModeOffset;  // field_bg.c
FieldCamera* g_FieldCamera;           // field_private.h
u8 g_FieldCurrentOpcode;              // game.h
s8 g_FieldDebugCurPage;               // game.h
s16 g_FieldDebugPages[6 * 0x17A / 2]; // field_debug.c, FieldDebugPage[6]
s16 g_FieldDebugRChars;               // field_debug.c
s16 g_FieldDebugRDm;                  // field_debug.c
s16 g_FieldDebugRLines;               // field_debug.c
s16 g_FieldDebugRRect;                // field_debug.c
u16 g_FieldDebugRb;                   // field_debug.c
s16 g_FieldDebugTransp;               // field_debug.c
FieldEncounters* g_FieldEncounters;   // field_private.h
FieldEncounters** g_FieldEncountersP; // field_private.h
u32 g_FieldKeyState;                  // field_entity.c
s16 g_FieldLineCount;                 // game.h
FieldLine g_FieldLines[32];           // game.h
u8 g_FieldMapVars[256];               // game.h
u8 g_FieldModelAnimId[16];            // game.h
u8 g_FieldModelAnimStatus[16];        // game.h
s16 g_FieldModelBaseAnimSpeed[16];    // game.h
u8 g_FieldModelCount;                 // game.h
// Initialised data of main that is still assembly (asm/us/main/data/3AE2C.data.s).
// The address is inside the PSX RAM that src/pc/main.c reserves.
FieldModelData* g_FieldModelData = (FieldModelData*)0x80138250;
s16 g_FieldModelEffAnimSpeed[16];             // game.h
FieldModelLoaderData* g_FieldModelLoaderData; // game.h
FieldEntity* g_FieldModels;                   // game.h
FieldModelLoaderHeader** g_FieldModelsP;      // field_main.c
volatile s16 g_FieldMoviePlayed;              // field_private.h
u16 g_FieldPaletteBuffer[64][16];             // game.h
DVECTOR g_FieldPlayerScreenPos;               // field_bg.c
s16 g_FieldPreloadMapId;                      // field_main.c
s16 g_FieldRain[64 * 0x18 / 2];               // field_rain.c, struct FieldRain[64]
#ifndef N64
FieldRenderData g_FieldRenderData[2];         // field_private.h
#endif
u16 g_FieldScriptPC[48];                      // game.h
u8 g_FieldScriptPriority[48];                 // game.h
u8 g_FieldScriptSyncState[48][8];             // game.h
u8 g_FieldScriptSyncWaitEntity[48][8];        // game.h
FieldScriptHeader* g_FieldScripts;            // game.h
u8* g_FieldText;                              // game.h
FieldTilemap** g_FieldTilemap;                // field_private.h
FieldTriggers* g_FieldTriggers;               // field_private.h
FieldTriggers** g_FieldTriggersP;             // field_main.c
u16 g_FieldWaitCounter[48];                   // game.h
u32 g_MimImage1BlockSize;                     // field_loop.c
u_long* g_MimImage1Data;                      // field_loop.c
u16 g_MimImage1Height;                        // field_loop.c
u16 g_MimImage1TPage;                         // field_loop.c
u16 g_MimImage1Width;                         // field_loop.c
s16 g_MimImage1X;                             // field_loop.c
s16 g_MimImage1Y;                             // field_loop.c
u32 g_MimImage2BlockSize;                     // field_loop.c
u_long* g_MimImage2Data;                      // field_loop.c
u16 g_MimImage2Height;                        // field_loop.c
u16 g_MimImage2TPage;                         // field_loop.c
u16 g_MimImage2Width;                         // field_loop.c
s16 g_MimImage2X;                             // field_loop.c
s16 g_MimImage2Y;                             // field_loop.c
u32 g_MimPaletteBlockSize;                    // field_loop.c
u_long* g_MimPaletteData;                     // field_loop.c
u16 g_MimPaletteHeight;                       // field_loop.c
u16 g_MimPaletteWidth;                        // field_loop.c
u16 g_MimPaletteX;                            // field_loop.c
u16 g_MimPaletteY;                            // field_loop.c
FieldCamera* g_MovieCamera;                   // field_private.h
u8 g_PosCursorDisabled;                       // field_private.h
u8 g_PosCursorPrimId;                         // field_event.c
POLY_FT4 g_PosCursorPrims[2];                 // field_event.c
s16 g_PosCursorX;                             // field_bg.c
s16 g_PosCursorY;                             // field_bg.c
u8 g_RainForce;                               // field_private.h
u8 g_RandomTableIndex;                        // field_opcodes.c
u8 g_RandomTableStep = 1;
u16 g_SavedFieldScriptPC[48][8];         // game.h
u16 g_SplitJoinOrigMoveSpeed[24];        // field_opcodes.c
FieldWalkmeshAccess* g_WalkmeshAccesses; // field_private.h
SVECTOR* g_WalkmeshTriangles;            // field_private.h
u8 g_WindowBuffer[4][16];                // field_dialog.c
s16 g_WindowBufferPos[4];                // field_dialog.c
u8 g_WindowCount;                        // game.h
WindowData g_WindowData[4];              // game.h
s16 g_WindowExtraRows[4];                // field_dialog.c
s16 g_WindowFastForwardLevel[4];         // field_dialog.c
s16 g_WindowNameCopyCount[4];            // field_dialog.c
u8 g_WindowReplaceBank[4][8];            // field_private.h
u16 g_WindowReplaceBankAddr[4][8];       // field_private.h
s16 g_WindowReplaceParam[4];             // field_dialog.c
u8 g_WindowString[4][256];               // field_dialog.c
u8* g_WindowStringPtr[4];                // field_dialog.c
s16 g_WindowTextBudget[4];               // field_dialog.c
u8 g_WindowToEntity[4];                  // game.h
s16 g_WindowTotalRowsHeight[4];          // field_dialog.c
s16 g_WindowWaitTime[4];                 // field_dialog.c
FieldState* g_pFieldState;               // game.h

// Debug page buffers (bss of the field overlay), declared in field_debug.c.
SPRT_8 D_800E1028[2][344];
LINE_F3 D_800E3B28[2][24];
TILE D_800E3FA8[2][12];
DR_MODE D_800E4128[2][6];
OT_TYPE D_800E41C8[2][7];
u16 D_800E4200[8];

// The field loop reads the current movie frame through this pointer on every
// frame. SysMoviePlay (src/main/34F3C.c) points it at the header of the
// stream frame; before the first movie it points here.
static Unk80075D00 s_MovieState;
Unk80075D00* D_80075D00 = &s_MovieState;

// The field's models natively (FieldModelLoadAndInit, field_camera.c). On the
// PS1 they go from the end of their structures to below FIELD_LOAD_BUFFER,
// 0x801B0000. A native primitive is 4 bytes larger, and a memory movie loads
// after the models when they end below FIELD_LOAD_BUFFER, so the area holds
// the PS1 room from 0x80138250 to 0x80200000 twice over.
#ifdef N64
// Share the mutually-exclusive World Map model buffer (402 KB in stubs_world.c)
// since GAMESTATE_FIELD and GAMESTATE_WORLD never run simultaneously and both
// reload their model buffers on state entry. Frees 384 KB of RDRAM for triple-buffering.
extern u8 g_WmPackModelPackets[(0x801BD800 - 0x8016D000) * 5 / 4];
#define s_FieldModelArea g_WmPackModelPackets
#else
static u8 s_FieldModelArea[0x190000] __attribute__((aligned(16)));
#endif
static u32 s_FieldModelRoom;

#ifdef N64
// A native primitive is larger, and some fields' matrices and packets end past
// the area (up to 577 KB, BLACKBG2; MDS7, field 151, takes 433 KB). The rest
// goes to the world map's other model buffer, which the field does not use.
// Battle writes over it and the field loads its models again afterwards. A
// field's movie takes what is left of it (N64_MovieArenaBegin).
extern u8 g_WmSetModelPackets[(0x8013A7CC - 0x80117000) * 5 / 4];
static u32 s_FieldModelSpill;

// with room for the splash packets that follow (NativeFieldModelScratch)
u32 NativeFieldModelSpillUsed(void) { return s_FieldModelSpill ? s_FieldModelSpill + 0x4000 : 0; }
#endif

// Room for a model's matrices or a part's packets: at *nextFree, which moves
// past it, or in the spill buffer when the area is full.
u8* NativeFieldModelAlloc(u8** nextFree, u32 size) {
    u8* p = *nextFree;

#ifdef N64
    if (p + size > s_FieldModelArea + sizeof(s_FieldModelArea)) {
        p = g_WmSetModelPackets + s_FieldModelSpill;
        s_FieldModelSpill += (size + 7) & ~7;
        if (s_FieldModelSpill > sizeof(g_WmSetModelPackets)) {
            ERRORF("field %d: the models need %u bytes past the native area", g_FieldCurrentMap, s_FieldModelSpill);
            abort();
        }
        return p;
    }
#endif
    *nextFree = p + size;
    return p;
}

// The end of the model file's workspace counts PS1 primitives. The native
// packets can end past it. Returns the end of what the models use in the area.
u8* NativeFieldModelEnd(u8* workspaceEnd, u8* nextFree) {
    if (workspaceEnd < nextFree || workspaceEnd > s_FieldModelArea + sizeof(s_FieldModelArea)) {
        return nextFree;
    }
    return workspaceEnd;
}

// Where KawaiInitSplashPkts builds its packets: after everything else.
u8* NativeFieldModelScratch(u8* end) {
#ifdef N64
    if (s_FieldModelSpill) {
        return g_WmSetModelPackets + s_FieldModelSpill;
    }
#endif
    return end;
}

u8* NativeFieldModelArea(u8* ps1Start) {
#ifdef N64
    s_FieldModelSpill = 0;
#endif
    s_FieldModelRoom = (u32)((uintptr_t)FIELD_LOAD_BUFFER - (uintptr_t)ps1Start);
    return s_FieldModelArea;
}

// FieldModelLoadBcx copies a global model that an earlier loader loaded from
// models->modelEntries[existingIndex], where existingIndex is a loader index.
// When a loader before it has no entry (npcFlag clear: Cloud in BLACKBG6,
// field 98, with two Tifa models after him), the copy comes from the wrong
// entry or from the model itself, and the part and animation pointers stay
// NULL. The PS1 reads and writes the kernel RAM at address 0 through them;
// natively they point to a page of zeros (field sweep, 2026-10-29).
#ifdef N64
static u8 s_FieldKernelPage[0x2000] __attribute__((aligned(16)));
#else
static u8 s_FieldKernelPage[0x10000] __attribute__((aligned(16)));
#endif

void NativeFieldModelNullData(FieldModelEntry* model, s32 globalModelId) {
    FieldModelPart* parts = (FieldModelPart*)(model->modelData + model->partsOffset);
    FieldModelAnimation* animations = (FieldModelAnimation*)(model->modelData + model->animationOffset);
    s32 count = 0;
    u32 i;

    for (i = 0; i < model->partCount; i++) {
        if (!parts[i].data) {
            parts[i].data = s_FieldKernelPage;
            count++;
        }
    }
    for (i = 0; i < model->animationCount; i++) {
        if (!animations[i].data) {
            animations[i].data = s_FieldKernelPage;
            count++;
        }
    }
    if (count) {
        WARNF("field %d: global model %d copied with %d NULL data pointers (address 0 on the PS1)", g_FieldCurrentMap,
              globalModelId, count);
    }
}

// With FF7_TRACE: the native size of the models against the PS1 room.
void NativeFieldModelAreaCheck(u8* end) {
    u32 size = (u32)(end - s_FieldModelArea);

    if (size > sizeof(s_FieldModelArea)) {
        ERRORF("field %d: the models take %u bytes, the native area holds %u", g_FieldCurrentMap, size,
               (u32)sizeof(s_FieldModelArea));
        abort();
    }
    if (getenv("FF7_TRACE")) {
        INFOF("TRACE field %d models %u bytes, PS1 room %u", g_FieldCurrentMap, size, s_FieldModelRoom);
    }
}
