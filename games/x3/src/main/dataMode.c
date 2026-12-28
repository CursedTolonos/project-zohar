#include "common.h"
#include <stdlib.h>
#include "main/databaseContext.h"
#include "x3_text.h"
#include "main/fontQueue.h"
#include "main/gameLoop.h"
#include "main/gs_packet_setup.h"
#include "main/gameLoopRuntime.h"
#include "main/helpLine.h"
#include "main/keyGuide.h"
#include "main/listFrame.h"
#include "main/mcSaveImage.h"
#include "main/menuPad.h"
#include "main/menuStatusWindows.h"
#include "main/messageRuntime.h"
#include "main/njPlane.h"
#include "main/njString.h"
#include "main/noticeBox.h"
#include "main/padStatus.h"
#include "main/partyRoster.h"
#include "main/planeHost.h"
#include "main/poolBlock.h"
#include "main/shardField.h"
#include "main/sound_driver.h"
#include "main/xc_decode.h"
#include "main/xglCdReadQueue.h"
#include "main/xglDirectQueueRecords.h"
#include "main/xglFontDraw.h"
#include "main/xglFontQueue.h"
#include "main/xgl_cd.h"
#include "main/xgl_font.h"
#include "main/xgl_jpeg.h"
#include "main/xgl_pad.h"
#include "main/xgl_render.h"
#include "main/xgl_thread.h"
#include "main/step_loop.h"
#include "main/itemNameLookup.h"
#include "x3_memory.h"
#include "main/menuBackground.h"
#include "main/saveScreen.h"
#include "main/sineWaves.h"
#include "main/listCursor.h"
#include "x3_frame.h"
#include "zohar/zlog.h"
#include "zohar/zsv_picture.h"

extern s32 (*x3_gRenderCallback)(void);
s32 x3_battleHudBenchOpen(void);

void x3_xglFontSetDepthIndex(int index);
int x3_xglFontGetDepthIndex(void);
void x3_menuPulseCounterSet(s32 newStatusBits);
void x3_menuPulseAdvance(void);
void x3_menuBgClearSections(void);
void x3_sineWavesReset(void);
void x3_sineWavesAdvance(void);
void x3_menuPadUpdate(void);
void x3_keyGuideClearEntries(void);
void x3_njStringResetWindow(NjString *string);
void x3_njStringDrawWindow(NjString *string);
void x3_clearSaveTables(void);
void x3_Game(void);
void x3_narrEvPlayEpisode(s32 episode);
void *x3_xglStudioGetActiveCamera(void);
s32 x3_partyOwnsItem(s32 category, s32 itemId);
void x3_njPlaneDrawJpgQuad(NjPlane *plane, s32 width, s32 height);

/* The cursor of a list (listCursor.c): integers only. */


/* The model viewer (modelViewer.c). */
s32 x3_modelViewerStatusGet(void);
s32 x3_modelViewerEnter(s32 savedArg);
void x3_modelViewerShutdown(void);
const char *x3_modelViewerTextGet(s32 lookupIndex);
s32 x3_modelViewerListCountGet(s32 listIndex);
void x3_modelViewerListSet(s32 row);
void x3_modelViewerPlanesSetup(void);
void x3_modelViewerCursorReset(void);
void x3_modelViewerListRefresh(void);
void x3_modelViewerDraw(void);
void x3_modelViewerShowInit(void);
void x3_modelViewerTitlesFlagSet(s32 shown);
void x3_modelViewerActorRelease(void);
void x3_modelViewerRefresh(void);
void x3_modelViewerUpdate(void);

/* One (button, text) pair of the key guide of the Data mode. */
typedef struct DataModeKeyGuidePair {
    s32 mask;
    const char *text;
} DataModeKeyGuidePair;

/* State block of the Data mode (gDataModeScreen). */
typedef struct DataModeState {
    void *jpegSource;
    void *jpegDestination;
    DataModeKeyGuidePair keyGuide[14];
    s32 fadeInFrame;
    s32 progressValue;
    void (*frameCallback)(void);
    void (*drawCallback)(void);
    const char *sheetText;  /* the help line sheet shown */
    const char *titleText;  /* the title of the screen box */
    s32 stateIndex;
    s32 modelViewerHelpShown;
    s32 chapterRow;         /* the saved cursor of the chapter list */
    s32 unk_3E4;
    s32 chapterWindowStart;
    s32 eventRow;           /* the saved cursor of the event list */
    s32 unk_3F0;
    s32 eventWindowStart;
    s32 sceneRow;           /* the saved cursor of the scene list */
    s32 unk_3FC;
    s32 sceneWindowStart;
    s32 swimsuitAllowed;
    s32 swimsuitOn;
    s32 swimsuitShown;
    s32 discCheck;
    s32 discCheckPrevious;
    s8 eventScreenPhase;
    s8 menuRow;      /* the saved cursor of the Data menu */
    s8 modelListRow; /* the saved cursor of the model list menu */
    s8 frameCallbackFlag;
    s8 saveAnswer;
} DataModeState;

DataModeState x3_gDataModeScreen;

/* The slot of the render state block that holds the drawer of the screen of the current mode. */
#define GAME_LOOP_HOOK (x3_gRenderStateBlock.finalPacketCallbacks[X3_RENDER_HOOK_GAME_LOOP])

void x3_dataModeEnter(void);
void x3_dataModeLeave(void);
s32 x3_dataModeStateMachine(void);
void x3_dataModeDraw(void);

/* The drawer of the screen of the current mode, as the final packet callback it is.
 * PORT: exported so xgl_render.c can re-run it during draw runs between two logic frames. */
void x3_dataModeDrawHook(XglPacket *packet) {
    (void)packet;
    if (x3_StepDrawRun && x3_modelViewerStatusGet() != 0) {
        return;
    }
    x3_dataModeDraw();
}

/* Runs the Data mode like dataModeRun (entry from the debug menu) and returns 0, a nonzero step result points
 * gRenderCallback at battleHudBenchOpen instead. */
s32 x3_dataModeRunFromDebugMenu(void) {
    s32 guardedStepResult;
    s32 savedFlag;

    savedFlag = x3_gVsyncsPerFrame;
    x3_gVsyncsPerFrame = 1;
    x3_dataModeEnter();
    guardedStepResult = x3_dataModeStateMachine();
    x3_dataModeLeave();
    if (guardedStepResult != 0) {
        guardedStepResult = 0;
        x3_gRenderCallback = x3_battleHudBenchOpen;
    }
    x3_gVsyncsPerFrame = savedFlag;
    return guardedStepResult;
}

/* The state key table file (key 0x0900000A), 0x8000 bytes. */
unsigned char x3_stateKeyTableRoot[0x8000];

/* Loads the state key table (XC load key 0x0900000A) into stateKeyTableRoot and waits for the queue to drain. */
void x3_tableSubmitRequest(void) {
    XcLoadCommand packet;
    char path[0x80];
    s32 fileSize;

    memset(x3_stateKeyTableRoot, 0, sizeof(x3_stateKeyTableRoot));
    if (x3_xcKeyBuildFilePath(path, 0x0900000A) != 0) {
        fileSize = x3_xglCdGetAlignedFileSize(path);
        if (fileSize < 0 || (size_t)fileSize > sizeof(x3_stateKeyTableRoot)) {
            zlog_write(zlog_channel("x3"), ZLOG_WARN, "data mode table %s size %d does not fit buffer (%u bytes)", path,
                       fileSize, (unsigned int)sizeof(x3_stateKeyTableRoot));
            return;
        }
    }
    x3_xcBlockClear(&packet);
    packet.key = 0x0900000A;
    packet.buffer = x3_stateKeyTableRoot;
    x3_xcLoadFile(&packet);
    x3_xglCdWaitQueueDrain(0, 0, 0);
}

/* Looks up slotKey in the slot key table, whose offset is word 0x19 of stateKeyTableRoot. */
const char *x3_stateSlotKeyLookup(s32 slotKey) {
    s32 slotKeyTableOffset;

    /* PORT: word the Event Theater disc notices for converted PC disc data instead of disc trays. */
    switch (slotKey) {
    case 17: return x3_text(X3_TEXT_MAIN_DATA_PC_DISC_TITLE);
    case 18: return x3_text(X3_TEXT_MAIN_DISC_PC_CHECKING);
    case 19: return x3_text(X3_TEXT_MAIN_DATA_PC_DISC_MISSING);
    case 20:
    case 23:
    case 24: return x3_text(X3_TEXT_MAIN_DISC_PC_WAIT_1);
    case 21:
    case 22:
    case 25: return x3_text(X3_TEXT_MAIN_DISC_PC_WAIT_2);
    default: break;
    }
    slotKeyTableOffset = x3_tableGetWord(x3_stateKeyTableRoot, 0x19);
    return x3_tableResolveEntry(&x3_stateKeyTableRoot[slotKeyTableOffset], slotKey);
}

/* Looks up key of group groupId in the group key table (word 1 of stateKeyTableRoot, 8 bytes per group). */
const char *x3_groupKeyLookup(s32 groupId, s32 key) {
    s32 groupKeyTableOffset;

    groupKeyTableOffset = x3_tableGetWord(x3_stateKeyTableRoot, 1);
    return x3_tableResolveEntry(&x3_stateKeyTableRoot[groupKeyTableOffset], key + (groupId * 8));
}

/* Returns the second word (+4) of the key record of group groupId. */
s32 x3_groupKeySecondWordGet(s32 groupId) {
    s32 groupKeyTableOffset;

    groupKeyTableOffset = x3_tableGetWord(x3_stateKeyTableRoot, 1);
    return x3_tableGetWord(&x3_stateKeyTableRoot[groupKeyTableOffset], (groupId * 8) + 4);
}

/* Returns the key of member 0 or 1 of the group pair groupId (table word 3, 4 bytes per group), null for any other
 * member. */
const char *x3_groupPairKeyValueGet(s32 groupId, s32 pairMember) {
    u8 *groupPairKeyTable;

    groupPairKeyTable = &x3_stateKeyTableRoot[x3_tableGetWord(x3_stateKeyTableRoot, 3)];
    if (pairMember == 0) {
        return x3_tableResolveEntry(groupPairKeyTable, (groupId * 4) + 1);
    }
    if (pairMember == 1) {
        const char *text = x3_tableResolveEntry(groupPairKeyTable, (groupId * 4) + 3);
        const char *discNote = text != 0 ? strstr(text, " You will need ") : 0;

        /* PORT: omit the trailing "You will need ... DISC 1/2." sentence from Event Theater chapter help. */
        if (discNote != 0) {
            static char chapterHelpText[128];
            size_t len = (size_t)(discNote - text);

            if (len < sizeof(chapterHelpText)) {
                memcpy(chapterHelpText, text, len);
                chapterHelpText[len] = 0;
                return chapterHelpText;
            }
        }
        return text;
    }
    return 0;
}

/* Returns the auxiliary word (+2) of the group pair record of groupId (table word 3). */
s32 x3_groupPairKeyAuxWordGet(s32 groupId) {
    s32 groupPairKeyTableOffset;

    groupPairKeyTableOffset = x3_tableGetWord(x3_stateKeyTableRoot, 3);
    return x3_tableGetWord(&x3_stateKeyTableRoot[groupPairKeyTableOffset], (groupId * 4) + 2);
}

/* One slot record of a group of the state key table. */
typedef struct SlotRecord {
    s32 unmodeled_00;
    const char *eventName; /* word 1: the event name */
    const char *sceneName; /* word 2: the scene name */
    s32 tier;              /* word 3 */
    s32 startWord;         /* word 4 */
    s32 endWord;           /* word 5 */
    s32 unlockLimit;       /* word 6: the story progress that unlocks it */
    s32 pictureWord;       /* word 7 */
} SlotRecord;

/* Fills record with the keys and words of slot slotNumber of group groupId (8 words per slot). */
void x3_groupSlotKeyRecordFill(SlotRecord *record, s32 groupId, s32 slotNumber) {
    s32 tableWordIndex;
    s32 recordOffset;
    s32 slotKeyOffset;
    u8 *groupSlotKeyTable;

    memset(record, 0, sizeof(*record));
    tableWordIndex = (groupId * 2) + 1;
    if (groupId < 0 || slotNumber < 0 || (size_t)tableWordIndex * 4u + 4u > sizeof(x3_stateKeyTableRoot)) {
        return;
    }
    recordOffset = x3_tableGetWord(x3_stateKeyTableRoot, tableWordIndex);
    if (recordOffset < 0 || (size_t)recordOffset >= sizeof(x3_stateKeyTableRoot) ||
        (size_t)slotNumber >= (sizeof(x3_stateKeyTableRoot) - (size_t)recordOffset) / 32u) {
        return;
    }
    groupSlotKeyTable = &x3_stateKeyTableRoot[recordOffset];
    slotKeyOffset = slotNumber * 8;
    record->eventName = x3_tableResolveEntry(groupSlotKeyTable, slotKeyOffset + 1);
    record->sceneName = x3_tableResolveEntry(groupSlotKeyTable, slotKeyOffset + 2);
    record->tier = x3_tableGetWord(groupSlotKeyTable, slotKeyOffset + 3);
    record->startWord = x3_tableGetWord(groupSlotKeyTable, slotKeyOffset + 4);
    record->endWord = x3_tableGetWord(groupSlotKeyTable, slotKeyOffset + 5);
    record->unlockLimit = x3_tableGetWord(groupSlotKeyTable, slotKeyOffset + 6);
    record->pictureWord = x3_tableGetWord(groupSlotKeyTable, slotKeyOffset + 7);
}

