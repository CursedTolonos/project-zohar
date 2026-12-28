#include "common.h"
#include "main/step_loop.h"
#include "main/menu_pages_draw.h"
#include "main/e_battle_win_open.h"
#include "main/e_message.h"
#include "main/menu_top_command_check.h"
#include "main/menu_1.h"
#include "main/party.h"
#include "main/window_tex_load.h"
#include "shared.h"
#include "main/e_number_main.h"
#include "main/end_print.h"
#include "main/menu_para_pt_rate_get.h"
#include "main/open_close_main.h"
#include "main/xgl_dma.h"
#include "main/chara_record.h"
#include "ov01/data_unit_org_get.h"
#include "x1_frame.h"
#include "x1_text.h"
#include "x1_original_defect.h"
#include "zohar/zlog.h"

/* Sound effect ids (xglSoundEffectNormalID); see also SE_* in shared.h. */
#define SE_EQUIP 12

/*
 * MenuWork.menu_state[3] / MenuWork.nextState: the technique menu's states.
 * Set: choose a slot, then a technique for it. Use T.Pts: choose a technique,
 * then which of its TECH / SPEED / WAIT to improve, confirm, and show the result.
 */
enum MenuTecState {
    MENU_TEC_STATE_INIT = 0,
    MENU_TEC_STATE_CHARACTER = 0x10,
    MENU_TEC_STATE_MENU = 0x20,
    MENU_TEC_STATE_SET_SLOT = 0x30,
    MENU_TEC_STATE_SET_LIST = 0x32,
    MENU_TEC_STATE_UPGRADE_LIST = 0x50,
    MENU_TEC_STATE_UPGRADE_ROW = 0x52,
    MENU_TEC_STATE_UPGRADE_CONFIRM = 0x54,
    MENU_TEC_STATE_UPGRADE_DONE = 0x56,
    MENU_TEC_STATE_CLOSE = 0xF0,
    MENU_TEC_STATE_DONE = 0xFF
};

/* MenuWork.resetFlags bits. */
#define MENU_TEC_FLAG_STATE_ENTERED 0x1
#define MENU_TEC_FLAG_TARGET_CONFLICT 0x4
#define MENU_TEC_FLAG_SPEED_CONFLICT 0x8

/* Widget state: *Main routines build their windows in INIT, then run. */
#define MENU_TEC_WIDGET_INIT 0
#define MENU_TEC_WIDGET_RUN 2

/* Draw ordering keys (+1, +2 for sub layers) of the widgets. */
#define MENU_TEC_DRAW_KEY 0x00FFFFF0
#define MENU_TEC_DRAW_KEY_LIST 0x00FFFFF8
#define MENU_TEC_DRAW_KEY_TOP 0x00FFFFFF
#define MENU_TEC_DRAW_KEY_STATUS 0x00FFF000

/* Counts. */
#define MENU_TEC_CHARACTER_COUNT 8
#define MENU_TEC_PER_CHARACTER 8
#define MENU_TEC_SLOT_COUNT 6
#define MENU_TEC_MENU_ENTRIES 3
#define MENU_TEC_UPGRADE_ROWS 3
#define MENU_TEC_ROSTER_MAX 8
#define MENU_TEC_ATTACKER_COUNT 3
#define MENU_TEC_INFO_MESSAGE_SIZE 0x100

/* MenuWork.inputDelay values (frames) set when a state changes. */
#define MENU_TEC_DELAY_SHORT 8
#define MENU_TEC_DELAY_CHARACTER 12
#define MENU_TEC_DELAY_CLOSE 16
#define MENU_TEC_DELAY_MENU_ENTER 24

/* Technique 0x61 shows "Spirits Absorbed". */
#define MENU_TEC_BIT_SPIRIT_ABSORB 0x61

/* Window slide targets of the right-hand lists and menus. */
#define MENU_TEC_X_HIDDEN_RIGHT (528 + x1_frame_picture_extend())
/* A hidden place at the left, moved out of the wide picture by the extension. */
#define MENU_TEC_X_HIDDEN_LEFT(x) ((x) - x1_frame_picture_extend())
#define MENU_TEC_STATUS_HIDDEN_X(i) (((i) & 1) ? 544 + x1_frame_picture_extend() : -272 - x1_frame_picture_extend())
#define MENU_TEC_X_SHOWN 288

typedef struct MenuTecInfoWork {
    unsigned char state;
    signed char active;
    signed char showCharacterHelp;
    unsigned char showActionHelp;
    int color;
    WindowDX window;
    MenuTopInfoPanel detail; /* the help text panel MenuInfoWindow draws */
    char message[MENU_TEC_INFO_MESSAGE_SIZE];
} MenuTecInfoWork;

typedef struct MenuTecData {
    unsigned char basePower[MENU_TEC_PER_CHARACTER]; /* the base power of each technique, not read by the menu */
    unsigned char levelPointIncrement[MENU_TEC_PER_CHARACTER];
    unsigned short levelPointBase[MENU_TEC_PER_CHARACTER];
    unsigned short speedPointCost[MENU_TEC_PER_CHARACTER];
    unsigned short waitPointCost[MENU_TEC_PER_CHARACTER];
} MenuTecData;

_Static_assert(sizeof(MenuTecData) == 0x40, "a tecdata.bin record is 64 bytes");

typedef struct MenuTecPasWork MenuTecPasWork;

typedef struct MenuTecMenuWork MenuTecMenuWork;

typedef struct MenuTecL1R1Work MenuTecL1R1Work;

typedef struct MenuTecListWork MenuTecListWork;

typedef struct MenuTecSetWinWork MenuTecSetWinWork;

typedef struct MenuTecPasBox {
    short x;      /* +0x00 */
    short y;      /* +0x02 */
    int color;    /* +0x04 */
    short width;  /* +0x08 */
    short height; /* +0x0A */
} MenuTecPasBox;

struct MenuTecPasWork {
    unsigned char state; /* +0x000 */
    unsigned char unmodeled_01[3];
    int color;                /* +0x004 */
    WindowDX window;          /* +0x008 */
    EMessageParam message[3]; /* +0x19C */
    unsigned char unmodeled_268[0x334 - 0x268];
    MenuTecPasBox box;                /* +0x334 */
    unsigned char callbackWork[0x10]; /* +0x340 */
};

typedef struct MenuTecSetWinRow {
    ETagFontMainData label[2]; /* +0x00: the row name, then its status text */
    ENumberMainData number[2]; /* +0x40: the current level, then the next cost */
} MenuTecSetWinRow;

struct MenuTecSetWinWork {
    unsigned char state; /* +0x000 */
    unsigned char flags;
    unsigned char unmodeled_02[2];
    int color;                                   /* +0x004 */
    WindowDX window;                             /* +0x008 */
    MenuTecSetWinRow row[MENU_TEC_UPGRADE_ROWS]; /* +0x19C */
    ETagFontMainData footer;                     /* +0x5BC */
    unsigned char unmodeled_5dc[0x61C - 0x5DC];
    ECursolMainData x1_cursor; /* +0x61C */
};

/* The two selection windows. Each list is the work of the close callback
 * MenuSelectWindow: rows 0 draws a command list, 1 a text line under a heading. */
struct MenuTecMenuWork {
    unsigned char state; /* +0x000 */
    unsigned char unmodeled_01[3];
    int color;                /* +0x004 */
    WindowDX window[2];       /* +0x008 */
    MenuTopMenuPanel list[2]; /* +0x330 */
};

/* The sprites of this menu are the shared sprite widget (eSpriteSet, eSpriteMain). */
typedef ESprite MenuTecL1R1Sprite;

struct MenuTecL1R1Work {
    unsigned char state; /* +0x00 */
    unsigned char unmodeled_01;
    signed char slideOffset[2];  /* +0x02: added into sprite[i].x while non-zero */
    int spriteWork;              /* +0x04: shared initial value for both sprites' work */
    MenuTecL1R1Sprite sprite[2]; /* +0x08: L1, then R1 */
};

struct MenuTecListWork {
    unsigned char state; /* +0x00 */
    unsigned char unmodeled_01;
    unsigned char valid;   /* +0x02 */
    unsigned char side;    /* +0x03 */
    int color;             /* +0x04 */
    WindowSPCursor window; /* +0x08 */
};

typedef struct MenuTecL1R1SpriteIds {
    short id[2];
} MenuTecL1R1SpriteIds;

typedef struct MenuTecL1R1SlideStep {
    signed char side[2];
} MenuTecL1R1SlideStep;

typedef struct MenuTecExRow {
    ERibbonMainData ribbon;
    ETagFontMainData label;
    ENumberMainData number;
} MenuTecExRow;

typedef struct MenuTecExWork {
    unsigned char state;
    unsigned char unmodeled_01[3];
    unsigned int drawOrder;
    MenuTecExRow row[1];
} MenuTecExWork;

struct MenuStatusPanelWindow;

struct MenuStatusPanel;

typedef struct MenuTecStatusHeader {
    unsigned char state;
    unsigned char mode;
    unsigned char unmodeled_02[2];
    unsigned char verticalFirst;
    unsigned char compact;
    unsigned char transition;
    signed char previousCursor;
    int color;
} MenuTecStatusHeader;

/*
 * The status windows, one per roster member: the shared header, the windows,
 * the panel each window's close callback MenuStatusDisp draws, and the cursors.
 * In the original the windows follow the header directly, the panels follow the
 * windows (0x840 bytes each) and the cursors follow the panels.
 */
typedef struct MenuTecStatusWork {
    MenuTecStatusHeader header;
    WindowDX window[MENU_TEC_ROSTER_MAX];
    MenuStatusPanel detail[MENU_TEC_ROSTER_MAX];
    ECursolMainData x1_cursor[2];
} MenuTecStatusWork;

typedef struct MenuTecList2Row {
    WindowDX window;
    EMessageParam techniqueName[4];
    EMessageParam equipmentName[4];
    MenuTecL1R1Sprite icon[8];
    unsigned char unmodeled_4f4[0x6b4 - 0x4f4];
    MenuTecL1R1Sprite marker[4];
} MenuTecList2Row;

typedef struct MenuTecList2Work {
    unsigned char state;
    unsigned char mode;
    unsigned char unmodeled_02[2];
    int color;
    MenuTecList2Row row[2];
    WindowDX detailWindow;
    EMessageParam detailLabel[2];
    ENumberMainData detailNumber[2];
    ECursolMainData x1_cursor;
} MenuTecList2Work;

typedef struct MenuTecList2SpriteIds {
    short id[10];
} MenuTecList2SpriteIds;

typedef struct MenuTecList2MessageIds {
    int id[6];
} MenuTecList2MessageIds;

extern signed char x1_nextMenuTable[];
extern char x1_tecLabel[];
extern char x1_msFormat[];
extern char x1_sliFormat[];
extern char x1_lstFormat[];
extern char x1_sctFormat[];
extern MenuTecInfoWork *x1_MenuTecInfo;
extern unsigned char *x1_MainMenuWorkEnd;
extern const char x1_tecDataPath[];
extern MenuTecData *x1_MenuTecDataBuf;
extern MenuWorkState x1_MenuWork;
extern MenuTecPasWork *x1_MenuTecPas;
extern MenuTecMenuWork *x1_MenuTecMenu;
extern MenuTecL1R1Work *x1_MenuTecL1R1;
extern MenuTecListWork *x1_MenuTecList;
extern MenuTecSetWinWork *x1_MenuTecSetWin;
static const char *msg00_1_0036DC78[];
static const char *msg01_2_0036DC80[];
static const char *msg02_9[];
static unsigned char MenuTecTrgTbl00[];
static unsigned char MenuTecTrgTbl01[];
extern char x1_infoPeriodText[];
extern char x1_infoSentenceEndText[];
extern MenuTecExWork *x1_MenuTecEx;
static const char *msg00_3_0036DC88[];
extern MenuTecStatusWork *x1_MenuTecStatus;
extern unsigned char x1_MenuKeepSelect[];
extern const MenuTecList2MessageIds x1_list2MessageIdTable;
extern const MenuTecList2SpriteIds x1_list2SpriteIdTable;
extern MenuTecList2Work *x1_MenuTecList2;
static const char *msg01_5[];

void x1_WindowSPSet(WindowSPCursor *x1_cursor);
void x1_WindowSPMain(WindowSPCursor *x1_cursor);
void x1_WindowSPSelectJump(WindowSPCursor *x1_cursor, int selection);
void *x1_MenuTecDataGet(int chrNo);
TecInitEntry *x1_MenuTecSaveDataGet(int chrNo);
int x1_MenuTecNextSpeedPointGet(int chrNo, int point);

/* The player record of a character (ov01): T.Pts and the Tech Attack slots. */
struct PlCharacter *x1_dataPlChaGet(int cid);

int x1_MenuTecTLevLimitCheck(int chrNo, int point);
int x1_MenuTecNextTLevPointGet(int chrNo, int point);
/* The unit record of a character (ov01): the six technique slots. */
void *x1_dataUnitOrgGet(int unitOrgId);

/* The battle record of a technique (ov01), or NULL with a diagnostic print for a non-positive id. */
TecRecord *x1_dataTecGet(int tecId);

/* Sets technique specialId in slot `slot` of the character's unit record (ov01 calc.c). */
int x1_calcSpecEquipOrg(int charaId, int slot, int specialId);

/* Maps a technique bit (45 to 98) to its index within its group of bits, or -1 outside the groups. */
int x1_BitToTecNo(int bit);

