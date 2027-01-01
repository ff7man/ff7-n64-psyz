//! PSYQ=3.3 CC1=2.6.3
#include <game.h>
#include <libetc.h>
#ifdef N64
#include <libcd.h>
#endif
#include "field_private.h"

extern u32 g_FieldKeyState;
extern s8 D_80071C0C;
extern OT_TYPE D_8007E7A0[2];
extern s32 D_800965E4;
extern s32 D_8009A060;
extern u_long* g_MimPaletteData;
extern u32 g_MimPaletteBlockSize;
extern u16 g_MimPaletteX;
extern u16 g_MimPaletteY;
extern u16 g_MimPaletteWidth;
extern u16 g_MimPaletteHeight;
extern u_long* g_MimImage1Data;
extern u32 g_MimImage1BlockSize;
extern s16 g_MimImage1X;
extern s16 g_MimImage1Y;
extern u16 g_MimImage1Width;
extern u16 g_MimImage1Height;
extern u16 g_MimImage1TPage;
extern u_long* g_MimImage2Data;
extern u32 g_MimImage2BlockSize;
extern s16 g_MimImage2X;
extern s16 g_MimImage2Y;
extern u16 g_MimImage2Width;
extern u16 g_MimImage2Height;
extern u16 g_MimImage2TPage;
extern s32 D_80114478;
extern s32 D_8011447C;
extern volatile s16 g_GameState;
#ifdef N64
extern StHEADER D_80075DF0;
#endif

void FieldEntityLineInteract(FieldEntity* entity, FieldLine* lines);
void HandleKawaiDataInModel(FieldRenderData* renderData);
void FieldModelLoadAndInit(void);
void FieldEntityInitPos(void);
void FieldCameraAssign(void);
void FieldEventUpdate(OT_TYPE* ot);
void FieldBGScrollInit(void);
void FieldBGScrollUpdate(void);
void FieldBGShakeUpdate(FieldShakeData* data);
void FieldBGUpdateDrawenv(FieldRenderData* renderData);
void FieldEntityMovementUpdate(u32 keys);
void FieldEntityCheckTalk(void);
void FieldRainUpdate(void);
void FieldArrowsAddToRender(FieldRenderData* renderData, MATRIX* matrix, FieldGateway* gateways);
void SysFadeUpdate(void);
void FieldUpdateMovieStream(void);

static u32 FieldButtonsUpdate(s16* scrollX, s16* scrollY);

