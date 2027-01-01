//! PSYQ=3.3 CC1=2.6.3
#include <game.h>
#include <libetc.h>
#include "field_private.h"

s32 g_WmPreSector = 2903;
u32 g_WmPreSize = 280222;
extern FieldModelLoaderHeader** g_FieldModelsP;
extern FieldTriggers** g_FieldTriggersP;
extern s16 g_FieldPreloadMapId;
extern u8 D_800716D0;
extern u16 D_8007173C;
extern s8 D_80071A58;
extern FieldScriptHeader** D_8007EB64;
extern u8 D_8007EBC8;
extern s8 D_8009A048[16];
extern volatile s16 g_GameState;
extern u8 D_8009C6D8;
extern DRAWENV D_80113FE4[2];
extern DRAWENV D_8011409C[2];
extern DRAWENV D_80114154[2];
extern DRAWENV D_8011420C[2];

void FieldArrowsInit(SPRT_16* arrows, DR_MODE* drawMode);
void FieldEnablePartyModels(void);
void FieldEntityBgTriggerInit(FieldBgTrigger* triggers);
void FieldEventInit(FieldState* fieldState, FieldEntity* fieldModels, FieldScriptHeader* fieldScripts);
void SysFadeCopyScreen(void);
void SysFadeInitPoly(void);
void SystemCdromAbortLoading(void);

#ifdef N64
static inline u16 N64_Swap16(u16 v) { return __builtin_bswap16(v); }
static inline u32 N64_Swap32(u32 v) { return __builtin_bswap32(v); }
static void N64_SwapU16Arr(void* ptr, int count) {
    u16* p = (u16*)ptr;
    for (int i = 0; i < count; i++) p[i] = N64_Swap16(p[i]);
}
static void N64_SwapU32Arr(void* ptr, int count) {
    u32* p = (u32*)ptr;
    for (int i = 0; i < count; i++) p[i] = N64_Swap32(p[i]);
}

typedef struct { s16 x, y; u8 u, v; u16 clut; } N64_FieldBgTile16;
typedef struct { N64_FieldBgTile16 tile; u8 parameter, state; } N64_FieldBgTile;
typedef struct { N64_FieldBgTile16 tile; u16 tpage, depth; u8 parameter, state; } N64_FieldBgAnimTile16;