/* The Memory Code block: the three cursors, the strings (the chapter list uses them as one row of 31, the event screen
 * as 5 event names and 14 scene rows), the event slots, the two list frames and the counters of the event screen. */
typedef struct MemoryCodeEventBlock {
    ListCursor chapterCursor;
    ListCursor eventCursor;
    ListCursor sceneCursor;
    union {
        NjString chapterSlots[31];
        struct {
            NjString names[5];
            NjString rows[14];
        } event;
    } strings;
    s32 peakRowWidth;  /* widest row */
    s32 previousReady; /* the chapter of the last event screen step */
    s32 slots[20];
    ListFrame eventPlane;
    ListFrame scenePlane;
    s32 stateA; /* 1 while the event list has the focus */
    s32 stateB;
    s32 flagsNow;
    s32 flagsPrevious;
    s16 seedFirst;
    s16 seedSecond;
    u8 chapterCount;  /* rows of the chapter list */
    s8 chapterRow;    /* the chapter chosen */
    s8 slotCount;     /* events listed */
    s8 ordinal;
    s8 eventShown;    /* the event the picture belongs to */
    s8 sceneShown;
    s8 ctlA;
    s8 ctlB;
    s8 jpegDecodeStatus; /* 1 once the picture is decoded */
} MemoryCodeEventBlock;

MemoryCodeEventBlock x3_gMemoryCodeEventBlockSet;

#define MCE (x3_gMemoryCodeEventBlockSet)

/* Walks the 0x20-byte records of group groupId, each record starts with the "EVE" tag. For every record it stores the
 * running ordinal of the slots that hit into the slots of the Memory Code block. */
void x3_memoryCodeBuildEvents(s32 groupId) {
    u8 *record;
    u8 *cursor;
    u8 *tableEnd = x3_stateKeyTableRoot + sizeof(x3_stateKeyTableRoot);
    s32 recordOffset;
    s32 recordIndex;
    s32 hitCount;
    s32 slotKeyBase;

    recordIndex = 0;
    hitCount = 0;
    MCE.slotCount = 0;
    MCE.ordinal = 0;
    memset(MCE.slots, -1, sizeof(MCE.slots));
    if (groupId < 0 || (size_t)(groupId * 2 + 1) * 4u + 4u > sizeof(x3_stateKeyTableRoot)) {
        return;
    }
    recordOffset = x3_tableGetWord(x3_stateKeyTableRoot, groupId * 2 + 1);
    if (recordOffset < 0 || (size_t)recordOffset + 0x20u > sizeof(x3_stateKeyTableRoot)) {
        return;
    }
    record = &x3_stateKeyTableRoot[recordOffset];
    if ((s8)record[0] == 0x45 && (s8)record[1] == 0x56 && (s8)record[2] == 0x45) {
        cursor = record;
        for (;;) {
            slotKeyBase = recordIndex * 8;
            recordIndex++;
            if (x3_tableResolveEntry(record, slotKeyBase + 1)) {
                if (hitCount < 19) {
                    MCE.slots[hitCount] = MCE.ordinal;
                    hitCount++;
                    MCE.slotCount++;
                }
            }
            if (x3_tableResolveEntry(record, slotKeyBase + 2)) {
                MCE.ordinal++;
            }
            cursor += 0x20;
            if (cursor + 0x20 > tableEnd ||
                !((s8)cursor[0] == 0x45 && (s8)cursor[1] == 0x56 && (s8)cursor[2] == 0x45)) {
                break;
            }
        }
    }
    MCE.slots[hitCount] = MCE.ordinal;
}

/* Re-filters the pending slots of the current group against slotKeyLimit and counts the ones that pass. */
void x3_memoryCodeCountUnlockedEvents(void) {
    SlotRecord slotAttributes;
    s32 slotIndex;
    s32 pendingSlotCount;

    pendingSlotCount = (s8)MCE.slotCount;
    MCE.slotCount = 0;
    for (slotIndex = 1; slotIndex < pendingSlotCount + 1 && slotIndex < 20; slotIndex++) {
        if (MCE.slots[slotIndex] <= 0) {
            continue;
        }
        x3_groupSlotKeyRecordFill(&slotAttributes, MCE.chapterRow + 2, MCE.slots[slotIndex] - 1);
        if (x3_gDataModeScreen.progressValue >= slotAttributes.unlockLimit) {
            MCE.slotCount++;
        }
    }
}

/* Runs one Data mode step with gVsyncsPerFrame forced to 1, then restores the previous value. */
void x3_dataModeRun(void) {
    s32 savedFlag;

    savedFlag = x3_gVsyncsPerFrame;
    x3_gVsyncsPerFrame = 1;
    x3_dataModeEnter();
    x3_dataModeStateMachine();
    x3_dataModeLeave();
    x3_gVsyncsPerFrame = savedFlag;
}

void x3_dataModeRebuild(void);
s32 x3_jpegBuffersRelease(void);
void x3_memoryCodeEventScreenInit(void);
s32 x3_tuSceneSetupPoll(void);
s32 x3_dataModeSwimsuitAllowed(void);
void x3_allocateBuffers(void);
extern unsigned char x3_gModelViewerSeenFlags[256];
extern char x3_gDataModeSheetName[];
s8 x3_runFrameCallbackAndGetFlag(void);

/* The first word of the active camera: the mode it is set to while the Data mode plays an event scene. */
typedef struct StudioCameraHead {
    s32 unmodeled_00;
    s32 mode;
} StudioCameraHead;

/* State machine of the Data mode: runs the handler of gDataModeScreen.stateIndex, repeating until frameCallbackFlag is
 * set, and returns that flag. */
s32 x3_dataModeStateMachine(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s8 frameFlag = 0;
    s8 frameFlagByte;
    StateSaveImage *placement = &x3_gSaveImage.savedState;

    do {
        switch (state->stateIndex - 1) {
        case 2:
            x3_jpegBuffersRelease();
            x3_xglCdWaitQueueDrain(3, 0, 0);
            x3_gVsyncsPerFrame = 2;
            x3_Game();
            x3_gVsyncsPerFrame = 1;
            x3_xglRenderLockClear();
            if (x3_xglStudioGetActiveCamera() != 0) {
                ((StudioCameraHead *)x3_xglStudioGetActiveCamera())->mode = 4;
            }
            state->stateIndex = 2;
            x3_dataModeRebuild();
            x3_allocateBuffers();
            state->stateIndex = 2;
            state->frameCallback = x3_memoryCodeEventScreenInit;
            x3_helpLineSetText(x3_gDataModeSheetName);
            x3_helpLineUpdate();
            state->frameCallback();
            x3_xglPadSetRepeat(0, 0xF00C, 0xA, 3);
            break;
        case 0:
            x3_clearSaveTables();
            GAME_LOOP_BLOCK->loopFlags = 0;
            memset(x3_gModelViewerSeenFlags, 0, 0x100);
            x3_saveScreenRun(1);
            frameFlagByte = state->saveAnswer;
            if (frameFlagByte == 1) {
                state->frameCallbackFlag = frameFlagByte;
            } else if (frameFlagByte >= 0) {
                state->progressValue = x3_storyProgressOrClearGet();
                state->stateIndex = 2;
                GAME_LOOP_HOOK = x3_dataModeDrawHook;
            } else {
                x3_dataModeRebuild();
                x3_xglPadSetRepeat(0, 0xF00C, 0xA, 3);
                x3_stateRestore(placement);
                x3_xglMcImageUnpack();
                state->swimsuitAllowed = x3_dataModeSwimsuitAllowed();
                state->progressValue = x3_storyProgressOrClearGet();
                state->stateIndex = 2;
                GAME_LOOP_HOOK = x3_dataModeDrawHook;
            }
            break;
        case 3:
            GAME_LOOP_HOOK = 0;
            x3_narrEvPlayEpisode(0);
            GAME_LOOP_HOOK = x3_dataModeDrawHook;
            x3_dataModeRebuild();
            state->stateIndex = 2;
            x3_xglPadSetRepeat(0, 0xF00C, 0xA, 3);
            /* Polls pad bits 0x40 and 0x10: each one starts the scene setup (dataModeRebuild, frame callback
             * dataMenuInit) and sets gSceneSetupDone, which is returned. */
            if (x3_tuSceneSetupPoll() == 0) {
                x3_xglSleep();
            }
            break;
        case 4:
            GAME_LOOP_HOOK = 0;
            x3_narrEvPlayEpisode(1);
            GAME_LOOP_HOOK = x3_dataModeDrawHook;
            x3_dataModeRebuild();
            state->stateIndex = 2;
            x3_xglPadSetRepeat(0, 0xF00C, 0xA, 3);
            if (x3_tuSceneSetupPoll() == 0) {
                x3_xglSleep();
            }
            break;
        case 5:
            GAME_LOOP_HOOK = 0;
            x3_narrEvPlayEpisode(3);
            GAME_LOOP_HOOK = x3_dataModeDrawHook;
            state->stateIndex = 2;
            x3_xglPadSetRepeat(0, 0xF00C, 0xA, 3);
            if (x3_tuSceneSetupPoll() == 0) {
                x3_xglSleep();
            }
            break;
        case 1:
        default:
            /* PORT: Data mode menus (outside the 3D model viewer) advance by pieces at 120+ fps. */
            if (x3_modelViewerStatusGet() != 0) {
                x3_StepLoopLeave();
                x3_runFrameCallbackAndGetFlag();
                x3_xglSleep();
            } else {
                if (!x3_StepLoopFrameBegin()) {
                    x3_StepLoopDrawRunBegin();
                    x3_StepLoopDrawRunEnd();
                    continue;
                }
                x3_runFrameCallbackAndGetFlag();
                if (state->frameCallbackFlag != 0 || state->stateIndex != 2 || x3_modelViewerStatusGet() != 0) {
                    x3_StepLoopLeave();
                    x3_xglSleep();
                } else {
                    x3_StepLoopShownForPicture();
                    x3_StepLoopFrameEnd();
                }
            }
            break;
        }
        frameFlag = state->frameCallbackFlag;
    } while (frameFlag == 0);
    x3_StepLoopLeave();
    return frameFlag;
}

void x3_initStateTable(void);
void x3_dataMenuInit(void);
void x3_dataModeKeyGuideSet(s32 sheetIndex);
void x3_xcBlockPointersReload(void);

/* Rebuilds the Data mode state: pads, render, CD queue, state table, sine waves and the frame callback. */
void x3_dataModeRebuild(void) {
    x3_gVsyncsPerFrame = 1;
    x3_xglPadInitial();
    x3_menuPadReset();
    x3_xglRenderClearFrame();
    x3_xglRenderClearColor(0);
    x3_poolInit(x3_memUpperAt(0x00F00000u), 0x1100000);
    x3_xglCdReadQueueClear();
    x3_xcLoadTablesReset();
    x3_tableSubmitRequest();
    x3_gDataModeScreen.sheetText = 0;
    x3_gDataModeScreen.titleText = 0;
    x3_xcBlockPointersReload();
    x3_initStateTable();
    x3_dataModeKeyGuideSet(0);
    x3_helpLineReset();
    x3_helpLineSetText(0);
    x3_gDataModeScreen.frameCallback = x3_dataMenuInit;
    x3_gDataModeScreen.modelViewerHelpShown = 0;
    x3_sineWavesReset();
    x3_gDataModeScreen.frameCallbackFlag = 0;
    GAME_LOOP_HOOK = x3_dataModeDrawHook;
}

void x3_dataModeSaveAnswerClear(void);

/* Entry setup of the Data mode: runs dataModeRebuild, then clears the per-frame flags of the state block. */
void x3_dataModeEnter(void) {
    DataModeState *state = &x3_gDataModeScreen;

    x3_dataModeRebuild();
    state->eventScreenPhase = 0;
    state->stateIndex = 1;
    state->unk_3F0 = 0;
    state->eventRow = 0;
    state->eventWindowStart = 0;
    state->unk_3FC = 0;
    state->sceneRow = 0;
    state->sceneWindowStart = 0;
    state->unk_3E4 = 0;
    state->chapterRow = 0;
    state->chapterWindowStart = 0;
    state->menuRow = 0;
    state->modelListRow = 0;
    state->swimsuitOn = 0;
    state->progressValue = 0;
    state->swimsuitShown = 1;
    x3_dataModeSaveAnswerClear();
}

void x3_advanceCounter(void);

/* Runs one frame: sine waves, the frame callback, counter and sheet update, returns the frame callback flag. */
s8 x3_runFrameCallbackAndGetFlag(void) {
    DataModeState *screenState = &x3_gDataModeScreen;
    void (*frameCallback)(void);

    x3_sineWavesAdvance();
    x3_menuPadUpdate();
    frameCallback = screenState->frameCallback;
    screenState->frameCallbackFlag = 0;
    frameCallback();
    x3_advanceCounter();
    x3_keyGuideUpdate();
    x3_helpLineSetText(screenState->sheetText);
    x3_helpLineUpdate();
    return screenState->frameCallbackFlag;
}

/* Queues font state entry stateEntryId, then restores the font colour index and state mask that were active before. */
void x3_xglFontRunWithSavedColor(s32 stateEntryId) {
    s32 previousStateMask;
    s32 previousColorIndex;

    previousColorIndex = x3_xglFontGetDepthIndex();
    previousStateMask = x3_xglFontGetStateMask();
    x3_xglFontSetDepthIndex(0xFFFF01);
    x3_keyGuideDrawAt(stateEntryId);
    x3_fontQueueColorState(previousStateMask);
    x3_xglFontSetDepthIndex(previousColorIndex);
}

void x3_blockFadeInDraw(void);
void x3_dataModeTitleBoxDraw(void);

/* Per-frame draw of the current Data mode screen: fade-in while no model is shown, the sheet at its latched position,
 * the frame callback of the screen, then the font flush. */