int x1_MenuTecNextWaitPointGet(int chrNo, int point);
struct MenuListEntry *x1_MenuListGet(int list);
struct MenuListEntry *x1_MenuListMake(int list, int mode);
int x1_MenuSortCheck(int list);
void x1_eSpriteSet(void *sprite, short spriteId);
void x1_eSpriteMain(void *sprite);
int x1_MenuTecSpeedLimitCheck(int chrNo, int point);
int x1_MenuTecWaitLimitCheck(int chrNo, int point);
int x1_MenuTecCharTLevUpCheck(void);
int x1_MenuTecCharSpeedUpCheck(void);
int x1_MenuTecCharWaitUpCheck(void);
short x1_dataSpecLearnGet(int chrNo, int tecNo);
void *x1_MenuSortAddrGet(int list);
int x1_MenuSortGet(int listIndex, int entryIndex);
char *x1_MenuCharNameGet(int characterNo);
char *x1_MenuNumberTextGet(long long value, int width, int mode);
int x1_PartyAttackerCheck(int characterNo);
const char *x1_MenuTagTextGet(int tag);

static const char *msg_0_0036DC68[3];

static const char *msg00_7[3];

static const char *msg01_8_0036DCB8[3];

static const char *msg03_10[10];

static const char *msg00_4_0036DC90[3];

static const char *msg_0_0036DC68[3] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_TEC_ATTACKS_TEXT),
                                        X1_TEXT_CELL(X1_TEXT_MAIN_MENU_TEC_SET_TEXT),
                                        X1_TEXT_CELL(X1_TEXT_MAIN_MENU_TEC_USE_TP_TEXT)};

static const char *msg00_1_0036DC78[] = {X1_TEXT_CELL(X1_TEXT_MAIN_TECH_SET_MENU_TEXT)};

static const char *msg01_2_0036DC80[] = {X1_TEXT_CELL(X1_TEXT_MAIN_CONFIRM_YES_NO_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_TECH_CONFIRM_QUESTION_TEXT)};

static const char *msg00_3_0036DC88[] = {X1_TEXT_CELL(X1_TEXT_MAIN_TECH_POINTS_TEXT)};

static const char *msg00_4_0036DC90[3] = {X1_TEXT_CELL(X1_TEXT_MAIN_TIMES_USED_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_NUMBER_DEFEATED_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_SPIRITS_ABSORBED_TEXT)};

static const char *msg01_5[] = {X1_TEXT_CELL(X1_TEXT_MAIN_NEAR_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_FAR_TEXT)};

static const char *msg00_7[3] = {X1_TEXT_CELL(X1_TEXT_MAIN_TECH_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_SPEED_TEXT),
                                 X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_TEXT)};

static const char *msg01_8_0036DCB8[3] = {X1_TEXT_CELL(X1_TEXT_MAIN_UP_OK_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_COMPLETE_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_DASH_LINE_TEXT)};

static const char *msg03_10[10] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A0_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A1_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A2_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A3_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A4_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A5_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A6_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A7_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A8_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_WAIT_LEVEL_A9_TEXT)};

static const char *msg02_9[] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_TEC_SPEED_LIMITED_VALUE),
                                X1_TEXT_CELL(X1_TEXT_MAIN_MENU_TEC_SPEED_UNLIMITED_VALUE)};

static unsigned char MenuTecTrgTbl00[] = {0, 1, 0, 0, 1, 0};

static unsigned char MenuTecTrgTbl01[] = {1, 1, 1, 1, 1, 1};

static short MenuTecParty[MENU_TEC_ROSTER_MAX];

TecInitEntry *x1_MenuTecSaveDataGet(int chrNo) {
    int characterIndex = chrNo & 0xffff;
    PartyDataPrefix *party = x1_PartyDataGet();
    TecInitEntry *records = party->tech_records;

    if ((unsigned int)(characterIndex - 1) >= MENU_TEC_CHARACTER_COUNT)
        return 0;
    return &records[characterIndex - 1];
}

void *x1_MenuTecDataGet(int characterNo) {
    unsigned int characterIndex = characterNo & 0xFFFF;
    MenuTecData *records = x1_MenuTecDataBuf;

    if (characterIndex - 1 >= MENU_TEC_CHARACTER_COUNT)
        return 0;

    return &records[characterIndex - 1];
}

int x1_BitToTecNo(int bit) {
    int techniqueBit = bit & 0xffff;

    if (techniqueBit >= 45 && techniqueBit <= 52)
        return techniqueBit - 45;
    if (techniqueBit >= 53 && techniqueBit <= 59)
        return techniqueBit - 53;
    if (techniqueBit >= 60 && techniqueBit <= 67)
        return techniqueBit - 60;
    if (techniqueBit >= 68 && techniqueBit <= 75)
        return techniqueBit - 68;
    if (techniqueBit >= 76 && techniqueBit <= 82)
        return techniqueBit - 76;
    if (techniqueBit >= 83 && techniqueBit <= 90)
        return techniqueBit - 83;
    if (techniqueBit >= 91 && techniqueBit <= 98)
        return techniqueBit - 91;
    return -1;
}

int x1_MenuTecNextTLevPointGet(int chrNo, int point) {
    MenuTecData *data = x1_MenuTecDataGet(chrNo);
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(chrNo);

    if (point < 0)
        return 0;
    return data->levelPointBase[point] + data->levelPointIncrement[point] * (saveData->level[point] + 1);
}

int x1_MenuTecTLevLimitCheck(int chrNo, int point) {
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(chrNo);

    if (point < 0)
        return 0;
    return saveData->level[point] < saveData->levelLimit[point];
}

/* Raises a technique's level by one, sets its level adjustment and spends the points. */
void x1_MenuTecTLevUp(int chrNo, int point) {
    int maskedChrNo = chrNo & 0xffff;
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(maskedChrNo);
    PlayerRecord *character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(maskedChrNo);

    if (point >= 0) {
        int points = x1_MenuTecNextTLevPointGet(chrNo, point);

        saveData->level[point]++;
        character->special[point].levelAdjustment = saveData->level[point] * 3 - 3;
        character->tech_points -= points;
    }
}

int x1_MenuTecNextSpeedPointGet(int chrNo, int point) {
    MenuTecData *data = x1_MenuTecDataGet(chrNo);

    if (point < 0)
        return 0;

    return data->speedPointCost[point];
}

int x1_MenuTecSpeedLimitCheck(int chrNo, int point) {
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(chrNo);

    if (point < 0)
        return 0;

    return saveData->speed[point] != 1;
}

void x1_MenuTecSpeedUp(int chrNo, int point) {
    int maskedChrNo = chrNo & 0xFFFF;
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(maskedChrNo);
    PlayerRecord *unit = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(maskedChrNo);

    if (point >= 0) {
        int points = x1_MenuTecNextSpeedPointGet(chrNo, point);

        saveData->speed[point] = 1;
        unit->tech_points -= points;
    }
}

int x1_MenuTecNextWaitPointGet(int chrNo, int point) {
    MenuTecData *data = x1_MenuTecDataGet(chrNo);

    if (point < 0)
        return 0;

    return data->waitPointCost[point];
}

int x1_MenuTecWaitLimitCheck(int chrNo, int point) {
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(chrNo);

    if (point < 0) {
        return 0;
    }
    return saveData->wait[point] != 0;
}

void x1_MenuTecWaitUp(int chrNo, int point) {
    int maskedChrNo = chrNo & 0xffff;
    TecInitEntry *saveData = x1_MenuTecSaveDataGet(chrNo);
    PlayerRecord *character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(maskedChrNo);

    if (point >= 0) {
        int points = x1_MenuTecNextWaitPointGet(chrNo, point);

        saveData->wait[point]--;
        character->special[point].waitAdjustment = saveData->wait[point];
        character->tech_points -= points;
    }
}

int x1_MenuTecCharTLevUpCheck(void) {
    PlayerRecord *characterData;
    int nextPoint;

    if (x1_MenuTecTLevLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        characterData = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);
        nextPoint = x1_MenuTecNextTLevPointGet(x1_MenuWork.characterNo, x1_MenuWork.point);
        if (characterData->tech_points >= nextPoint)
            return 1;
    }

    return 0;
}

int x1_MenuTecCharSpeedUpCheck(void) {
    PlayerRecord *characterData;
    int nextPoint;

    if (x1_MenuTecSpeedLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        characterData = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);
        nextPoint = x1_MenuTecNextSpeedPointGet(x1_MenuWork.characterNo, x1_MenuWork.point);
        if (characterData->tech_points >= nextPoint)
            return 1;
    }
    return 0;
}

int x1_MenuTecCharWaitUpCheck(void) {
    PlayerRecord *characterData;
    int nextPoint;

    if (x1_MenuTecWaitLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        characterData = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);
        nextPoint = x1_MenuTecNextWaitPointGet(x1_MenuWork.characterNo, x1_MenuWork.point);
        if (characterData->tech_points >= nextPoint)
            return 1;
    }
    return 0;
}

/*
 * Runs the technique side window: builds it on first call, then slides the
 * window and its three entries in or out according to the menu state.
 */
void x1_MenuTecPasMain(void) {
    MenuTecPasWork *pas = x1_MenuTecPas;
    int tabLength[MENU_TEC_MENU_ENTRIES];
    short tabTarget[MENU_TEC_MENU_ENTRIES];
    short slideTarget;
    int i;

    /* A draw run (main/step_loop.h) only draws a window that is built. */
    if (x1_StepDrawRun && pas->state != MENU_TEC_WIDGET_RUN)
        return;
    for (i = 0; i < MENU_TEC_MENU_ENTRIES; i++)
        tabLength[i] = x1_MenuPasLengthGet(msg_0_0036DC68[i]);

    switch (pas->state) {
    case MENU_TEC_WIDGET_INIT:
        pas->color = MENU_TEC_DRAW_KEY;
        x1_WindowDXSet(&pas->window);
        pas->window.x = MENU_TEC_X_HIDDEN_LEFT(-288);
        pas->window.y = 8;
        pas->window.style = pas->color;
        pas->window.width = 272;
        pas->window.height = 30;
        pas->window.close_callback = x1_MenuPasWindow;
        pas->window.close_callback_arg = pas->callbackWork;
        pas->window.state = 1;
        x1_WindowDXMain(&pas->window);
        pas->window.state = 3;
        for (i = 0; i < MENU_TEC_MENU_ENTRIES; i++) {
            x1_eMessageSet(&pas->message[i], msg_0_0036DC68[i]);
            pas->message[i].mode = 0x20;
            pas->message[i].x = 288;
            pas->message[i].y = 11;
            pas->message[i].draw_parameter = pas->color + 2;
        }
        pas->state = MENU_TEC_WIDGET_RUN;
        /* fallthrough */
    case MENU_TEC_WIDGET_RUN: break;
    default: return;
    }

    slideTarget = -16;
    for (i = 0; i < MENU_TEC_MENU_ENTRIES; i++)
        tabTarget[i] = 288;

    /* The window slides in for the character, menu and list states, and out otherwise. */
    switch (x1_MenuWork.menu_state[3]) {
    case MENU_TEC_STATE_CHARACTER:
    case MENU_TEC_STATE_MENU: tabTarget[0] = 16; break;
    case MENU_TEC_STATE_SET_SLOT:
    case MENU_TEC_STATE_SET_LIST:
    case MENU_TEC_STATE_UPGRADE_LIST:
    case MENU_TEC_STATE_UPGRADE_ROW:
    case MENU_TEC_STATE_UPGRADE_CONFIRM:
    case MENU_TEC_STATE_UPGRADE_DONE:
        tabTarget[0] = 16;
        tabTarget[x1_MenuWork.listCursor + 1] = tabLength[0] + 16;
        break;
    default: slideTarget = MENU_TEC_X_HIDDEN_LEFT(-288); break;
    }

    x1_MoveSlide(&pas->window.x, &slideTarget, 3.0f);
    x1_WindowDXMain(&pas->window);
    if (pas->window.state == 3) {
        pas->box.x = pas->window.x + 3;
        pas->box.y = pas->window.y + 3;
        pas->box.color = pas->color;
        pas->box.width = pas->window.width - 6;
        pas->box.height = pas->window.height - 6;
        x1_endPrintExtFunc(pas->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_SET, &pas->box);
        for (i = 0; i < 3; i++) {
            x1_MoveSlide(&pas->message[i].x, &tabTarget[i], 5.0f);
            if (pas->message[i].x < 256)
                x1_eMessageMain(&pas->message[i]);
        }
        x1_endPrintExtFunc(pas->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_RESET, 0);
    }
}

/*
 * Runs the help window at the bottom of the screen: builds it on first call,
 * then fills its message for the current menu state and slides it into place.
 */