static void N64_SwapFieldDat(FieldDatHeader* hdr) {
    hdr->scripts = (FieldScriptHeader*)N64_Swap32((u32)hdr->scripts);
    hdr->walkmesh = (FieldWalkmesh*)N64_Swap32((u32)hdr->walkmesh);
    hdr->tilemap = (FieldTilemap*)N64_Swap32((u32)hdr->tilemap);
    hdr->camera = (FieldCamera*)N64_Swap32((u32)hdr->camera);
    hdr->triggers = (FieldTriggers*)N64_Swap32((u32)hdr->triggers);
    hdr->encounters = (FieldEncounters*)N64_Swap32((u32)hdr->encounters);
    hdr->modelLoader = (FieldModelLoaderHeader*)N64_Swap32((u32)hdr->modelLoader);

    if (hdr->scripts) {
        FieldScriptHeader* sc = hdr->scripts;
        sc->stringOffset = N64_Swap16(sc->stringOffset);
        sc->numExtras = N64_Swap16(sc->numExtras);
        sc->scale = N64_Swap16(sc->scale);
        // Keep extras[] in Little-Endian: GetAkaoBlockOffset / OpcodeFuncTutor read it byte-by-byte as LE.
    }

    if (hdr->walkmesh) {
        FieldWalkmesh* wm = hdr->walkmesh;
        wm->triangleCount = N64_Swap16(wm->triangleCount);
        N64_SwapU16Arr(wm->data, wm->triangleCount * 15);
    }

    if (hdr->tilemap) {
        FieldTilemap* tm = hdr->tilemap;
        tm->layer1Offset = N64_Swap32(tm->layer1Offset);
        tm->texturePageOffset = N64_Swap32(tm->texturePageOffset);
        tm->layer2Offset = N64_Swap32(tm->layer2Offset);
        tm->layer3Offset = N64_Swap32(tm->layer3Offset);

        s16* rec = tm->data;
        u16* tpages = (u16*)((u8*)tm + tm->texturePageOffset);
        N64_FieldBgTile16* l1 = (N64_FieldBgTile16*)((u8*)tm + tm->layer1Offset);
        for (;; rec += 3) {
            rec[0] = (s16)N64_Swap16((u16)rec[0]);
            if (rec[0] == 0x7FFF) { rec++; break; }
            rec[1] = (s16)N64_Swap16((u16)rec[1]);
            rec[2] = (s16)N64_Swap16((u16)rec[2]);
            if (rec[0] == 0x7FFE) { *tpages = N64_Swap16(*tpages); tpages++; }
            else {
                for (int c = rec[2]; c > 0; c--, l1++) {
                    l1->x = (s16)N64_Swap16((u16)l1->x);
                    l1->y = (s16)N64_Swap16((u16)l1->y);
                    l1->clut = N64_Swap16(l1->clut);
                }
            }
        }
        N64_FieldBgAnimTile16* l2 = (N64_FieldBgAnimTile16*)((u8*)tm + tm->layer2Offset);
        for (;; rec += 3) {
            rec[0] = (s16)N64_Swap16((u16)rec[0]);
            if (rec[0] == 0x7FFF) { rec++; break; }
            rec[1] = (s16)N64_Swap16((u16)rec[1]);
            rec[2] = (s16)N64_Swap16((u16)rec[2]);
            for (int c = rec[2]; c > 0; c--, l2++) {
                l2->tile.x = (s16)N64_Swap16((u16)l2->tile.x);
                l2->tile.y = (s16)N64_Swap16((u16)l2->tile.y);
                l2->tile.clut = N64_Swap16(l2->tile.clut);
                l2->tpage = N64_Swap16(l2->tpage);
                l2->depth = N64_Swap16(l2->depth);
            }
        }
        N64_FieldBgTile* l3 = (N64_FieldBgTile*)((u8*)tm + tm->layer3Offset);
        for (int pass = 0; pass < 2; pass++) {
            for (;; rec += 3) {
                rec[0] = (s16)N64_Swap16((u16)rec[0]);
                if (rec[0] == 0x7FFF) { rec++; break; }
                rec[1] = (s16)N64_Swap16((u16)rec[1]);
                rec[2] = (s16)N64_Swap16((u16)rec[2]);
                if (rec[0] == 0x7FFE) { *tpages = N64_Swap16(*tpages); tpages++; }
                else {
                    for (int c = rec[2]; c > 0; c--, l3++) {
                        l3->tile.x = (s16)N64_Swap16((u16)l3->tile.x);
                        l3->tile.y = (s16)N64_Swap16((u16)l3->tile.y);
                        l3->tile.clut = N64_Swap16(l3->tile.clut);
                    }
                }
            }
        }
    }

    if (hdr->camera) {
        FieldCamera* cam = hdr->camera;
        N64_SwapU16Arr(cam->lookAt.m, 9);
        N64_SwapU32Arr(cam->lookAt.t, 3);
        cam->offset.vx = (s16)N64_Swap16((u16)cam->offset.vx);
        cam->offset.vy = (s16)N64_Swap16((u16)cam->offset.vy);
        cam->zoom = (s16)N64_Swap16((u16)cam->zoom);
        cam->unk = N64_Swap16(cam->unk);
    }

    if (hdr->triggers) {
        FieldTriggers* tr = hdr->triggers;
        tr->viewOffset = (s16)N64_Swap16((u16)tr->viewOffset);
        N64_SwapU16Arr(&tr->cameraRange, 4);
        N64_SwapU16Arr(&tr->layer2AnimWidth, 12);
        for (int i = 0; i < 12; i++) {
            N64_SwapU16Arr(&tr->gateways[i].pos, 6);
            tr->gateways[i].destFieldPos.vx = (s16)N64_Swap16((u16)tr->gateways[i].destFieldPos.vx);
            tr->gateways[i].destFieldPos.vy = (s16)N64_Swap16((u16)tr->gateways[i].destFieldPos.vy);
            tr->gateways[i].pcPosI = (s16)N64_Swap16((u16)tr->gateways[i].pcPosI);
            tr->gateways[i].fieldMapId = N64_Swap16(tr->gateways[i].fieldMapId);
            N64_SwapU16Arr(&tr->triggers[i].pos, 6);
            N64_SwapU32Arr(&tr->arrows[i], 4);
        }
    }

    if (hdr->encounters) {
        N64_SwapU16Arr(hdr->encounters, sizeof(FieldEncounters) / 2);
    }

    if (hdr->modelLoader) {
        hdr->modelLoader->modelCount = N64_Swap16(hdr->modelLoader->modelCount);
    }
}
#endif