void x3_dataModeDraw(void) {
    if (x3_modelViewerStatusGet() == 0) {
        x3_blockFadeInDraw();
    }
    x3_xglFontRunWithSavedColor(398 - x3_helpLineGetOffset());
    x3_helpLineDrawRow(415);
    x3_gDataModeScreen.drawCallback();
    x3_dataModeTitleBoxDraw();
    x3_xglFontFlush();
}

void x3_xcBlockFlagsRefresh(void);

/* Leaves the Data mode: clears the pad repeat and the callback slot, resets the render colour and alpha. */
void x3_dataModeLeave(void) {
    x3_xglPadSetRepeat(0, 0xF00C, 5, 1);
    GAME_LOOP_HOOK = 0;
    x3_xcBlockFlagsRefresh();
    x3_xglRenderClearColor(0x80000000u);
    x3_xglRenderClearFrame();
}

/* Draws the title box of the Data mode screens with its text (titleText). */
void x3_dataModeTitleBoxDraw(void) {
    FontRect rect;
    NjString titleString;
    s32 savedColorIndex;
    s32 savedStateMask;
    int savedAnchor = x3_frame_anchor();

    x3_frame_anchor_set(ZR_ANCHOR_LEFT);
    savedColorIndex = x3_xglFontGetDepthIndex();
    savedStateMask = x3_xglFontGetStateMask();
    x3_fontQueueDepthTest(0);
    x3_xglFontSetDepthIndex(0xFFFF01);
    rect.left = 0x6FF8;
    rect.top = 0x72A8;
    rect.right = 0x71A8;
    rect.bottom = 0x7438;
    x3_fontQueueColorState(0x734B3E3E);
    x3_xglFontDrawBoxBlend(&rect, 0x22, 0x73221E1D, 1);
    rect.left = 0x71F8;
    rect.right = 0x7E48;
    x3_xglFontDrawDefault(&rect, 0);
    rect.left = 0x71B8;
    rect.top = 0x72D8;
    rect.right = 0x71E8;
    rect.bottom = 0x7438;
    x3_xglFontBindAtlas();
    x3_xglFontQueueHighlightPanel(rect.left, rect.top, 1, 0x5A);
    x3_njStringReset(&titleString);
    x3_njStringSetPosition(&titleString, 44.0f, 13.0f);
    x3_njStringSetColor(&titleString, 196, 196, 196);
    x3_njStringSetZoom(&titleString, 14, 14);
    x3_njStringSetLineText(&titleString, x3_gDataModeScreen.titleText);
    x3_njStringSetFlags(&titleString, 12);
    x3_njStringDraw(&titleString);
    x3_fontQueueColorState(savedStateMask);
    x3_xglFontSetDepthIndex(savedColorIndex);
    x3_frame_anchor_set(savedAnchor);
}

/* The shard field of the Data mode background (a 0x340-byte block). */
static ShardFieldBlock gDataModeShardBlock;

/* Reloads the XC block: clears the block status bits, clears and reloads the payload sections, reinitialises the shard
 * field and clears its word at byte offset 0x340. */
void x3_xcBlockPointersReload(void) {
    x3_menuPulseCounterSet(0);
    x3_menuBgClearSections();
    x3_menuBgLoadSections();
    x3_shardFieldInit(&gDataModeShardBlock);
}

/* Advances the block status and the fade-in frame counter of the Data mode state. */
void x3_advanceCounter(void) {
    s32 fadeBefore = x3_gDataModeScreen.fadeInFrame;

    x3_menuPulseAdvance();
    x3_gDataModeScreen.fadeInFrame = x3_gDataModeScreen.fadeInFrame + 1;
    x3_StepShownMoved(&x3_gDataModeScreen.fadeInFrame, X3_STEP_SHOWN_INT, &fadeBefore);
}

/* Fade-in overlay of the Data mode background: alpha scales with fadeInFrame until the 16-frame fade is done. */
void x3_blockFadeInDraw(void) {
    s32 alphaScale;
    u8 fade;

    x3_xglFontSetDepthIndex(0x64);
    alphaScale = 0x80;
    if (x3_gDataModeScreen.fadeInFrame < 0x10) {
        fade = x3_gDataModeScreen.fadeInFrame;
        alphaScale = (fade * 8) & 0xFF;
    }
    x3_xglFontSetAlphaScale(alphaScale);
    x3_shardFieldUpdate((ShardField *)&gDataModeShardBlock);
    x3_xglFontSetAlphaScale(0x80);
    x3_xglFontSetDepthIndex(0xFFFF01);
}

/* Resets the XC block flags of the shard field. */
void x3_xcBlockFlagsRefresh(void) {
    x3_shardFieldRelease(&gDataModeShardBlock);
}

/* Initialises the Data mode state: the init values and the slot keys 1-26 read from the state key table. */
void x3_initStateTable(void) {
    DataModeKeyGuidePair *pair = x3_gDataModeScreen.keyGuide;

    x3_keyGuideReset();
    pair[0].mask = 0x10;
    pair[0].text = x3_stateSlotKeyLookup(3);
    pair[1].mask = 0x40;
    pair[1].text = x3_stateSlotKeyLookup(2);
    pair[2].mask = 0x20;
    pair[2].text = x3_stateSlotKeyLookup(1);
    pair[3].mask = 8;
    pair[3].text = x3_stateSlotKeyLookup(4);
    pair[4].mask = 4;
    pair[4].text = 0;
    pair[5].mask = 0x80;
    pair[5].text = x3_stateSlotKeyLookup(0xB);
    pair[6].mask = 8;
    pair[6].text = x3_stateSlotKeyLookup(0xD);
    pair[7].mask = 4;
    pair[7].text = 0;
    pair[8].mask = 0x80;
    pair[8].text = x3_stateSlotKeyLookup(0xE);
    pair[9].mask = 0x80;
    pair[9].text = x3_stateSlotKeyLookup(0xF);
    pair[10].mask = 8;
    pair[10].text = x3_stateSlotKeyLookup(0x10);
    pair[11].mask = 4;
    pair[11].text = 0;
    pair[12].mask = 8;
    pair[12].text = x3_stateSlotKeyLookup(0x1A);
    pair[13].mask = 4;
    pair[13].text = 0;
}

/* The key guide pairs of each sheet index (indexes into the pairs of the state block, -1 ends a row). */
static const s8 gKeyGuideSheets[11][7] = {
    {1, 2, -1},        {0, 1, 2, -1},        {0, 1, 2, 3, 4, -1}, {0, 1, 2, 10, 11, -1},
    {0, 1, 2, 8, 10, 11, -1}, {0, 1, 2, 9, 10, 11, -1}, {1, -1},
    {0, 1, 2, -1},     {0, 1, 2, 12, 13, -1}, {0, 1, 5, 6, 7, -1},   {0, 1, 2, -1},
};

/* Sets up the key guide of sheet index: each sheet passes its (button mask, text) pairs to keyGuideAddEntry in order
 * and then calls keyGuideCommit. */
void x3_dataModeKeyGuideSet(s32 sheetIndex) {
    s32 i;

    if (sheetIndex < 0 || sheetIndex > 10) {
        return;
    }
    x3_keyGuideClearEntries();
    for (i = 0; gKeyGuideSheets[sheetIndex][i] >= 0; i++) {
        s32 pairIndex = gKeyGuideSheets[sheetIndex][i];

        x3_keyGuideAddEntry(x3_gDataModeScreen.keyGuide[pairIndex].mask, x3_gDataModeScreen.keyGuide[pairIndex].text);
    }
    x3_keyGuideCommit();
}

extern s32 x3_gDataModeLayoutTable[];
void x3_dataMenuFramesDraw(void);
void x3_dataMenuTick(void);

/* The Data menu: its cursor, the four rows, the level notice box and the widest row. */
typedef struct DataMenuBlock {
    ListCursor cursor;
    NjString slots[4];
    NoticeBox panel;
    s32 maxWidth;
    s32 litMask;
    s32 frameFlag;
} DataMenuBlock;

static DataMenuBlock gDataMenu;

/* Builds the Data menu (four rows): their strings, positions and lit flags, then resets the counters and installs the
 * model list callbacks. */
void x3_dataMenuInit(void) {
    s32 groupIndex;
    NjString *groupString;
    f32 posX;
    f32 posY;
    s32 groupSecondWord;

    gDataMenu.litMask = 0;
    gDataMenu.frameFlag = 0;
    gDataMenu.maxWidth = 0;
    for (groupIndex = 0; groupIndex < 4; groupIndex++) {
        groupString = &gDataMenu.slots[groupIndex];
        x3_njStringReset(groupString);
        x3_njStringSetFlags(groupString, 12);
        x3_njStringSetZoom(groupString, 15, 15);
        posX = (f32)(x3_gDataModeLayoutTable[0] + 0x1C);
        posY = (f32)(x3_gDataModeLayoutTable[1] + groupIndex * 0x19 + 1);
        x3_njStringSetPosition(groupString, posX, posY);
        x3_njStringSetLineText(groupString, x3_groupKeyLookup(groupIndex, 1));
        groupSecondWord = x3_groupKeySecondWordGet(groupIndex);
        if (x3_gDataModeScreen.progressValue >= groupSecondWord) {
            x3_njStringSetTint(groupString, (u64)0x80626262);
            gDataMenu.litMask = gDataMenu.litMask | (1 << groupIndex);
        } else {
            x3_njStringSetTint(groupString, (u64)0x80323232);
        }
        if (gDataMenu.maxWidth < x3_njStringLayoutAll(groupString)) {
            gDataMenu.maxWidth = x3_njStringLayoutAll(groupString);
        }
    }
    x3_listCursorClear(&gDataMenu.cursor);
    x3_listCursorSetWrapMode(&gDataMenu.cursor, 2);
    x3_listCursorSetItemCount(&gDataMenu.cursor, 4);
    x3_listCursorSet(&gDataMenu.cursor, 0, x3_gDataModeScreen.menuRow, 4);
    x3_listCursorSetButtonPair(&gDataMenu.cursor, 0);
    x3_gDataModeScreen.drawCallback = x3_dataMenuFramesDraw;
    x3_gDataModeScreen.frameCallback = x3_dataMenuTick;
    x3_gDataModeScreen.titleText = x3_stateSlotKeyLookup(0);
    x3_noticeBoxInit(&gDataMenu.panel);
    x3_noticeBoxSetTitle(&gDataMenu.panel, x3_stateSlotKeyLookup(6));
    x3_dataModeKeyGuideSet(0);
}

void x3_memoryCodeChapterListInit(void);
void x3_modelListMenuInit(void);

/* Restarts the pool and the read queue for one of the Data menu entries. */
static void dataMenuPoolRestart(u32 poolStart, u32 poolSize) {
    x3_poolInit(x3_memUpperAt(poolStart), poolSize);
    x3_xglCdReadQueueClear();
    x3_xcLoadTablesReset();
}

/* Per-frame tick of the Data menu: draws the rows, starts the chosen entry (Memory Code, model viewer or an episode)
 * and sets the next frame callback. */
void x3_dataMenuTick(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s32 groupIndex;
    s32 activeGroup;
    const char *selectedKey = 0;

    if (gDataMenu.frameFlag == 0) {
        x3_listCursorUpdate(&gDataMenu.cursor);
    }
    activeGroup = x3_listCursorGetRow(&gDataMenu.cursor);
    for (groupIndex = 0; groupIndex < 4; groupIndex++) {
        if (state->progressValue >= x3_groupKeySecondWordGet(groupIndex)) {
            if (groupIndex == activeGroup) {
                x3_njStringSetTint(&gDataMenu.slots[activeGroup], (unsigned long long)0x80767B5D);
            } else {
                x3_njStringSetTint(&gDataMenu.slots[groupIndex], (unsigned long long)0x80626262);
            }
        } else {
            x3_njStringSetTint(&gDataMenu.slots[groupIndex], (unsigned long long)0x80323232);
        }
    }
    state->sheetText = x3_groupKeyLookup(activeGroup, 2);
    if (x3_menuPadPressedTest(0x20) != 0) {
        x3_seVoiceStartDefault(2);
        if (gDataMenu.frameFlag != 0) {
            gDataMenu.frameFlag = 0;
        } else {
            switch (x3_listCursorGetRow(&gDataMenu.cursor)) {
            case 0:
                if ((gDataMenu.litMask & 0x1) != 0) {
                    dataMenuPoolRestart(0x00F00000u, 0x1100000);
                    x3_allocateBuffers();
                    state->chapterRow = 0;
                    state->chapterWindowStart = 0;
                    state->frameCallback = x3_memoryCodeChapterListInit;
                    state->frameCallback();
                } else {
                    gDataMenu.frameFlag = 1;
                }
                selectedKey = x3_groupKeyLookup(0, 3);
                break;
            case 1:
                if ((gDataMenu.litMask & 0x2) != 0) {
                    dataMenuPoolRestart(X3_UPPER_POOL, 0x1200000);
                    state->frameCallback = x3_modelListMenuInit;
                    state->frameCallback();
                } else {
                    gDataMenu.frameFlag = 1;
                }
                selectedKey = x3_groupKeyLookup(1, 3);
                break;
            case 2:
                if ((gDataMenu.litMask & 0x4) != 0) {
                    dataMenuPoolRestart(X3_UPPER_POOL, 0x1200000);
                    GAME_LOOP_HOOK = 0;
                    state->stateIndex = 4;
                } else {
                    gDataMenu.frameFlag = 1;
                }
                selectedKey = x3_groupKeyLookup(2, 3);
                break;
            case 3:
                if ((gDataMenu.litMask & 0x8) != 0) {
                    dataMenuPoolRestart(X3_UPPER_POOL, 0x1200000);
                    GAME_LOOP_HOOK = 0;
                    state->stateIndex = 5;
                } else {
                    gDataMenu.frameFlag = 1;
                }
                selectedKey = x3_groupKeyLookup(3, 3);
                break;
            case 4:
                if ((gDataMenu.litMask & 0x10) != 0) {
                    dataMenuPoolRestart(X3_UPPER_POOL, 0x1200000);
                    GAME_LOOP_HOOK = 0;
                    state->stateIndex = 6;
                } else {
                    gDataMenu.frameFlag = 1;
                }
                selectedKey = x3_groupKeyLookup(4, 3);
                break;
            }
        }
        x3_noticeBoxLayout(&gDataMenu.panel, selectedKey);
    }
    state->frameCallbackFlag = 0;
    if (x3_menuPadPressedTest(0x40) != 0) {
        x3_seVoiceStartDefault(8);
        if (gDataMenu.frameFlag != 0) {
            gDataMenu.frameFlag = 0;
        } else {
            state->frameCallbackFlag = 1;
        }
    }
    state->menuRow = x3_listCursorGetRow(&gDataMenu.cursor);
}