void x1_MenuTecInfoMain(void) {
    MenuTecInfoWork **workSlot = &x1_MenuTecInfo;
    const char *characterHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_CHOOSE_A_CHARACTER),
                                   x1_text(X1_TEXT_MAIN_MENU_TEC_CANNOT_BE_CHOSEN)};
    const char *menuHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_SET_TECH_ATTACK_NOTE_ATTACKS),
                              x1_text(X1_TEXT_MAIN_MENU_TEC_USE_T_PTS_TO_IMPROVE),
                              x1_text(X1_TEXT_MAIN_MENU_TEC_CANCEL)};
    const char *upgradeHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_TECH), x1_text(X1_TEXT_MAIN_MENU_TEC_SPEED),
                                 x1_text(X1_TEXT_MAIN_MENU_TEC_WAIT), x1_text(X1_TEXT_MAIN_MENU_TEC_XX_S_LEVEL),
                                 /* Text: is now XX.\x1F */
                                 x1_text(X1_TEXT_MAIN_MENU_TEC_IS_NOW_XX)};
    const char *limitHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_LEVEL_CAN_BE_INCREASED),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_INCREASES_ATTACK_POWER),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_ENABLES_TECH_ATTACK_TO_BE),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_RECOVER_FASTER_AFTER_USING_TECH),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_YOU_DO_NOT_HAVE_ENOUGH),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_CANNOT_BE_IMPROVED_ANY_FURTHER)};
    const char *pointHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_XX), x1_text(X1_TEXT_MAIN_MENU_TEC_WILL_BE_CHANGED_TO),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_HI), x1_text(X1_TEXT_MAIN_MENU_TEC_LW),
                               x1_text(X1_TEXT_MAIN_MENU_TEC_IS_NOW)};
    const char *waitHelp[] = {/* JP: ０
                               * EN: 0 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025766),
                              /* JP: １
                               * EN: 1 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025919),
                              /* JP: ２
                               * EN: 2 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025400),
                              /* JP: ３
                               * EN: 3 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB60255B3),
                              /* JP: ４
                               * EN: 4 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025E32),
                              /* JP: ５
                               * EN: 5 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025FE5),
                              /* JP: ６
                               * EN: 6 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025ACC),
                              /* JP: ７
                               * EN: 7 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6025C7F),
                              /* JP: ８
                               * EN: 8 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB60264FE),
                              /* JP: ９
                               * EN: 9 */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB60266B1),
                              /* JP: Ａ
                               * EN: A */
                              x1_text(X1_TEXT_MAIN_MENU_TEC_TB6031769)};
    const char *listHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_SET_A_HI_SPEED_TECH),
                              x1_text(X1_TEXT_MAIN_MENU_TEC_SET_A_LW_OR_HI)};
    const char *equipmentHelp[] = {x1_text(X1_TEXT_MAIN_MENU_TEC_BECAUSE_THIS_TECH_ATTACK_S),
                                   x1_text(X1_TEXT_MAIN_MENU_TEC_BECAUSE_THIS_TECH_ATTACK_S_2),
                                   x1_text(X1_TEXT_MAIN_MENU_TEC_BECAUSE_THIS_TECH_ATTACK_CONFLICTS)};
    short targetY;
    unsigned char wait;
    MenuTecInfoWork *work = *workSlot;

    if (x1_StepDrawRun && work->state != MENU_TEC_WIDGET_RUN)
        return;
    switch (work->state) {
    case MENU_TEC_WIDGET_INIT:
        work->color = MENU_TEC_DRAW_KEY;
        x1_WindowDXSet(&work->window);
        work->window.x = -16;
        work->window.style = work->color;
        work->window.y = 480;
        work->window.width = 544;
        work->window.height = 54;
        work->window.close_callback_arg = &work->detail;
        work->window.close_callback = x1_MenuInfoWindow;
        work->detail.text = 0;
        work->window.state = 1;
        x1_frame_anchor_set(ZR_ANCHOR_SPAN);
        x1_WindowDXMain(&work->window);
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        work->window.state = 3;
        work->active = 1;
        work->showCharacterHelp = 0;
        work->showActionHelp = 0;
        memset(work->message, 0, sizeof(work->message));
        work->state = MENU_TEC_WIDGET_RUN;
    case MENU_TEC_WIDGET_RUN:
        targetY = 386;
        if (x1_StepDrawRun) {
            /* A draw run reads no button and keeps the help text of the last pass. */
        } else if (work->showCharacterHelp == 0) {
            if (x1_PadData.half_2a & PAD_CIRCLE)
                work->showCharacterHelp = 1;
        } else if (x1_PadData.mappedRepeat != 0) {
            work->showCharacterHelp = 0;
        }
        /* Pick the help line for the current menu state. */
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_CHARACTER:
            x1_eMessageCpyN(work->message, sizeof(work->message), characterHelp[0]);
            if (work->showCharacterHelp && x1_MenuWork.characterHelp != 0) {
                x1_eMessageCpyN(work->message, sizeof(work->message), x1_MenuCharNameGet(x1_MenuWork.characterNo));
                x1_eMessageCatN(work->message, sizeof(work->message), characterHelp[1]);
            }
            break;
        case MENU_TEC_STATE_MENU:
            x1_eMessageCpyN(work->message, sizeof(work->message), menuHelp[x1_MenuWork.listCursor]);
            break;
        case MENU_TEC_STATE_SET_SLOT:
            if (x1_MenuWork.mode < 2)
                x1_eMessageCpyN(work->message, sizeof(work->message), listHelp[0]);
            else
                x1_eMessageCpyN(work->message, sizeof(work->message), listHelp[1]);
            break;
        case MENU_TEC_STATE_SET_LIST:
            if (x1_MenuWork.selectedTechnique >= 0) {
                if (work->showActionHelp == 0) {
                    x1_eMessageCpyN(work->message, sizeof(work->message),
                                    x1_MenuTextGet(x1_MenuSortGet(0, x1_MenuWork.selectedTechnique))->auxiliary);
                    if (x1_MenuWork.mode < 2) {
                        if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_SPEED_CONFLICT) {
                            if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_TARGET_CONFLICT)
                                x1_eMessageCpyN(work->message, sizeof(work->message), equipmentHelp[1]);
                            else
                                x1_eMessageCpyN(work->message, sizeof(work->message), equipmentHelp[0]);
                            work->showActionHelp = 1;
                        } else if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_TARGET_CONFLICT) {
                            x1_eMessageCpyN(work->message, sizeof(work->message), equipmentHelp[2]);
                            work->showActionHelp = 1;
                        }
                    } else if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_TARGET_CONFLICT) {
                        x1_eMessageCpyN(work->message, sizeof(work->message), equipmentHelp[2]);
                        work->showActionHelp = 1;
                    }
                } else if (x1_PadData.mappedRepeat & 0xfffd) {
                    work->showActionHelp = 0;
                }
            }
            break;
        case MENU_TEC_STATE_UPGRADE_LIST:
            if (x1_MenuWork.selectedTechnique >= 0) {
                if (work->showActionHelp == 0) {
                    if (x1_PadData.half_2a & PAD_CIRCLE) {
                        if (x1_MenuTecCharTLevUpCheck() || x1_MenuTecCharSpeedUpCheck() || x1_MenuTecCharWaitUpCheck()) {
                            x1_eMessageCpyN(work->message, sizeof(work->message),
                                            x1_MenuTextGet(x1_MenuSortGet(0, x1_MenuWork.selectedTechnique))->auxiliary);
                        } else {
                            if (x1_MenuTecTLevLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) ||
                                x1_MenuTecSpeedLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) ||
                                x1_MenuTecWaitLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point)) {
                                x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[4]);
                                work->showActionHelp = 1;
                            } else {
                                x1_eMessageCpyN(work->message, sizeof(work->message),
                                                x1_MenuTextGet(x1_MenuSortGet(0, x1_MenuWork.selectedTechnique))->name);
                                x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[5]);
                                work->showActionHelp = 1;
                            }
                        }
                    } else {
                        x1_eMessageCpyN(work->message, sizeof(work->message),
                                        x1_MenuTextGet(x1_MenuSortGet(0, x1_MenuWork.selectedTechnique))->auxiliary);
                    }
                } else if (x1_PadData.mappedRepeat & 0xfffd) {
                    work->showActionHelp = 0;
                }
            }
            break;
        case MENU_TEC_STATE_UPGRADE_ROW:
            switch (x1_MenuWork.rowCursor) {
            case 0:
                if (x1_MenuTecTLevLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point)) {
                    if (x1_MenuTecCharTLevUpCheck()) {
                        x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[0]);
                        x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[1]);
                    } else {
                        x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[4]);
                    }
                } else {
                    x1_eMessageCpyN(work->message, sizeof(work->message), upgradeHelp[0]);
                    x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[5]);
                }
                break;
            case 1:
                if (x1_MenuTecSpeedLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point)) {
                    if (x1_MenuTecCharSpeedUpCheck()) {
                        x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[0]);
                        x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[2]);
                    } else {
                        x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[4]);
                    }
                } else {
                    x1_eMessageCpyN(work->message, sizeof(work->message), upgradeHelp[1]);
                    x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[5]);
                }
                break;
            case 2:
                if (x1_MenuTecWaitLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point)) {
                    if (x1_MenuTecCharWaitUpCheck()) {
                        x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[0]);
                        x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[3]);
                    } else {
                        x1_eMessageCpyN(work->message, sizeof(work->message), limitHelp[4]);
                    }
                } else {
                    x1_eMessageCpyN(work->message, sizeof(work->message), upgradeHelp[2]);
                    x1_eMessageCatN(work->message, sizeof(work->message), limitHelp[5]);
                }
                break;
            }
            break;
        /* Confirm and done: show the level or wait value, one step ahead in the confirm state. */
        case MENU_TEC_STATE_UPGRADE_CONFIRM:
        case MENU_TEC_STATE_UPGRADE_DONE:
            if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_STATE_ENTERED) {
                int improved;
                long long level;
                int selected = 1;
                improved = x1_MenuWork.menu_state[3] == MENU_TEC_STATE_UPGRADE_CONFIRM ? selected : 0;
                x1_eMessageCpyN(work->message, sizeof(work->message), upgradeHelp[x1_MenuWork.rowCursor]);
                x1_eMessageCatN(work->message, sizeof(work->message), pointHelp[1]);
                switch (x1_MenuWork.rowCursor) {
                case 0:
                    level = (long long)improved + x1_MenuTecSaveDataGet(x1_MenuWork.characterNo)->level[x1_MenuWork.point];
                    x1_eMessageCatN(work->message, sizeof(work->message), x1_MenuNumberTextGet(level, -1, 0));
                    break;
                case 1: x1_eMessageCatN(work->message, sizeof(work->message), pointHelp[2]); break;
                case 2:
                    wait = x1_MenuTecSaveDataGet(x1_MenuWork.characterNo)->wait[x1_MenuWork.point];
                    x1_eMessageCatN(work->message, sizeof(work->message), waitHelp[10]);
                    x1_eMessageCatN(work->message, sizeof(work->message), waitHelp[wait - improved]);
                    break;
                }
                if (x1_MenuWork.menu_state[3] == MENU_TEC_STATE_UPGRADE_CONFIRM)
                    x1_eMessageCatN(work->message, sizeof(work->message), x1_infoPeriodText);
                else
                    x1_eMessageCatN(work->message, sizeof(work->message), x1_infoSentenceEndText);
            }
            break;
        default: targetY = 512; break;
        }
        work->detail.text = work->message;
        x1_MoveSlide(&work->window.y, &targetY, 3.0f);
        /* The help bar crosses the picture: its ends go to the picture's edges. */
        x1_frame_anchor_set(ZR_ANCHOR_SPAN);
        x1_WindowDXMain(&work->window);
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        break;
    }
}

/* Builds the two selection windows on first call, then slides them in and out for the menu state. */
void x1_MenuTecMenuMain(void) {
    MenuTecMenuWork *work = x1_MenuTecMenu;
    short target[2];
    int i;

    if (x1_StepDrawRun && work->state != MENU_TEC_WIDGET_RUN)
        return;
    switch (work->state) {
    case MENU_TEC_WIDGET_INIT: {
        work->color = MENU_TEC_DRAW_KEY;
        x1_WindowDXSet(&work->window[0]);
        work->window[0].x = MENU_TEC_X_HIDDEN_RIGHT;
        work->window[0].y = 192;
        work->window[0].style = work->color;
        work->window[0].width = 193;
        work->window[0].height = 78;
        work->window[0].tag_id = x1_text(X1_TEXT_MAIN_MENU_TEC_MENU);
        work->window[0].close_callback = x1_MenuSelectWindow;
        work->window[0].close_callback_arg = &work->list[0];
        work->list[0].x1_cursor = 0;
        work->list[0].rows = 0;
        work->list[0].text = msg00_1_0036DC78[0];
        work->window[0].state = 1;
        x1_WindowDXMain(&work->window[0]);
        work->window[0].state = 3;
        x1_WindowDXSet(&work->window[1]);
        work->window[1].x = MENU_TEC_X_HIDDEN_RIGHT;
        work->window[1].y = 240;
        work->window[1].style = work->color;
        work->window[1].width = 169;
        work->window[1].height = 102;
        work->window[1].tag_id = x1_text(X1_TEXT_MAIN_MENU_TEC_SELECT);
        work->window[1].close_callback = x1_MenuSelectWindow;
        work->window[1].close_callback_arg = &work->list[1];
        work->list[1].x1_cursor = 0;
        work->list[1].rows = 1;
        work->list[1].text = msg01_2_0036DC80[0];
        work->list[1].heading = msg01_2_0036DC80[1];
        work->window[1].state = 1;
        x1_WindowDXMain(&work->window[1]);
        work->window[1].state = 3;
        work->state = MENU_TEC_WIDGET_RUN;
    }
        /* fallthrough */
    case MENU_TEC_WIDGET_RUN:
        target[0] = target[1] = MENU_TEC_X_HIDDEN_RIGHT;
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_MENU:
            if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_STATE_ENTERED) {
                work->window[0].x = MENU_TEC_X_HIDDEN_RIGHT;
                work->list[0].x1_cursor = 0;
            }
            target[0] = MENU_TEC_X_SHOWN;
            work->list[0].x1_cursor = x1_MenuWork.listCursor;
            break;
        case MENU_TEC_STATE_UPGRADE_CONFIRM:
            if (x1_MenuWork.resetFlags & MENU_TEC_FLAG_STATE_ENTERED) {
                work->window[1].x = MENU_TEC_X_HIDDEN_RIGHT;
                work->list[1].x1_cursor = 0;
            }
            target[1] = MENU_TEC_X_SHOWN;
            work->list[1].x1_cursor = x1_MenuWork.selectCursor;
            break;
        }
        for (i = 0; i < 2; i++) {
            x1_MoveSlide(&work->window[i].x, &target[i], 3.0f);
            x1_WindowDXMain(&work->window[i]);
        }
        break;
    }
}