static void FieldLoadMimDatFiles(void) {
    if (!g_IsFieldLoading) {
        SysCdromStartLoadLzs(g_FieldFileInfo[g_FieldCurrentMap * 6 + 2], g_FieldFileInfo[g_FieldCurrentMap * 6 + 3],
                             FIELD_TEXTURE_BUFFER, NULL);
        while (SystemCdromReadChain()) {
        }
    } else {
        while (SystemCdromReadChain()) {
        }
        SystemLzsDecompress(FIELD_LOAD_BUFFER, FIELD_TEXTURE_BUFFER);
    }
    SysCdromStartLoadLzs(g_FieldFileInfo[g_FieldCurrentMap * 6 + 0], g_FieldFileInfo[g_FieldCurrentMap * 6 + 1],
                         (u_long*)FIELD_DAT_HEADER, NULL);
    while (SystemCdromReadChain()) {
    }
#ifdef N64
    N64_SwapFieldDat(FIELD_DAT_HEADER);
#endif
    g_FieldTriggers = *g_FieldTriggersP;
    g_FieldEncounters = *g_FieldEncountersP;
    D_8007E770 = *g_FieldModelsP;
    g_FieldModelLoaderData = (FieldModelLoaderData*)(D_8007E770 + 1);
}

void StopFieldMapPreload(void) {
    if (g_IsFieldLoading == 1) {
        SystemCdromAbortLoading();
    }
    D_80071A5C = 0; // needs to be called g_preloadedFieldMapId;
    g_IsFieldLoading = 0;
}

void PreloadNextFieldMap(FieldEntity* player, FieldGateway* gateways) {
#ifdef N64
    (void)player;
    (void)gateways;
    return;
#endif
    VECTOR* pos;
    s32 minDistance = 2147483647;
    s32 i;
    s32 dx;
    s32 dy;
    s32 distance;

    pos = (VECTOR*)getScratchAddr(0);
    pos->vx = player->PosX >> 12;
    pos->vy = player->PosY >> 12;
    pos->vz = player->PosZ >> 12;

    if (!g_FieldState.characterLock) {
        for (i = 0; i < 12; i++, gateways++) {
            if (gateways->fieldMapId != 32767) {
                dx = gateways->pos.x1 - pos->vx;
                dy = gateways->pos.y1 - pos->vy;
                distance = dx * dx + dy * dy;
                if (distance < minDistance) {
                    minDistance = distance;
                    g_FieldPreloadMapId = gateways->fieldMapId;
                }
            }
        }
    }

    if (g_FieldState.eventCmd == EVTCMD_LOAD_MOVIE || g_FieldMoviePlayed == 1 ||
        g_FieldState.eventCmd == EVTCMD_ENTERING_BATTLE) {
        StopFieldMapPreload();
        return;
    }
    if (D_80071A5C == g_FieldPreloadMapId) {
        return;
    }
    if (g_FieldFileInfo[g_FieldPreloadMapId * 6 + 3] >= 319488) {
        return;
    }

    StopFieldMapPreload();
    D_80071A5C = g_FieldPreloadMapId;
    if (D_80071A5C >= 65) {
        SystemLoadFileBySector(
            g_FieldFileInfo[D_80071A5C * 6 + 2], g_FieldFileInfo[D_80071A5C * 6 + 3], FIELD_LOAD_BUFFER, NULL);
    } else {
        SystemLoadFileBySector(g_WmPreSector, g_WmPreSize, FIELD_LOAD_BUFFER, NULL);
    }
    g_IsFieldLoading = 1;
}