s32 FieldMainLoop(void) {
    RECT wideTop = {0, 0, 480, 8};
    RECT wideMiddle = {0, 232, 480, 8};
    RECT wideBottom = {0, 464, 480, 8};
    RECT top = {0, 0, 320, 8};
    RECT middle = {0, 232, 320, 8};
    RECT bottom = {0, 464, 320, 8};
    s16 displayDelay;
    FieldRenderData* renderData;

    g_CameraCenterX = 160;
    g_CameraCenterY = 120;
    if (g_PrevGameState != GAMESTATE_MENU && g_PrevGameState != GAMESTATE_MENU_COMMANND) {
        FieldModelLoadAndInit();
    }
    g_WalkmeshTriangles = (SVECTOR*)(*D_8009A044)->data;
    g_WalkmeshAccesses = (FieldWalkmeshAccess*)(g_WalkmeshTriangles + (*D_8009A044)->triangleCount * 3);
    if (g_PrevGameState != GAMESTATE_MENU && g_PrevGameState != GAMESTATE_BATTLE &&
        g_PrevGameState != GAMESTATE_MENU_COMMANND) {
        FieldEntityInitPos();
    }
    FieldBackgroundInitPackets(
        g_FieldRenderData[0].bg1, g_FieldRenderData[0].bg2, g_FieldRenderData[0].bgAnim, g_FieldRenderData[0].bgDm);
    FieldBackgroundInitPackets(
        g_FieldRenderData[1].bg1, g_FieldRenderData[1].bg2, g_FieldRenderData[1].bgAnim, g_FieldRenderData[1].bgDm);
    FieldRainInit(&g_FieldRenderData[0]);
    FieldRainInit(&g_FieldRenderData[1]);
    displayDelay = 1;
    g_FieldMovieJustStarted = 0;
    D_801142C8 = 0;
    g_FieldMoviePlayed = 0;
    D_80071C0C = 0;
    g_IsFieldLoading = 0;
#ifdef N64
    {
        extern void N64_ResetFaceTexCache(void);
        N64_ResetFaceTexCache();
    }
#endif

    while (1) {
        if (!displayDelay) {
            D_80075DEC++;
        }
        D_80075DEC &= 1;
        g_FieldState.renderBuffer = D_80075DEC;
        renderData = &g_FieldRenderData[D_80075DEC];
        ClearOTagR(renderData->ot, 4096);
        ClearOTagR(&renderData->otUi, 1);
        FieldCameraAssign();
        g_FieldKeyState = FieldButtonsUpdate(&g_CameraScrollX, &g_CameraScrollY);
        g_FieldState.currentMovieFrame = D_80075D00->unk8;
#ifdef N64
        {
            extern int N64_MovieIsPlaying(void);
            extern int N64_MovieCurFrame(void);
            extern int N64_MovieTotalFrames(void);
            extern void N64_MovieLoadCameraFrame(int idx0, void* cam_dst);
            extern void N64_MovieCloseCam(void);
            extern void N64_SetAudioFastForward(int on);
            extern void N64_VSyncResetAnchor(void);
            extern void Psyz_SpuFastForwardFlushKeyOff(void);
            extern void AkaoMainUpdate(void);
            static u32 s_prev_movie_raw_keys = 0;
            u32 raw_keys = g_FieldState.activeKeysRaw;
            int start_pressed = (raw_keys & PAD_START) && !(s_prev_movie_raw_keys & PAD_START);
            s_prev_movie_raw_keys = raw_keys;
            if (g_FieldMovieJustStarted && N64_MovieIsPlaying() && start_pressed && N64_MovieCurFrame() >= 4) {
                int cur = N64_MovieCurFrame();
                int total = N64_MovieTotalFrames();
                // Skip the whole movie: run the script up to the movie's last frame, then drop into gameplay.
                N64_SetAudioFastForward(1);
                SysMovieAbortPlay();
                for (int f = cur + 1; f <= total; f++) {
                    if (f == total || ((f & 7) == 0)) {
                        N64_MovieLoadCameraFrame(f - 1, g_MovieCamera);
                    }
                    D_80075DF0.frameCount = (u32)f;
                    g_FieldState.currentMovieFrame = (u32)f;
                    ClearOTagR(&renderData->otUi, 1);
                    g_FieldKeyState = 0;
                    FieldCameraAssign();
                    FieldEventUpdate(&renderData->otUi);
                    for (int t = 0; t < 16; t++) {
                        AkaoMainUpdate();
                    }
                    Psyz_SpuFastForwardFlushKeyOff();
                    if (g_FieldState.eventCmd != EVTCMD_PLAY_MOVIE && g_FieldState.eventCmd != EVTCMD_NONE) {
                        break;
                    }
                }
                N64_MovieCloseCam();
                N64_SetAudioFastForward(0);
                N64_VSyncResetAnchor();
                D_801142C8 = 1;
                g_FieldMovieJustStarted = 0;
                g_FieldMoviePlayed = 0;
                if (g_FieldState.eventCmd == EVTCMD_PLAY_MOVIE) {
                    g_FieldState.movieCommandState = MOVCMD_DONE;
                }
                FieldCameraAssign();
                ClearOTagR(&renderData->otUi, 1);
            }
        }
#endif
#ifdef PLATFORM_PSYZ
        // FF7_TRACE=2: the tick and the keys FieldButtonsUpdate read (src/pc/main.c)
        extern void NativeTraceFieldTick(void);
        NativeTraceFieldTick();
        // The native movie drive owns the event command until its movie ends.
        extern s32 NativeDriveMovie(void);
        if (!NativeDriveMovie())
#endif
            FieldEventUpdate(&renderData->otUi);
        g_PlayerModelId = g_FieldState.pcModelId;
        FieldBGScrollInit();
        FieldBGScrollUpdate();
        FieldBGShakeUpdate(&g_FieldState.shakeX);
        FieldBGShakeUpdate(&g_FieldState.shakeY);
        FieldBGUpdateDrawenv(renderData);
        PreloadNextFieldMap(&g_FieldEntity[g_PlayerModelId], g_FieldTriggers->gateways);
        if ((g_FieldState.activeKeysRaw & (PAD_START | PAD_SELECT | PAD_R1 | PAD_R2 | PAD_L1 | PAD_L2)) ==
            (PAD_START | PAD_SELECT | PAD_R1 | PAD_R2 | PAD_L1 | PAD_L2)) {
            g_FieldState.eventCmd = EVTCMD_TITLE_SCREEN;
            SysMovieAbortPlay();
            StopFieldMapPreload();
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_FIELD_MAP_CHANGE) {
            break;
        }
        if (g_FieldState.eventCmd == EVTCMD_LOAD_MINIGAME) {
            StopFieldMapPreload();
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_CD_CHANGE) {
            StopFieldMapPreload();
            g_GameState = GAMESTATE_CHANGE_DISK;
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_UNK19) {
            g_GameState = GAMESTATE_LOAD_INSTR2;
            StopFieldMapPreload();
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_YUFFIE_STEALS_MATERIA ||
            g_FieldState.eventCmd == EVTCMD_YUFFIE_RETURNS_MATERIA ||
            g_FieldState.eventCmd == EVTCMD_REMOVE_CHARS_MATERIA_ACCESSORY || g_FieldState.eventCmd == EVTCMD_UNK15 ||
            g_FieldState.eventCmd == EVTCMD_MASTER_MATERIA_CHECK ||
            g_FieldState.eventCmd == EVTCMD_ADD_MASTER_MATERIA ||
            g_FieldState.eventCmd == EVTCMD_JENOVA_SYNTH_COPY_LEVELS) {
            g_GameState = GAMESTATE_MENU_COMMANND;
            StopFieldMapPreload();
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_CHAR_NAME_ENTRY || g_FieldState.eventCmd == EVTCMD_PARTY_SELECT ||
            g_FieldState.eventCmd == EVTCMD_PARTY_MENU || g_FieldState.eventCmd == EVTCMD_SAVE_SCREEN ||
            g_FieldState.eventCmd == EVTCMD_SHOP || g_FieldState.eventCmd == EVTCMD_UNK12 ||
            g_FieldState.eventCmd == EVTCMD_UNK13) {
            g_GameState = GAMESTATE_MENU;
            StopFieldMapPreload();
            return;
        }
        if ((g_FieldKeyState & PAD_TRIANGLE) && !g_FieldState.menuDisabled && !g_FieldMoviePlayed &&
            !g_FieldMovieJustStarted) {
            g_GameState = GAMESTATE_MENU;
            g_FieldState.eventCmd = EVTCMD_PARTY_MENU;
            g_FieldState.eventCmdParam = 0;
            StopFieldMapPreload();
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_PLAY_ENDING_FMV || g_FieldState.eventCmd == EVTCMD_GAME_OVER) {
            StopFieldMapPreload();
            return;
        }
        if (g_FieldState.eventCmd == EVTCMD_ENTERING_BATTLE) {
            g_FieldState.pcPosX = g_FieldEntity[g_PlayerModelId].PosX / 4096;
            g_FieldState.pcPosY = g_FieldEntity[g_PlayerModelId].PosY / 4096;
            g_FieldState.pcPosI = g_FieldEntity[g_PlayerModelId].PosI;
            g_GameState = GAMESTATE_BATTLE;
            StopFieldMapPreload();
            return;
        }
        FieldEntityMovementUpdate(g_FieldKeyState);
        FieldEntityLineInteract(&g_FieldEntity[g_PlayerModelId], g_FieldLines);
        FieldEntityCheckTalk();
#ifdef N64
        HandleKawaiDataInModel(renderData);
        if (!g_FieldMovieJustStarted || D_8009A060 == 1) {
            AddBackgroundToRender(renderData);
        }
#ifdef PLATFORM_PSYZ
        extern void NativeBgShot(FieldRenderData * renderData, s32 drawn);
        NativeBgShot(renderData, !g_FieldMovieJustStarted || D_8009A060 == 1);
#endif
#else
        if (!g_FieldMovieJustStarted || D_8009A060 == 1) {
            AddBackgroundToRender(renderData);
        }
#ifdef PLATFORM_PSYZ
        // FF7_BG_SHOT (src/pc/bgshot.c): the background alone, before the models.
        extern void NativeBgShot(FieldRenderData * renderData, s32 drawn);
        NativeBgShot(renderData, !g_FieldMovieJustStarted || D_8009A060 == 1);
#endif
        HandleKawaiDataInModel(renderData);
#endif
        FieldRainUpdate();
        FieldRainAddToRender(renderData->ot, renderData->rain, &g_FieldCamera->lookAt, &renderData->rainDm);
        FieldArrowsAddToRender(renderData, &g_FieldCamera->lookAt, g_FieldTriggers->gateways);
        SysFadeUpdate();
        D_80114478 = VSync(1);
        while (DrawSync(1)) {
        }
        D_8011447C = VSync(1);
#ifdef N64
        VSync(g_FieldMovieJustStarted && D_800965E4 != 1 ? 4 : 2);
#else
        VSync(g_FieldMovieJustStarted && D_800965E4 != 1 ? 3 : 2);
#endif
        if (displayDelay) {
            if (!--displayDelay) {
                SetDispMask(1);
            }
        }
        ResetGraph(1);
        if (!g_FieldMovieJustStarted) {
            if (!D_801142C8) {
                D_8007EB68[D_80075DEC].isrgb24 = 0;
            } else {
                D_801142C8 = 0;
            }
        }
        PutDispEnv(&D_8007EB68[D_80075DEC]);
        PutDrawEnv(&D_8007EAAC[D_80075DEC]);
        if (!g_FieldMovieJustStarted) {
            ClearImage(&D_8007EAAC[D_80075DEC].clip, 0, 0, 0);
        } else if (!D_8007EB68[D_80075DEC].isrgb24) {
            ClearImage(&top, 0, 0, 0);
            ClearImage(&middle, 0, 0, 0);
            ClearImage(&bottom, 0, 0, 0);
        } else {
            ClearImage(&wideTop, 0, 0, 0);
            ClearImage(&wideMiddle, 0, 0, 0);
            ClearImage(&wideBottom, 0, 0, 0);
        }
        D_8007EBD8 = &D_8007EB68[D_80075DEC];
        D_8007EBD0 = &D_80113F2C[D_80075DEC];
        FieldUpdateMovieStream();
        if (!g_FieldState.mpdspSet) {
            DrawOTag(&renderData->otSceneDrenv);
            DrawOTag(&renderData->ot[4095]);
            DrawOTag(&renderData->otFadeDrenv);
            if (g_FieldState.fadeType != FFT_INSTANT) {
                DrawOTag(&D_8007E7A0[D_80075DEC]);
            }
        }
        DrawOTag(&renderData->otUi);
    }
}