/*
 * Runs the points ribbon: builds it on first call, shows the running
 * character's points, and slides it in for the menu states.
 */
void x1_MenuTecExMain(void) {
    MenuTecExWork *work = x1_MenuTecEx;
    int i;

    if (x1_StepDrawRun && work->state != MENU_TEC_WIDGET_RUN)
        return;
    switch (work->state) {
    case MENU_TEC_WIDGET_INIT: {
        const char **labelWords = msg00_3_0036DC88;
        unsigned char digitCount = 4;

        work->drawOrder = MENU_TEC_DRAW_KEY;
        for (i = 0; i < 1; i++) {
            short *position = &work->row[i].ribbon.x;
            short *dimensions = &work->row[i].ribbon.width;

            x1_eRibbonSet(&work->row[i].ribbon, 3);
            position[0] = MENU_TEC_X_HIDDEN_LEFT(-256);
            position[1] = 48;
            work->row[i].ribbon.work = work->drawOrder;
            dimensions[0] = 256;
            dimensions[1] = 24;
            x1_eTagFontSet(&work->row[i].label, labelWords[i]);
            work->row[i].label.work = work->drawOrder + 2;
            x1_eNumberSet(&work->row[i].number, 0);
            work->row[i].number.work = work->drawOrder + 2;
            work->row[i].number.x1_digits = digitCount;
            work->row[i].number.format = 0;
            work->row[i].number.value = 0;
        }
        work->state = MENU_TEC_WIDGET_RUN;
        break;
    }
    case MENU_TEC_WIDGET_RUN: break;
    default: return;
    }

    {
        short target[1];

        target[0] = MENU_TEC_X_HIDDEN_LEFT(-256);
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_MENU:
        case MENU_TEC_STATE_SET_SLOT:
        case MENU_TEC_STATE_SET_LIST:
        case MENU_TEC_STATE_UPGRADE_LIST:
        case MENU_TEC_STATE_UPGRADE_ROW:
        case MENU_TEC_STATE_UPGRADE_CONFIRM:
        case MENU_TEC_STATE_UPGRADE_DONE: {
            PlayerRecord *character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);

            work->row[0].number.value = character->tech_points;
            target[0] = 0;
            break;
        }
        }
        for (i = 0; i < 1; i++) {
            x1_MoveSlide(&work->row[i].ribbon.x, &target[i], 3.0f);
            x1_eRibbonMain(&work->row[i].ribbon);
            work->row[i].label.x = work->row[i].ribbon.x + work->row[i].ribbon.width - 68;
            work->row[i].label.y = work->row[i].ribbon.y + 4;
            x1_eTagFontMain(&work->row[i].label);
            work->row[i].number.x = work->row[i].ribbon.x + work->row[i].ribbon.width - 60;
            work->row[i].number.y = work->row[i].ribbon.y + 4;
            x1_eNumberMain(&work->row[i].number);
        }
    }
}

/*
 * Runs the L1 and R1 sprites: builds them on first call, slides them in for the
 * menu state, and offsets each one while its shoulder button is held.
 */
/* The slide of each sprite in the last pass: where it started, where it ended and where the pass
 * left the sprite with its offset (main/step_loop.h). */
static short tecL1R1Logical[2];
static short tecL1R1From[2];
static short tecL1R1To[2];

void x1_MenuTecL1R1Main(void) {
    MenuTecL1R1Work *self = x1_MenuTecL1R1;
    signed char *slideOffset;
    int i;

    if (x1_StepDrawRun && self->state != MENU_TEC_WIDGET_RUN)
        return;
    switch (self->state) {
    case MENU_TEC_WIDGET_INIT: {
        MenuTecL1R1SpriteIds spriteIds = {{0x112, 0x110}};

        self->spriteWork = MENU_TEC_DRAW_KEY_TOP;
        for (i = 0; i < 2; i++) {
            x1_eSpriteSet(&self->sprite[i], spriteIds.id[i]);
            self->sprite[i].work = self->spriteWork;
            self->sprite[i].y = 140;
        }
        self->sprite[0].x = MENU_TEC_X_HIDDEN_LEFT(-45);
        self->sprite[1].x = MENU_TEC_X_HIDDEN_RIGHT;
        slideOffset = self->slideOffset;
        self->slideOffset[1] = 0;
        self->slideOffset[0] = 0;
        for (i = 0; i < 2; i++) {
            tecL1R1Logical[i] = self->sprite[i].x;
            tecL1R1From[i] = self->sprite[i].x;
            tecL1R1To[i] = self->sprite[i].x;
        }
        i = 2;
        self->state = i;
        break;
    }
    case MENU_TEC_WIDGET_RUN: slideOffset = self->slideOffset; break;
    default: return;
    }

    {
        short target[2];

        target[0] = MENU_TEC_X_HIDDEN_LEFT(-45);
        target[1] = MENU_TEC_X_HIDDEN_RIGHT;
        if (x1_MenuWork.menu_state[3] == MENU_TEC_STATE_MENU) {
            target[0] = 8;
            target[1] = 475;
            if (x1_StepDrawRun) {
                /* A draw run reads no button. */
            } else if (x1_PadData.half_2a & PAD_L1) {
                self->slideOffset[0] = -6;
            } else if (x1_PadData.half_2a & PAD_R1) {
                self->slideOffset[1] = 6;
            }
        }

        {
            MenuTecL1R1SlideStep step = {{1, -1}};

            for (i = 0; i < 2 && !x1_StepDrawRun; i++) {
                if (self->slideOffset[i] != 0) {
                    self->slideOffset[i] = self->slideOffset[i] + step.side[i];
                }
            }
        }

        /*
         * The offset stays in the sprite's own position from one pass to the next, so the slide is
         * kept apart from it: the pass slides from the position it left (tecL1R1Logical), keeps the
         * step it made, and the sprite is drawn at the part of that step that the picture has
         * reached, with the offset. A draw run draws the same step again.
         */
        for (i = 0; i < 2; i++) {
            short shown;

            if (x1_StepDrawRun) {
                shown = (short)x1_StepBetween(tecL1R1From[i], tecL1R1To[i], x1_StepDrawReached);
                self->sprite[i].x = shown + slideOffset[i];
            } else {
                self->sprite[i].x = tecL1R1Logical[i];
                tecL1R1From[i] = self->sprite[i].x;
                x1_MoveSlide(&self->sprite[i].x, &target[i], 3.0f);
                shown = self->sprite[i].x;
                tecL1R1To[i] = x1_StepShownLogical(&self->sprite[i].x);
                tecL1R1Logical[i] = tecL1R1To[i] + slideOffset[i];
                self->sprite[i].x = shown + slideOffset[i];
            }
            x1_eSpriteMain(&self->sprite[i]);
        }
    }
}

/*
 * Runs the status windows, one per roster member: builds them on first call,
 * lays them out for the current menu state and moves the cursor to the
 * selected member.
 */
/* The position that a slide of this pass moves a field to, which the field shows only where the
 * picture has reached. The field keeps its value shown. */
static short tecLogical(short *field) {
    short shown = *field;
    short logical = x1_StepShownLogical(field);

    *field = shown;
    return logical;
}

void x1_MenuTecStatusMain(void) {
    MenuTecStatusWork *work = x1_MenuTecStatus;
    short targetX[8];
    short targetY[8];
    short targetWidth[8];
    short targetHeight[8];
    short targetDetail[8];
    int i;

    if (x1_StepDrawRun && work->header.state != MENU_TEC_WIDGET_RUN)
        return;
    switch (work->header.state) {
    case MENU_TEC_WIDGET_INIT:
        work->header.color = MENU_TEC_DRAW_KEY_STATUS;
        for (i = 0; i < x1_MenuWork.rosterCount; i++) {
            short characterNo = MenuTecParty[i];

            x1_WindowDXSet(&work->window[i]);
            work->window[i].x = MENU_TEC_STATUS_HIDDEN_X(i);
            work->window[i].style = work->header.color;
            work->window[i].y = i / 2 * 104 + 64;
            work->window[i].width = 240;
            work->window[i].height = 82;
            work->window[i].ribbon_initialized = 1;
            if (x1_PartyAttackerCheck(characterNo))
                work->window[i].tag_id = x1_MenuTagTextGet(MENU_TAG_COMBATANT);
            else
                work->window[i].tag_id = x1_MenuTagTextGet(MENU_TAG_RESERVE);
            work->window[i].close_callback = x1_MenuStatusDisp;
            work->window[i].close_callback_arg = &work->detail[i];
            work->detail[i].offsetX = 0;
            work->detail[i].chrNo = characterNo;
            work->detail[i].enabled = 0;
            work->detail[i].offsetY = 0;
            work->window[i].state = 1;
            x1_WindowDXMain(&work->window[i]);
            work->window[i].state = 3;
        }
        for (i = 0; i < 1; i++) {
            x1_eCursolSet(&work->x1_cursor[i], 0);
            work->x1_cursor[i].state = 0;
            work->x1_cursor[i].work = MENU_TEC_DRAW_KEY_TOP;
        }
        work->header.mode = 0;
        work->header.compact = 0;
        work->header.transition = 0;
        work->header.verticalFirst = 0;
        work->header.previousCursor = x1_MenuWork.rosterCursor;
        work->header.state = MENU_TEC_WIDGET_RUN;
        /* fallthrough */
    case MENU_TEC_WIDGET_RUN:
        /* Start from the default grid, then adjust the targets for the menu state. */
        for (i = 0; i < x1_MenuWork.rosterCount; i++) {
            targetX[i] = MENU_TEC_STATUS_HIDDEN_X(i);
            targetY[i] = i / 2 * 104 + 64;
            targetWidth[i] = 240;
            targetHeight[i] = 82;
            targetDetail[i] = 0;
        }
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_CHARACTER:
            if (x1_MenuWork.resetFlags & 1) {
                work->header.mode = 1;
                work->x1_cursor[0].state = 0x20;
                work->header.verticalFirst = 1;
                if (work->header.compact & 1) {
                    if (i != x1_MenuWork.rosterCursor) {
                        work->window[i].y = 24;
                        work->window[i].x = MENU_TEC_STATUS_HIDDEN_X(i);
                    }
                    work->header.compact &= ~1;
                }
            }
            for (i = 0; i < x1_MenuWork.rosterCount; i++)
                targetX[i] = (i & 1) * 240 + 16;
            break;
        case MENU_TEC_STATE_MENU:
        case MENU_TEC_STATE_SET_SLOT:
        case MENU_TEC_STATE_SET_LIST:
        case MENU_TEC_STATE_UPGRADE_LIST:
        case MENU_TEC_STATE_UPGRADE_ROW:
        case MENU_TEC_STATE_UPGRADE_CONFIRM:
        case MENU_TEC_STATE_UPGRADE_DONE:
            if (x1_MenuWork.resetFlags & 1) {
                if (x1_MenuWork.menu_state[3] == MENU_TEC_STATE_MENU) {
                    work->x1_cursor[0].state = 0;
                    work->header.previousCursor = x1_MenuWork.rosterCursor;
                }
            }
            if (work->header.previousCursor != x1_MenuWork.rosterCursor) {
                work->window[x1_MenuWork.rosterCursor].x = 264;
                work->window[x1_MenuWork.rosterCursor].y = 32;
                work->header.previousCursor = x1_MenuWork.rosterCursor;
            }
            if (work->header.compact & 1) {
                for (i = 0; i < x1_MenuWork.rosterCount; i++) {
                    if (i == x1_MenuWork.rosterCursor) {
                        targetX[i] = 264;
                        targetY[i] = 32;
                    } else {
                        targetX[i] = MENU_TEC_STATUS_HIDDEN_X(i);
                        work->window[i].x = MENU_TEC_STATUS_HIDDEN_X(i);
                    }
                }
            } else {
                for (i = 0; i < x1_MenuWork.rosterCount; i++) {
                    if (i == x1_MenuWork.rosterCursor) {
                        targetX[i] = 264;
                        targetY[i] = 32;
                    }
                }
                if (targetY[x1_MenuWork.rosterCursor] == work->window[x1_MenuWork.rosterCursor].y)
                    work->header.compact |= 1;
            }
            work->header.mode = 0;
            work->header.verticalFirst = 0;
            break;
        }
        /* Slide each window toward its target, horizontally or vertically first. */
        for (i = 0; i < x1_MenuWork.rosterCount; i++) {
            if (x1_StepDrawRun) {
                /* A draw run shows again what the last pass moved. */
                x1_StepShownAgain(&work->window[i].width);
                x1_StepShownAgain(&work->window[i].height);
                x1_StepShownAgain(&work->detail[i].offsetX);
                x1_StepShownAgain(&work->window[i].x);
                x1_StepShownAgain(&work->window[i].y);
            } else if (!work->header.verticalFirst) {
                x1_MoveSlide(&work->window[i].width, &targetWidth[i], 3.0f);
                x1_MoveSlide(&work->window[i].height, &targetHeight[i], 3.0f);
                x1_MoveSlide(&work->detail[i].offsetX, &targetDetail[i], 3.0f);
                x1_MoveSlide(&work->window[i].x, &targetX[i], 3.0f);
                if (tecLogical(&work->window[i].x) == targetX[i])
                    x1_MoveSlide(&work->window[i].y, &targetY[i], 3.0f);
            } else {
                x1_MoveSlide(&work->window[i].y, &targetY[i], 3.0f);
                if (tecLogical(&work->window[i].y) == targetY[i]) {
                    x1_MoveSlide(&work->window[i].width, &targetWidth[i], 3.0f);
                    x1_MoveSlide(&work->detail[i].offsetX, &targetDetail[i], 3.0f);
                    x1_MoveSlide(&work->window[i].x, &targetX[i], 3.0f);
                }
            }
            if (i == x1_MenuWork.rosterCursor)
                work->window[i].style = 0x7f00;
            else
                work->window[i].style = 0x7e00;
            x1_WindowDXMain(&work->window[i]);
        }
        work->x1_cursor[0].x = work->window[x1_MenuWork.rosterCursor].x + 3;
        work->x1_cursor[0].y =
            work->window[x1_MenuWork.rosterCursor].y + work->window[x1_MenuWork.rosterCursor].height / 2 - 4;
        work->x1_cursor[0].work = MENU_TEC_DRAW_KEY_TOP;
        x1_eCursolMain(&work->x1_cursor[0]);
        break;
    }
}