void FIELD_Main(void) {
    RECT clearRect = {0, 0, 480, 472};
    s32 i;

    ClearOTagR(&g_FieldRenderData[0].otFadeDrenv, 1);
    ClearOTagR(&g_FieldRenderData[1].otFadeDrenv, 1);
    SetDrawEnv(&g_FieldRenderData[0].fadeDrenv, &D_8007EAAC[0]);
    SetDrawEnv(&g_FieldRenderData[1].fadeDrenv, &D_8007EAAC[1]);
    addPrim(&g_FieldRenderData[0].otFadeDrenv, &g_FieldRenderData[0].fadeDrenv);
    addPrim(&g_FieldRenderData[1].otFadeDrenv, &g_FieldRenderData[1].fadeDrenv);
    SetDefDrawEnv(&D_80113F2C[0], 0, 8, 320, 224);
    SetDefDrawEnv(&D_80113F2C[1], 0, 240, 320, 224);
    SetDefDrawEnv(&D_80114154[0], 0, 8, 320, 224);
    SetDefDrawEnv(&D_80114154[1], 0, 240, 320, 224);
    SetDefDrawEnv(&D_8011420C[0], 0, 8, 320, 224);
    SetDefDrawEnv(&D_8011420C[1], 0, 240, 320, 224);
    D_80113F2C[0].dtd = 1;
    D_80113F2C[1].dtd = 1;
    D_80114154[0].dtd = 1;
    D_80114154[1].dtd = 1;
    D_8011420C[0].dtd = 1;
    D_8011420C[1].dtd = 1;
    D_80113F2C[0].isbg = 0;
    D_80113F2C[1].isbg = 0;
    D_80114154[0].isbg = 0;
    D_80114154[1].isbg = 0;
    D_8011420C[0].isbg = 0;
    D_8011420C[1].isbg = 0;
    ClearOTagR(&g_FieldRenderData[0].otSceneDrenv, 1);
    ClearOTagR(&g_FieldRenderData[1].otSceneDrenv, 1);
    SetDrawEnv(&g_FieldRenderData[0].sceneDrenv, &D_80113F2C[0]);
    SetDrawEnv(&g_FieldRenderData[1].sceneDrenv, &D_80113F2C[1]);
    addPrim(&g_FieldRenderData[0].otSceneDrenv, &g_FieldRenderData[0].sceneDrenv);
    addPrim(&g_FieldRenderData[1].otSceneDrenv, &g_FieldRenderData[1].sceneDrenv);
    SetDefDrawEnv(&D_80113FE4[0], 0, 8, 320, 224);
    SetDefDrawEnv(&D_80113FE4[1], 0, 240, 320, 224);
    D_80113FE4[0].isbg = 0;
    D_80113FE4[1].isbg = 0;
    D_80113FE4[0].dtd = 1;
    D_80113FE4[1].dtd = 1;
    SetDefDrawEnv(&D_8011409C[0], 0, 8, 320, 224);
    SetDefDrawEnv(&D_8011409C[1], 0, 240, 320, 224);
    D_8011409C[0].isbg = 0;
    D_8011409C[1].isbg = 0;
    D_8011409C[0].dtd = 1;
    D_8011409C[1].dtd = 1;
    SysFadeInitPoly();
    g_FieldState.fadeType = FFT_INSTANT;
    if (g_PrevGameState != GAMESTATE_FIELD && g_PrevGameState != GAMESTATE_BATTLE &&
        g_PrevGameState != GAMESTATE_WORLD && g_PrevGameState != GAMESTATE_MENU &&
        g_PrevGameState != GAMESTATE_MENU_COMMANND) {
        ClearImage(&clearRect, 0, 0, 0);
    }
    while (1) {
        DebugRunEveryLoop();
        D_80071A5C = 0;
        g_FieldPreloadMapId = 0;
        if ((g_PrevGameState == GAMESTATE_FIELD || g_PrevGameState == GAMESTATE_WORLD) &&
            g_FieldState.fadeType == FFT_INSTANT) {
            SysFadeCopyScreen();
            g_FieldState.fadeType = FFT_SYS_FADE_TO_BLACK_FIELD_CHANGE;
            D_80071A58 = 3;
            g_FieldState.fadeAdjust = 0;
            D_8007E768 = 0;
            D_80095DD4 = 1;
        }
        if (g_PrevGameState != GAMESTATE_MENU && g_PrevGameState != GAMESTATE_MENU_COMMANND) {
            D_8007EB64 = &FIELD_DAT_HEADER->scripts;
            D_8009A044 = &FIELD_DAT_HEADER->walkmesh;
            g_FieldTilemap = &FIELD_DAT_HEADER->tilemap;
            D_80083578 = &FIELD_DAT_HEADER->camera;
            g_FieldTriggersP = &FIELD_DAT_HEADER->triggers;
            g_FieldEncountersP = &FIELD_DAT_HEADER->encounters;
            g_FieldModelsP = &FIELD_DAT_HEADER->modelLoader;
            FieldLoadMimDatFiles();
        }
        if (g_PrevGameState == GAMESTATE_BATTLE) {
            D_8007EBE0 = 1;
            if (D_8007EBC8 == 1) {
                D_8007EBC8 = 0;
                D_8009C6D8 = 0;
                D_8007173C = 0;
                g_FieldState.eventCmd = EVTCMD_NONE;
            }
        }
        while (D_80095DD4) {
            WAIT_VSYNC_CALLBACK();
        }
        while (DrawSync(1)) {
        }
        if (g_PrevGameState != GAMESTATE_MENU_COMMANND) {
            g_FieldState.fadeType = FFT_INV4_TO_FIELD_SUB;
            g_FieldState.fadeSpeed = 16;
            g_FieldState.fadeAdjust = 256;
            g_FieldState.fadeRed = 0;
            g_FieldState.fadeGreen = 0;
            g_FieldState.fadeBlue = 0;
        }
        if (g_PrevGameState == 0 || g_PrevGameState == GAMESTATE_FIELD || g_PrevGameState == GAMESTATE_WORLD ||
            g_PrevGameState == GAMESTATE_HIGHWAY || g_PrevGameState == GAMESTATE_SNOWBOARD1 ||
            g_PrevGameState == GAMESTATE_CHOCOBO || g_PrevGameState == GAMESTATE_FORTCONDOR ||
            g_PrevGameState == GAMESTATE_JET || g_PrevGameState == GAMESTATE_SUBMARIME) {
            g_FieldState.layer2ScrollXSpeed = 0;
            g_FieldState.layer2ScrollYSpeed = 0;
            g_FieldState.layer3ScrollXSpeed = 0;
            g_FieldState.layer3ScrollYSpeed = 0;
            g_FieldState.layer3Depth = 1;
            g_FieldState.layer2Depth = 4095;
            g_CameraScrollEnabled = 0;
            g_CameraScrollX = 0;
            g_CameraScrollY = 0;
            g_FieldState.viewOffset = g_FieldTriggers->viewOffset;
            FieldEventInit(&g_FieldState, g_FieldEntity, *D_8007EB64);
            g_FieldEntity[g_FieldState.pcModelId].Dir = g_FieldState.pcDirection;
            if (!(Savemap.memory_bank_5[131] & 0x80)) {
                g_RainForce = 0;
            } else {
                g_RainForce = 0xFF;
            }
            for (i = 0; i < 16; i++) {
                D_8009A048[i] = -1;
            }
            FieldEntityBgTriggerInit(g_FieldTriggers->triggers);
        } else {
            g_FieldState.movieCommandState = MOVCMD_DONE;
        }
        FieldEnablePartyModels();
        FieldEntityLineClear(g_FieldLines);
        D_800716D0 = 0;
        FieldArrowsInit(g_FieldRenderData[0].arrows, &g_FieldRenderData[0].arrowsDm);
        FieldArrowsInit(g_FieldRenderData[1].arrows, &g_FieldRenderData[1].arrowsDm);
        if (g_PrevGameState != GAMESTATE_MENU && g_PrevGameState != GAMESTATE_MENU_COMMANND) {
            FieldLoadMimToVram(0, FIELD_TEXTURE_BUFFER);
        }
        if (g_PrevGameState == GAMESTATE_BATTLE) {
            g_AkaoCmd.opcode = AKAO_RESTORE_STATE;
            AkaoExec();
            g_AkaoCmd.opcode = AKAO_FADE_PLAY_MUSIC;
            g_AkaoCmd.params[1] = 4;
            g_AkaoCmd.params[0] = g_FieldState.nextFieldMusic;
            AkaoExec();
        }
        FieldMainLoop();
        while (DrawSync(1)) {
        }
        VSync(1);
        D_8007EB68[0].isrgb24 = 0;
        D_8007EB68[1].isrgb24 = 0;
        PutDispEnv(&D_8007EB68[D_80075DEC]);
        PutDrawEnv(&D_8007EAAC[D_80075DEC]);
        g_PrevGameState = GAMESTATE_FIELD;
        if (g_FieldState.eventCmd == EVTCMD_TITLE_SCREEN || g_FieldState.eventCmd == EVTCMD_GAME_OVER ||
            g_FieldState.eventCmd == EVTCMD_PLAY_ENDING_FMV) {
            break;
        }
        if (g_FieldState.eventCmd == EVTCMD_FIELD_MAP_CHANGE) {
            g_FieldState.prevFieldId = g_FieldCurrentMap;
            g_FieldCurrentMap = g_FieldState.eventCmdParam;
            if (g_FieldCurrentMap != D_80071A5C) {
                StopFieldMapPreload();
            }
            if (((u16)g_FieldCurrentMap - 1) < 64U) {
                g_GameState = GAMESTATE_WORLD;
                SysFadeCopyScreen();
                g_FieldState.fadeType = FFT_SYS_FADE_TO_BLACK_FIELD_CHANGE;
                D_80071A58 = 3;
                g_FieldState.fadeAdjust = 0;
                D_8007E768 = 0;
                D_80095DD4 = 1;
                break;
            }
        }
        if (g_FieldState.eventCmd == EVTCMD_LOAD_MINIGAME) {
            g_FieldState.prevFieldId = g_FieldCurrentMap;
            g_FieldCurrentMap = g_FieldState.eventCmdParam;
            switch (g_FieldState.backgroundLayerVisibility[0]) {
            case 0:
                g_GameState = GAMESTATE_HIGHWAY;
                break;
            case 1:
                g_GameState = GAMESTATE_CHOCOBO;
                break;
            case 2:
                g_GameState = GAMESTATE_SNOWBOARD1;
                break;
            case 3:
                g_GameState = GAMESTATE_FORTCONDOR;
                break;
            case 4:
                g_GameState = GAMESTATE_SUBMARIME;
                break;
            case 5:
                g_GameState = GAMESTATE_JET;
                break;
            case 6:
                g_GameState = GAMESTATE_SNOWBOARD2;
                break;
            }
            break;
        }
        if (g_FieldState.eventCmd == EVTCMD_ENTERING_BATTLE || g_FieldState.eventCmd == EVTCMD_CD_CHANGE) {
            break;
        }
        if (g_GameState == GAMESTATE_MENU) {
            SysFadeCopyScreen();
            g_FieldState.fadeType = FFT_SYS_FADE_TO_BLACK_MENU;
            D_80071A58 = 13;
            g_FieldState.fadeAdjust = 0;
            D_8007E768 = 0;
            D_80095DD4 = 1;
            break;
        }
        if (g_GameState == GAMESTATE_MENU_COMMANND || g_GameState == GAMESTATE_LOAD_INSTR2) {
            break;
        }
    }
    VSync(0);
}