void FieldLoadMimToVram(s32 arg0, void* mimData) {
    RECT rect;
    u8 unused[40];
    u_long* data = mimData;

#ifdef N64
    #define MIM_LE32(v) __builtin_bswap32((u32)(v))
    #define MIM_LE16(v) __builtin_bswap16((u16)(v))
    u32 w0 = MIM_LE32(*data++);
    u32 w1 = MIM_LE32(*data++);
    u32 w2 = MIM_LE32(*data++);
    g_MimPaletteBlockSize = w0;
    g_MimPaletteX = (s16)(w1 & 0xFFFF);
    g_MimPaletteY = (s16)(w1 >> 16);
    g_MimPaletteWidth = (s16)(w2 & 0xFFFF);
    g_MimPaletteHeight = (s16)(w2 >> 16);
    g_MimPaletteData = data;
    data += g_MimPaletteBlockSize / 4 - 3;

    w0 = MIM_LE32(*data++);
    w1 = MIM_LE32(*data++);
    w2 = MIM_LE32(*data++);
    g_MimImage1BlockSize = w0;
    g_MimImage1X = (s16)(w1 & 0xFFFF);
    g_MimImage1Y = (s16)(w1 >> 16);
    g_MimImage1Width = (s16)((w2 & 0xFFFF) * 2);
    g_MimImage1Height = (s16)(w2 >> 16);
    g_MimImage1Data = data;
    data += g_MimImage1BlockSize / 4 - 3;

    w0 = MIM_LE32(*data++);
    w1 = MIM_LE32(*data++);
    w2 = MIM_LE32(*data++);
    g_MimImage2BlockSize = w0;
    g_MimImage2X = (s16)(w1 & 0xFFFF);
    g_MimImage2Y = (s16)(w1 >> 16);
    g_MimImage2Width = (s16)((w2 & 0xFFFF) * 2);
    g_MimImage2Height = (s16)(w2 >> 16);
    g_MimImage2Data = data;
    #undef MIM_LE32
    #undef MIM_LE16
#else
    g_MimPaletteBlockSize = *data++;
    g_MimPaletteX = *data;
    g_MimPaletteY = *data++ >> 16;
    g_MimPaletteWidth = *data;
    g_MimPaletteHeight = *data++ >> 16;
    g_MimPaletteData = data;
    data += g_MimPaletteBlockSize / 4 - 3;

    g_MimImage1BlockSize = *data++;
    g_MimImage1X = *data;
    g_MimImage1Y = *data++ >> 16;
    g_MimImage1Width = *(u16*)data * 2;
    g_MimImage1Height = *data++ >> 16;
    g_MimImage1Data = data;
    data += g_MimImage1BlockSize / 4 - 3;

    g_MimImage2BlockSize = *data++;
    g_MimImage2X = *data;
    g_MimImage2Y = *data++ >> 16;
    g_MimImage2Width = *(u16*)data * 2;
    g_MimImage2Height = *data++ >> 16;
    g_MimImage2Data = data;
#endif

    setRECT(&rect, 0, 480, 256, 16);
    DrawSync(0);
    LoadImage(&rect, g_MimPaletteData);
    DrawSync(0);
    g_MimImage1TPage =
        LoadTPage(g_MimImage1Data, 1, 0, g_MimImage1X, g_MimImage1Y, g_MimImage1Width, g_MimImage1Height);
    if (g_MimImage2BlockSize) {
        DrawSync(0);
        g_MimImage2TPage =
            LoadTPage(g_MimImage2Data, 1, 0, g_MimImage2X, g_MimImage2Y, g_MimImage2Width, g_MimImage2Height);
    }
    DrawSync(0);
#ifdef N64
    {
        extern void N64_InvalidateFieldBgCache(void);
        N64_InvalidateFieldBgCache();
    }
#endif
}

static u32 FieldButtonsUpdate(s16* scrollX, s16* scrollY) {
    FieldState* state = &g_FieldState;

    g_FieldKeyState = InputReadPadsRaw();
    state->activeKeysPrevRaw = state->activeKeysRaw;
    state->activeKeysRaw = g_FieldKeyState;
    state->pressedKeysRaw = (g_FieldKeyState ^ state->activeKeysPrevRaw) & g_FieldKeyState;
    state->releasedKeysRaw = (g_FieldKeyState ^ state->activeKeysPrevRaw) & ~g_FieldKeyState;

    g_FieldKeyState = InputReadPads();
    state->activeKeysPrev = state->activeKeys;
    state->activeKeys = g_FieldKeyState;
    state->pressedKeys = (g_FieldKeyState ^ state->activeKeysPrev) & g_FieldKeyState;
    state->releasedKeys = (g_FieldKeyState ^ state->activeKeysPrev) & ~g_FieldKeyState;

    return g_FieldKeyState;
}