/* Draws the four Data menu frames, the active group gets a level bar from menuPulseFastGet, and the level panel is
 * drawn when the frame flag is set. */
void x3_dataMenuFramesDraw(void) {
    FontRect rect;
    s32 savedColorIndex;
    s32 savedStateMask;
    s32 groupIndex;
    s32 frameLevel;
    s32 rowTop;

    savedColorIndex = x3_xglFontGetDepthIndex();
    savedStateMask = x3_xglFontGetStateMask();
    x3_xglFontSetDepthIndex(0xFFFF01);
    x3_xglFontBindAtlas();
    for (groupIndex = 0; groupIndex < 4; groupIndex++) {
        rect.left = (((u16)x3_gDataModeLayoutTable[0] + 0x6FF) << 4) + 8;
        rowTop = ((u16)x3_gDataModeLayoutTable[1] + groupIndex * 25) << 4;
        rect.right = rect.left + (((u16)gDataMenu.maxWidth + 0x32) << 4);
        rect.top = rowTop + 0x71F8;
        rect.bottom = rowTop + 0x7388;
        if (x3_listCursorGetRow(&gDataMenu.cursor) == groupIndex) {
            frameLevel = (0x7F - (x3_menuPulseFastGet() >> 1)) & 0xff;
            x3_rectDrawLevelFrame(&rect, frameLevel, 0);
        } else {
            x3_rectDrawLevelFrame(&rect, 0, 0);
        }
        x3_njStringDraw(&gDataMenu.slots[groupIndex]);
    }
    if (gDataMenu.frameFlag != 0) {
        x3_noticeBoxDraw(&gDataMenu.panel);
    }
    x3_fontQueueColorState(savedStateMask);
    x3_xglFontSetDepthIndex(savedColorIndex);
}

void x3_modelListMenuTick(void);
void x3_modelListMenuFramesDraw(void);
void x3_modelListInit(void);
void x3_modelViewerScreenDrawTick(void);
void x3_modelViewerScreenUpdateTick(void);
void x3_modelListTick(void);
void x3_modelViewerScreenInit(void);
void x3_modelViewerScreenUpdate(void);

/* The model list menu: its cursor, the three rows and the widest row. */
typedef struct ModelListMenuBlock {
    ListCursor cursor;
    NjString slots[3];
    s32 peakWidth;
    s32 pendingReset;
} ModelListMenuBlock;

static ModelListMenuBlock gModelListMenu;

/* Sets up the three rows of the model list menu (strings, colour, position, counter), tracks the peak width and
 * installs the next callbacks. */
void x3_modelListMenuInit(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s32 slotIndex;
    s32 slotPeakWidth;

    x3_modelViewerEnter(state->progressValue);
    gModelListMenu.peakWidth = 0;
    for (slotIndex = 0; slotIndex < 3; slotIndex++) {
        x3_njStringReset(&gModelListMenu.slots[slotIndex]);
        x3_njStringSetFlags(&gModelListMenu.slots[slotIndex], 12);
        x3_njStringSetZoom(&gModelListMenu.slots[slotIndex], 15, 15);
        x3_njStringSetTint(&gModelListMenu.slots[slotIndex], (unsigned long long)0x80626262);
        x3_njStringSetPosition(&gModelListMenu.slots[slotIndex], (float)(x3_gDataModeLayoutTable[0] + 28),
                               (float)(x3_gDataModeLayoutTable[1] + slotIndex * 25 + 1));
        x3_njStringSetLineText(&gModelListMenu.slots[slotIndex], x3_modelViewerTextGet(slotIndex + 3));
        slotPeakWidth = x3_njStringLayoutAll(&gModelListMenu.slots[slotIndex]);
        if (gModelListMenu.peakWidth < slotPeakWidth) {
            gModelListMenu.peakWidth = x3_njStringLayoutAll(&gModelListMenu.slots[slotIndex]);
        }
    }
    x3_listCursorClear(&gModelListMenu.cursor);
    x3_listCursorSetWrapMode(&gModelListMenu.cursor, 2);
    x3_listCursorSetItemCount(&gModelListMenu.cursor, 3);
    x3_listCursorSet(&gModelListMenu.cursor, 0, state->modelListRow, 3);
    x3_listCursorSetButtonPair(&gModelListMenu.cursor, 0);
    state->titleText = x3_groupKeyLookup(1, 1);
    gModelListMenu.pendingReset = 0;
    state->drawCallback = x3_modelListMenuFramesDraw;
    state->frameCallback = x3_modelListMenuTick;
    x3_dataModeKeyGuideSet(7);
}

/* Per-frame tick of the model list menu: paints the three rows (idle, lit, active) and moves on to modelListInit or
 * back to dataMenuInit when the pad bits 0x20, 0x40 or 0x10 are set. */
void x3_modelListMenuTick(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s32 groupIndex;

    x3_listCursorUpdate(&gModelListMenu.cursor);
    for (groupIndex = 0; groupIndex < 3; groupIndex++) {
        if (x3_modelViewerListCountGet(groupIndex) != 0) {
            if (groupIndex == x3_listCursorGetRow(&gModelListMenu.cursor)) {
                x3_njStringSetTint(&gModelListMenu.slots[groupIndex], (unsigned long long)0x80767B5D);
            } else {
                x3_njStringSetTint(&gModelListMenu.slots[groupIndex], (unsigned long long)0x80626262);
            }
        } else {
            x3_njStringSetTint(&gModelListMenu.slots[groupIndex], (unsigned long long)0x80323232);
        }
    }
    state->sheetText = 0;
    state->modelListRow = x3_listCursorGetRow(&gModelListMenu.cursor);
    if (x3_menuPadPressedTest(0x20) != 0) {
        if (x3_modelViewerListCountGet(x3_listCursorGetRow(&gModelListMenu.cursor)) != 0) {
            x3_seVoiceStartDefault(2);
            gModelListMenu.pendingReset = 1;
            state->frameCallback = x3_modelListInit;
            state->frameCallback();
        } else {
            x3_seVoiceStartDefault(3);
        }
    }
    if (x3_menuPadPressedTest(0x40) != 0) {
        x3_modelViewerShutdown();
        x3_seVoiceStartDefault(8);
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
    }
    if (x3_menuPadPressedTest(0x10) != 0) {
        x3_modelViewerShutdown();
        x3_seVoiceStartDefault(8);
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
    }
}

/* Draws the three frames of the model list menu at the gDataModeLayoutTable positions, the active group gets a level
 * bar from menuPulseFastGet. */
void x3_modelListMenuFramesDraw(void) {
    FontRect frameRect;
    s32 groupIndex;
    s32 rowOffset;

    rowOffset = 0;
    for (groupIndex = 0; groupIndex < 3; groupIndex++) {
        s32 frameLeft;
        s32 frameTop;

        frameLeft = (u16)x3_gDataModeLayoutTable[0] << 4;
        frameTop = ((u16)x3_gDataModeLayoutTable[1] + rowOffset) << 4;
        frameRect.left = frameLeft + 28664;
        frameRect.top = frameTop + 29176;
        frameRect.right = frameLeft + 32072;
        frameRect.bottom = frameTop + 29576;
        if (x3_listCursorGetRow(&gModelListMenu.cursor) == groupIndex) {
            x3_rectDrawLevelFrame(&frameRect, (127 - ((unsigned int)x3_menuPulseFastGet() >> 1)) & 0xff, 0);
        } else {
            x3_rectDrawLevelFrame(&frameRect, 0, 0);
        }
        x3_njStringDraw(&gModelListMenu.slots[groupIndex]);
        rowOffset += 25;
    }
}

/* Model list step after the menu choice: clears the pending reset, sets the title and switches the frame callback to
 * modelListTick. */
void x3_modelListInit(void) {
    DataModeState *state = &x3_gDataModeScreen;

    x3_modelViewerPlanesSetup();
    x3_modelViewerListSet(x3_listCursorGetRow(&gModelListMenu.cursor));
    if (gModelListMenu.pendingReset != 0) {
        x3_modelViewerCursorReset();
    }
    gModelListMenu.pendingReset = 0;
    state->titleText = x3_modelViewerTextGet(x3_listCursorGetRow(&gModelListMenu.cursor) + 3);
    state->drawCallback = x3_modelViewerScreenDrawTick;
    state->frameCallback = x3_modelListTick;
    x3_listCursorSetButtonPair(&gModelListMenu.cursor, 2);
    x3_dataModeKeyGuideSet(8);
}

/* Model list tick: the pad bits 0x20, 0x40 and 0x10 pick the next frame callback (modelViewerScreenInit,
 * modelListMenuInit or dataMenuInit). */
void x3_modelListTick(void) {
    DataModeState *state = &x3_gDataModeScreen;

    x3_listCursorUpdate(&gModelListMenu.cursor);
    x3_modelViewerListSet(x3_listCursorGetRow(&gModelListMenu.cursor));
    x3_modelViewerListRefresh();
    state->titleText = x3_modelViewerTextGet(x3_listCursorGetRow(&gModelListMenu.cursor) + 3);
    state->sheetText = 0;
    state->modelListRow = x3_listCursorGetRow(&gModelListMenu.cursor);
    if (x3_menuPadPressedTest(32) != 0) {
        x3_seVoiceStartDefault(2);
        state->frameCallback = x3_modelViewerScreenInit;
        state->frameCallback();
    }
    if (x3_menuPadPressedTest(64) != 0) {
        x3_seVoiceStartDefault(8);
        x3_modelViewerShutdown();
        state->frameCallback = x3_modelListMenuInit;
        state->frameCallback();
    }
    if (x3_menuPadPressedTest(16) != 0) {
        x3_seVoiceStartDefault(8);
        x3_modelViewerShutdown();
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
    }
}

/* Per-frame tick of the model viewer state after the model list: draws the viewer. */
void x3_modelViewerScreenDrawTick(void) {
    x3_modelViewerDraw();
}

/* Initialises the model viewer state: stores the title, installs modelViewerScreenUpdateTick and
 * modelViewerScreenUpdate, then sets up sheet 9. */
void x3_modelViewerScreenInit(void) {
    DataModeState *state = &x3_gDataModeScreen;

    x3_modelViewerShowInit();
    state->titleText = x3_groupKeyLookup(1, 1);
    state->drawCallback = x3_modelViewerScreenUpdateTick;
    state->frameCallback = x3_modelViewerScreenUpdate;
    state->modelViewerHelpShown = 0;
    x3_modelViewerTitlesFlagSet(0);
    x3_dataModeKeyGuideSet(9);
}

/* Model viewer update: pad bits 0x40 and 0x10 switch to modelListInit or dataMenuInit, bit 0x80 toggles
 * modelViewerHelpShown, then the state is refreshed. */
void x3_modelViewerScreenUpdate(void) {
    DataModeState *state = &x3_gDataModeScreen;

    state->sheetText = 0;
    if (x3_menuPadPressedTest(64) != 0) {
        x3_seVoiceStartDefault(8);
        x3_modelViewerActorRelease();
        state->frameCallback = x3_modelListInit;
        state->frameCallback();
        return;
    }
    if (x3_menuPadPressedTest(16) != 0) {
        x3_seVoiceStartDefault(8);
        x3_modelViewerActorRelease();
        x3_modelViewerShutdown();
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
        return;
    }
    if (x3_menuPadPressedTest(128) != 0) {
        if (state->modelViewerHelpShown != 0) {
            x3_seVoiceStartDefault(5);
            state->modelViewerHelpShown = 0;
        } else {
            x3_seVoiceStartDefault(4);
            state->modelViewerHelpShown = 1;
        }
    }
    x3_modelViewerRefresh();
    x3_modelViewerTitlesFlagSet(state->modelViewerHelpShown);
}

/* Per-frame tick of the model viewer: runs modelViewerUpdate. */
void x3_modelViewerScreenUpdateTick(void) {
    x3_modelViewerUpdate();
}

/* Default sizes of the Data mode JPEG source and destination pool blocks, and overflow fallback
 * buffers for patched/modified discs whose thumbnails exceed the original sizes or dimensions. */
#define DATA_MODE_JPEG_SOURCE_SIZE 0x9800
#define DATA_MODE_JPEG_DEST_SIZE 0x25000
#define DATA_MODE_JPEG_SOURCE_MAX (16 * 1024 * 1024)
#define DATA_MODE_JPEG_DIM_MAX 1024