/*
 * Runs the side list window: slides it in for the slot and upgrade states, and
 * rebuilds its items the first time each state opens.
 */
void x1_MenuTecListMain(void) {
    short target[1];
    MenuTecListWork *work = x1_MenuTecList;
    unsigned char state = work->state;

    if (x1_StepDrawRun && state != MENU_TEC_WIDGET_RUN)
        return;
    switch (state) {
    case MENU_TEC_WIDGET_INIT:
        work->color = MENU_TEC_DRAW_KEY_LIST;
        work->window.style = work->color;
        work->window.x = MENU_TEC_X_HIDDEN_RIGHT;
        work->window.y = 144;
        work->window.draw_flags = 7;
        work->window.rows = 8;
        work->window.height = 198;
        work->window.title = 0;
        work->window.columns = 1;
        work->window.items = 0;
        x1_WindowSPSet(&work->window);
        work->state = MENU_TEC_WIDGET_RUN;
        work->valid = 1;
        /* fallthrough */
    case MENU_TEC_WIDGET_RUN: {
        if (!work->side)
            target[0] = MENU_TEC_X_HIDDEN_RIGHT;
        else
            target[0] = MENU_TEC_X_HIDDEN_LEFT(-224);
        /* A draw run changes no state: the list is drawn as the last pass left it. */
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_SET_SLOT:
            if (x1_MenuWork.resetFlags & 1) {
                if (!work->valid) {
                    MenuTecListWork *const *list = &work;
                    WindowSPCursor *window = &(*list)->window;

                    work->window.width = 216;
                    work->window.height = 126;
                    work->window.rows = 5;
                    work->window.draw_flags = 7;
                    work->window.x = MENU_TEC_X_HIDDEN_RIGHT;
                    work->window.title = x1_text(X1_TEXT_MAIN_TECH_LIST_TITLE_TEXT);
                    work->window.columns = 1;
                    work->window.items = x1_MenuListGet(0);
                    x1_WindowSPItemChange(window);
                    x1_WindowSPSetSelect(window, x1_MenuKeepSelect);
                    work->window.mode = 1;
                    window->state = 17;
                    x1_WindowSPMain(window);
                    work->valid = 1;
                }
                work->side = 0;
                work->window.draw_flags &= ~1;
            }
            target[0] = MENU_TEC_X_SHOWN;
            break;
        case MENU_TEC_STATE_SET_LIST:
            if (x1_MenuWork.resetFlags & 1)
                work->window.draw_flags |= 1;
            target[0] = MENU_TEC_X_SHOWN;
            break;
        case MENU_TEC_STATE_UPGRADE_LIST:
            if (x1_MenuWork.resetFlags & 1) {
                if (!work->valid) {
                    MenuTecListWork *const *list = &work;
                    WindowSPCursor *window = &(*list)->window;

                    work->window.width = 200;
                    work->window.height = 198;
                    work->window.rows = 8;
                    work->window.x = MENU_TEC_X_HIDDEN_LEFT(-224);
                    work->window.draw_flags = 3;
                    work->window.title = x1_text(X1_TEXT_MAIN_LIST_TITLE_TEXT);
                    work->window.columns = 1;
                    work->window.items = x1_MenuListGet(0);
                    x1_WindowSPItemChange(window);
                    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[5]);
                    work->window.mode = 1;
                    window->state = 17;
                    x1_WindowSPMain(window);
                    work->valid = 1;
                }
                work->side = 1;
            }
            /* fallthrough */
        case MENU_TEC_STATE_UPGRADE_ROW:
        case MENU_TEC_STATE_UPGRADE_CONFIRM:
        case MENU_TEC_STATE_UPGRADE_DONE: target[0] = 32; break;
        default:
            if (!x1_StepDrawRun)
                work->valid = 0;
            break;
        }
        x1_MoveSlide(&work->window.x, target, 3.0f);
        x1_WindowSPMain(&work->window);
        break;
    }
    default: break;
    }
}

/* Fills each row's equipment and technique names for the running character. */
static void subMenuTecListChange(MenuTecList2Work *work) {
    int i;
    int j;
    UnitOrgRecord *equipment = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.characterNo);

    if (x1_MenuWork.characterNo == MENU_CHAR_JR) {
        for (i = 0; i < 2; i++) {
            for (j = 0; j < i * 2 + 2; j++) {
                work->row[i].equipmentName[j].text = msg01_5[1];
            }
        }
    } else {
        MenuTecList2MessageIds messageIds = x1_list2MessageIdTable;

        for (i = 0; i < 2; i++) {
            for (j = 0; j < i * 2 + 2; j++) {
                work->row[i].equipmentName[j].text = msg01_5[messageIds.id[j + i * 2]];
            }
        }
    }
    for (i = 0; i < 2; i++) {
        for (j = 0; j < i * 2 + 2; j++) {
            short techniqueId = equipment->techniqueId[j + i * 2];

            if (techniqueId) {
                work->row[i].techniqueName[j].text =
                    x1_MenuTextGet(MENU_ENTRY_ABILITY_BASE + (unsigned short)techniqueId)->name;
            } else {
                work->row[i].techniqueName[j].text = 0;
            }
        }
    }
}

/*
 * Runs the two technique detail rows: builds them on first call and refreshes
 * their names for the current character.
 */