static u8 *gDataModeExtraJpegSource;
static size_t gDataModeExtraJpegSourceCapacity;
static u8 *gDataModeExtraJpegDest;
static size_t gDataModeExtraJpegDestCapacity;
static u8 *gDataModeActiveJpegSource;
static size_t gDataModeActiveJpegSourceBytes;
static u8 *gDataModeDecodedBuffer;
static s32 gDataModeDecodedWidth;
static s32 gDataModeDecodedHeight;

/* Allocates the JPEG source (0x9800 bytes) and destination (0x25000 bytes) pool blocks into the Data mode state. */
void x3_allocateBuffers(void) {
    x3_gDataModeScreen.jpegSource = x3_poolBlockAlloc(DATA_MODE_JPEG_SOURCE_SIZE);
    x3_gDataModeScreen.jpegDestination = x3_poolBlockAlloc(DATA_MODE_JPEG_DEST_SIZE);
    gDataModeActiveJpegSource = 0;
    gDataModeActiveJpegSourceBytes = 0;
    gDataModeDecodedBuffer = 0;
    gDataModeDecodedWidth = 0;
    gDataModeDecodedHeight = 0;
}

/* Clears the JPEG source and destination buffers and frees the destination (and then the source) if set. */
s32 x3_jpegBuffersRelease(void) {
    DataModeState *screenState = &x3_gDataModeScreen;

    if (screenState->jpegSource != 0) {
        memset(screenState->jpegSource, 0, DATA_MODE_JPEG_SOURCE_SIZE);
    }
    if (screenState->jpegDestination != 0) {
        memset(screenState->jpegDestination, 0, DATA_MODE_JPEG_DEST_SIZE);
        x3_poolBlockFree(screenState->jpegDestination);
        screenState->jpegDestination = 0;
    }
    if (screenState->jpegSource != 0) {
        x3_poolBlockFree(screenState->jpegSource);
        screenState->jpegSource = 0;
    }
    free(gDataModeExtraJpegSource);
    gDataModeExtraJpegSource = 0;
    gDataModeExtraJpegSourceCapacity = 0;
    free(gDataModeExtraJpegDest);
    gDataModeExtraJpegDest = 0;
    gDataModeExtraJpegDestCapacity = 0;
    gDataModeActiveJpegSource = 0;
    gDataModeActiveJpegSourceBytes = 0;
    gDataModeDecodedBuffer = 0;
    gDataModeDecodedWidth = 0;
    gDataModeDecodedHeight = 0;
    return 0;
}

void x3_memoryCodeChapterListFramesDraw(void);
void x3_memoryCodeChapterListTick(void);

/* Builds the chapter list of the Memory Code (ten rows) in the Memory Code block: strings for the rows whose aux word
 * passes the state counter, the widest row and the counter setup for the next frame callback memoryCodeChapterListTick. */
void x3_memoryCodeChapterListInit(void) {
    DataModeState *screenState = &x3_gDataModeScreen;
    NjString *slotString;
    s32 groupIndex;
    s32 rowTop;
    s32 stringPeak;

    MCE.peakRowWidth = 0;
    MCE.chapterCount = 0;
    rowTop = 0;
    for (groupIndex = 0; groupIndex < 10; groupIndex++) {
        if (screenState->progressValue >= x3_groupPairKeyAuxWordGet(groupIndex)) {
            slotString = &MCE.strings.chapterSlots[groupIndex];
            x3_njStringReset(slotString);
            x3_njStringSetFlags(slotString, 12);
            x3_njStringSetZoom(slotString, 15, 15);
            x3_njStringSetTint(slotString, (unsigned long long)0x80626262);
            x3_njStringSetPosition(slotString, (float)(x3_gDataModeLayoutTable[0] + 28),
                                   (float)(x3_gDataModeLayoutTable[1] + rowTop + 1));
            x3_njStringSetLineText(slotString, x3_groupPairKeyValueGet(groupIndex, 0));
            stringPeak = x3_njStringLayoutAll(slotString);
            if (MCE.peakRowWidth < stringPeak) {
                MCE.peakRowWidth = x3_njStringLayoutAll(slotString);
            }
            MCE.chapterCount++;
        }
        rowTop += 25;
    }
    x3_listCursorClear(&MCE.chapterCursor);
    x3_listCursorSetWrapMode(&MCE.chapterCursor, 2);
    x3_listCursorSetItemCount(&MCE.chapterCursor, MCE.chapterCount);
    x3_listCursorSet(&MCE.chapterCursor, 0, screenState->chapterRow, MCE.chapterCount);
    x3_listCursorSetButtonPair(&MCE.chapterCursor, 0);
    screenState->titleText = x3_groupKeyLookup(0, 1);
    screenState->drawCallback = x3_memoryCodeChapterListFramesDraw;
    screenState->frameCallback = x3_memoryCodeChapterListTick;
    MCE.previousReady = 0;
    MCE.chapterRow = 0;
    x3_dataModeKeyGuideSet(1);
}

/* Chapter list tick: paints the rows (the active one highlighted), sets the sheet index and selects the next callback
 * on pad bits 0x20, 0x40 and 0x10. */
void x3_memoryCodeChapterListTick(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s32 groupIndex;

    x3_listCursorUpdate(&MCE.chapterCursor);
    MCE.chapterRow = x3_listCursorGetRow(&MCE.chapterCursor);
    for (groupIndex = 0; groupIndex < MCE.chapterCount; groupIndex++) {
        if (groupIndex == MCE.chapterRow) {
            x3_njStringSetTint(&MCE.strings.chapterSlots[groupIndex], (unsigned long long)0x80767B5D);
        } else {
            x3_njStringSetTint(&MCE.strings.chapterSlots[groupIndex], (unsigned long long)0x80626262);
        }
    }
    state->sheetText = x3_groupPairKeyValueGet(MCE.chapterRow, 1);
    if (x3_menuPadPressedTest(0x20) != 0) {
        x3_seVoiceStartDefault(2);
        state->eventRow = 0;
        state->eventWindowStart = 0;
        state->frameCallback = x3_memoryCodeEventScreenInit;
        state->frameCallback();
    }
    if (x3_menuPadPressedTest(0x40) != 0) {
        x3_jpegBuffersRelease();
        x3_seVoiceStartDefault(8);
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
    }
    if (x3_menuPadPressedTest(0x10) != 0) {
        x3_jpegBuffersRelease();
        x3_seVoiceStartDefault(8);
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
    }
    state->chapterWindowStart = x3_listCursorGetWindowStart(&MCE.chapterCursor);
    state->chapterRow = x3_listCursorGetRow(&MCE.chapterCursor);
}

/* Draws the frames of the chapter list (one per row), with a level bar on the active row. */
void x3_memoryCodeChapterListFramesDraw(void) {
    s32 groupIndex;
    FontRect frameRect;
    s32 levelColor;

    for (groupIndex = 0; groupIndex < MCE.chapterCount; groupIndex++) {
        frameRect.left = (x3_gDataModeLayoutTable[0] << 4) + 0x6FF8;
        frameRect.top = ((x3_gDataModeLayoutTable[1] + groupIndex * 25) << 4) + 0x71F8;
        frameRect.right = (x3_gDataModeLayoutTable[0] << 4) + 0x7D48;
        frameRect.bottom = ((x3_gDataModeLayoutTable[1] + groupIndex * 25) << 4) + 0x7388;
        if (x3_listCursorGetRow(&MCE.chapterCursor) == groupIndex) {
            levelColor = (0x7F - ((unsigned int)x3_menuPulseFastGet() >> 1)) & 0xFF;
            x3_rectDrawLevelFrame(&frameRect, levelColor, 0);
        } else {
            x3_rectDrawLevelFrame(&frameRect, 0, 0);
        }
        x3_njStringDraw(&MCE.strings.chapterSlots[groupIndex]);
    }
}

/* Draws the title box of the chapter list. */
void x3_memoryCodeChapterListTitleDraw(void) {
    FontRect panelRect;
    NjString panelString;
    s32 savedColorIndex;
    s32 savedStateMask;
    s32 panelX;
    s32 panelY;

    savedColorIndex = x3_xglFontGetDepthIndex();
    panelX = x3_gDataModeLayoutTable[2];
    panelY = x3_gDataModeLayoutTable[3];
    savedStateMask = x3_xglFontGetStateMask();
    x3_xglFontSetDepthIndex(0xFFFF01);
    panelRect.left = (((panelX + 0x6FF) << 4) + 8);
    panelRect.top = (((panelY + 0x71F) << 4) + 8);
    panelRect.right = (((panelX + 0x70B) << 4) + 8);
    panelRect.bottom = (((panelY + 0x738) << 4) + 8);
    x3_fontQueueColorState(0x734B3E3E);
    x3_xglFontDrawBoxBlend(&panelRect, 0x22, 0x73221E1D, 1);
    panelRect.left = (((panelX + 0x70F) << 4) + 8);
    panelRect.right = (((panelX + 0x7D4) << 4) + 8);
    x3_xglFontDrawDefault(&panelRect, 0);
    panelRect.left = (((panelX + 0x70B) << 4) + 8);
    panelRect.top = (((panelY + 0x722) << 4) + 8);
    panelRect.bottom = (((panelY + 0x738) << 4) + 8);
    panelRect.right = (((panelX + 0x70E) << 4) + 8);
    panelY += 2;
    panelX += 28;
    x3_xglFontBindAtlas();
    x3_xglFontQueueHighlightPanel(panelRect.left, panelRect.top, 0, 0x5A);
    x3_njStringReset(&panelString);
    x3_njStringSetPosition(&panelString, (float)panelX, (float)panelY);
    x3_njStringSetColor(&panelString, 196, 196, 196);
    x3_njStringSetZoom(&panelString, 14, 14);
    x3_njStringSetLineText(&panelString, x3_groupPairKeyValueGet(MCE.chapterRow, 0));
    x3_njStringSetFlags(&panelString, 12);
    x3_njStringDraw(&panelString);
    x3_fontQueueColorState(savedStateMask);
    x3_xglFontSetDepthIndex(savedColorIndex);
}

void x3_memoryCodeEventScreenTick(void);
void x3_memoryCodeEventScreenDraw(void);

/* Sets up the event list of the Memory Code: the two list frames (titles from stateSlotKeyLookup 7 and 8, their string
 * rows), the event cursors and block state, then installs memoryCodeEventScreenDraw and memoryCodeEventScreenTick and
 * checks the CD disk. */
void x3_memoryCodeEventScreenInit(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s32 stringIndex;
    s32 offsetY;
    s32 *positionTable = x3_gDataModeLayoutTable;
    s32 eventScreenPhaseValue;

    offsetY = 0;
    x3_linedPanelInit(&MCE.eventPlane);
    x3_linedPanelSetTitle(&MCE.eventPlane, x3_stateSlotKeyLookup(7));
    x3_linedPanelSetLastRow(&MCE.eventPlane, 5);
    x3_linedPanelSetWidth(&MCE.eventPlane, 197.0f);
    x3_linedPanelSetMargin(&MCE.eventPlane, 0x10);
    x3_linedPanelSetRowSpacing(&MCE.eventPlane, 0x16);
    x3_linedPanelSetOffset(&MCE.eventPlane, (float)positionTable[4], (float)positionTable[5]);
    x3_listFrameSetPosition(&MCE.eventPlane, 8.0f, 3.0f);
    for (stringIndex = 0; stringIndex < 5; stringIndex++) {
        NjString *planeString = &MCE.strings.event.names[stringIndex];

        x3_njStringReset(planeString);
        x3_njStringSetPosition(planeString, (float)(positionTable[4] + 8), (float)(positionTable[5] + offsetY + 0x10));
        offsetY += 0x16;
        x3_njStringSetFlags(planeString, 0x80C);
        x3_njStringSetZoom(planeString, 0xD, 0xF);
    }

    offsetY = 0;
    x3_linedPanelInit(&MCE.scenePlane);
    x3_linedPanelSetTitle(&MCE.scenePlane, x3_stateSlotKeyLookup(8));
    x3_linedPanelSetLastRow(&MCE.scenePlane, 0xE);
    x3_linedPanelSetWidth(&MCE.scenePlane, 233.0f);
    x3_linedPanelSetMargin(&MCE.scenePlane, 0x10);
    x3_linedPanelSetRowSpacing(&MCE.scenePlane, 0x16);
    x3_linedPanelSetOffset(&MCE.scenePlane, (float)positionTable[10], (float)positionTable[11]);
    x3_listFrameSetPosition(&MCE.scenePlane, 8.0f, 3.0f);
    for (stringIndex = 0; stringIndex < 14; stringIndex++) {
        NjString *planeString = &MCE.strings.event.rows[stringIndex];

        x3_njStringReset(planeString);
        x3_njStringSetPosition(planeString, (float)(positionTable[10] + 8), (float)(positionTable[11] + offsetY + 0x10));
        offsetY += 0x16;
        x3_njStringSetFlags(planeString, 0x80C);
        x3_njStringSetZoom(planeString, 0xD, 0xF);
    }

    x3_listCursorClear(&MCE.eventCursor);
    x3_listCursorSetWrapMode(&MCE.eventCursor, 2);
    x3_listCursorSetButtonPair(&MCE.eventCursor, 0);
    x3_listCursorClear(&MCE.sceneCursor);
    x3_listCursorSetWrapMode(&MCE.sceneCursor, 2);
    x3_listCursorSetButtonPair(&MCE.sceneCursor, 0);
    x3_listCursorSetButtonPair(&MCE.chapterCursor, 2);
    state->titleText = x3_groupKeyLookup(0, 1);
    state->drawCallback = x3_memoryCodeEventScreenDraw;
    state->frameCallback = x3_memoryCodeEventScreenTick;
    x3_dataModeKeyGuideSet(2);
    x3_memoryCodeBuildEvents(MCE.chapterRow + 2);
    x3_memoryCodeCountUnlockedEvents();
    if (MCE.slotCount >= 6) {
        x3_listCursorSetItemCount(&MCE.eventCursor, MCE.slotCount);
        x3_listCursorSet(&MCE.eventCursor, state->eventWindowStart, state->eventRow, 5);
    } else {
        x3_listCursorSetItemCount(&MCE.eventCursor, MCE.slotCount);
        x3_listCursorSet(&MCE.eventCursor, state->eventWindowStart, state->eventRow, MCE.slotCount);
    }
    eventScreenPhaseValue = state->eventScreenPhase;
    MCE.sceneShown = MCE.eventShown = -1;
    MCE.flagsPrevious = -1;
    MCE.stateA = 1;
    MCE.stateB = 1;
    MCE.flagsNow = 0;
    if (eventScreenPhaseValue == 1) {
        x3_memoryCodeEventScreenTick();
        MCE.stateA = 0;
        MCE.stateB = eventScreenPhaseValue;
        x3_dataModeKeyGuideSet(3);
    }
    state->discCheck = x3_xglCdDiskCheck();
}

/* Fills the five name rows of the Memory Code block (from its eventCursor window): each row gets a group slot label,
 * its colour and a counter. */
void x3_memoryCodeEventRowsFill(void) {
    SlotRecord slotAttributes;
    s32 groupId;
    s32 counterStartIndex;
    s32 rowIndex;
    s32 slot;
    s32 slotListIndex;

    groupId = MCE.chapterRow + 2;
    counterStartIndex = x3_listCursorGetWindowStart(&MCE.eventCursor);
    for (rowIndex = 0; rowIndex < 5; rowIndex++) {
        NjString *nameString = &MCE.strings.event.names[rowIndex];

        slotListIndex = counterStartIndex + rowIndex;
        if (slotListIndex < MCE.slotCount) {
            slot = MCE.slots[slotListIndex];
            if (slot >= 0 && slot < MCE.ordinal) {
                x3_groupSlotKeyRecordFill(&slotAttributes, groupId, slot);
                if (slotListIndex == x3_listCursorGetPosition(&MCE.eventCursor)) {
                    if (MCE.stateA != 0) {
                        x3_njStringSetTint(nameString, (unsigned long long)0x80767B5D);
                    } else {
                        x3_njStringSetTint(nameString, (unsigned long long)0x80AC5B5A);
                    }
                } else {
                    x3_njStringSetTint(nameString, (unsigned long long)0x80626262);
                }
                x3_njStringSetLineText(nameString, slotAttributes.eventName);
            } else {
                x3_njStringSetLineText(nameString, 0);
            }
        } else {
            x3_njStringSetLineText(nameString, 0);
        }
    }
    x3_listFrameSetPlane(&MCE.eventPlane);
}

/* Recomputes the seed span of the scene cursor and resets the event screen phase words. */
void x3_memoryCodeSceneCursorUpdate(void) {
    s32 eventIndex;
    s32 seedSpan;

    seedSpan = 0;
    eventIndex = x3_listCursorGetPosition(&MCE.eventCursor);
    if (eventIndex < 19 && eventIndex < MCE.slotCount) {
        MCE.seedFirst = MCE.slots[eventIndex];
        MCE.seedSecond = MCE.slots[eventIndex + 1];
        seedSpan = MCE.seedSecond - MCE.seedFirst + 1;
    }
    if (x3_gDataModeScreen.eventScreenPhase == 0) {
        x3_gDataModeScreen.unk_3FC = 0;
        x3_gDataModeScreen.sceneRow = 0;
        x3_gDataModeScreen.sceneWindowStart = 0;
    } else {
        x3_gDataModeScreen.eventScreenPhase = 0;
    }
    if (seedSpan >= 15) {
        x3_listCursorSetItemCount(&MCE.sceneCursor, seedSpan);
        x3_listCursorSet(&MCE.sceneCursor, x3_gDataModeScreen.sceneWindowStart, x3_gDataModeScreen.sceneRow, 14);
    } else {
        x3_listCursorSetItemCount(&MCE.sceneCursor, seedSpan);
        x3_listCursorSet(&MCE.sceneCursor, x3_gDataModeScreen.sceneWindowStart, x3_gDataModeScreen.sceneRow, seedSpan);
    }
    if (x3_gDataModeScreen.swimsuitOn != 0) {
        x3_gDataModeScreen.swimsuitShown = 0;
    } else {
        x3_gDataModeScreen.swimsuitShown = 1;
    }
}

/* Writes the 13 detail rows of the Memory Code block (rows[1] onward): colour, label and counter per row, under a
 * header row. */
void x3_memoryCodeSceneRowsFill(void) {
    SlotRecord slotAttributes;
    s32 groupId;
    s32 windowStart;
    s32 windowEnd;
    s32 lastWindowIndex;
    s32 slotSeed;
    s32 rowIndex;

    rowIndex = 0;
    groupId = MCE.chapterRow + 2;
    windowStart = x3_listCursorGetWindowStart(&MCE.sceneCursor);
    windowEnd = x3_listCursorGetRow(&MCE.sceneCursor);
    lastWindowIndex = windowEnd - 1;
    x3_njStringSetTint(&MCE.strings.event.rows[0], (unsigned long long)0x80351399);
    x3_njStringSetLineText(&MCE.strings.event.rows[0], x3_stateSlotKeyLookup(10));
    do {
        NjString *rowString = &MCE.strings.event.rows[1 + rowIndex];

        slotSeed = MCE.seedFirst + rowIndex + windowStart;
        if (slotSeed < MCE.seedSecond) {
            x3_groupSlotKeyRecordFill(&slotAttributes, groupId, slotSeed);
            switch (slotAttributes.tier) {
            case 0: x3_njStringSetTint(rowString, (unsigned long long)0x80626262); break;
            case 1: x3_njStringSetTint(rowString, (unsigned long long)0x8080781A); break;
            case 2: x3_njStringSetTint(rowString, (unsigned long long)0x80105580); break;
            }
            x3_njStringSetLineText(rowString, slotAttributes.sceneName);
            if (lastWindowIndex == -1) {
                MCE.ctlA = 0;
            } else if (rowIndex == lastWindowIndex) {
                MCE.ctlA = (u8)slotAttributes.tier;
            }
        } else {
            x3_njStringSetLineText(rowString, 0);
        }
        rowIndex++;
    } while (rowIndex < 13);
    x3_listFrameSetPlane(&MCE.scenePlane);
}

/* The request of the replay: the swimsuit flag and the two slot words. */
extern unsigned short x3_gReplayRequest[];

/* Captures the group slot words of the current event screen step into gReplayRequest and the saved counter bounds,
 * then sets the boot mode to 2 and the event screen phase to 1. */
void x3_memoryCodeStartReplay(void) {
    SlotRecord slotAttributes;
    s32 secondSlotIndex;
    s32 groupId;
    s32 counterCount;
    s32 seededSlotIndex;
    s32 sceneCursorEnd;

    counterCount = x3_listCursorGetPosition(&MCE.sceneCursor);
    groupId = MCE.chapterRow + 2;
    seededSlotIndex = MCE.seedFirst + counterCount - 1;
    x3_gDataModeScreen.eventWindowStart = x3_listCursorGetWindowStart(&MCE.eventCursor);
    x3_gDataModeScreen.eventRow = x3_listCursorGetRow(&MCE.eventCursor);
    sceneCursorEnd = x3_listCursorGetRow(&MCE.sceneCursor);
    if (sceneCursorEnd == 0) {
        x3_groupSlotKeyRecordFill(&slotAttributes, groupId, MCE.seedFirst);
        secondSlotIndex = MCE.seedSecond - 1;
        x3_gReplayRequest[1] = slotAttributes.startWord;
        x3_groupSlotKeyRecordFill(&slotAttributes, groupId, secondSlotIndex);
        x3_gReplayRequest[2] = slotAttributes.startWord;
    } else {
        x3_groupSlotKeyRecordFill(&slotAttributes, groupId, seededSlotIndex);
        x3_gReplayRequest[1] = slotAttributes.startWord;
        x3_gReplayRequest[2] = slotAttributes.endWord;
    }
    if (x3_gDataModeScreen.swimsuitOn != 0) {
        x3_gReplayRequest[0] = 1;
    } else {
        x3_gReplayRequest[0] = 0;
    }
    x3_gGameBootMode = 2;
    GAME_LOOP_HOOK = 0;
    x3_gDataModeScreen.stateIndex = 3;
    x3_gDataModeScreen.eventScreenPhase = 1;
}

void x3_memoryCodePictureSelect(void);

/* Memory Code event screen step: pad bits 0x20 and 0x40 change stateA of the Memory Code block, 0x80 toggles the
 * sheet ready flag, 0x10 installs dataMenuInit. */
void x3_memoryCodeEventScreenStep(void) {
    DataModeState *state = &x3_gDataModeScreen;

    if (MCE.stateA != 0) {
        if (x3_menuPadPressedTest(0x20)) {
            x3_seVoiceStartDefault(2);
            MCE.stateA = 0;
            x3_memoryCodeSceneCursorUpdate();
            if (state->swimsuitAllowed == 0) {
                x3_dataModeKeyGuideSet(3);
            }
        }
        if (x3_menuPadPressedTest(0x40)) {
            x3_seVoiceStartDefault(8);
            state->frameCallback = x3_memoryCodeChapterListInit;
            state->frameCallback();
        }
    } else {
        if (x3_menuPadPressedTest(0x20)) {
            x3_seVoiceStartDefault(2);
            state->eventScreenPhase = 2;
        }
        if (x3_menuPadPressedTest(0x40)) {
            x3_seVoiceStartDefault(8);
            MCE.stateA = 1;
            MCE.eventShown = -1;
            MCE.flagsPrevious = 0;
            x3_memoryCodePictureSelect();
            if (state->swimsuitAllowed == 0) {
                x3_dataModeKeyGuideSet(2);
            }
        }
        if (x3_menuPadPressedTest(0x80) && MCE.ctlA != 2) {
            x3_seVoiceStartDefault(7);
            if (state->swimsuitOn != 0) {
                state->swimsuitOn = 0;
            } else {
                state->swimsuitOn = 1;
            }
        }
    }
    if (x3_menuPadPressedTest(0x10)) {
        x3_jpegBuffersRelease();
        x3_seVoiceStartDefault(8);
        state->frameCallback = x3_dataMenuInit;
        state->frameCallback();
    }
}

/* Memory Code key guide handler: compares the block's stateB with stateA and ctlB with ctlA, then installs the sheet
 * setup dataModeKeyGuideSet that matches the new state. */
void x3_memoryCodeKeyGuideUpdate(void) {
    if (x3_gDataModeScreen.swimsuitAllowed != 0) {
        if (MCE.stateB != MCE.stateA) {
            if (MCE.stateA != 0) {
                x3_dataModeKeyGuideSet(2);
            } else if (MCE.ctlB != MCE.ctlA && MCE.ctlA == 2) {
                x3_dataModeKeyGuideSet(3);
            } else {
                x3_dataModeKeyGuideSet(4);
            }
        }
        if (MCE.stateA == 0) {
            if (MCE.ctlB != MCE.ctlA) {
                if (MCE.ctlA == 2) {
                    x3_dataModeKeyGuideSet(3);
                } else if (x3_gDataModeScreen.swimsuitOn != 0) {
                    x3_dataModeKeyGuideSet(5);
                } else {
                    x3_dataModeKeyGuideSet(4);
                }
            } else if (x3_gDataModeScreen.swimsuitOn != x3_gDataModeScreen.swimsuitShown) {
                if (MCE.ctlB == 2) {
                    x3_dataModeKeyGuideSet(3);
                } else if (x3_gDataModeScreen.swimsuitOn != 0) {
                    x3_dataModeKeyGuideSet(5);
                } else {
                    x3_dataModeKeyGuideSet(4);
                }
            }
        }
    }
}

s32 x3_memoryCodePictureRead(s32 recordNumber);

/* Refreshes the slot flag of the Memory Code block when counter B or counter A moved: it refills the slot words from
 * the seed tables and calls memoryCodePictureRead when the flag changed or the gate is open. */
void x3_memoryCodePictureSelect(void) {
    SlotRecord slotAttributes;
    s32 groupId;
    s32 eventPos;
    s32 sceneCursorStart;
    s32 sceneCursorEnd;
    s32 previousSlotFlag;
    s32 slotFlag;

    groupId = MCE.chapterRow + 2;
    eventPos = x3_listCursorGetPosition(&MCE.eventCursor);
    if (MCE.slotCount <= 0 || eventPos < 0 || eventPos >= 20 || MCE.slots[eventPos] < 0) {
        MCE.jpegDecodeStatus = -1;
        return;
    }
    if (MCE.stateA != 0) {
        if (MCE.eventShown != eventPos) {
            x3_groupSlotKeyRecordFill(&slotAttributes, groupId, MCE.slots[eventPos]);
            MCE.flagsNow = slotAttributes.pictureWord;
        }
    } else {
        if (MCE.eventShown != eventPos) {
            x3_groupSlotKeyRecordFill(&slotAttributes, groupId, MCE.slots[eventPos]);
            MCE.flagsNow = slotAttributes.pictureWord;
        }
        if (MCE.sceneShown != x3_listCursorGetPosition(&MCE.sceneCursor)) {
            sceneCursorStart = x3_listCursorGetWindowStart(&MCE.sceneCursor);
            sceneCursorEnd = x3_listCursorGetRow(&MCE.sceneCursor);
            if (sceneCursorEnd == 0) {
                x3_groupSlotKeyRecordFill(&slotAttributes, groupId, MCE.slots[eventPos]);
                MCE.flagsNow = slotAttributes.pictureWord;
            } else {
                s32 sceneSlot = MCE.seedFirst + sceneCursorEnd + sceneCursorStart - 1;

                if (sceneSlot >= 0) {
                    x3_groupSlotKeyRecordFill(&slotAttributes, groupId, sceneSlot);
                    MCE.flagsNow = slotAttributes.startWord;
                }
            }
        }
    }
    slotFlag = MCE.flagsNow;
    previousSlotFlag = MCE.flagsPrevious;
    if (slotFlag != previousSlotFlag || (x3_gDataModeScreen.discCheckPrevious <= 0 && x3_gDataModeScreen.discCheck > 0)) {
        x3_memoryCodePictureRead(slotFlag);
    }
}