void x1_MenuTecListMain2(void) {
    int i;
    int j;
    MenuTecList2Work *work = x1_MenuTecList2;

    MenuTecList2SpriteIds spriteIds;
    short targetX[8];
    short targetY[8];
    short targetDetail;

    if (x1_StepDrawRun && work->state != MENU_TEC_WIDGET_RUN)
        return;
    switch (work->state) {
    case MENU_TEC_WIDGET_INIT:
        work->color = MENU_TEC_DRAW_KEY_LIST;
        for (i = 0; i < 2; i++) {
            int positionY;
            int rowHeight;

            x1_WindowDXSet(&work->row[i].window);
            positionY = i * 68 + 192;
            rowHeight = i * 48 + 54;
            work->row[i].window.x = MENU_TEC_X_HIDDEN_LEFT(-272);
            work->row[i].window.y = positionY;
            work->row[i].window.style = work->color;
            work->row[i].window.width = 285;
            work->row[i].window.height = rowHeight;
            if (i == 0)
                work->row[i].window.tag_id = x1_text(X1_TEXT_MAIN_SET_LIST_HI_TITLE_TEXT);
            else
                work->row[i].window.tag_id = x1_text(X1_TEXT_MAIN_SET_LIST_LW_TITLE_TEXT);
            work->row[i].window.state = 1;
            x1_WindowDXMain(&work->row[i].window);
            work->row[i].window.state = 3;
            for (j = 0; j < 4; j++) {
                x1_eMessageSet(&work->row[i].techniqueName[j], 0);
                work->row[i].techniqueName[j].mode = 0x20;
                work->row[i].techniqueName[j].draw_parameter = work->color + 2;
                x1_eMessageSet(&work->row[i].equipmentName[j], 0);
                work->row[i].equipmentName[j].mode = 0x20;
                work->row[i].equipmentName[j].draw_parameter = work->color + 2;
            }
            {
                spriteIds = x1_list2SpriteIdTable;

                for (j = 0; j < i * 6 + 2; j++) {
                    x1_eSpriteSet(&work->row[i].icon[j], spriteIds.id[j + i * 2]);
                    work->row[i].icon[j].work = work->color + 2;
                }
            }
            for (j = 0; j < 4; j++) {
                x1_eSpriteSet(&work->row[i].marker[j], 0x60b);
                work->row[i].marker[j].work = work->color + 1;
            }
        }
        x1_WindowDXSet(&work->detailWindow);
        {
            MenuTecList2Work *detailWork = work;

            detailWork->detailWindow.x = MENU_TEC_X_HIDDEN_LEFT(-272);
            detailWork->detailWindow.y = 314;
            detailWork->detailWindow.style = detailWork->color;
            detailWork->detailWindow.width = 285;
            detailWork->detailWindow.height = 54;
            detailWork->detailWindow.state = 1;
        }
        x1_WindowDXMain(&work->detailWindow);
        work->detailWindow.state = 3;
        for (i = 0; i < 2; i++) {
            x1_eMessageSet(&work->detailLabel[i], 0);
            work->detailLabel[i].mode = 0x20;
            work->detailLabel[i].draw_parameter = work->color + 2;
        }
        for (i = 0; i < 2; i++) {
            x1_eNumberSet(&work->detailNumber[i], 0);
            work->detailNumber[i].work = work->color + 2;
            work->detailNumber[i].format = 0;
            work->detailNumber[i].x1_digits = 5;
            work->detailNumber[i].value = 0;
        }
        x1_eCursolSet(&work->x1_cursor, 0);
        work->x1_cursor.state = 0;
        {
            MenuTecList2Work *cursorWork = work;

            cursorWork->mode = 0;
            cursorWork->x1_cursor.work = cursorWork->color + 2;
        }
        work->state = MENU_TEC_WIDGET_RUN;
        /* fallthrough */
    case MENU_TEC_WIDGET_RUN:
        for (i = 0; i < 2; i++) {
            targetX[i] = MENU_TEC_X_HIDDEN_LEFT(-304);
            targetY[i] = i * 68 + 192;
        }
        targetDetail = MENU_TEC_X_HIDDEN_LEFT(-304);
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_MENU:
            targetX[1] = 0;
            targetX[0] = 0;
            work->x1_cursor.state = 0;
            subMenuTecListChange(work);
            break;
        case MENU_TEC_STATE_SET_SLOT:
            if (x1_MenuWork.resetFlags & 1)
                x1_eCursolModeChange(&work->x1_cursor, 0x20);
            /* fallthrough */
        case MENU_TEC_STATE_SET_LIST: {
            PlayerRecord *character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);

            if (x1_MenuWork.point >= 0) {
                work->detailNumber[0].value = character->special[x1_MenuWork.point].useCount;
                work->detailNumber[1].value = character->special[x1_MenuWork.point].targetCount;
            } else {
                work->detailNumber[0].value = -1;
                work->detailNumber[1].value = -1;
            }
            targetY[0] = 144;
            targetY[1] = 212;
            targetX[1] = 0;
            targetX[0] = 0;
            targetDetail = 0;
            subMenuTecListChange(work);
            break;
        }
        default:
            if (!x1_StepDrawRun)
                work->x1_cursor.state = 0;
            break;
        }
        /* Slide the rows, then place their markers, names and icons inside them. */
        for (i = 0; i < 2; i++) {
            x1_MoveSlide(&work->row[i].window.x, &targetX[i], 3.0f);
            x1_MoveSlide(&work->row[i].window.y, &targetY[i], 3.0f);
            x1_WindowDXMain(&work->row[i].window);
            if (i == 0) {
                for (j = 0; j < 2; j++) {
                    work->row[i].marker[j].x = work->row[i].window.x + 115;
                    work->row[i].marker[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eSpriteMain(&work->row[i].marker[j]);
                    work->row[i].equipmentName[j].x = work->row[i].window.x + 67;
                    work->row[i].equipmentName[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eMessageMain(&work->row[i].equipmentName[j]);
                    work->row[i].techniqueName[j].x = work->row[i].window.x + 123;
                    work->row[i].techniqueName[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eMessageMain(&work->row[i].techniqueName[j]);
                    work->row[i].icon[j].x = work->row[i].window.x + 19;
                    work->row[i].icon[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eSpriteMain(&work->row[i].icon[j]);
                }
            } else {
                for (j = 0; j < 4; j++) {
                    work->row[i].marker[j].x = work->row[i].window.x + 115;
                    work->row[i].marker[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eSpriteMain(&work->row[i].marker[j]);
                    work->row[i].equipmentName[j].x = work->row[i].window.x + 67;
                    work->row[i].equipmentName[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eMessageMain(&work->row[i].equipmentName[j]);
                    work->row[i].techniqueName[j].x = work->row[i].window.x + 123;
                    work->row[i].techniqueName[j].y = work->row[i].window.y + j * 24 + 3;
                    x1_eMessageMain(&work->row[i].techniqueName[j]);
                }
                for (j = 0; j < 8; j++) {
                    work->row[i].icon[j].x = work->row[i].window.x + (j & 1) * 24 + 19;
                    work->row[i].icon[j].y = work->row[i].window.y + j / 2 * 24 + 3;
                    x1_eSpriteMain(&work->row[i].icon[j]);
                }
            }
        }
        /* Place the detail labels and numbers inside the detail window. */
        x1_MoveSlide(&work->detailWindow.x, &targetDetail, 3.0f);
        x1_WindowDXMain(&work->detailWindow);
        work->detailLabel[0].text = msg00_4_0036DC90[0];
        work->detailLabel[0].x = work->detailWindow.x + 80;
        if (x1_MenuWork.tecBit == MENU_TEC_BIT_SPIRIT_ABSORB) {
            work->detailLabel[1].x = work->detailWindow.x + 23;
            work->detailLabel[1].text = msg00_4_0036DC90[2];
        } else {
            work->detailLabel[1].x = work->detailWindow.x + 36;
            work->detailLabel[1].text = msg00_4_0036DC90[1];
        }
        for (j = 0; j < 2; j++) {
            work->detailLabel[j].y = work->detailWindow.y + j * 24 + 3;
            x1_eMessageMain(&work->detailLabel[j]);
        }
        for (j = 0; j < 2; j++) {
            work->detailNumber[j].x = work->detailWindow.x + 215;
            work->detailNumber[j].y = work->detailWindow.y + j * 24 + 7;
            x1_eNumberMain(&work->detailNumber[j]);
        }
        work->x1_cursor.x = work->row[0].window.x + 3;
        if (x1_MenuWork.mode < 2)
            work->x1_cursor.y = work->row[0].window.y + x1_MenuWork.mode * 24 + 7;
        else
            work->x1_cursor.y = work->row[1].window.y + x1_MenuWork.mode * 24 - 41;
        x1_eCursolMain(&work->x1_cursor);
        break;
    }
}

/*
 * A byte of a field of the character's technique record, at index point. The original indexes
 * the field with MenuWork.point unchecked, and point is -1 when no technique is under the
 * cursor (BitToTecNo of an empty list entry), so it reads the byte in front of the field: in
 * front of level the last byte of the previous record, or in front of the first record the
 * last byte of the third attack slot, and in front of wait the last speed byte. The party
 * state keeps the original's layout, so that same byte is read from it here.
 */
static int tecSaveByteGet(int chrNo, size_t field, int point) {
    if (point < 0) {
        static int reported;
        const unsigned char *party = (const unsigned char *)x1_PartyDataGet();
        long offset = (long)offsetof(PartyDataPrefix, tech_records) +
                      (long)((chrNo & 0xFFFF) - 1) * (long)sizeof(TecInitEntry) + (long)field + point;
        if (!reported) {
            reported = 1;
            X1_ORIGINAL_DEFECT(A2, "subListChange: no technique under the cursor reads the byte in front of the field");
        }
        return offset >= 0 && offset < (long)sizeof(PartyDataPrefix) ? party[offset] : 0;
    }
    return ((const unsigned char *)x1_MenuTecSaveDataGet(chrNo))[field + (size_t)point];
}

/* Fills the three rows from the technique under the cursor. */
static void subListChange(MenuTecSetWinWork *work) {
    int i;

    work->row[0].number[0].value =
        tecSaveByteGet(x1_MenuWork.characterNo, offsetof(TecInitEntry, level), x1_MenuWork.point);
    work->row[1].number[0].format = 10;
    if (x1_MenuTecSpeedLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        work->row[1].number[0].text = msg02_9[0];
    } else {
        work->row[1].number[0].text = msg02_9[1];
    }
    work->row[2].number[0].format = 10;
    work->row[2].number[0].text =
        msg03_10[tecSaveByteGet(x1_MenuWork.characterNo, offsetof(TecInitEntry, wait), x1_MenuWork.point)];
    if (x1_MenuTecTLevLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        work->row[0].number[1].format = 0;
        work->row[0].number[1].value = x1_MenuTecNextTLevPointGet(x1_MenuWork.characterNo, x1_MenuWork.point);
    } else {
        work->row[0].number[1].format = 9;
    }
    if (x1_MenuTecSpeedLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        work->row[1].number[1].format = 0;
        work->row[1].number[1].value = x1_MenuTecNextSpeedPointGet(x1_MenuWork.characterNo, x1_MenuWork.point);
    } else {
        work->row[1].number[1].format = 9;
    }
    if (x1_MenuTecWaitLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0) {
        work->row[2].number[1].format = 0;
        work->row[2].number[1].value = x1_MenuTecNextWaitPointGet(x1_MenuWork.characterNo, x1_MenuWork.point);
    } else {
        work->row[2].number[1].format = 9;
    }
    if (x1_MenuTecTLevLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0 && x1_MenuTecCharTLevUpCheck() != 0) {
        work->row[0].label[1].render.text = msg01_8_0036DCB8[0];
    } else {
        work->row[0].label[1].render.text = 0;
    }
    if (x1_MenuTecSpeedLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0 && x1_MenuTecCharSpeedUpCheck() != 0) {
        work->row[1].label[1].render.text = msg01_8_0036DCB8[0];
    } else {
        work->row[1].label[1].render.text = 0;
    }
    if (x1_MenuTecWaitLimitCheck(x1_MenuWork.characterNo, x1_MenuWork.point) != 0 && x1_MenuTecCharWaitUpCheck() != 0) {
        work->row[2].label[1].render.text = msg01_8_0036DCB8[0];
    } else {
        work->row[2].label[1].render.text = 0;
    }
    for (i = 0; i < 3; i++) {
        work->row[i].label[1].color[0] = 96;
        work->row[i].label[1].color[2] = 96;
        work->row[i].label[1].color[1] = 0x80;
    }
}

/*
 * Runs the upgrade window for the selected technique: builds it on first call,
 * fills its level, speed and wait rows, and slides it in for the list states.
 */
void x1_MenuTecSetWinMain(void) {
    MenuTecSetWinWork *work = x1_MenuTecSetWin;
    int i;
    short slide;
    int j;

    if (x1_StepDrawRun && work->state != MENU_TEC_WIDGET_RUN)
        return;
    switch (work->state) {
    case MENU_TEC_WIDGET_INIT:
        work->color = MENU_TEC_DRAW_KEY_LIST;
        x1_WindowDXSet(&work->window);
        work->window.x = MENU_TEC_X_HIDDEN_RIGHT;
        work->window.y = 144;
        work->window.style = work->color;
        work->window.width = 240;
        work->window.height = 64;
        /* Text: Set\x03,Lv{x 530}T.Pts */
        work->window.tag_id = x1_text(X1_TEXT_MAIN_MENU_TEC_SET_LV_T_PTS);
        work->window.state = 1;
        x1_WindowDXMain(&work->window);
        work->window.state = 3;
        for (i = 0; i < 3; i++) {
            x1_eTagFontSet(&work->row[i].label[0], msg00_7[i]);
            x1_eTagFontSet(&work->row[i].label[1], 0);
            x1_eNumberSet(&work->row[i].number[0], 0);
            x1_eNumberSet(&work->row[i].number[1], 0);
            work->row[i].number[0].x1_digits = 2;
            work->row[i].number[1].x1_digits = 4;
            for (j = 0; j < 2; j++) {
                work->row[i].label[j].work = work->color + 2;
                work->row[i].number[j].work = work->color + 2;
                work->row[i].number[j].format = 0;
                work->row[i].number[j].value = 0;
            }
        }
        x1_eTagFontSet(&work->footer, 0);
        x1_eCursolSet(&work->x1_cursor, 0);
        work->x1_cursor.state = 0;
        work->x1_cursor.work = work->color + 2;
        work->flags = 0;
        work->state = MENU_TEC_WIDGET_RUN;
        /* fallthrough */
    case MENU_TEC_WIDGET_RUN:
        slide = MENU_TEC_X_HIDDEN_RIGHT;
        switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
        case MENU_TEC_STATE_SET_LIST:
            if (x1_MenuWork.resetFlags & 1) {
                work->x1_cursor.state = 0;
                work->window.y = 290;
                work->window.width = 216;
            }
            subListChange(work);
            slide = MENU_TEC_X_SHOWN;
            break;
        case MENU_TEC_STATE_UPGRADE_LIST:
        case MENU_TEC_STATE_UPGRADE_DONE:
            if (x1_MenuWork.resetFlags & 1) {
                work->x1_cursor.state = 0;
                work->window.y = 144;
                work->window.width = 240;
            }
            subListChange(work);
            slide = 264;
            break;
        case MENU_TEC_STATE_UPGRADE_ROW:
        case MENU_TEC_STATE_UPGRADE_CONFIRM:
            if (x1_MenuWork.resetFlags & 1) {
                x1_eCursolModeChange(&work->x1_cursor, 32);
                work->window.y = 144;
            }
            subListChange(work);
            slide = 264;
            break;
        default:
            if (!x1_StepDrawRun)
                work->x1_cursor.state = 0;
            break;
        }
        x1_MoveSlide(&work->window.x, &slide, 3.0f);
        x1_WindowDXMain(&work->window);
        for (i = 0; i < 3; i++) {
            work->row[i].label[0].x = work->window.x + 67;
            work->row[i].label[0].y = work->window.y + i * 18 + 6;
            x1_eTagFontMain(&work->row[i].label[0]);
            work->row[i].number[0].x = work->window.x + 75;
            work->row[i].number[0].y = work->window.y + i * 18 + 6;
            x1_eNumberMain(&work->row[i].number[0]);
            work->row[i].number[1].x = work->window.x + 105;
            work->row[i].number[1].y = work->window.y + i * 18 + 6;
            x1_eNumberMain(&work->row[i].number[1]);
            work->row[i].label[1].x = work->window.x + 157;
            work->row[i].label[1].y = work->window.y + i * 18 + 6;
            x1_eTagFontMain(&work->row[i].label[1]);
        }
        work->x1_cursor.x = work->window.x + 3;
        work->x1_cursor.y = work->window.y + x1_MenuWork.rowCursor * 18 + 6;
        x1_eCursolMain(&work->x1_cursor);
        break;
    }
}

/* Fills the sort row with the running character's techniques, terminated by 0. */
void x1_MenuTecSortSet00(void) {
    int *sortRow = x1_MenuSortAddrGet(0);
    int tecNo;
    struct {
        short first;
        short last;
    } range[7] = {
        {0x2D, 0x34}, {0x35, 0x3B}, {0x3C, 0x43}, {0x44, 0x4B}, {0x4C, 0x52}, {0x53, 0x5A}, {0x5B, 0x62},
    };

    for (tecNo = range[x1_MenuWork.characterNo - 1].first; tecNo <= range[x1_MenuWork.characterNo - 1].last; tecNo++) {
        if (X1_OVERLAY_CALL(1, x1_dataSpecLearnGet)(x1_MenuWork.characterNo, tecNo) != 0)
            *sortRow++ = MENU_ENTRY_ABILITY_BASE + (tecNo & 0xFFFF);
    }
    *sortRow = 0;
}

int x1_MenuTecEquipCheck(int chrNo, int tecNo) {
    int maskedTecNo = tecNo & 0xFFFF;
    UnitOrgRecord *equip = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(chrNo & 0xFFFF);
    int count = 0;
    int i;

    for (i = 0; i < MENU_TEC_SLOT_COUNT; i++) {
        if (equip->techniqueId[i] == maskedTecNo)
            count++;
    }

    return count;
}

/* Returns nonzero when the technique has a far range: either of the low two bits of its attribute byte. */
int x1_MenuTecTrgCheck(int tecBit) {
    return (X1_OVERLAY_CALL(1, x1_dataTecGet)(tecBit & 0xFFFF)->attr & 3) != 0;
}

int x1_MenuTecTypeCheck(int chrNo, int bit) {
    int tecNo;

    chrNo = chrNo & 0xFFFF;
    tecNo = x1_BitToTecNo(bit);
    return x1_MenuTecSaveDataGet(chrNo)->speed[tecNo] == 1;
}

/* PORT: whether the set list accepts the technique in the slot (MENU_TEC_STATE_SET_LIST): one of the slot's range and,
 * in the first two slots, one whose speed was raised. For x1_auto_set_tech. */
int x1_MenuTecSlotAccepts(int chrNo, int slot, int tecNo) {
    const unsigned char *table = chrNo == MENU_CHAR_JR ? MenuTecTrgTbl01 : MenuTecTrgTbl00;

    return x1_MenuTecTrgCheck(tecNo) == table[slot] && (slot >= 2 || x1_MenuTecTypeCheck(chrNo, tecNo));
}

/* Rebuilds the technique list, storing the number of equipped slots for each entry. */
void x1_MenuTecListMake00(void) {
    short *techniqueIds;
    int sortCount;
    struct MenuListEntry *rows;

    rows = x1_MenuListGet(0);
    techniqueIds = x1_MenuSortAddrGet(0);
    sortCount = x1_MenuSortCheck(0);
    x1_MenuListMake(0, 0);
    if (sortCount > 0) {
        int remaining = sortCount;

        do {
            short techniqueId = *techniqueIds;
            int equippedCount;

            techniqueIds += 2;
            remaining--;
            equippedCount = x1_MenuTecEquipCheck(x1_MenuWork.characterNo, techniqueId);
            rows->flag = 0;
            rows->amount = equippedCount;
            rows++;
        } while (remaining != 0);
    }
}

/* Sets each list row's flag from whether the technique is learned and matches the current mode's trigger. */
void x1_MenuTecListMake00_2(void) {
    MenuListEntry *rows = x1_MenuListGet(0);
    int *sortRow = x1_MenuSortAddrGet(0);
    int count = x1_MenuSortCheck(0);
    int lowMode = x1_MenuWork.mode < 2;
    int i;

    for (i = 0; i < count; i++) {
        int learned = x1_MenuTecTypeCheck(x1_MenuWork.characterNo, sortRow[i]);

        if (lowMode == learned || learned == 1) {
            const unsigned char *table = x1_MenuWork.characterNo == MENU_CHAR_JR ? MenuTecTrgTbl01 : MenuTecTrgTbl00;
            unsigned char wanted = table[x1_MenuWork.mode];

            if (wanted == x1_MenuTecTrgCheck(sortRow[i]))
                rows[i].flag = 0;
            else
                rows[i].flag = 1;
        } else {
            rows[i].flag = 1;
        }
    }
}

/*
 * Rebuilds the upgrade list. Each entry's flag comes from the upgrade checks for
 * that technique; the saved technique bit and point are restored afterward.
 */
void x1_MenuTecListMake01(void) {
    MenuListEntry *rows = x1_MenuListGet(0);
    int *sortRow = x1_MenuSortAddrGet(0);
    int count = x1_MenuSortCheck(0);
    signed char savedBit = x1_MenuWork.tecBit;
    signed char savedPoint = x1_MenuWork.point;
    int i;

    x1_MenuListMake(0, 0);
    for (i = 0; i < count; i++) {
        rows[i].amount = x1_MenuTecEquipCheck(x1_MenuWork.characterNo, (short)sortRow[i]);
        x1_MenuWork.tecBit = sortRow[i];
        x1_MenuWork.point = x1_BitToTecNo(x1_MenuWork.tecBit);
        if (x1_MenuTecCharTLevUpCheck() != 0 || x1_MenuTecCharWaitUpCheck() != 0)
            rows[i].flag = 0;
        else if (x1_MenuTecCharSpeedUpCheck() != 0)
            rows[i].flag = 0;
        else
            rows[i].flag = 1;
    }
    x1_MenuWork.tecBit = savedBit;
    x1_MenuWork.point = savedPoint;
}

/*
 * 1 while the technique menu can run as a draw run (main/step_loop.h): its windows are built and
 * it is past its first call and before its last. Every state in between draws from the state of
 * the last pass alone.
 */
int x1_MenuTecDrawable(void) {
    if (x1_MenuWork.menu_state[3] == MENU_TEC_STATE_INIT || x1_MenuWork.menu_state[3] == MENU_TEC_STATE_DONE)
        return 0;
    if (x1_MenuTecPas == 0 || x1_MenuTecInfo == 0 || x1_MenuTecStatus == 0 || x1_MenuTecMenu == 0 ||
        x1_MenuTecList == 0 || x1_MenuTecSetWin == 0 || x1_MenuTecList2 == 0 || x1_MenuTecEx == 0 ||
        x1_MenuTecL1R1 == 0)
        return 0;
    return x1_MenuTecPas->state == MENU_TEC_WIDGET_RUN && x1_MenuTecInfo->state == MENU_TEC_WIDGET_RUN &&
           x1_MenuTecStatus->header.state == MENU_TEC_WIDGET_RUN && x1_MenuTecMenu->state == MENU_TEC_WIDGET_RUN &&
           x1_MenuTecList->state == MENU_TEC_WIDGET_RUN && x1_MenuTecSetWin->state == MENU_TEC_WIDGET_RUN &&
           x1_MenuTecList2->state == MENU_TEC_WIDGET_RUN && x1_MenuTecEx->state == MENU_TEC_WIDGET_RUN &&
           x1_MenuTecL1R1->state == MENU_TEC_WIDGET_RUN;
}

/*
 * Runs the technique menu for one frame. The first call loads the tech data
 * and carves the sub-window work buffers from the heap. Each frame then handles
 * the input of the current state, and the sub-windows are updated last.
 */
void x1_MenuTec(void) {
    unsigned char *heap;
    int dataSize;
    PartyDataPrefix *party;
    int i;
    int character;
    int convertedCharacter;
    int oldCursor;
    int selected;
    int validTarget;
    int validType;
    signed char nextMenu[3];
    int canImprove[3];

    /* First call: carve each sub-window's work buffer from the heap and fill the roster. */
    if (!x1_StepDrawRun && x1_MenuWork.menu_state[3] == MENU_TEC_STATE_INIT) {
        MenuTecPasWork *pas;
        MenuTecInfoWork *info;
        MenuTecStatusWork *status;
        MenuTecMenuWork *menu;
        MenuTecListWork *list;
        MenuTecList2Work *list2;
        MenuTecSetWinWork *setWin;
        MenuTecExWork *extra;
        MenuTecL1R1Work *shoulder;
        /* The tech data keeps its file size. Each widget block after it is carved with the
         * size of its host record, which differs from the original's on a 64-bit host. */
        heap = x1_MainMenuWorkEnd;
        x1_MenuTecDataBuf = (MenuTecData *)heap;
        dataSize = x1_xglCdReadFile(x1_tecDataPath, heap, 0, 1);
        heap = __builtin_align_up(heap + dataSize, 16);
        pas = (MenuTecPasWork *)heap;
        x1_MenuTecPas = pas;
        heap += sizeof(*pas);
        pas->state = 0;
        info = (MenuTecInfoWork *)heap;
        x1_MenuTecInfo = info;
        heap += sizeof(*info);
        info->state = 0;
        status = (MenuTecStatusWork *)heap;
        x1_MenuTecStatus = status;
        heap += sizeof(*status);
        status->header.state = 0;
        menu = (MenuTecMenuWork *)heap;
        x1_MenuTecMenu = menu;
        heap += sizeof(*menu);
        menu->state = 0;
        list = (MenuTecListWork *)heap;
        x1_MenuTecList = list;
        heap += sizeof(*list);
        list->state = 0;
        list2 = (MenuTecList2Work *)heap;
        x1_MenuTecList2 = list2;
        heap += sizeof(*list2);
        list2->state = 0;
        setWin = (MenuTecSetWinWork *)heap;
        x1_MenuTecSetWin = setWin;
        heap += sizeof(*setWin);
        setWin->state = 0;
        extra = (MenuTecExWork *)heap;
        x1_MenuTecEx = extra;
        heap += sizeof(*extra);
        extra->state = 0;
        shoulder = (MenuTecL1R1Work *)heap;
        x1_MenuTecL1R1 = shoulder;
        shoulder->state = 0;
        x1_MenuWork.nextState = MENU_TEC_STATE_CHARACTER;
        x1_MenuWork.inputDelay = MENU_TEC_DELAY_CHARACTER;
        x1_MenuWork.resetFlags = 0;
        x1_MenuWork.rosterCursor = 0;
        x1_MenuWork.rosterCount = 0;
        x1_MenuKeepSelectReset();
        party = x1_PartyDataGet();
        for (i = 0; i < 3; i++) {
            character = party->attack_slots[i].party_id;
            if (character != 0) {
                convertedCharacter = x1_MenuMaryIdChange(character);
                MenuTecParty[x1_MenuWork.rosterCount] = convertedCharacter;
                x1_MenuWork.rosterCount++;
            }
        }
        for (character = 1; character < 8; character++) {
            if (x1_PartyFriendLockCheck(character, 1) && !x1_PartyAttackerCheck(character)) {
                convertedCharacter = x1_MenuMaryIdChange(character);
                MenuTecParty[x1_MenuWork.rosterCount] = convertedCharacter;
                x1_MenuWork.rosterCount++;
            }
        }
    }
    /* A changed state sets resetFlags bit 0 for one frame, so the state can reset itself. */
    if (x1_StepDrawRun) {
        /* A draw run (main/step_loop.h) changes no state and reads no button. */
    } else if (x1_MenuWork.menu_state[3] != x1_MenuWork.nextState) {
        x1_MenuWork.menu_state[3] = x1_MenuWork.nextState;
        x1_MenuWork.resetFlags |= 1;
    } else {
        x1_MenuWork.resetFlags &= 0xfe;
    }
    if (!x1_StepDrawRun && x1_MenuWork.inputDelay != 0)
        x1_MenuWork.inputDelay--;
    /* Input for the current state. Each case sets nextState to change state. */
    switch (x1_StepDrawRun ? -1 : x1_MenuWork.menu_state[3]) {
    case MENU_TEC_STATE_CHARACTER:
        if (x1_MenuWork.resetFlags & 1) {
            x1_MenuWork.listCursor = 0;
            x1_MenuWork.characterNo = MenuTecParty[x1_MenuWork.rosterCursor];
        }
        if (x1_MenuWork.inputDelay != 0)
            break;
        if (x1_PadData.mappedRepeat & 0xf000) {
            if (x1_MenuWork.rosterCount == 1)
                break;
            switch (x1_PadData.mappedRepeat) {
            case PAD_UP: x1_MenuWork.rosterCursor -= 2; break;
            case PAD_DOWN: x1_MenuWork.rosterCursor += 2; break;
            case PAD_LEFT: x1_MenuWork.rosterCursor--; break;
            case PAD_RIGHT: x1_MenuWork.rosterCursor++; break;
            }
            if (x1_MenuWork.rosterCursor < 0)
                x1_MenuWork.rosterCursor += x1_MenuWork.rosterCount;
            if (x1_MenuWork.rosterCursor >= x1_MenuWork.rosterCount)
                x1_MenuWork.rosterCursor -= x1_MenuWork.rosterCount;
            x1_MenuWork.characterNo = MenuTecParty[x1_MenuWork.rosterCursor];
            x1_xglSoundEffectNormalID(SE_CURSOR, 0);
        } else if (x1_PadData.half_2a == PAD_CIRCLE) {
            if (x1_MenuMainCharCheck(x1_MenuWork.characterNo)) {
                x1_MenuWork.nextState = MENU_TEC_STATE_MENU;
                x1_MenuWork.inputDelay = MENU_TEC_DELAY_MENU_ENTER;
                x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                x1_MenuWork.characterHelp = 0;
            } else {
                x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                x1_MenuWork.characterHelp = 1;
            }
        } else if (x1_PadData.half_2a == PAD_CROSS) {
            x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            x1_MenuWork.nextState = MENU_TEC_STATE_CLOSE;
        }
        break;
    case MENU_TEC_STATE_MENU:
        if (x1_MenuWork.inputDelay != 0)
            break;
        if (x1_PadData.half_2a == PAD_L1) {
            for (i = 0; i < x1_MenuWork.rosterCount; i++) {
                if (x1_MenuWork.rosterCursor == 0)
                    x1_MenuWork.rosterCursor = x1_MenuWork.rosterCount - 1;
                else
                    x1_MenuWork.rosterCursor--;
                x1_MenuWork.characterNo = MenuTecParty[x1_MenuWork.rosterCursor];
                if (x1_MenuMainCharCheck(x1_MenuWork.characterNo))
                    break;
            }
            x1_xglSoundEffectNormalID(SE_CURSOR, 0);
            x1_MenuKeepSelectReset();
        }
        if (x1_PadData.half_2a == PAD_R1) {
            for (i = 0; i < x1_MenuWork.rosterCount; i++) {
                if (x1_MenuWork.rosterCursor == x1_MenuWork.rosterCount - 1)
                    x1_MenuWork.rosterCursor = 0;
                else
                    x1_MenuWork.rosterCursor++;
                x1_MenuWork.characterNo = MenuTecParty[x1_MenuWork.rosterCursor];
                if (x1_MenuMainCharCheck(x1_MenuWork.characterNo))
                    break;
            }
            x1_xglSoundEffectNormalID(SE_CURSOR, 0);
            x1_MenuKeepSelectReset();
        }
        oldCursor = x1_MenuWork.listCursor;
        x1_MenuWork.listCursor = x1_MenuSelectMove(x1_MenuWork.listCursor, MENU_TEC_MENU_ENTRIES, 0);
        if (x1_MenuWork.listCursor == oldCursor) {
            if (x1_PadData.half_2a == PAD_CIRCLE) {
                __builtin_memcpy(nextMenu, x1_nextMenuTable, sizeof(nextMenu));
                x1_MenuWork.inputDelay = MENU_TEC_DELAY_SHORT;
                x1_MenuWork.nextState = nextMenu[x1_MenuWork.listCursor];
                if (!x1_MenuCursorKeepCheck()) {
                    x1_MenuWork.mode = 0;
                    x1_MenuWork.rowCursor = 0;
                }
                if (x1_MenuWork.listCursor == 2) {
                    x1_MenuKeepSelectReset();
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                } else {
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                x1_MenuWork.nextState = MENU_TEC_STATE_CHARACTER;
                x1_MenuWork.inputDelay = MENU_TEC_DELAY_CHARACTER;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuKeepSelectReset();
            }
        }
        break;
    case MENU_TEC_STATE_SET_SLOT:
        if (x1_MenuWork.resetFlags & 1) {
            x1_MenuTecSortSet00();
            x1_MenuTecListMake00();
        }
        if (x1_MenuWork.inputDelay == 0) {
            x1_MenuWork.mode = x1_MenuSelectMove(x1_MenuWork.mode, MENU_TEC_SLOT_COUNT, 0);
            if (x1_PadData.half_2a == PAD_CIRCLE) {
                if (x1_MenuSortCheck(0)) {
                    x1_MenuWork.nextState = MENU_TEC_STATE_SET_LIST;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                } else {
                    x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                if (!x1_MenuCursorKeepCheck())
                    x1_MenuWork.listCursor = 0;
                x1_WindowSPKeepSelectCheck(x1_MenuKeepSelect);
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.inputDelay = MENU_TEC_DELAY_SHORT;
                x1_MenuWork.nextState = MENU_TEC_STATE_MENU;
            }
        }
        x1_MenuWork.tecBit = ((UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.characterNo))->techniqueId[x1_MenuWork.mode];
        x1_MenuWork.point = x1_BitToTecNo(x1_MenuWork.tecBit);
        break;
    case MENU_TEC_STATE_SET_LIST:
        if (x1_MenuWork.resetFlags & 1)
            x1_MenuTecListMake00_2();
        if (x1_MenuWork.inputDelay == 0) {
            x1_MenuWork.selectedTechnique = x1_WindowSPSelect(&x1_MenuTecList->window, x1_PadData.mappedRepeat);
            x1_WindowSPKeepSelect(&x1_MenuTecList->window, x1_MenuKeepSelect);
            if (x1_MenuWork.selectedTechnique >= 0) {
                x1_MenuWork.tecBit = x1_MenuSortGet(0, x1_MenuWork.selectedTechnique);
                x1_MenuWork.point = x1_BitToTecNo(x1_MenuWork.tecBit);
                x1_MenuWork.resetFlags &= 0xf3;
                if (x1_PadData.half_2a == PAD_CIRCLE) {
                    validTarget = x1_MenuTecTrgCheck(x1_MenuWork.tecBit);
                    if (x1_MenuWork.characterNo == MENU_CHAR_JR)
                        selected = MenuTecTrgTbl01[x1_MenuWork.mode];
                    else
                        selected = MenuTecTrgTbl00[x1_MenuWork.mode];
                    if (validTarget == selected)
                        x1_MenuWork.resetFlags &= 0xfb;
                    else
                        x1_MenuWork.resetFlags |= MENU_TEC_FLAG_TARGET_CONFLICT;
                    validType = x1_MenuTecTypeCheck(x1_MenuWork.characterNo, x1_MenuWork.tecBit);
                    if (validType == (x1_MenuWork.mode < 2))
                        x1_MenuWork.resetFlags &= 0xf7;
                    else
                        x1_MenuWork.resetFlags |= MENU_TEC_FLAG_SPEED_CONFLICT;
                    if ((x1_MenuWork.resetFlags & MENU_TEC_FLAG_TARGET_CONFLICT) == 0) {
                        if (validType == 1 || (x1_MenuWork.resetFlags & MENU_TEC_FLAG_SPEED_CONFLICT) == 0) {
                            UnitOrgRecord *equip = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.characterNo);
                            int slot = x1_MenuWork.mode;
                            int technique = x1_MenuWork.tecBit;
                            selected = equip->techniqueId[slot];
                            if (selected == technique) {
                                x1_xglSoundEffectNormalID(SE_EQUIP, 0);
                            } else {
                                X1_OVERLAY_CALL(1, x1_calcSpecEquipOrg)(x1_MenuWork.characterNo, slot, technique);
                                x1_xglSoundEffectNormalID(SE_EQUIP, 0);
                            }
                            x1_MenuTecListMake00();
                            x1_MenuTecListMake00_2();
                        } else {
                            x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                        }
                    } else {
                        x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                    }
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.nextState = MENU_TEC_STATE_SET_SLOT;
            }
        }
        break;
    case MENU_TEC_STATE_UPGRADE_LIST:
        if (x1_MenuWork.resetFlags & 1) {
            x1_MenuTecSortSet00();
            x1_MenuTecListMake01();
        }
        if (x1_MenuWork.inputDelay == 0) {
            x1_MenuWork.selectedTechnique = x1_WindowSPSelect(&x1_MenuTecList->window, x1_PadData.mappedRepeat);
            x1_WindowSPKeepSelect(&x1_MenuTecList->window, &x1_MenuKeepSelect[5]);
            if (x1_MenuWork.selectedTechnique >= 0) {
                x1_MenuWork.tecBit = x1_MenuSortGet(0, x1_MenuWork.selectedTechnique);
                x1_MenuWork.point = x1_BitToTecNo(x1_MenuWork.tecBit);
                if (x1_PadData.mappedPressed == PAD_CIRCLE) {
                    if (x1_MenuTecCharTLevUpCheck() || x1_MenuTecCharSpeedUpCheck() || x1_MenuTecCharWaitUpCheck()) {
                        x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_ROW;
                        x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    } else {
                        x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                    }
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                if (!x1_MenuCursorKeepCheck())
                    x1_MenuWork.listCursor = 0;
                x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[5]);
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.nextState = MENU_TEC_STATE_MENU;
                x1_MenuWork.inputDelay = MENU_TEC_DELAY_SHORT;
            }
        } else {
            x1_MenuWork.selectedTechnique = x1_WindowSPSelect(&x1_MenuTecList->window, 0);
            x1_MenuWork.tecBit = x1_MenuSortGet(0, x1_MenuWork.selectedTechnique);
            x1_MenuWork.point = x1_BitToTecNo(x1_MenuWork.tecBit);
        }
        break;
    case MENU_TEC_STATE_UPGRADE_ROW:
        if ((x1_MenuWork.resetFlags & 1) && !x1_MenuCursorKeepCheck())
            x1_MenuWork.rowCursor = 0;
        if (x1_MenuWork.inputDelay == 0) {
            canImprove[0] = x1_MenuTecCharTLevUpCheck();
            canImprove[1] = x1_MenuTecCharSpeedUpCheck();
            canImprove[2] = x1_MenuTecCharWaitUpCheck();
            x1_MenuWork.rowCursor = x1_MenuSelectMove(x1_MenuWork.rowCursor, MENU_TEC_UPGRADE_ROWS, 0);
            if (x1_PadData.half_2a == PAD_CIRCLE) {
                if (canImprove[0] + canImprove[1] + canImprove[2] != 0) {
                    if (canImprove[x1_MenuWork.rowCursor] != 0) {
                        x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_CONFIRM;
                        x1_MenuWork.inputDelay = MENU_TEC_DELAY_SHORT;
                        x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    } else {
                        x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                    }
                } else {
                    x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_LIST;
            }
        }
        break;
    case MENU_TEC_STATE_UPGRADE_CONFIRM:
        if (x1_MenuWork.resetFlags & 1)
            x1_MenuWork.selectCursor = 0;
        if (x1_MenuWork.inputDelay == 0) {
            x1_MenuWork.selectCursor = x1_MenuSelectMove(x1_MenuWork.selectCursor, 2, 0);
            if (x1_PadData.half_2a == PAD_CIRCLE) {
                if (x1_MenuWork.selectCursor == 0) {
                    switch (x1_MenuWork.rowCursor) {
                    case 0: x1_MenuTecTLevUp(x1_MenuWork.characterNo, x1_MenuWork.point); break;
                    case 1: x1_MenuTecSpeedUp(x1_MenuWork.characterNo, x1_MenuWork.point); break;
                    case 2: x1_MenuTecWaitUp(x1_MenuWork.characterNo, x1_MenuWork.point); break;
                    }
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_DONE;
                } else {
                    x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_ROW;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
                x1_MenuTecListMake01();
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_ROW;
            }
        }
        break;
    case MENU_TEC_STATE_UPGRADE_DONE:
        if (x1_MenuWork.inputDelay == 0 && (x1_PadData.half_2a & PAD_CIRCLE))
            x1_MenuWork.nextState = MENU_TEC_STATE_UPGRADE_ROW;
        break;
    case MENU_TEC_STATE_CLOSE:
        if (x1_MenuWork.resetFlags & 1)
            x1_MenuWork.inputDelay = MENU_TEC_DELAY_CLOSE;
        if (x1_MenuWork.inputDelay == 0)
            x1_MenuWork.nextState = MENU_TEC_STATE_DONE;
        break;
    case MENU_TEC_STATE_DONE: x1_ChangeTopLevel(0); break;
    }
    /* Update the sub-windows for this frame. */
    /* The title panel hugs the left edge of the screen, which cuts its end: it stays at the edge. */
    x1_frame_anchor_set(ZR_ANCHOR_LEFT);
    x1_MenuTecPasMain();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
    x1_MenuTecInfoMain();
    x1_MenuTecStatusMain();
    x1_MenuTecMenuMain();
    x1_MenuTecListMain();
    x1_MenuTecSetWinMain();
    x1_MenuTecListMain2();
    x1_MenuTecExMain();
    x1_MenuTecL1R1Main();
    if (!x1_StepDrawRun)
        x1_MenuWork.resetFlags |= 2;
    x1_xglFontDebugPrintf(0, 64, x1_tecLabel);
    x1_xglFontDebugPrintf(0, 80, x1_msFormat, x1_MenuWork.listCursor);
    x1_xglFontDebugPrintf(0, 88, x1_sliFormat, x1_MenuWork.mode);
    x1_xglFontDebugPrintf(0, 96, x1_lstFormat, x1_MenuWork.selectedTechnique);
    x1_xglFontDebugPrintf(0, 104, x1_sctFormat, x1_MenuWork.rowCursor);
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */
/* Defined after MenuTec: the original .sdata places it after every string literal of the TU's functions. */
MenuTecData *x1_MenuTecDataBuf = 0;

const MenuTecList2MessageIds x1_list2MessageIdTable = {.id = {0, 1, 0, 0, 1, 0}};

const MenuTecList2SpriteIds x1_list2SpriteIdTable = {.id = {513, 514, 513, 513, 513, 514, 514, 514, 514, 513}};

const char x1_tecDataPath[32] = "data\\endou\\tec\\tecdata.bin";

char x1_infoPeriodText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_INFO_PERIOD_TEXT);

/* Text: {reset}tec */
char x1_tecLabel[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_TEC_LABEL);

/* Text: {reset}ms %2d */
char x1_msFormat[8] = "\013ms %2d";

/* Text: {reset}sli%2d */
char x1_sliFormat[8] = "\013sli%2d";

/* Text: {reset}lst%2d */
char x1_lstFormat[8] = "\013lst%2d";

/* Text: {reset}sct%2d */
char x1_sctFormat[8] = "\013sct%2d";

MenuTecPasWork *x1_MenuTecPas = 0;

MenuTecInfoWork *x1_MenuTecInfo = 0;

MenuTecMenuWork *x1_MenuTecMenu = 0;

MenuTecExWork *x1_MenuTecEx = 0;

MenuTecL1R1Work *x1_MenuTecL1R1 = 0;

MenuTecStatusWork *x1_MenuTecStatus = 0;

MenuTecListWork *x1_MenuTecList = 0;

MenuTecList2Work *x1_MenuTecList2 = 0;

MenuTecSetWinWork *x1_MenuTecSetWin = 0;

/* Text: . \x1F */
char x1_infoSentenceEndText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_INFO_SENTENCE_END_TEXT);

signed char x1_nextMenuTable[8] = {48, 80, 16, 0, 0, 0, 0, 0};

/* TEXT: cells of the tables of this file that x1_text_mount fills. */
static const X1TextCell x1_text_cells[] = {
    X1_TEXT_POINTER_CELL(msg_0_0036DC68[0], X1_TEXT_MAIN_MENU_TEC_ATTACKS_TEXT),
    X1_TEXT_POINTER_CELL(msg_0_0036DC68[1], X1_TEXT_MAIN_MENU_TEC_SET_TEXT),
    X1_TEXT_POINTER_CELL(msg_0_0036DC68[2], X1_TEXT_MAIN_MENU_TEC_USE_TP_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DC78[0], X1_TEXT_MAIN_TECH_SET_MENU_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036DC80[0], X1_TEXT_MAIN_CONFIRM_YES_NO_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036DC80[1], X1_TEXT_MAIN_TECH_CONFIRM_QUESTION_TEXT),
    X1_TEXT_POINTER_CELL(msg00_3_0036DC88[0], X1_TEXT_MAIN_TECH_POINTS_TEXT),
    X1_TEXT_POINTER_CELL(msg00_4_0036DC90[0], X1_TEXT_MAIN_TIMES_USED_TEXT),
    X1_TEXT_POINTER_CELL(msg00_4_0036DC90[1], X1_TEXT_MAIN_NUMBER_DEFEATED_TEXT),
    X1_TEXT_POINTER_CELL(msg00_4_0036DC90[2], X1_TEXT_MAIN_SPIRITS_ABSORBED_TEXT),
    X1_TEXT_POINTER_CELL(msg01_5[0], X1_TEXT_MAIN_NEAR_TEXT),
    X1_TEXT_POINTER_CELL(msg01_5[1], X1_TEXT_MAIN_FAR_TEXT),
    X1_TEXT_POINTER_CELL(msg00_7[0], X1_TEXT_MAIN_TECH_TEXT),
    X1_TEXT_POINTER_CELL(msg00_7[1], X1_TEXT_MAIN_SPEED_TEXT),
    X1_TEXT_POINTER_CELL(msg00_7[2], X1_TEXT_MAIN_WAIT_TEXT),
    X1_TEXT_POINTER_CELL(msg01_8_0036DCB8[0], X1_TEXT_MAIN_UP_OK_TEXT),
    X1_TEXT_POINTER_CELL(msg01_8_0036DCB8[1], X1_TEXT_MAIN_COMPLETE_TEXT),
    X1_TEXT_POINTER_CELL(msg01_8_0036DCB8[2], X1_TEXT_MAIN_DASH_LINE_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[0], X1_TEXT_MAIN_WAIT_LEVEL_A0_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[1], X1_TEXT_MAIN_WAIT_LEVEL_A1_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[2], X1_TEXT_MAIN_WAIT_LEVEL_A2_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[3], X1_TEXT_MAIN_WAIT_LEVEL_A3_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[4], X1_TEXT_MAIN_WAIT_LEVEL_A4_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[5], X1_TEXT_MAIN_WAIT_LEVEL_A5_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[6], X1_TEXT_MAIN_WAIT_LEVEL_A6_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[7], X1_TEXT_MAIN_WAIT_LEVEL_A7_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[8], X1_TEXT_MAIN_WAIT_LEVEL_A8_TEXT),
    X1_TEXT_POINTER_CELL(msg03_10[9], X1_TEXT_MAIN_WAIT_LEVEL_A9_TEXT),
    X1_TEXT_POINTER_CELL(msg02_9[0], X1_TEXT_MAIN_MENU_TEC_SPEED_LIMITED_VALUE),
    X1_TEXT_POINTER_CELL(msg02_9[1], X1_TEXT_MAIN_MENU_TEC_SPEED_UNLIMITED_VALUE),
    X1_TEXT_ARRAY_CELL(x1_infoPeriodText, X1_TEXT_MAIN_INFO_PERIOD_TEXT),
    X1_TEXT_ARRAY_CELL(x1_tecLabel, X1_TEXT_MAIN_TEC_LABEL),
    X1_TEXT_ARRAY_CELL(x1_infoSentenceEndText, X1_TEXT_MAIN_INFO_SENTENCE_END_TEXT),
};
X1_TEXT_CELLS(x1_text_cells)