/* Event screen phase tick: refreshes the ready counts from the cursors, reloads the slot lists when they change, then
 * dispatches on eventScreenPhase (0/1 normal, 2 waits for pad bit 0x40, 3 resets the CD arc and re-arms the planes). */
void x3_memoryCodeEventScreenTick(void) {
    DataModeState *state = &x3_gDataModeScreen;
    s8 readyCount;
    s32 counterTotal;

    state->discCheck = x3_xglCdDiskCheck();
    switch (state->eventScreenPhase) {
    case 0:
    case 1:
        if (MCE.stateA != 0) {
            x3_listCursorUpdate(&MCE.chapterCursor);
            if (MCE.stateA != 0) {
                x3_listCursorSetButtonPair(&MCE.eventCursor, 0);
                goto flagSet;
            }
        }
        x3_listCursorSetButtonPair(&MCE.eventCursor, 2);
    flagSet:
        counterTotal = x3_listCursorGetPosition(&MCE.chapterCursor);
        MCE.chapterRow = counterTotal;
        readyCount = counterTotal;
        if (MCE.previousReady != readyCount) {
            x3_memoryCodeBuildEvents(readyCount + 2);
            x3_memoryCodeCountUnlockedEvents();
            if (MCE.slotCount >= 6) {
                x3_listCursorSetItemCount(&MCE.eventCursor, MCE.slotCount);
                x3_listCursorSet(&MCE.eventCursor, 0, 0, 5);
            } else {
                x3_listCursorSetItemCount(&MCE.eventCursor, MCE.slotCount);
                x3_listCursorSet(&MCE.eventCursor, 0, 0, MCE.slotCount);
            }
            MCE.eventShown = -1;
        }
        if (state->discCheck > 0) {
            x3_listCursorUpdate(&MCE.eventCursor);
        }
        if (MCE.stateA == 0 && state->discCheck > 0) {
            x3_listCursorUpdate(&MCE.sceneCursor);
        }
        if (MCE.eventShown != x3_listCursorGetPosition(&MCE.eventCursor)) {
            x3_memoryCodeSceneCursorUpdate();
        }
        x3_memoryCodePictureSelect();
        x3_memoryCodeEventRowsFill();
        x3_memoryCodeSceneRowsFill();
        state->sheetText = 0;
        if (state->discCheck > 0 && MCE.jpegDecodeStatus != 0) {
            x3_memoryCodeEventScreenStep();
        }
        x3_memoryCodeKeyGuideUpdate();
        state->sceneWindowStart = x3_listCursorGetWindowStart(&MCE.sceneCursor);
        state->sceneRow = x3_listCursorGetRow(&MCE.sceneCursor);
        MCE.eventShown = x3_listCursorGetPosition(&MCE.eventCursor);
        MCE.sceneShown = x3_listCursorGetPosition(&MCE.sceneCursor);
        MCE.previousReady = MCE.chapterRow;
        MCE.stateB = MCE.stateA;
        if (MCE.stateA == 0) {
            state->swimsuitShown = state->swimsuitOn;
        }
        MCE.ctlB = MCE.ctlA;
        MCE.flagsPrevious = MCE.flagsNow;
        break;
    case 2:
        if (state->discCheck > 0) {
            if (x3_menuPadPressedTest(0x40) != 0) {
                state->eventScreenPhase = 1;
            }
        }
        break;
    case 3:
        x3_xglCdArcReset();
        state->eventScreenPhase = 1;
        x3_memoryCodeStartReplay();
        break;
    }
    state->chapterWindowStart = x3_listCursorGetWindowStart(&MCE.chapterCursor);
    state->chapterRow = x3_listCursorGetRow(&MCE.chapterCursor);
    state->discCheckPrevious = state->discCheck;
}

/* Draws the highlight bar of a list row from the layout table: a fade in from the left half and out to the right
 * half. The colours are the two ends of the bar. */
static void gaugeBarDraw(s32 fillX, s32 fillY, s32 row, s32 midX, s32 endX, s32 pulsing) {
    FontRect fillBar;
    s32 savedColorIndex;

    savedColorIndex = x3_xglFontGetDepthIndex();
    x3_fontQueueDepthTest(0);
    fillBar.left = ((fillX + 0x6FF) << 4) + 8;
    fillBar.right = ((fillX + midX) << 4) + 8;
    fillBar.top = ((fillY + row * 22 + 0x72F) << 4) + 8;
    fillBar.bottom = ((fillY + row * 22 + 0x745) << 4) + 8;
    x3_xglFontSetDepthIndex(0xFFFFF0);
    if (pulsing) {
        x3_fontQueueRectTwoColors(&fillBar, 0xE3FF5F,
                                  (s32)((u64)(((u32)x3_sineWaveMidGet() >> 1 & 0xFF) + 42) << 24 | 0xE3FF5F), 0x101);
        fillBar.left = ((fillX + midX) << 4) + 8;
        fillBar.right = ((fillX + endX) << 4) + 8;
        x3_fontQueueRectTwoColors(&fillBar, (s32)((u64)(((u32)x3_sineWaveMidGet() >> 1 & 0xFF) + 42) << 24 | 0xE3FF5F),
                                  0xE3FF5F, 0x101);
    } else {
        x3_fontQueueRectTwoColors(&fillBar, 0xF98980, 0x4AF98980, 0x101);
        fillBar.left = ((fillX + midX) << 4) + 8;
        fillBar.right = ((fillX + endX) << 4) + 8;
        x3_fontQueueRectTwoColors(&fillBar, 0x4AF98980, 0xF98980, 0x101);
    }
    x3_xglFontSetDepthIndex(savedColorIndex);
}

/* Draws the gauge of the event list: the list frame, the scroll bar, the five name strings and the bar of the active
 * row (animated with sineWaveMidGet while the list has the focus). */
void x3_memoryCodeEventBarDraw(void) {
    FontRect statusBox;
    s32 *layout = x3_gDataModeLayoutTable;
    s32 slotIndex;

    x3_listFrameDraw(&MCE.eventPlane);
    x3_xglFontBindAtlas();
    statusBox.left = ((layout[6] + 0x6FF) << 4) + 8;
    statusBox.top = ((layout[7] + 0x71F) << 4) + 8;
    statusBox.right = ((layout[6] + layout[8] + 0x6FF) << 4) + 8;
    statusBox.bottom = ((layout[7] + layout[9] + 0x71F) << 4) + 8;
    x3_scrollBarDraw(&statusBox, MCE.slotCount, 5, x3_listCursorGetWindowStart(&MCE.eventCursor));
    for (slotIndex = 0; slotIndex < 5; slotIndex++) {
        x3_njStringDraw(&MCE.strings.event.names[slotIndex]);
    }
    gaugeBarDraw(layout[4], layout[5], x3_listCursorGetRow(&MCE.eventCursor), 0x74D, 0x7C4, MCE.stateA != 0);
}

/* Draws the second highlight gauge (scenes): list frame, scroll bar, fourteen row strings and, when not busy, the bar
 * of the active row. */
void x3_memoryCodeSceneBarDraw(void) {
    FontRect statusBox;
    s32 *layout = x3_gDataModeLayoutTable;
    s32 slotIndex;

    x3_listFrameDraw(&MCE.scenePlane);
    statusBox.left = ((layout[12] + 0x6FF) << 4) + 8;
    statusBox.top = ((layout[13] + 0x71F) << 4) + 8;
    statusBox.right = ((layout[12] + layout[14] + 0x6FF) << 4) + 8;
    statusBox.bottom = ((layout[13] + layout[15] + 0x71F) << 4) + 8;
    x3_scrollBarDraw(&statusBox, MCE.seedSecond - MCE.seedFirst + 1, 14, x3_listCursorGetWindowStart(&MCE.sceneCursor));
    for (slotIndex = 0; slotIndex < 14; slotIndex++) {
        x3_njStringDraw(&MCE.strings.event.rows[slotIndex]);
    }
    if (MCE.stateA != 0) {
        return;
    }
    gaugeBarDraw(layout[10], layout[11], x3_listCursorGetRow(&MCE.sceneCursor), 0x75C, 0x7E8, 1);
}

s32 x3_memoryCodeDiscMessage(void);
void x3_memoryCodePictureDraw(void);

/* Draws the row panel, the two gauges and the overlay planes, then moves eventScreenPhase from 2 to 3 once
 * memoryCodeDiscMessage reports done. */
void x3_memoryCodeEventScreenDraw(void) {
    DataModeState *screenState = &x3_gDataModeScreen;

    x3_memoryCodeChapterListTitleDraw();
    x3_memoryCodeEventBarDraw();
    x3_memoryCodeSceneBarDraw();
    x3_memoryCodePictureDraw();
    if ((screenState->eventScreenPhase == 2) && (x3_memoryCodeDiscMessage() != 0) && !x3_StepDrawRun) {
        screenState->eventScreenPhase = 3;
    }
    x3_memoryCodeDiscMessage();
}

/* Shows the disc check message box for the answer gDataModeScreen.discCheck and draws it when the event screen phase or
 * the answer asks for it, returns the ready flag. */
s32 x3_memoryCodeDiscMessage(void) {
    NoticeBox box;
    s32 ready;
    s32 lookupKey;

    ready = 0;
    x3_noticeBoxInit(&box);
    switch (x3_gDataModeScreen.discCheck) {
    case -3:
        x3_noticeBoxSetTitle(&box, x3_stateSlotKeyLookup(17));
        ready = 0;
        x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(18));
        break;
    case -2: break;
    case -1:
        x3_noticeBoxSetTitle(&box, x3_stateSlotKeyLookup(17));
        ready = 0;
        if (MCE.chapterRow >= 7) {
            x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(21));
        } else {
            lookupKey = 20;
            x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(lookupKey));
        }
        break;
    case 1:
        ready = 1;
        if (MCE.chapterRow >= 7) {
            x3_noticeBoxSetTitle(&box, x3_stateSlotKeyLookup(17));
            ready = 0;
            x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(22));
        }
        break;
    case 2:
        ready = 1;
        if (MCE.chapterRow < 7) {
            x3_noticeBoxSetTitle(&box, x3_stateSlotKeyLookup(17));
            ready = 0;
            x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(23));
        }
        break;
    case CD_DISC_FLAGS_BOTH:
        /* PORT: both discs are converted, so every chapter is ready without swapping. */
        ready = 1;
        break;
    case 0:
        x3_noticeBoxSetTitle(&box, x3_stateSlotKeyLookup(17));
        ready = 0;
        if (MCE.chapterRow >= 7) {
            x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(25));
        } else {
            x3_noticeBoxLayout(&box, x3_stateSlotKeyLookup(24));
        }
        break;
    }
    if (x3_gDataModeScreen.eventScreenPhase == 2) {
        if (!ready && box.title != 0) {
            x3_noticeBoxDraw(&box);
        }
        return ready;
    }
    if (x3_gDataModeScreen.discCheck == -1 || x3_gDataModeScreen.discCheck == -3 || x3_gDataModeScreen.discCheck == 0) {
        x3_noticeBoxDraw(&box);
    }
    return ready;
}

static s32 gSceneSetupDone;

/* Arms the scene after a pad bit: stateIndex 2, group rows init, sheet gDataModeSheetName. */
static void sceneSetupArm(void) {
    DataModeState *armState = &x3_gDataModeScreen;

    armState->stateIndex = 2;
    x3_dataModeRebuild();
    armState->stateIndex = 2;
    armState->frameCallback = x3_dataMenuInit;
    x3_helpLineSetText(x3_gDataModeSheetName);
    x3_helpLineUpdate();
    gSceneSetupDone = 1;
}

/* Polls the menu pad bits 0x40 and 0x10, either one arms the scene and sets gSceneSetupDone. Returns
 * gSceneSetupDone. */
s32 x3_tuSceneSetupPoll(void) {
    gSceneSetupDone = 0;
    x3_menuPadUpdate();
    x3_menuPadPressedTest(0x20);
    if (x3_menuPadPressedTest(0x40) != 0) {
        sceneSetupArm();
    }
    if (x3_menuPadPressedTest(0x10) != 0) {
        sceneSetupArm();
    }
    return gSceneSetupDone;
}

/* Checks the master flag, then the key ranges 65..74 (type 2) and 49 (type 8), returns 0 when the master flag is clear
 * and 1 otherwise. */
s32 x3_dataModeSwimsuitAllowed(void) {
    s32 i;

    if (x3_gameClearedTest() == 0) {
        return 0;
    }
    for (i = 0; i < 10; i++) {
        if (x3_partyOwnsItem(2, i + 65) != 0) {
            break;
        }
    }
    for (i = 0; i <= 0; i++) {
        if (x3_partyOwnsItem(8, i + 49) != 0) {
            break;
        }
    }
    return 1;
}

/* Returns 1 when gameClearedTest is nonzero, otherwise 0. */
s32 x3_masterFlagIsSet(void) {
    return x3_gameClearedTest() != 0;
}

static char gMemoryCodePicturePath[128];
static char gMemoryCodePictureNumberText[16];
static const char gMemoryCodePictureNumberFormat[8] = "%04d";
static const char gMemoryCodePicturePathPrefix[] = "jpg\\mcimg_";
static const char gMemoryCodePictureExtension[16] = ".jpg";

static u8 *dataModeEnsureDestBuffer(size_t needBytes, size_t *capacityOut) {
    DataModeState *screenState = &x3_gDataModeScreen;

    if (needBytes <= DATA_MODE_JPEG_DEST_SIZE && screenState->jpegDestination != 0) {
        *capacityOut = DATA_MODE_JPEG_DEST_SIZE;
        return screenState->jpegDestination;
    }
    if (needBytes > gDataModeExtraJpegDestCapacity) {
        u8 *grown = realloc(gDataModeExtraJpegDest, needBytes);

        if (grown == 0) {
            *capacityOut = 0;
            return 0;
        }
        gDataModeExtraJpegDest = grown;
        gDataModeExtraJpegDestCapacity = needBytes;
    }
    *capacityOut = gDataModeExtraJpegDestCapacity;
    return gDataModeExtraJpegDest;
}

/* While the disc check answer is positive and the CD read queue reports 1, decodes the Memory Code picture from the
 * active source buffer into a destination buffer sized for the picture. Sets jpegDecodeStatus to 1 on success or -1
 * when the picture cannot be decoded (so the placeholder draws without blocking input). */
void x3_runJpegDecode(void *callbackParam) {
    DataModeState *screenState = &x3_gDataModeScreen;
    JpegDecodeControl jpegRequest;
    s32 pollStatus;
    u8 *src;
    size_t srcBytes;

    (void)callbackParam;
    if (screenState->discCheck <= 0) {
        MCE.jpegDecodeStatus = 0;
        return;
    }
    pollStatus = x3_xglCdReadQueuedCount(0);
    if (pollStatus == 1) {
        int probeW = 0;
        int probeH = 0;
        u8 *dest = 0;
        size_t destCap = 0;

        gDataModeDecodedBuffer = 0;
        gDataModeDecodedWidth = 0;
        gDataModeDecodedHeight = 0;
        src = gDataModeActiveJpegSource != 0 ? gDataModeActiveJpegSource : (u8 *)screenState->jpegSource;
        srcBytes = gDataModeActiveJpegSourceBytes != 0 ? gDataModeActiveJpegSourceBytes : DATA_MODE_JPEG_SOURCE_SIZE;
        if (src == 0 || srcBytes < 2 || !zsv_jpeg_info(src, srcBytes, &probeW, &probeH)) {
            zlog_write(zlog_channel("x3"), ZLOG_WARN, "data mode thumbnail %s is not a valid JPEG",
                       gMemoryCodePicturePath);
            MCE.jpegDecodeStatus = -1;
            return;
        }
        /* Pictures larger than the GS quad's 1024x1024 texture space are scaled down cleanly. */
        if (probeW > DATA_MODE_JPEG_DIM_MAX || probeH > DATA_MODE_JPEG_DIM_MAX) {
            int fitW = 0;
            int fitH = 0;
            uint8_t *rgba =
                zsv_jpeg_decode_rgba(src, srcBytes, DATA_MODE_JPEG_DIM_MAX, DATA_MODE_JPEG_DIM_MAX, &fitW, &fitH);

            if (rgba != 0 && fitW > 0 && fitH > 0) {
                size_t needBytes = (size_t)fitW * (size_t)fitH * 4u;

                dest = dataModeEnsureDestBuffer(needBytes, &destCap);
                if (dest != 0 && destCap >= needBytes) {
                    size_t i;

                    memcpy(dest, rgba, needBytes);
                    for (i = 3; i < needBytes; i += 4) {
                        dest[i] = 0;
                    }
                    gDataModeDecodedBuffer = dest;
                    gDataModeDecodedWidth = fitW;
                    gDataModeDecodedHeight = fitH;
                    MCE.jpegDecodeStatus = 1;
                    zsv_jpeg_free(rgba);
                    return;
                }
            }
            zsv_jpeg_free(rgba);
            zlog_write(zlog_channel("x3"), ZLOG_WARN, "data mode thumbnail %s (%dx%d) could not be decoded",
                       gMemoryCodePicturePath, probeW, probeH);
            MCE.jpegDecodeStatus = -1;
            return;
        }
        dest = dataModeEnsureDestBuffer((size_t)probeW * (size_t)probeH * 4u, &destCap);
        if (dest == 0) {
            MCE.jpegDecodeStatus = -1;
            return;
        }
        memset(dest, 0, (size_t)probeW * (size_t)probeH * 4u);
        memset(&jpegRequest, 0, sizeof(jpegRequest));
        jpegRequest.jpegBytes = src;
        jpegRequest.decodedBuffer = dest;
        if (x3_xglJpegDecodeBounded(&jpegRequest, srcBytes, destCap) == 0 && jpegRequest.imageLimits.width > 0 &&
            jpegRequest.imageLimits.height > 0) {
            gDataModeDecodedBuffer = dest;
            gDataModeDecodedWidth = jpegRequest.imageLimits.width;
            gDataModeDecodedHeight = jpegRequest.imageLimits.height;
            MCE.jpegDecodeStatus = 1;
        } else {
            zlog_write(zlog_channel("x3"), ZLOG_WARN, "data mode thumbnail %s (%dx%d) failed to decode",
                       gMemoryCodePicturePath, probeW, probeH);
            MCE.jpegDecodeStatus = -1;
        }
    }
}

/* Builds the CD path of record recordNumber from the format at "%04d", clears the JPEG buffers and starts the record
 * read that feeds runJpegDecode. Returns the read result, or 0 when no pending count is set. */
s32 x3_memoryCodePictureRead(s32 recordNumber) {
    CdFileRequest request;
    DataModeState *screenState = &x3_gDataModeScreen;
    s32 result = 0;

    if (screenState->discCheck > 0) {
        s32 alignedSize;
        u8 *readBuffer;

        memset(gMemoryCodePicturePath, 0, sizeof(gMemoryCodePicturePath));
        memset(gMemoryCodePictureNumberText, 0, sizeof(gMemoryCodePictureNumberText));
        snprintf(gMemoryCodePictureNumberText, sizeof(gMemoryCodePictureNumberText), gMemoryCodePictureNumberFormat,
                 recordNumber);
        snprintf(gMemoryCodePicturePath, sizeof(gMemoryCodePicturePath), "%s%s%s", gMemoryCodePicturePathPrefix,
                 gMemoryCodePictureNumberText, gMemoryCodePictureExtension);
        if (screenState->jpegSource != 0) {
            memset(screenState->jpegSource, 0, DATA_MODE_JPEG_SOURCE_SIZE);
        }
        if (screenState->jpegDestination != 0) {
            memset(screenState->jpegDestination, 0, DATA_MODE_JPEG_DEST_SIZE);
        }
        gDataModeActiveJpegSource = 0;
        gDataModeActiveJpegSourceBytes = 0;
        gDataModeDecodedBuffer = 0;
        gDataModeDecodedWidth = 0;
        gDataModeDecodedHeight = 0;
        MCE.jpegDecodeStatus = 0;
        alignedSize = x3_xglCdGetAlignedFileSize(gMemoryCodePicturePath);
        if (alignedSize <= 0 || alignedSize > DATA_MODE_JPEG_SOURCE_MAX) {
            MCE.jpegDecodeStatus = -1;
            return 0;
        }
        if (alignedSize <= DATA_MODE_JPEG_SOURCE_SIZE && screenState->jpegSource != 0) {
            readBuffer = screenState->jpegSource;
        } else {
            if ((size_t)alignedSize > gDataModeExtraJpegSourceCapacity) {
                u8 *grown = realloc(gDataModeExtraJpegSource, (size_t)alignedSize);

                if (grown == 0) {
                    MCE.jpegDecodeStatus = -1;
                    return 0;
                }
                gDataModeExtraJpegSource = grown;
                gDataModeExtraJpegSourceCapacity = (size_t)alignedSize;
            }
            memset(gDataModeExtraJpegSource, 0, (size_t)alignedSize);
            readBuffer = gDataModeExtraJpegSource;
        }
        gDataModeActiveJpegSource = readBuffer;
        gDataModeActiveJpegSourceBytes = (size_t)alignedSize;
        x3_xglCdFileRequestClear(&request);
        request.path = gMemoryCodePicturePath;
        request.fileBuffer = readBuffer;
        request.callback = x3_runJpegDecode;
        request.callbackParam = 0;
        result = x3_xglCdReadRecordPrepare(&request);
        if (result == 0) {
            MCE.jpegDecodeStatus = -1;
            return 0;
        }
        x3_xglCdWaitQueueDrain(0, 0, 0);
    }
    return result;
}

/* Draws the JPEG overlay planes: with the picture decoded, two planes at the positions of gDataModeLayoutTable,
 * otherwise three planes and a right-aligned half-cell label at their centre. */
void x3_memoryCodePictureDraw(void) {
    NjPlaneWithTail planes[3];
    s32 savedStateMask;
    s32 *positionTable = x3_gDataModeLayoutTable;
    s32 centerX;
    s32 centerY;

    savedStateMask = x3_xglFontGetStateMask();
    x3_njPlaneInit(&planes[0].plane);
    x3_njPlaneInit(&planes[1].plane);
    x3_njPlaneInit(&planes[2].plane);
    if (MCE.jpegDecodeStatus > 0 && gDataModeDecodedBuffer != 0 && gDataModeDecodedWidth > 0 &&
        gDataModeDecodedHeight > 0) {
        x3_xglDirectQueueLoadImage(gDataModeDecodedBuffer, gDataModeDecodedWidth, gDataModeDecodedHeight);
        x3_njPlaneSetOffset(&planes[0].plane, (float)positionTable[16], (float)positionTable[17]);
        x3_njPlaneSetSize(&planes[0].plane, (float)(positionTable[18] + 2), (float)(positionTable[19] + 2));
        x3_njPlaneSetTintWord(&planes[0].plane, 0x80000000ULL);
        x3_njPlaneSetOffset(&planes[1].plane, (float)(positionTable[16] + 1), (float)(positionTable[17] + 1));
        x3_njPlaneSetSize(&planes[1].plane, (float)positionTable[18], (float)positionTable[19]);
        x3_njPlaneSetTintWord(&planes[1].plane, 0x80808080ULL);
        x3_njPlaneSubmitGsRecords(&planes[0].plane);
        x3_njPlaneDrawJpgQuad(&planes[1].plane, gDataModeDecodedWidth, gDataModeDecodedHeight);
    } else {
        x3_njPlaneSetOffset(&planes[0].plane, (float)positionTable[16], (float)positionTable[17]);
        x3_njPlaneSetSize(&planes[0].plane, (float)positionTable[18], (float)positionTable[19]);
        x3_njPlaneSetTintWord(&planes[0].plane, 0x80000000ULL);
        x3_njPlaneSetOffset(&planes[1].plane, (float)(positionTable[16] + 2), (float)(positionTable[17] + 2));
        x3_njPlaneSetSize(&planes[1].plane, (float)(positionTable[18] - 4), (float)(positionTable[19] - 4));
        x3_njPlaneSetTintWord(&planes[1].plane, 0x80562E2DULL);
        x3_njPlaneSetOffset(&planes[2].plane, (float)(positionTable[16] + 4), (float)(positionTable[17] + 4));
        x3_njPlaneSetSize(&planes[2].plane, (float)(positionTable[18] - 8), (float)(positionTable[19] - 8));
        x3_njPlaneSetTintWord(&planes[2].plane, 0x80000000ULL);
        x3_njPlaneSubmitGsRecords(&planes[0].plane);
        x3_njPlaneSubmitGsRecords(&planes[1].plane);
        x3_njPlaneSubmitGsRecords(&planes[2].plane);
        centerX = (positionTable[16] + positionTable[18] / 2) << 4;
        centerY = (positionTable[17] + positionTable[19] / 2) << 4;
        x3_fontQueueColorState(0x80562E2D);
        x3_xglFontDrawRightAlignedHalfCell((centerX + 28664) & 0xfff8, (centerY + 29048) & 0xfff8,
                                           (const s8 *)x3_stateSlotKeyLookup(9), 16);
    }
    x3_fontQueueColorState(savedStateMask);
}

/* Clears the save answer of the Data mode (stores -1). */
void x3_dataModeSaveAnswerClear(void) {
    x3_gDataModeScreen.saveAnswer = -1;
}

/* Stores answer as the save answer of the Data mode. */
void x3_dataModeSaveAnswerSet(s32 answer) {
    x3_gDataModeScreen.saveAnswer = answer;
}

/* Starts a CD read of path into *recordBuffer with no callback and waits for the queue to drain. */
void x3_cdFileReadWait(void **recordBuffer, const char *path) {
    CdFileRequest request;

    x3_xglCdFileRequestClear(&request);
    request.path = path;
    request.fileBuffer = *recordBuffer;
    request.callback = 0;
    request.channel = 0;
    x3_xglCdReadRecordPrepare(&request);
    x3_xglCdWaitQueueDrain(0, 0, 0);
}

/* Initialized data. */
s32 x3_gDataModeLayoutTable[20] = {16, 47, 16, 47, 16, 72, 213, 72, 16, 142, 245, 72, 478, 72, 16, 340, 16, 232, 205, 179};

unsigned char x3_gModelViewerSeenFlags[256] = {0};

char x3_gDataModeSheetName[4] = "   ";
