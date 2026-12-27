#include "common.h"
#include "main/step_loop.h"
#include "main/menu_pages_draw.h"
#include "main/e_battle_win_open.h"
#include "main/e_message.h"
#include "main/menu_1.h"
#include "main/window_tex_load.h"
#include "shared.h"
#include "menu_agws_para_set.h"
#include "main/menu_top_command_check.h"
#include "main/open_close_main.h"
#include "main/party.h"
#include "main/xgl_camera.h"
#include "main/xgl_font.h"
#include "main/menu_para_pt_rate_get.h"
#include "main/data.h"
#include "main/menu_model.h"
#include "main/end_print.h"
#include "x1_frame.h"
#include "x1_text.h"
/* MenuWork.agws.state / pendingState values (high nibble = screen, low = step). */
#define AGWS_STATE_SELECT 0x10       /* pick the AGWS unit */
#define AGWS_STATE_COMMAND 0x22      /* command list of the chosen unit */
#define AGWS_STATE_EQUIP 0x40        /* equipment slots */
#define AGWS_STATE_WEAPON_MOUNT 0x42 /* choose the mount position */
#define AGWS_STATE_WEAPON_LIST 0x44
#define AGWS_STATE_AMMO_LIST 0x46
#define AGWS_STATE_ACCESSORY_LIST 0x62
#define AGWS_STATE_PILOT_LIST 0xC2
#define AGWS_STATE_CLOSE 0xF0
#define AGWS_STATE_CLOSE_WAIT 0xF1
#define AGWS_STATE_EXIT 0xFF

/* Frame waits loaded into MenuWork.agws.transitionTicks. */
#define AGWS_WAIT_SCROLL 4
#define AGWS_WAIT_LEAVE 12
#define AGWS_WAIT_SWITCH 16
#define AGWS_WAIT_COMMAND 24

#define AGWS_SE_EQUIP 0x10
#define AGWS_SE_REMOVE 0x11
#define AGWS_SE_PILOT_SET 0x12
#define AGWS_SE_PILOT_REMOVE 0x13

#define AGWS_FIRST_UNIT_ID 0x11 /* PartyTakeAgwsCheck range start */
#define AGWS_UNIT_ID_END 0x21
#define AGWS_UNIT_MAX 0x10
#define AGWS_LIST_WINDOW_COUNT 4
#define AGWS_KEEP_SLOT_SIZE 5        /* MenuKeepSelect entries per list */
#define AGWS_WEAPON_HAND_ACCESSORY 3 /* weaponHand value for the accessory row */
#define AGWS_MODEL_MEMORY_ID 0xB

#define AGWS_WEAPON2_SETUP 0
#define AGWS_WEAPON2_MAIN 2
#define M2C_FIELD(expr, type_ptr, offset) (*(type_ptr)((s8 *)(expr) + (offset)))
#define NULL ((void *)0)

typedef struct AgwsWeapon2Sprite {
    unsigned char unmodeled_00[4];
    short x;   /* +0x04 */
    short y;   /* +0x06 */
    int color; /* +0x08 */
    unsigned char unmodeled_0c[0x28 - 0x0C];
} AgwsWeapon2Sprite;

typedef struct AgwsWeapon2Row {
    unsigned char unmodeled_00[0x14];
    WindowDX window;             /* +0x014 */
    EMessageParam message[3];    /* +0x1A8 */
    AgwsWeapon2Sprite sprite[3]; /* +0x274 */
    unsigned char unmodeled_2ec[0x300 - 0x2EC];
} AgwsWeapon2Row;

typedef struct AgwsWeapon2PanelView {
    unsigned char state; /* +0x00 */
    unsigned char mode;  /* +0x01 */
    unsigned char unmodeled_02[2];
    int color; /* +0x04 */
    unsigned char cursorPrefix[0x10];
    AgwsWeapon2Row row[4]; /* +0x18 */
    unsigned char unmodeled_c18[0x14];
} AgwsWeapon2PanelView;

typedef struct AgwsWeapon2CursolControl {
    signed char state;
    signed char active;
    signed char timer;
    signed char width;
    short x;
    short y;
    int work;
    signed char color[4];
} AgwsWeapon2CursolControl;

typedef struct AgwsWeapon2CursolData {
    AgwsWeapon2CursolControl control;
    unsigned char unmodeled_10[0x14];
} AgwsWeapon2CursolData;

typedef union AgwsWeapon2Work AgwsWeapon2Work;

union AgwsWeapon2Work {
    AgwsWeapon2PanelView panels;
    /* Row zero's leading bytes overlap the cursor sprite tail. */
    struct {
        unsigned char controlPrefix[8];
        AgwsWeapon2CursolData cursol; /* +0x08 */
    } x1_cursor;
};

typedef struct AgwsWeapon2MountRow {
    unsigned short icon[3];
} AgwsWeapon2MountRow;

typedef struct AgwsWeapon2MountSide {
    unsigned short icon[2];
} AgwsWeapon2MountSide;

typedef struct AgwsWeapon2Cursol {
    unsigned char state; /* +0x00 */
    unsigned char unmodeled_01[3];
    short x;   /* +0x04 */
    short y;   /* +0x06 */
    int color; /* +0x08 */
    unsigned char unmodeled_0c[0x24 - 0x0C];
} AgwsWeapon2Cursol;

typedef signed char s8;

typedef int s32;

typedef s32 M2C_UNK;

typedef struct AgwsNamePoint {
    short x, y;
    int depth;
    unsigned char r, g, b, a;
} AgwsNamePoint;

typedef struct AgwsNameWorkPrefix {
    unsigned char unmodeled_00[0x10];
    unsigned char state;
    unsigned char mode;
    unsigned char slide;
    signed char selection;
    int timer;
    int color;
    struct WindowDX window[8];
    AgwsWeapon2Sprite portrait[8];
    unsigned char unmodeled_dfc[0xF3C - 0xDFC];
    EMessageParam message[8][2];
    AgwsWeapon2Cursol cursol;
    AgwsNamePoint ribbon[8][20];
    unsigned char unmodeled_1b20[0x1D00 - 0x1B20];
} AgwsNameWorkPrefix;

extern const char x1_infoClearText[];
extern AgwsWeapon2Work *x1_AgwsWeapon2;
extern AgwsWeapon2MountRow x1_weapon2MountRowTable[];
extern const AgwsWeapon2MountSide x1_weapon2MountSideTable[];
extern AgwsNameWorkPrefix *x1_AgwsName;
extern unsigned char *x1_MainMenuWorkEnd;
extern const char x1_equipPosFormat[];
extern char x1_agwsTitleText[];
extern char x1_paddedNumberFormat[];
extern AgwsInfoWork *x1_AgwsInfo;
static const char *msg00_1_0036D988[];
extern AgwsSelectWork *x1_AgwsSelect;
extern char x1_menuWindowTitleText[];
extern char x1_selectWindowTitleText[];
extern const char x1_emptyMessageText[];
extern char x1_menuAgwsParaSetYesNoText[8];
extern char x1_rightArmText[8];
extern char x1_leftAltText[8];
extern char x1_rightAltText[8];
extern char x1_leftArmText[8];
extern char x1_okayQuestionText[8];

void x1_WindowSPSet(WindowSPCursor *x1_cursor);
void x1_WindowSPMain(WindowSPCursor *x1_cursor);
void x1_WindowSPSelectJump(WindowSPCursor *x1_cursor, int selection);
int x1_PartyAttackerCheck(int chrNo);
char *x1_MenuTagTextGet(int index);
int x1_MenuAgwsPilotCheck(int chrNo);
void x1_eSpriteSet(void *sprite, short spriteId);
void x1_eSpriteMain(void *sprite);
void x1_MenuModelAllBreak(void);
void x1_MenuModelMemorySet(int);
void x1_MenuModelMenuMotionLoad(void);
void x1_AgwsNameMain(void);
void x1_AgwsWeapon2Main(void);
int x1_OptMntToWpnPos(int mountCode);
char *x1_MenuCharNameGet(unsigned int charId);

static const char *msg00_0_0036D940[17] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_NAME_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_EQUIP_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_UNEQUIP_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_PILOT_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LIST_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_ARM_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_ARM_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_SHOULDER_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_SHOULDER_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_ALT_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_ALT_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_AMMO_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ACCESSORY_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ASSIGN_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_REMOVE_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ENGINE_UNIT_COMMAND_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ASSIGN_PILOT_COMMAND_LABEL),
};

static const char *msg_10[7] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_PARA_SET_FHP_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_DPOW_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_PARM_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_EARM_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_AGL_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_WAG_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_PARA_SET_WEIGHT_TEXT),
};

AgwsParaDisplay x1_MenuAgwsPara = {{0}};

AgwsParaDisplay x1_MenuAgwsPara2 = {{0}};

AgwsSwitchSlideStep x1_switchSlideStepTable[4] = {
    {{1, -1}},
    {{0, 0}},
    {{0, 0}},
    {{0, 0}},
};

AgwsPasWork *x1_AgwsPas = 0;

AgwsListWork *x1_AgwsList = 0;

AgwsStatusWork *x1_AgwsStatus = 0;

AgwsFaceWork *x1_AgwsFace = 0;

AgwsSwitchWork *x1_AgwsSwitch = 0;

static const char *msg01_2_0036D990[4];

static const char *msg02_3_0036D9A0[6];

static const char *msg03_4_0036D9B8[5];

static const char *msg04_5[4];

static const char *msg05_6[5];

static const char *msg_7_0036D9F8[17];

static const char *msg01_8_0036DA40[3];

static const char *msg00_1_0036D988[] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_SELECT_PROMPT_TEXT)};

static const char *msg01_2_0036D990[4] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_EQUIP_HELP_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_UNEQUIP_HELP_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ASSIGN_HELP_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_VIEW_HELP_TEXT)};

static const char *msg02_3_0036D9A0[6] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_ARM_LABEL),      X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_ARM_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_SHOULDER_LABEL), X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_SHOULDER_LABEL),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_ALT_LABEL),      X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_ALT_LABEL)};

static const char *msg03_4_0036D9B8[5] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_SEPARATOR_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_WEAPON_AVAILABLE_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_NOTHING_EQUIPPED_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_AMMO_REMOVE_BLOCKED_TEXT),
                                          X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ACCESSORY_AVAILABLE_TEXT)};

static const char *msg04_5[4] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_AND_EQUIP_ANOTHER_TEXT),
                                 X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_REMOVE_WEAPON_FROM_TEXT),
                                 X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_AND_EQUIP_ON_TEXT),
                                 X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_EQUIP_WEAPON_ON_TEXT)};

static const char *msg05_6[5] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_ASSIGN_VERB_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_REMOVE_VERB_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_IS_ASSIGNED_TO_TEXT), X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_PARA_SET_PERIOD_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_AS_PILOT_OF_THIS_TEXT)};

static const char *msg_7_0036D9F8[17] = {0,
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_EQUIP_UNEQUIP_PILOT_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_EQUIP_UNEQUIP_CANCEL_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_EQUIP_UNEQUIP_CANCEL_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_PILOT_CHOICES_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_CONFIRM_PROMPT_TEXT),
                                         x1_menuAgwsParaSetYesNoText,
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_GRAYED_SLOT_CHOICES_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ARM_SLOT_CHOICES_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_SHOULDER_SLOT_CHOICES_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ALT_SLOT_CHOICES_TEXT),
                                         x1_rightArmText,
                                         x1_leftArmText,
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_RIGHT_SHOULDER_SLOT_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_LEFT_SHOULDER_SLOT_TEXT),
                                         x1_rightAltText,
                                         x1_leftAltText};

static const char *msg01_8_0036DA40[3] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_AGWS_ASSIGN_REMOVE_CANCEL_TEXT),
                                          x1_okayQuestionText, x1_menuAgwsParaSetYesNoText};

static unsigned short AgwsNo[16];

static WindowSPCursor *AgwsWinSP[4];

static char mmsg_9[256];

const AgwsCameraPreset x1_cameraSetPreset = {{
    {0.5f, 2.8f, 4.5f, 1.0f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};

const AgwsCameraTargets x1_cameraMoveTargets = {{
    {0.5f, 2.8f, 4.5f, 1.0f},
    {-1.5f, 2.0f, 8.0f, 1.0f},
}};

const AgwsModelPositions x1_modelPositionTable = {{
    {0.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 1.04719758f, 0.0f, 0.0f},
    {0.0f, -1.04719758f, 0.0f, 0.0f},
    {0.7853982f, 0.7853982f, 0.0f, 0.0f},
    {0.7853982f, -0.7853982f, 0.0f, 0.0f},
    {0.3926991f, 2.0943952f, 0.0f, 0.0f},
    {0.3926991f, -2.0943952f, 0.0f, 0.0f},
}};

const DoublewordAlignedVector4 x1_modelUnitScaleVector = {1.0f, 1.0f, 1.0f, 1.0f};

/* Sums the WAGL value of the character's equipped weapons. */
static short WaglGet(AgwsCharPara *para) {
    short total;
    short weaponId;
    int slot;

    total = 0;
    for (slot = 0; slot < 3; slot++) {
        weaponId = para->weapon[slot];
        if (weaponId != 0) {
            total += ((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(x1_MenuRWeaponCheck2(weaponId)))->wagl;
        }
    }
    return total;
}

/*
 * Fills one parameter display block from the character's stats and the attack and defense bonuses.
 */
static void ParaSet(AgwsCharPara *para, AgwsParaDisplay *dest, int *attack, int *defense) {
    dest->value[AGWS_PARA_MAX_HP] = para->maxHp;
    dest->value[AGWS_PARA_ATTACK] = para->attack + attack[0] + attack[1] + attack[2];
    dest->value[AGWS_PARA_PHY_DEFENSE] = para->phyDefense + defense[0];
    dest->value[AGWS_PARA_MAG_DEFENSE] = para->magDefense + defense[1];
    dest->value[AGWS_PARA_STAT8] = (signed char)para->stat8;
    dest->value[AGWS_PARA_WAGL] = WaglGet(para);
    dest->value[AGWS_PARA_STAT9] = para->stat9;
}

/*
 * Refreshes the parameter display blocks for one unit; chrNo 0 does nothing.
 * State 0 and 10 also fill MenuAgwsPara, and state 10 keeps the unit's HP.
 */
void x1_MenuAgwsParaSet(int chrNo, int state) {
    int attack[4];
    int defense[4];
    AgwsUnitOrg *org;
    short keptHp;
    AgwsCharPara *para;

    if (chrNo != 0) {
        org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(chrNo);
        keptHp = org->hp;
        para = (AgwsCharPara *)X1_OVERLAY_CALL(1, x1_calcTotalParaMenu)(chrNo, attack, defense);
        ParaSet(para, &x1_MenuAgwsPara2, attack, defense);
        if (state == 0) {
            ParaSet(para, &x1_MenuAgwsPara, attack, defense);
        }
        if (state == 10) {
            ParaSet(para, &x1_MenuAgwsPara, attack, defense);
            org->hp = keptHp;
        }
    }
}

/*
 * The position a slid field has reached for the logic of a pass. The field itself shows the part
 * of the step that the picture has reached (main/step_loop.h), which is the position itself at
 * the original rate. The field keeps showing that part.
 */
static short SlideLogical(short *field) {
    short logical = x1_StepShownLogical(field);

    x1_StepShownAgain(field);
    return logical;
}

/*
 * One step of x1_MoveSlide for a position that is not moved through the shown fields of the
 * step layer.
 */
static short SlideStep(short current, short target, float rate) {
    float step;
    int movement;

    if (current == target)
        return current;
    if (target < current) {
        step = zgs_console_div((float)(current - target), rate);
        movement = (int)ZGS_DOUBLE(step + 1.5);
        if (movement < 0)
            movement = 0;
    } else {
        step = zgs_console_div((float)(current - target), rate);
        movement = (int)ZGS_DOUBLE(step - 1.5);
        if (movement > 0)
            movement = 0;
    }
    if (movement == 0)
        return target;
    return (short)(current - movement);
}

/*
 * Opens the pas window on the first call, then slides it and its tabs
 * toward the targets for the current AGWS state. A draw run draws them where the last pass left
 * them, the slides at the part of the step reached.
 */
static void agwsPasDraw(void) {
    AgwsPasWork *pas = x1_AgwsPas;
    int tabLength[17];
    short tabTarget[17] = {0};
    short slideTarget = AGWS_PAS_X_IN;
    int i;

    if (x1_StepDrawRun && pas->state != AGWS_PAS_SLIDE)
        return;

    if (!x1_StepDrawRun) {
        for (i = 0; i < 17; i++)
            tabLength[i] = x1_MenuPasLengthGet(msg00_0_0036D940[i]);

        switch (pas->state) {
        case AGWS_PAS_START:
            pas->color = AGWS_PAS_COLOR;
            x1_WindowDXSet(&pas->window);
            pas->window.x = AGWS_PAS_X_OUT;
            pas->window.y = 8;
            pas->window.style = pas->color;
            pas->window.width = AGWS_PAS_WIDTH;
            pas->window.height = 0x20;
            pas->window.close_callback = x1_MenuPasWindow;
            pas->window.close_callback_arg = pas->callbackWork;
            pas->window.state = WINDOWDX_STATE_OPEN;
            x1_WindowDXMain(&pas->window);
            pas->window.state = WINDOWDX_STATE_READY;
            for (i = 0; i < 17; i++) {
                x1_eMessageSet(&pas->message[i], msg00_0_0036D940[i]);
                pas->message[i].mode = E_MODE_SHOW_START;
                pas->message[i].x = AGWS_PAS_TAB_PARKED;
                pas->message[i].y = 0xB;
                pas->message[i].draw_parameter = pas->color + 2;
            }
            pas->mask = 1;
            pas->selectNo = -1;
            pas->state = AGWS_PAS_SLIDE;
            /* fallthrough */
        case AGWS_PAS_SLIDE: break;
        default: return;
        }

        for (i = 0; i < 17; i++)
            tabTarget[i] = AGWS_PAS_TAB_PARKED;

        /* Choose the window and tab targets for the current menu state. */
        {
            AgwsMenuWork *menu = &x1_MenuWork.agws;

            switch (menu->state) {
            case AGWS_STATE_SELECT:
            case 0x20:
            case AGWS_STATE_COMMAND: tabTarget[0] = 0x10; break;
            case AGWS_STATE_WEAPON_LIST:
                tabTarget[0] = -(tabLength[0] + AGWS_PAS_TAB_GAP);
                tabTarget[menu->reserveCursor + 1] = 0x10;
                tabTarget[menu->selectedIndex + AGWS_PAS_TAB_SLOT] = tabLength[menu->reserveCursor + 1] + 0x10;
                break;
            case AGWS_STATE_AMMO_LIST:
                tabTarget[0] = -(tabLength[0] + tabLength[menu->reserveCursor + 1] + AGWS_PAS_TAB_GAP);
                tabTarget[menu->reserveCursor + 1] = -(tabLength[menu->reserveCursor + 1] + AGWS_PAS_TAB_GAP);
                tabTarget[menu->selectedIndex + AGWS_PAS_TAB_SLOT] = 0x10;
                tabTarget[AGWS_PAS_TAB_AMMO] = tabLength[menu->selectedIndex + AGWS_PAS_TAB_SLOT] + 0x10;
                break;
            case AGWS_STATE_ACCESSORY_LIST:
                tabTarget[0] = -(tabLength[0] + AGWS_PAS_TAB_GAP);
                tabTarget[menu->reserveCursor + 1] = 0x10;
                tabTarget[AGWS_PAS_TAB_ACCESSORY] = tabLength[menu->reserveCursor + 1] + 0x10;
                break;
            case AGWS_STATE_EQUIP:
            case AGWS_STATE_WEAPON_MOUNT:
            case AGWS_STATE_PILOT_LIST:
                tabTarget[0] = 0x10;
                tabTarget[menu->reserveCursor + 1] = tabLength[0] + 0x10;
                break;
            default: slideTarget = AGWS_PAS_X_OUT; break;
            }
        }
    }

    x1_MoveSlide(&pas->window.x, &slideTarget, 3.0f);
    x1_WindowDXMain(&pas->window);
    if (pas->window.state == WINDOWDX_STATE_READY) {
        pas->box.x = pas->window.x + 3;
        pas->box.y = pas->window.y + 3;
        pas->box.color = pas->color;
        pas->box.width = pas->window.width - 6;
        pas->box.height = pas->window.height - 6;
        x1_endPrintExtFunc(pas->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_SET, &pas->box);
        for (i = 0; i < 17; i++) {
            x1_MoveSlide(&pas->message[i].x, &tabTarget[i], 3.0f);
            if (pas->message[i].x < AGWS_PAS_TAB_LIMIT)
                x1_eMessageMain(&pas->message[i]);
        }
        x1_endPrintExtFunc(pas->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_RESET, 0);
    }
}

/* The tab window waits off the left edge and slides in from it, so it and its tabs are anchored left. */
void x1_AgwsPasMain(void) {
    x1_frame_anchor_set(ZR_ANCHOR_LEFT);
    agwsPasDraw();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/*
 * Builds the help text for the current AGWS state and slides the help
 * panel in or out. A draw run draws the panel with the text of the last pass.
 */
static void agwsInfoDraw(void) {
    AgwsInfoWork *info = x1_AgwsInfo;
    AgwsUnitOrg *org;
    short targetY;
    int position;
    int selectedPosition;
    int selectedRow;
    MenuListEntry *row;

    if (x1_StepDrawRun) {
        if (info->state == 2) {
            targetY = 0;
            x1_MoveSlide(&info->window.y, &targetY, 3.0f);
            x1_WindowDXMain(&info->window);
        }
        return;
    }
    switch (info->state) {
    case 0:
        info->color = 0x00FFFFF0;
        x1_WindowDXSet(&info->window);
        info->window.x = -16;
        info->window.y = 480;
        info->window.width = 544;
        info->window.height = 54;
        info->window.state = 0;
        info->window.close_callback = x1_MenuInfoWindow;
        info->window.close_callback_arg = &info->contents;
        info->contents.x = 0;
        info->window.style = info->color;
        info->window.state = WINDOWDX_STATE_OPEN;
        info->contents.y = 0;
        info->contents.text = 0;
        x1_WindowDXMain(&info->window);
        info->window.state = WINDOWDX_STATE_READY;
        info->state = 2;
        info->detail = 0;
        memset(info->text, 0, sizeof(info->text));
        /* The initialized help panel draws its first message immediately. */
    case 2:
        org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
        targetY = 386;
        if (info->detail == 0) {
            if (x1_PadData.half_2a & PAD_CIRCLE)
                info->detail = 1;
        } else if (x1_PadData.mappedRepeat != 0) {
            info->detail = 0;
        }
        /* Help text for each state. */
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_SELECT: x1_eMessageCpyN(info->text, sizeof(info->text), msg00_1_0036D988[0]); break;
        case AGWS_STATE_COMMAND:
            x1_eMessageCpyN(info->text, sizeof(info->text), msg01_2_0036D990[x1_MenuWork.agws.reserveCursor]);
            break;
        case AGWS_STATE_EQUIP:
            if (x1_MenuWork.agws.weaponHand != 3) {
                if (x1_MenuWork.agws.equipSlot == 0) {
                    if (org->weaponId[x1_MenuWork.agws.weaponHand] != 0) {
                        const char **mountText = msg02_3_0036D9A0;

                        position = x1_OptMntToWpnPos(org->hand[x1_MenuWork.agws.weaponHand]);
                        x1_eMessageCpyN(info->text, sizeof(info->text), mountText[position - 1]);
                        x1_eMessageCatN(info->text, sizeof(info->text), msg03_4_0036D9B8[0]);
                        x1_eMessageCatN(
                            info->text, sizeof(info->text),
                            x1_MenuTextGet((unsigned short)org->weaponId[x1_MenuWork.agws.weaponHand] + 0x30000)
                                ->auxiliary);
                    } else if (x1_MenuWork.agws.reserveCursor == 0) {
                        x1_eMessageCpyN(info->text, sizeof(info->text), msg03_4_0036D9B8[1]);
                    } else {
                        x1_eMessageCpyN(info->text, sizeof(info->text), msg03_4_0036D9B8[2]);
                    }
                } else {
                    x1_eMessageCpyN(info->text, sizeof(info->text),
                                    x1_MenuTextGet(org->ammoId[x1_MenuWork.agws.weaponHand] + 0x40000)->auxiliary);
                    if (x1_MenuWork.agws.reserveCursor == 1 && info->detail == 1)
                        x1_eMessageCpyN(info->text, sizeof(info->text), msg03_4_0036D9B8[3]);
                }
            } else {
                short accessoryId = org->accessoryId[x1_MenuWork.agws.equipSlot];

                if (accessoryId != 0) {
                    x1_eMessageCpyN(info->text, sizeof(info->text),
                                    x1_MenuTextGet((unsigned short)accessoryId + 0x50000)->auxiliary);
                } else if (x1_MenuWork.agws.reserveCursor == 0) {
                    x1_eMessageCpyN(info->text, sizeof(info->text), msg03_4_0036D9B8[4]);
                } else {
                    x1_eMessageCpyN(info->text, sizeof(info->text), msg03_4_0036D9B8[2]);
                }
            }
            break;
        case AGWS_STATE_WEAPON_MOUNT: {
            const char *mountingMessage;

            position = x1_OptMntToWpnPos(org->hand[x1_MenuWork.agws.weaponHand]) - 1;
            selectedPosition = x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex] - 1;
            if (position < 0) {
                x1_eMessageCpyN(info->text, sizeof(info->text), msg04_5[3]);
                mountingMessage = msg02_3_0036D9A0[selectedPosition];
            } else if (position == selectedPosition) {
                x1_eMessageCpyN(info->text, sizeof(info->text), msg04_5[1]);
                x1_eMessageCatN(info->text, sizeof(info->text), msg02_3_0036D9A0[selectedPosition]);
                x1_eMessageCatN(info->text, sizeof(info->text), x1_text(X1_TEXT_MAIN_COMMA_TEXT));
                x1_eMessageCatN(info->text, sizeof(info->text), msg04_5[0]);
                break;
            } else {
                x1_eMessageCpyN(info->text, sizeof(info->text), msg04_5[1]);
                x1_eMessageCatN(info->text, sizeof(info->text), msg02_3_0036D9A0[position]);
                x1_eMessageCatN(info->text, sizeof(info->text), msg04_5[2]);
                mountingMessage = msg02_3_0036D9A0[selectedPosition];
            }
            x1_eMessageCatN(info->text, sizeof(info->text), mountingMessage);
            x1_eMessageCatN(info->text, sizeof(info->text), x1_text(X1_TEXT_MAIN_MENU_AGWS_PARA_SET_PERIOD_TEXT));
            break;
        }
        case AGWS_STATE_WEAPON_LIST:
            selectedRow = x1_MenuWork.agws.selectedWeapon;
            if (selectedRow >= 0)
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_MenuTextGet(x1_MenuSortGet(0, selectedRow))->auxiliary);
            else
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_infoClearText);
            break;
        case AGWS_STATE_AMMO_LIST:
            selectedRow = x1_MenuWork.agws.selectedAmmo;
            if (selectedRow >= 0)
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_MenuTextGet(x1_MenuSortGet(0, selectedRow))->auxiliary);
            else
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_infoClearText);
            break;
        case 0x60: {
            if (x1_MenuWork.agws.weaponHand != 2) {
                const char **categoryText = msg01_2_0036D990;

                x1_eMessageCpyN(info->text, sizeof(info->text), categoryText[5]);
                x1_eMessageCatN(info->text, sizeof(info->text), categoryText[x1_MenuWork.agws.weaponHand + 2]);
            } else {
                x1_eMessageCpyN(info->text, sizeof(info->text), msg02_3_0036D9A0[0]);
            }
            break;
        }
        case AGWS_STATE_ACCESSORY_LIST:
            selectedRow = x1_MenuWork.agws.selectedAccessory;
            if (selectedRow >= 0)
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_MenuTextGet(x1_MenuSortGet(0, selectedRow))->auxiliary);
            else
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_infoClearText);
            break;
        case AGWS_STATE_PILOT_LIST:
            if (x1_MenuWork.agws.listSelect >= 0) {
                row = &x1_MenuListGet(0)[x1_MenuWork.agws.listSelect];
                if (row->flag == 1) {
                    AgwsUnitOrg *selectedOrg = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(
                        (short)x1_MenuSortAddrGet(0)[x1_MenuWork.agws.listSelect]);

                    x1_eMessageCpyN(info->text, sizeof(info->text), row->name);
                    x1_eMessageCatN(info->text, sizeof(info->text), msg05_6[2]);
                    x1_eMessageCatN(info->text, sizeof(info->text), x1_MenuCharNameGet(selectedOrg->agwsId));
                    x1_eMessageCatN(info->text, sizeof(info->text), msg05_6[3]);
                } else {
                    if (row->status == 0)
                        x1_eMessageCpyN(info->text, sizeof(info->text), msg05_6[0]);
                    else
                        x1_eMessageCpyN(info->text, sizeof(info->text), msg05_6[1]);
                    x1_eMessageCatN(info->text, sizeof(info->text), row->name);
                    x1_eMessageCatN(info->text, sizeof(info->text), msg05_6[4]);
                }
            } else {
                x1_eMessageCpyN(info->text, sizeof(info->text), x1_infoClearText);
            }
            break;
        default: targetY = 512; break;
        }
        info->contents.text = info->text;
        x1_MoveSlide(&info->window.y, &targetY, 3.0f);
        x1_WindowDXMain(&info->window);
        break;
    }
}

/* The help panel crosses the whole picture and slides in from below, so it spans the wide picture. */
void x1_AgwsInfoMain(void) {
    x1_frame_anchor_set(ZR_ANCHOR_SPAN);
    agwsInfoDraw();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/* The anchor of a select window: the mount window waits off the left edge, the command and the two
 * confirm windows wait off the right edge, and each keeps the edge it slides from. */
static int agwsSelectAnchor(int window) {
    return window == 1 ? ZR_ANCHOR_LEFT : ZR_ANCHOR_RIGHT;
}

/*
 * Opens the four select windows on the first call, then slides them to the
 * targets for the current AGWS state.
 */
void x1_AgwsSelectMain(void) {
    short targetX[4];
    short targetY[4];
    AgwsSelectWork *select = x1_AgwsSelect;
    int i;

    /* A draw run draws the windows where the last pass left them, the slides at the part of the
     * step reached. */
    if (x1_StepDrawRun) {
        if (select->state == 2) {
            for (i = 0; i < 4; i++) {
                targetX[i] = targetY[i] = 0;
                x1_MoveSlide(&select->window[i].x, &targetX[i], 3.0f);
                x1_MoveSlide(&select->window[i].y, &targetY[i], 3.0f);
                x1_frame_anchor_set(agwsSelectAnchor(i));
                x1_WindowDXMain(&select->window[i]);
            }
            x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        }
        return;
    }
    switch (select->state) {
    case 0: {
        select->color = 0x00FFFFF0;
        for (i = 0; i <= 3; i++) {
            const char **x1_menuText;
            x1_WindowDXSet(&select->window[i]);
            x1_menuText = msg_7_0036D9F8;
            select->window[i].style = select->color;
            select->window[i].tag_id = x1_menuWindowTitleText;
            select->contents[i].x1_cursor = 0;
            select->contents[i].text = x1_menuText[1];
            select->contents[i].rows = 0;
            select->window[i].close_callback = x1_MenuSelectWindow;
            select->window[i].close_callback_arg = &select->contents[i];
        }
        select->contents[2].text = msg01_8_0036DA40[0];
        select->window[3].tag_id = x1_selectWindowTitleText;
        select->contents[3].text = msg01_8_0036DA40[2];
        select->window[0].x = 544;
        select->window[0].y = 160;
        select->window[0].width = 160;
        select->window[0].height = 78;
        select->window[1].x = -192;
        select->window[1].y = 128;
        select->window[1].width = 166;
        select->window[1].height = 0;
        select->window[2].x = 544;
        select->window[2].y = 176;
        select->window[2].width = 176;
        select->window[2].height = 96;
        select->window[3].x = 544;
        select->window[3].y = 128;
        select->window[3].width = 176;
        select->window[3].height = 112;
        select->contents[3].rows = 1;
        select->contents[3].heading = msg01_8_0036DA40[1];
        for (i = 0; i < 4; i++) {
            select->window[i].state = WINDOWDX_STATE_OPEN;
            x1_frame_anchor_set(agwsSelectAnchor(i));
            x1_WindowDXMain(&select->window[i]);
            select->window[i].state = WINDOWDX_STATE_READY;
        }
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        select->visible = 1;
        select->selectNo = -1;
        select->state = 2;
    }
        /* The new windows immediately enter their slide animation. */
    case 2:
        targetX[0] = 544;
        targetY[0] = 160;
        targetX[1] = -192;
        targetY[1] = 128;
        targetX[2] = 544;
        targetY[2] = 176;
        targetX[3] = 544;
        targetY[3] = 128;
        /*
         * Per-state targets: the command window moves left, and the mount
         * window lists the equipped weapons.
         */
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_COMMAND:
            targetX[0] = 272;
            select->contents[0].x1_cursor = x1_MenuWork.agws.reserveCursor;
            break;
        case AGWS_STATE_WEAPON_MOUNT:
            mmsg_9[0] = '\0';
            i = 0;
            while (x1_MenuWork.agws.weaponSlot[i] != 0) {
                x1_eMessageCatN(mmsg_9, sizeof(mmsg_9), msg_7_0036D9F8[x1_MenuWork.agws.weaponSlot[i] + 10]);
                if (++i >= 6)
                    break;
            }
            select->window[1].height = x1_MenuWork.agws.nameRow * 24 + 6;
            select->contents[1].text = mmsg_9;
            targetX[1] = 48;
            select->contents[1].x1_cursor = x1_MenuWork.agws.selectedIndex;
            break;
        }
        for (i = 0; i < 4; i++) {
            x1_MoveSlide(&select->window[i].x, &targetX[i], 3.0f);
            x1_MoveSlide(&select->window[i].y, &targetY[i], 3.0f);
            x1_frame_anchor_set(agwsSelectAnchor(i));
            x1_WindowDXMain(&select->window[i]);
        }
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        break;
    }
}

/*
 * Builds the weapon list for the selected slot; entries that fail MenuWeaponEquipPosCheck get flag
 * 0.
 */
void x1_MenuAgwsListMake_Wpn(void) {
    int *sortRow = x1_MenuSortAddrGet(0);
    MenuListEntry *entries = x1_MenuListGet(0);
    WindowSPCursor *window = &x1_AgwsList->window[0];
    int count;
    int i;

    x1_MenuSortSet(0, 4, x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex] | 0x2000);
    x1_MenuListMake(0, 0);
    count = x1_MenuSortCheck(0);
    for (i = 0; i < count; i++) {
        if (x1_MenuWeaponEquipPosCheck(x1_MenuWork.agws.chrNo, (short)sortRow[i],
                                    x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex],
                                    x1_MenuWork.agws.weaponHand) != 0) {
            entries[i].flag = 0;
        } else {
            entries[i].flag = 1;
        }
    }
    window->width = 229;
    window->rows = 7;
    window->height = 174;
    window->columns = 1;
    window->draw_flags = 7;
    window->title = 0;
    window->items = x1_MenuListGet(0);
    x1_WindowSPItemChange(window);
    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex] * 5 - 5]);
}

/* Builds the ammo list for the selected weapon; entries that fail MenuBulletCheck get flag 0. */
void x1_MenuAgwsListMake_Gun(void) {
    int *sortRow = x1_MenuSortAddrGet(0);
    MenuListEntry *entries = x1_MenuListGet(0);
    WindowSPCursor *window = &x1_AgwsList->window[0];
    int count;
    int i;

    x1_MenuSortSet(0, 8, -2);
    x1_MenuListMake(0, 0);
    count = x1_MenuSortCheck(0);
    for (i = 0; i < count; i++) {
        if (x1_MenuBulletCheck(x1_MenuWork.agws.weaponId, (short)sortRow[i]) != 0) {
            entries[i].flag = 0;
        } else {
            entries[i].flag = 1;
        }
    }
    window->width = 229;
    window->rows = 7;
    window->height = 174;
    window->columns = 1;
    window->draw_flags = 7;
    window->title = 0;
    window->items = x1_MenuListGet(0);
    x1_WindowSPItemChange(window);
    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[30]);
}

/*
 * Builds the accessory list for the selected equip slot; entries that fail MenuAccessoryEquipCheck
 * get flag 0.
 */
void x1_MenuAgwsListMake_Acc(void) {
    int *sortRow = x1_MenuSortAddrGet(0);
    MenuListEntry *entries = x1_MenuListGet(0);
    WindowSPCursor *window = &x1_AgwsList->window[0];
    int count;
    int i;

    x1_MenuSortSet(0, 16, -2);
    x1_MenuListMake(0, 0);
    count = x1_MenuSortCheck(0);
    for (i = 0; i < count; i++) {
        if (x1_MenuAccessoryEquipCheck(x1_MenuWork.agws.chrNo, (short)sortRow[i], x1_MenuWork.agws.equipSlot) != 0) {
            entries[i].flag = 0;
        } else {
            entries[i].flag = 1;
        }
    }
    window->width = 229;
    window->height = 150;
    window->columns = 1;
    window->rows = 6;
    window->draw_flags = 7;
    window->title = 0;
    window->items = x1_MenuListGet(0);
    x1_WindowSPItemChange(window);
    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[35]);
}

/* Builds the pilot list; entries whose AGWS unit is the selected unit get status 1. */
void x1_MenuAgwsListMake_Pilot(void) {
    MenuListEntry *entries = x1_MenuListGet(0);
    int *sortRow = x1_MenuSortAddrGet(0);
    WindowSPCursor *window = &x1_AgwsList->window[0];
    AgwsUnitOrg *org;
    int count;
    int i;

    x1_MenuSortSet(0, 32, 1);
    x1_MenuListMake(0, 0);
    count = x1_MenuSortCheck(0);
    for (i = 0; i < count; i++) {
        org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)((short)sortRow[i]);
        if (org->agwsId != x1_MenuWork.agws.chrNo && org->agwsId != 0) {
            entries[i].flag = 1;
        } else {
            entries[i].flag = 0;
        }
        if (org->agwsId == x1_MenuWork.agws.chrNo) {
            entries[i].status = 1;
        } else {
            entries[i].status = 0;
        }
    }
    window->width = 208;
    window->height = 144;
    window->columns = 1;
    window->rows = 5;
    window->draw_flags = 3;
    window->title = x1_text(X1_TEXT_MAIN_PILOT_LIST_TITLE_TEXT);
    window->items = x1_MenuListGet(0);
    x1_WindowSPItemChange(window);
    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[40]);
}

/*
 * Opens the list window for the current AGWS state, slides it in or out,
 * and draws the pilot tags while the pilot list is shown.
 */
void x1_AgwsListMain(void) {
    AgwsListWork *list = x1_AgwsList;
    short targetX;
    int i;
    int count;
    MenuListEntry *rows;

    /* A draw run draws the list window and its pilot tags where the last pass left them, the
     * slide at the part of the step reached, and runs none of the state machine. */
    if (x1_StepDrawRun) {
        if (list->state == 0)
            return;
        if (list->visible != 0) {
            targetX = 0;
            x1_MoveSlide(&list->window[0].x, &targetX, 3.0f);
        }
    } else
    switch (list->state) {
    case 0:
        list->color = 0x00FFF000;
        list->window[0].x = 528;
        list->window[0].style = list->color;
        list->window[0].title = x1_infoClearText;
        list->window[0].y = 64;
        list->window[0].draw_flags = 7;
        list->window[0].rows = 11;
        list->window[0].height = 270;
        list->window[0].state = 0;
        list->window[0].items = 0;
        x1_WindowSPSet(&list->window[0]);
        list->visible = 1;
        list->state = 2;
        list->selectedRow = 0;
        /* fall through */
    case 2:
        list->visible = 0;
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_WEAPON_LIST: list->state = 10; break;
        case AGWS_STATE_AMMO_LIST: list->state = 20; break;
        case AGWS_STATE_ACCESSORY_LIST: list->state = 30; break;
        case AGWS_STATE_PILOT_LIST: list->state = 40; break;
        }
        break;
    case 10:
    case 20:
    case 30:
    case 40:
        if (list->state == 40) {
            list->window[0].x = 528 + x1_frame_picture_extend();
            list->window[0].y = 128;
            x1_MenuAgwsListMake_Pilot();
            list->visible = 2;
            list->state = 41;
        } else {
            list->window[0].x = -244;
            if (list->state == 30) {
                list->window[0].y = 126;
            } else {
                list->window[0].y = 104;
            }
            list->visible = 1;
            if (list->state == 20) {
                list->state = 21;
            } else {
                list->state = 11;
            }
            switch (list->state) {
            case 10: x1_MenuAgwsListMake_Wpn(); break;
            case 20: x1_MenuAgwsListMake_Gun(); break;
            case 30: x1_MenuAgwsListMake_Acc(); break;
            }
        }
        list->window[0].state = 17;
        /* fall through */
    case 11:
    case 13:
    case 21:
    case 41:
    case 43:
        targetX = 16;
        switch (list->state) {
        case 41: targetX = 288; break;
        case 13: targetX = -244; break;
        case 43: targetX = 528 + x1_frame_picture_extend(); break;
        }
        x1_MoveSlide(&list->window[0].x, &targetX, 3.0f);
        if (SlideLogical(&list->window[0].x) == targetX) {
            switch (list->state) {
            case 21: list->state = 22; break;
            case 11:
            case 41: list->state = 12; break;
            case 13:
            case 43: list->state = 2; break;
            }
        }
        break;
    case 12:
    case 22:
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_WEAPON_MOUNT: list->state = 13; break;
        case AGWS_STATE_COMMAND: list->state = 43; break;
        case AGWS_STATE_EQUIP: list->state = 13; break;
        case AGWS_STATE_AMMO_LIST:
            if (list->state != 12)
                break;
            list->state = 20;
            break;
        }
        break;
    }
    /* Pilot tags and cursor; visible 2 is set only for the pilot list. */
    if (list->visible != 0) {
        /* The weapon, ammo and accessory lists slide in from the left edge. The pilot list sits against the
         * face panel in the middle and waits out of the picture on the right, so it stays centred. */
        x1_frame_anchor_set(list->visible == 2 ? ZR_ANCHOR_CENTRE : ZR_ANCHOR_LEFT);
        x1_WindowSPMain(&list->window[0]);
        if (list->visible == 2 && x1_MenuWork.agws.listSelect >= 0) {
            count = x1_MenuSortCheck(0);
            rows = x1_MenuListGet(0);
            for (i = 0; i < count; i++) {
                short chrNo = x1_MenuSortGet(0, i);
                if (!x1_StepDrawRun) {
                    if (x1_PartyAttackerCheck(chrNo)) {
                        x1_eTagFontSet(&list->tag[i], x1_MenuTagTextGet(MENU_TAG_COMBATANT));
                    } else {
                        x1_eTagFontSet(&list->tag[i], x1_MenuTagTextGet(MENU_TAG_RESERVE));
                    }
                }
                if (rows[i].flag == 1) {
                    list->tag[i].color[1] = 64;
                    list->tag[i].color[2] = 64;
                    list->tag[i].color[0] = 64;
                } else {
                    list->tag[i].color[1] = 128;
                    list->tag[i].color[2] = 128;
                    list->tag[i].color[0] = 128;
                }
                list->tag[i].x = list->window[0].x + 107;
                list->tag[i].work = list->window[0].style + 2;
                list->tag[i].y = list->window[0].y + i * 24 + 7;
                x1_eTagFontMain(&list->tag[i]);
                if (chrNo == x1_MenuAgwsPilotCheck(x1_MenuWork.agws.chrNo)) {
                    if (!x1_StepDrawRun)
                        x1_eSpriteSet(&list->x1_cursor, 0x60A);
                    list->x1_cursor.x = list->window[0].x + list->window[0].width - 24;
                    list->x1_cursor.y = list->window[0].y + i * 24 + 3;
                    list->x1_cursor.depth = list->window[0].style + 2;
                    x1_eSpriteMain(&list->x1_cursor);
                }
            }
        }
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
    }
}

/*
 * Opens the status window on the first call, slides it for the current AGWS
 * state, and refreshes the six parameter rows.
 */
static void agwsStatusDraw(void) {
    AgwsStatusWork *status = x1_AgwsStatus;
    int i;

    if (x1_StepDrawRun && status->state != AGWS_STATUS_SLIDE)
        return;
    switch (status->state) {
    case AGWS_STATUS_START:
        status->color = AGWS_STATUS_COLOR;
        x1_WindowDXSet(&status->window);
        status->window.x = AGWS_STATUS_X_OUT;
        status->window.y = 304;
        status->window.style = status->color;
        status->window.width = 480;
        status->window.height = 64;
        status->window.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(&status->window);
        status->window.state = WINDOWDX_STATE_READY;
        for (i = 0; i < 7; i++) {
            x1_eTagFontSet(&status->label[i], msg_10[i]);
            status->label[i].work = status->color + 2;
            status->label[i].color[0] = 112;
        }
        {
            unsigned char digit[7] = {4, 3, 3, 3, 2, 2, 4};

            for (i = 0; i < 7; i++) {
                x1_eNumberSet(&status->number[i], 0);
                status->number[i].work = status->color + 2;
                status->number[i].format = 5;
                status->number[i].x1_digits = digit[i];
            }
        }
        status->selectNo = -1;
        status->state = AGWS_STATUS_SLIDE;
        status->mask = 0;
        /* fallthrough */
    case AGWS_STATUS_SLIDE: {
        short slideTarget = AGWS_STATUS_X_OUT;

        if (!x1_StepDrawRun) {
            switch (x1_MenuWork.agws.state) {
            case AGWS_STATE_EQUIP:
                slideTarget = AGWS_STATUS_X_IN;
                if (x1_MenuWork.agws.reserveCursor == 1) {
                    status->mask = 1;
                } else {
                    status->mask = 0;
                }
                break;
            case AGWS_STATE_COMMAND: slideTarget = AGWS_STATUS_X_IN; break;
            case AGWS_STATE_WEAPON_MOUNT:
            case AGWS_STATE_WEAPON_LIST:
            case AGWS_STATE_AMMO_LIST:
            case AGWS_STATE_ACCESSORY_LIST:
            case AGWS_STATE_PILOT_LIST:
                status->mask = 0;
                slideTarget = AGWS_STATUS_X_IN;
                break;
            }
        }
        x1_MoveSlide(&status->window.x, &slideTarget, 3.0f);
        x1_WindowDXMain(&status->window);
        if (status->window.state == WINDOWDX_STATE_READY) {
            for (i = 0; i < 6; i++) {
                int rows = 3;

                status->label[i].x = status->window.x + (i / rows) * 160 + 48;
                status->label[i].y = status->window.y + (i % rows) * 20 + 3;
                x1_eTagFontMain(&status->label[i]);
            }
            for (i = 0; i < 6; i++) {
                status->number[i].value = x1_MenuAgwsPara.value[i] + (x1_MenuAgwsPara2.value[i] << 16);
            }
            /* The color mode comes from comparing the two packed values of each row. */
            for (i = 0; i < 6; i++) {
                unsigned short shown[2];

                shown[0] = status->number[i].value;
                shown[1] = status->number[i].value >> 16;
                if (shown[0] < shown[1]) {
                    status->number[i].colorModeSecond = 2;
                    status->number[i].firstOnly = 0;
                } else if (shown[1] < shown[0]) {
                    status->number[i].colorModeSecond = 1;
                    status->number[i].firstOnly = 0;
                } else {
                    status->number[i].colorModeSecond = 0;
                    status->number[i].firstOnly = 1;
                }
                {
                    int rows = 3;

                    status->number[i].x = status->window.x + (i / rows) * 160 + 100;
                    status->number[i].y = status->window.y + (i % rows) * 20 + 3;
                }
                x1_eNumberMain(&status->number[i]);
            }
        }
        break;
    }
    }
}

/* The parameter window waits off the left edge and slides in from it, so it is anchored left. */
void x1_AgwsStatusMain(void) {
    x1_frame_anchor_set(ZR_ANCHOR_LEFT);
    agwsStatusDraw();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/*
 * Lays out the weapon panel rows on the first call, then slides them for the
 * current AGWS state and draws each row's weapon, ammo and mount icons.
 */
static void agwsWeapon2Draw(void) {
    int i;
    int digit;
    AgwsUnitOrg *para;
    int one;
    int lines;
    AgwsWeapon2Work *storage = x1_AgwsWeapon2;
    AgwsWeapon2PanelView *work = &storage->panels;
    int position;
    int lineY;
    int textIndex;
    short px, py, sy;
    short x[4];
    short y[4];
    unsigned int bullet[3];
    unsigned int equipped[3];
    const char *text[2];
    AgwsWeapon2MountRow mountRow;
    AgwsWeapon2MountSide mountSide;
    short icon[2];

    /* A draw run draws the rows and the cursor where the last pass left them, the slides at the
     * part of the step reached, and sets up none of the texts and sprites. */
    if (x1_StepDrawRun && work->state != AGWS_WEAPON2_MAIN)
        return;
    switch (work->state) {
    case AGWS_WEAPON2_SETUP:
        work->color = 0xFFFF00;
        for (i = 0; i < 4; i++) {
            x1_WindowDXSet(&work->row[i].window);
            work->row[i].window.y = 0x30 + i * 0x36;
            work->row[i].window.style = work->color;
            work->row[i].window.height = 0x36;
            work->row[i].window.x = -0x102;
            work->row[i].window.width = 0xE5;
            if (i == 3) {
                work->row[i].window.height = 0x4E;
            } else {
                work->row[i].window.height = 0x36;
            }
            work->row[i].window.state = WINDOWDX_STATE_OPEN;
            x1_WindowDXMain(&work->row[i].window);
            work->row[i].window.state = WINDOWDX_STATE_READY;
        }
        x1_eCursolSet((ECursolMainData *)&storage->x1_cursor.cursol, 0);
        work->mode = 0;
        work->state = AGWS_WEAPON2_MAIN;
        /* fallthrough */
    case AGWS_WEAPON2_MAIN:
        para = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
        for (i = 0; i < 4; i++) {
            x[i] = -0x102;
            y[i] = 0x30 + i * 0x36;
        }
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_EQUIP:
            for (i = 0; i < 4; i++)
                x[i] = 0x10;
            if (!x1_StepDrawRun)
                storage->x1_cursor.cursol.control.state = E_MODE_SHOW_START;
            break;
        case AGWS_STATE_COMMAND:
            if (!x1_StepDrawRun)
                storage->x1_cursor.cursol.control.state = 0;
            break;
        case AGWS_STATE_WEAPON_MOUNT:
        case AGWS_STATE_WEAPON_LIST:
        case AGWS_STATE_AMMO_LIST:
            x[x1_MenuWork.agws.weaponHand] = 0x10;
            y[x1_MenuWork.agws.weaponHand] = 0x30;
            break;
        case AGWS_STATE_ACCESSORY_LIST:
            x[3] = 0x10;
            y[3] = 0x30;
            break;
        case AGWS_STATE_PILOT_LIST: break;
        }
        for (i = 0; i < 4; i++) {
            x1_MoveSlide(&work->row[i].window.x, &x[i], 3.0f);
            x1_MoveSlide(&work->row[i].window.y, &y[i], 3.0f);
        }
        /* Rows 0 to 2: weapon name, ammo name, and mount icons. */
        for (i = 0; i < 3; i++) {
            x1_WindowDXMain(&work->row[i].window);
            one = 1;
            if (para->weaponId[i] != 0)
                equipped[i] = one;
            else
                equipped[i] = 0;
            bullet[i] = x1_MenuBulletCheck(para->weaponId[i], -1);
            text[0] = x1_MenuTextGet(MENU_TEXT_WEAPON + (unsigned short)para->weaponId[i])->name;
            text[1] = x1_MenuTextGet(MENU_TEXT_BULLET + para->ammoId[i])->name;
            lines = 1;
            if (equipped[i] != 0) {
                lines = 2;
                if (bullet[i] == 0)
                    lines = 1;
            }
            for (textIndex = 0; textIndex < lines; textIndex++) {
                if (!x1_StepDrawRun) {
                    x1_eMessageSet(&work->row[i].message[textIndex], text[textIndex]);
                    work->row[i].message[textIndex].mode = E_MODE_SHOW_START;
                }
                work->row[i].message[textIndex].draw_parameter = work->row[i].window.style + 2;
                work->row[i].message[textIndex].x = work->row[i].window.x + 39;
                work->row[i].message[textIndex].y = work->row[i].window.y + ((lines & 1) * 12 + textIndex * 24) + 3;
                x1_eMessageMain(&work->row[i].message[textIndex]);
            }
            if (equipped[i] != 0) {
                mountRow = x1_weapon2MountRowTable[0];
                mountSide = x1_weapon2MountSideTable[0];
                position = x1_OptMntToWpnPos(para->hand[i]) - 1;
                icon[0] = mountRow.icon[position / 2];
                icon[1] = mountSide.icon[position & 1];
                for (digit = 0; digit < 2; digit++) {
                    if (!x1_StepDrawRun)
                        x1_eSpriteSet(&work->row[i].sprite[digit], icon[digit]);
                    px = work->row[i].window.x + digit + 19;
                    work->row[i].sprite[digit].x = px;
                    sy = work->row[i].window.y + (digit * 14 + (bullet[i] ^ 1) * 12) + 3;
                    work->row[i].sprite[digit].y = sy;
                    work->row[i].sprite[digit].color = work->row[i].window.style + digit * 2 + 2;
                    x1_eSpriteMain(&work->row[i].sprite[digit]);
                }
                if (bullet[i] != 0) {
                    if (!x1_StepDrawRun)
                        x1_eSpriteSet(&work->row[i].sprite[2], 0x31B);
                    px = work->row[i].window.x + 19;
                    work->row[i].sprite[2].x = px;
                    work->row[i].sprite[2].color = work->row[i].window.style + 2;
                    py = work->row[i].window.y + 27;
                    work->row[i].sprite[2].y = py;
                    x1_eSpriteMain(&work->row[i].sprite[2]);
                }
            } else {
                if (!x1_StepDrawRun)
                    x1_eSpriteSet(&work->row[i].sprite[2], 0x321);
                work->row[i].sprite[2].x = work->row[i].window.x + 19;
                work->row[i].sprite[2].color = work->row[i].window.style + 2;
                work->row[i].sprite[2].y = work->row[i].window.y + 15;
                x1_eSpriteMain(&work->row[i].sprite[2]);
            }
        }
        /* Row 3: the three accessory slots. */
        x1_WindowDXMain(&work->row[3].window);
        for (i = 0; i < 3; i++) {
            if (!x1_StepDrawRun)
                x1_eSpriteSet(&work->row[3].sprite[i], 0x315);
            work->row[3].sprite[i].x = work->row[3].window.x + 19;
            work->row[3].sprite[i].color = work->row[3].window.style + 2;
            work->row[3].sprite[i].y = work->row[3].window.y + i * 24 + 3;
            x1_eSpriteMain(&work->row[3].sprite[i]);
            if (!x1_StepDrawRun) {
                x1_eMessageSet(&work->row[3].message[i], x1_MenuTextGet(x1_MenuIdChange(para->accessoryId[i], 5))->name);
                work->row[3].message[i].mode = E_MODE_SHOW_START;
            }
            work->row[3].message[i].x = work->row[3].window.x + 39;
            work->row[3].message[i].draw_parameter = work->row[3].window.style + 2;
            work->row[3].message[i].y = work->row[3].window.y + i * 24 + 3;
            x1_eMessageMain(&work->row[3].message[i]);
        }
        /* The cursor follows the selected hand and equip slot. */
        storage->x1_cursor.cursol.control.x = work->row[x1_MenuWork.agws.weaponHand].window.x + 3;
        lineY = (unsigned short)work->row[x1_MenuWork.agws.weaponHand].window.y + x1_MenuWork.agws.equipSlot * 24;
        storage->x1_cursor.cursol.control.y = lineY + 7;
        if (x1_MenuWork.agws.weaponHand != 3 &&
            (equipped[x1_MenuWork.agws.weaponHand] == 0 || bullet[x1_MenuWork.agws.weaponHand] == 0))
            storage->x1_cursor.cursol.control.y = lineY + 19;
        storage->x1_cursor.cursol.control.work = work->color + 2;
        x1_eCursolMain((ECursolMainData *)&storage->x1_cursor.cursol);
        break;
    }
}

/* The weapon rows wait off the left edge and slide in from it, so they and their cursor are anchored left. */
void x1_AgwsWeapon2Main(void) {
    x1_frame_anchor_set(ZR_ANCHOR_LEFT);
    agwsWeapon2Draw();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/* The anchor of a name panel: the panels of the left column wait off the left edge and the panels of the
 * right column off the right edge, and the selected panel moves across to the right side. A panel takes the
 * edge of the half of the picture its middle is in. */
static int agwsNameAnchor(const WindowDX *window) {
    return window->x + window->width / 2 < ZR_GAME_WIDTH / 2 ? ZR_ANCHOR_LEFT : ZR_ANCHOR_RIGHT;
}

/*
 * Drives the name panels of the AGWS units: builds them on the first call,
 * then slides and selects them for the current AGWS state.
 */
void x1_AgwsNameMain(void) {
    int settledRows;
    int rowIndex;
    short slideTargetY;
    int titleLeft;
    int titleTop;
    int nameRight;
    int nameLeft;
    int nameTop;
    int pilot;
    int portraitLeft;
    int portraitRight;
    int portraitBottom;
    int pilotLeft;
    int pilotRight;
    int pilotTop;
    int titleRight;
    int messageDepth;
    int portraitTop;
    int pilotBottom;
    int titleBottom;
    int nameBottom;
    int portraitDepth;
    int pilotDepth;
    int titleDepth;
    int nameDepth;
    int cursorY;
    unsigned short character;
    AgwsNameWorkPrefix *name;
    char *pilotText;
    AgwsNamePoint *portraitRibbon;
    AgwsNamePoint *pilotRibbon;
    AgwsNamePoint *titleRibbon;
    AgwsNamePoint *nameRibbon;
    AgwsWeapon2Cursol *x1_cursor;

    name = x1_AgwsName;
    /* A draw run draws the panels where the last pass left them, the slides at the part of the
     * step reached, and runs none of the steps of the panels. */
    if (x1_StepDrawRun && name->state == 0)
        return;
    X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
    switch (x1_StepDrawRun ? -1 : name->state) {
    case 0x0: {
        int band;
        int pilot;
        int face;
        int depth;

        name->color = 0xFFFFF0;
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            int character = AgwsNo[rowIndex];
            X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(character);
            pilot = x1_MenuAgwsPilotCheck(character);
            x1_WindowDXSet(&name->window[rowIndex]);
            name->window[rowIndex].x = (rowIndex & 1) * 0x320 - 0x100;
            name->window[rowIndex].y = rowIndex / 2 * 0x60 + 0x40;
            name->window[rowIndex].style = name->color;
            name->window[rowIndex].width = 0xE0;
            name->window[rowIndex].height = 0x36;
            if (pilot == 0)
                name->window[rowIndex].tag_id = x1_MenuTagTextGet(MENU_TAG_RESERVE);
            else if (x1_PartyAttackerCheck(pilot) != 0)
                name->window[rowIndex].tag_id = x1_MenuTagTextGet(MENU_TAG_REGISTERED_COMBATANT);
            else
                name->window[rowIndex].tag_id = x1_MenuTagTextGet(MENU_TAG_REGISTERED_RESERVE);
            name->window[rowIndex].ribbon_initialized = 1;
            name->window[rowIndex].state = WINDOWDX_STATE_OPEN;
            x1_frame_anchor_set(agwsNameAnchor(&name->window[rowIndex]));
            x1_WindowDXMain(&name->window[rowIndex]);
            name->window[rowIndex].state = WINDOWDX_STATE_READY;
            x1_eMessageSet(&name->message[rowIndex][0], x1_MenuCharNameGet(character));
            name->message[rowIndex][0].draw_parameter = name->color + 2;
            name->message[rowIndex][0].mode = E_MODE_SHOW_START;
            x1_eMessageSet(&name->message[rowIndex][1], x1_MenuCharNameGet(pilot));
            name->message[rowIndex][1].draw_parameter = name->color + 4;
            name->message[rowIndex][1].mode = E_MODE_SHOW_START;
            for (band = 0; band < 4; band++) {
                AgwsNamePoint *ribbonColors;
                ribbonColors = &name->ribbon[rowIndex][band * 5 + 3];
                ribbonColors[0].b = 1;
                ribbonColors[-1].b = 1;
                ribbonColors[-2].b = 1;
                ribbonColors[-3].b = 1;
                ribbonColors[0].g = 1;
                ribbonColors[-1].g = 1;
                ribbonColors[-2].g = 1;
                ribbonColors[-3].g = 1;
                ribbonColors[0].r = 1;
                ribbonColors[-1].r = 1;
                ribbonColors[-2].r = 1;
                ribbonColors[-3].r = 1;
                depth = name->color;
                name->ribbon[rowIndex][band * 5 + 3].depth = depth;
                name->ribbon[rowIndex][band * 5 + 2].depth = depth;
                name->ribbon[rowIndex][band * 5 + 1].depth = depth;
                name->ribbon[rowIndex][band * 5 + 0].depth = depth;
                name->ribbon[rowIndex][band * 5 + 4].depth = 0;
                ribbonColors[-2].a = 0x80;
                ribbonColors[-3].a = 0x80;
                ribbonColors[0].a = 0;
                ribbonColors[-1].a = 0;
            }
            face = x1_MenuFaceEpidGet(character, 0);
            x1_eSpriteSet(&name->portrait[rowIndex], face);
            name->portrait[rowIndex].color = name->color + 1;
        }
        x1_eCursolSet((ECursolMainData *)&name->cursol, 0);
        name->mode = 0;
        name->selection = -1;
        name->state = 0xA;
        name->slide = 0;
        name->timer = 0;
        break;
    }
    case 0xA:
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            name->window[rowIndex].y = rowIndex / 2 * 0x60 + 0x40;
            name->window[rowIndex].x = (rowIndex & 1) * 0x320 - 0x100;
        }
        name->cursol.state = E_MODE_SHOW_START;
        name->state = 0xB;
        /* fallthrough */
    /* 0xB slides the panels into two columns; 0x33 slides them back to the off-screen x they started from. */
    case 0xB:
    case 0x33:
        settledRows = 0;
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            short target;
            if (name->state == 0xB)
                target = (rowIndex & 1) * 0xF0 + 0x18;
            else
                target = (rowIndex & 1) * 0x320 - 0x100;
            x1_MoveSlide(&name->window[rowIndex].x, &target, 3.0f);
            if (SlideLogical(&name->window[rowIndex].x) == target)
                settledRows++;
        }
        if (settledRows == x1_MenuWork.agws.agwsCount) {
            if (name->state == 0xB)
                name->state = 0xC;
            else
                name->state = 2;
        }
        break;
    case 0xC:
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_COMMAND: name->state = 0x14; break;
        case AGWS_STATE_CLOSE_WAIT: name->state = 0x33; break;
        }
        break;
    case 0x14:
        name->cursol.state = 0;
        name->state = 0x15;
        /* fallthrough */
    /*
     * 0x15 moves the selected unit's panel to the front position; the others return to their grid
     * cells.
     */
    case 0x15:
        settledRows = 0;
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            short targetX, targetY;
            if (rowIndex == x1_MenuWork.agws.selectedAgws) {
                targetX = 0x110;
                targetY = 0x18;
            } else {
                targetX = (rowIndex & 1) * 0x320 - 0x100;
                targetY = rowIndex / 2 * 0x60 + 0x40;
            }
            x1_MoveSlide(&name->window[rowIndex].x, &targetX, 3.0f);
            if (SlideLogical(&name->window[rowIndex].x) == targetX) {
                x1_MoveSlide(&name->window[rowIndex].y, &targetY, 3.0f);
                if (SlideLogical(&name->window[rowIndex].y) == targetY)
                    settledRows++;
            }
        }
        if (settledRows == x1_MenuWork.agws.agwsCount)
            name->state = 0x16;
        break;
    case 0x3D:
        settledRows = 0;
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            short targetY;
            short targetX;
            targetX = (rowIndex & 1) * 0xF0 + 0x18;
            targetY = rowIndex / 2 * 0x60 + 0x40;
            x1_MoveSlide(&name->window[rowIndex].y, &targetY, 3.0f);
            if (SlideLogical(&name->window[rowIndex].y) == targetY) {
                x1_MoveSlide(&name->window[rowIndex].x, &targetX, 3.0f);
                if (SlideLogical(&name->window[rowIndex].x) == targetX)
                    settledRows++;
            }
        }
        if (settledRows == x1_MenuWork.agws.agwsCount)
            name->state = 0xC;
        break;
    case 0x16:
        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_SELECT:
            name->cursol.state = E_MODE_SHOW_START;
            name->state = 0x3D;
            break;
        case AGWS_STATE_EQUIP: name->state = 0x1E; break;
        }
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            if (rowIndex == x1_MenuWork.agws.selectedAgws) {
                name->window[rowIndex].x = 0x110;
                name->window[rowIndex].y = 0x18;
            } else {
                name->window[rowIndex].x = (rowIndex & 1) * 0x320 - 0x100;
                name->window[rowIndex].y = rowIndex / 2 * 0x60 + 0x40;
            }
        }
        break;
    case 0x1E:
    case 0x28:
        slideTargetY = 0x18;
        if (name->state == 0x1E)
            slideTargetY = -0x40;
        x1_MoveSlide(&name->window[x1_MenuWork.agws.selectedAgws].y, &slideTargetY, 3.0f);
        if (SlideLogical(&name->window[x1_MenuWork.agws.selectedAgws].y) == slideTargetY) {
            if (name->state == 0x1E)
                name->state = 0x20;
            else
                name->state = 0x16;
        }
        break;
    case 0x20:
        if (x1_MenuWork.agws.state == 0x22)
            name->state = 0x28;
        break;
    }
    x1_cursor = &name->cursol;
    rowIndex = 0;
    if (x1_MenuWork.agws.agwsCount > 0) {
        for (rowIndex = 0; rowIndex < x1_MenuWork.agws.agwsCount; rowIndex++) {
            X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(AgwsNo[rowIndex]);
            if (rowIndex == x1_MenuWork.agws.selectedAgws) {
                name->window[rowIndex].style = 0xFFFF00;
            } else {
                name->window[rowIndex].style = 0xFFF000;
            }
            pilot = x1_MenuAgwsPilotCheck(AgwsNo[rowIndex]);
            if (pilot == 0) {
                name->window[rowIndex].title_font.render.text = x1_MenuTagTextGet(MENU_TAG_RESERVE);
            } else if (x1_PartyAttackerCheck(pilot) != 0) {
                name->window[rowIndex].title_font.render.text = x1_MenuTagTextGet(MENU_TAG_REGISTERED_COMBATANT);
            } else {
                name->window[rowIndex].title_font.render.text = x1_MenuTagTextGet(MENU_TAG_REGISTERED_RESERVE);
            }
            x1_frame_anchor_set(agwsNameAnchor(&name->window[rowIndex]));
            x1_WindowDXMain(&name->window[rowIndex]);
            portraitRibbon = &name->ribbon[rowIndex][0];
            portraitLeft = (unsigned short)name->window[rowIndex].x + 3;
            portraitDepth = name->window[rowIndex].style;
            portraitRibbon[1].x = (short)portraitLeft;
            portraitRibbon[0].x = (short)portraitLeft;
            name->ribbon[rowIndex][3].depth = portraitDepth;
            portraitRight = (unsigned short)name->window[rowIndex].x + 0x53;
            name->ribbon[rowIndex][3].x = (short)portraitRight;
            name->ribbon[rowIndex][1].depth = portraitDepth;
            name->ribbon[rowIndex][2].x = (short)portraitRight;
            name->ribbon[rowIndex][2].depth = portraitDepth;
            name->ribbon[rowIndex][0].depth = portraitDepth;
            portraitTop = (unsigned short)name->window[rowIndex].y + 3;
            name->ribbon[rowIndex][2].y = (short)portraitTop;
            name->ribbon[rowIndex][0].y = (short)portraitTop;
            portraitBottom =
                ((unsigned short)name->window[rowIndex].y + (unsigned short)name->window[rowIndex].height) - 3;
            name->ribbon[rowIndex][3].y = (short)portraitBottom;
            name->ribbon[rowIndex][1].y = (short)portraitBottom;
            x1_endPrintExtFunc(name->color, END_PRINT_CMD_RIBBON, portraitRibbon);
            pilotRibbon = &name->ribbon[rowIndex][5];
            pilotLeft =
                ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 0x8E;
            pilotDepth = name->window[rowIndex].style;
            name->ribbon[rowIndex][6].x = (short)pilotLeft;
            name->ribbon[rowIndex][5].x = (short)pilotLeft;
            name->ribbon[rowIndex][8].depth = pilotDepth;
            name->ribbon[rowIndex][6].depth = pilotDepth;
            pilotRight = ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 3;
            name->ribbon[rowIndex][7].depth = pilotDepth;
            name->ribbon[rowIndex][5].depth = pilotDepth;
            name->ribbon[rowIndex][8].x = (short)pilotRight;
            name->ribbon[rowIndex][7].x = (short)pilotRight;
            pilotTop = (unsigned short)name->window[rowIndex].y + 0x1B;
            name->ribbon[rowIndex][7].y = (short)pilotTop;
            name->ribbon[rowIndex][5].y = (short)pilotTop;
            pilotBottom =
                ((unsigned short)name->window[rowIndex].y + (unsigned short)name->window[rowIndex].height) - 3;
            name->ribbon[rowIndex][8].y = (short)pilotBottom;
            name->ribbon[rowIndex][6].y = (short)pilotBottom;
            x1_endPrintExtFunc(name->color, END_PRINT_CMD_RIBBON, pilotRibbon);
            titleRibbon = &name->ribbon[rowIndex][10];
            titleRight = ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 3;
            titleDepth = name->window[rowIndex].style;
            name->ribbon[rowIndex][11].x = (short)titleRight;
            name->ribbon[rowIndex][10].x = (short)titleRight;
            name->ribbon[rowIndex][13].depth = titleDepth;
            name->ribbon[rowIndex][11].depth = titleDepth;
            titleLeft =
                ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 0xA0;
            name->ribbon[rowIndex][12].depth = titleDepth;
            name->ribbon[rowIndex][10].depth = titleDepth;
            name->ribbon[rowIndex][13].x = (short)titleLeft;
            name->ribbon[rowIndex][12].x = (short)titleLeft;
            titleTop = (unsigned short)name->window[rowIndex].y + 3;
            name->ribbon[rowIndex][12].y = (short)titleTop;
            name->ribbon[rowIndex][10].y = (short)titleTop;
            titleBottom = (unsigned short)name->window[rowIndex].y + 0x1B;
            name->ribbon[rowIndex][13].y = (short)titleBottom;
            name->ribbon[rowIndex][11].y = (short)titleBottom;
            x1_endPrintExtFunc(name->color, END_PRINT_CMD_RIBBON, titleRibbon);
            name->portrait[rowIndex].x = (short)((unsigned short)name->window[rowIndex].x + 0x13);
            name->portrait[rowIndex].color = name->window[rowIndex].style;
            name->portrait[rowIndex].y = (unsigned short)name->window[rowIndex].y + 3;
            x1_eSpriteMain(&name->portrait[rowIndex]);
            nameRibbon = &name->ribbon[rowIndex][15];
            nameRight =
                ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 0x8C;
            nameDepth = name->window[rowIndex].style;
            name->ribbon[rowIndex][16].x = (short)nameRight;
            name->ribbon[rowIndex][15].x = (short)nameRight;
            name->ribbon[rowIndex][18].depth = nameDepth;
            name->ribbon[rowIndex][16].depth = nameDepth;
            name->ribbon[rowIndex][17].depth = nameDepth;
            name->ribbon[rowIndex][15].depth = nameDepth;
            nameLeft = ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 0xB4;
            name->ribbon[rowIndex][18].x = (short)nameLeft;
            name->ribbon[rowIndex][17].x = (short)nameLeft;
            nameTop = (unsigned short)name->window[rowIndex].y + 0x1B;
            name->ribbon[rowIndex][17].y = (short)nameTop;
            name->ribbon[rowIndex][15].y = (short)nameTop;
            nameBottom = ((unsigned short)name->window[rowIndex].y + (unsigned short)name->window[rowIndex].height) - 3;
            name->ribbon[rowIndex][18].y = (short)nameBottom;
            name->ribbon[rowIndex][16].y = (short)nameBottom;
            x1_endPrintExtFunc(name->color, END_PRINT_CMD_RIBBON, nameRibbon);
            name->message[rowIndex][0].x = (short)((unsigned short)name->window[rowIndex].x + 0x3C);
            name->message[rowIndex][0].draw_parameter = name->window[rowIndex].style + 2;
            name->message[rowIndex][0].y = (unsigned short)name->window[rowIndex].y + 0x1B;
            x1_eMessageMain(&name->message[rowIndex][0]);
            name->message[rowIndex][1].x =
                ((unsigned short)name->window[rowIndex].x + (unsigned short)name->window[rowIndex].width) - 0x53;
            name->message[rowIndex][1].y = (unsigned short)name->window[rowIndex].y + 3;
            character = AgwsNo[rowIndex];
            pilotText = x1_MenuCharNameGet(x1_MenuAgwsPilotCheck(character));
            messageDepth = name->window[rowIndex].style;
            name->message[rowIndex][1].text = pilotText;
            name->message[rowIndex][1].draw_parameter = messageDepth + 2;
            x1_eMessageMain(&name->message[rowIndex][1]);
        }
    }
    /* The cursor follows the selected panel and so its side. */
    x1_frame_anchor_set(agwsNameAnchor(&name->window[x1_MenuWork.agws.selectedAgws]));
    name->cursol.x = (unsigned short)name->window[x1_MenuWork.agws.selectedAgws].x + 3;
    cursorY = (unsigned short)name->window[x1_MenuWork.agws.selectedAgws].y + 0x13;
    name->cursol.color = name->color + 3;
    name->cursol.y = cursorY;
    x1_eCursolMain((ECursolMainData *)x1_cursor);
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
    x1_endPrintExtFunc(name->color, END_PRINT_CMD_SCISSOR_RESET, NULL);
}

/*
 * Opens the face panel on the first call, then slides it in while the pilot
 * list is open and draws the face of the highlighted pilot.
 */
void x1_AgwsFaceMain(void) {
    AgwsFaceWork *self = x1_AgwsFace;
    short target;
    /* The face panel stays centred next to the pilot list, so its waiting place is out of the wide picture. */
    short hidden = -103 - x1_frame_picture_extend();

    /* A draw run draws the face panel where the last pass left it, the slide at the part of the
     * step reached. */
    if (x1_StepDrawRun) {
        if (self->state == 2 && self->visible != 0) {
            target = 0;
            x1_MoveSlide(&self->window.x, &target, 3.0f);
            x1_WindowDXMain(&self->window);
            if (x1_MenuWork.agws.listSelect >= 0) {
                self->face.x = self->window.x + 3;
                self->face.y = self->window.y + 3;
                self->face.work = self->window.style + 2;
                x1_eSpriteMain(&self->face);
            }
        }
        return;
    }
    switch (self->state) {
    case 0:
        self->color = 0x00FFFFF0;
        x1_WindowDXSet(&self->window);
        self->window.x = hidden;
        self->window.style = self->color;
        self->window.y = 128;
        self->window.width = 71;
        self->window.height = 100;
        self->window.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(&self->window);
        self->window.state = WINDOWDX_STATE_READY;
        x1_eSpriteSet(&self->face, 0);
        self->visible = 0;
        self->state = 2;
        break;
    case 2: break;
    default: return;
    }

    target = hidden;
    if (x1_MenuWork.agws.state == 0xC2) {
        if (x1_MenuWork.agws.flags & 1) {
            self->visible = 0;
        } else {
            self->visible = 1;
        }
        target = 208;
    }
    if (self->visible != 0) {
        x1_MoveSlide(&self->window.x, &target, 3.0f);
        if (SlideLogical(&self->window.x) == hidden) {
            self->visible = 0;
        }
        x1_WindowDXMain(&self->window);
        if (x1_MenuWork.agws.listSelect >= 0) {
            x1_eSpriteSet(&self->face, x1_MenuFaceEpidGet((short)x1_MenuSortGet(0, x1_MenuWork.agws.listSelect), 0));
            self->face.x = self->window.x + 3;
            self->face.y = self->window.y + 3;
            self->face.work = self->window.style + 2;
            x1_eSpriteMain(&self->face);
        }
    }
}

/*
 * The switch sprites' positions of the last pass. A pass moves a sprite from the position it
 * had to the one it reaches, and the picture shows the part of that step that it has reached
 * (main/step_loop.h). The next pass takes the position it reached back.
 */
typedef struct AgwsSwitchShown {
    int moved;
    short from;
    short to;
    short shown;
} AgwsSwitchShown;

static AgwsSwitchShown agwsSwitchShown[2];

/*
 * Opens the two switch sprites on the first call, then slides them for the
 * current AGWS state. In state 34, L1 and R1 nudge the matching sprite. A draw run draws the
 * sprites where the last pass left them, at the part of the step reached.
 */
void x1_AgwsSwitchMain(void) {
    AgwsSwitchWork *self = x1_AgwsSwitch;
    int i;

    if (x1_StepDrawRun) {
        if (self->state != 2)
            return;
        for (i = 0; i < 2; i++) {
            AgwsSwitchShown *record = &agwsSwitchShown[i];

            if (record->moved && (self->sprite[i].x == record->shown || self->sprite[i].x == record->to)) {
                record->shown = (short)x1_StepBetween(record->from, record->to, x1_StepDrawReached);
                self->sprite[i].x = record->shown;
            }
            x1_frame_anchor_set(i == 0 ? ZR_ANCHOR_LEFT : ZR_ANCHOR_RIGHT);
            x1_eSpriteMain(&self->sprite[i]);
            x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        }
        return;
    }
    switch (self->state) {
    case 0:
        self->spriteWork = 0x00FFFFFF;
        x1_eSpriteSet(&self->sprite[0], 0x112);
        x1_eSpriteSet(&self->sprite[1], 0x110);
        self->sprite[0].x = -45;
        self->sprite[1].x = 557;
        for (i = 0; i < 2; i++) {
            self->sprite[i].work = self->spriteWork;
            self->sprite[i].y = 224;
            agwsSwitchShown[i].moved = 0;
        }
        self->slideOffset[1] = 0;
        self->state = 2;
        self->slideOffset[0] = 0;
        break;
    case 2: break;
    default: return;
    }

    {
        short target[2];

        target[0] = -45;
        target[1] = 557;
        if (x1_MenuWork.agws.state == 34) {
            target[0] = 16;
            target[1] = 467;
            if (x1_PadData.half_2a & PAD_L1) {
                self->slideOffset[0] = -6;
            } else if (x1_PadData.half_2a & PAD_R1) {
                self->slideOffset[1] = 6;
            }
        }

        {
            AgwsSwitchSlideStep step = x1_switchSlideStepTable[0];

            for (i = 0; i < 2; i++) {
                if (self->slideOffset[i] != 0) {
                    self->slideOffset[i] = self->slideOffset[i] + step.side[i];
                }
            }
        }

        for (i = 0; i < 2; i++) {
            AgwsSwitchShown *record = &agwsSwitchShown[i];
            short from;
            short to;

            /* The sprite takes back the position the last pass reached. */
            if (record->moved && self->sprite[i].x == record->shown)
                self->sprite[i].x = record->to;
            record->moved = 0;
            from = self->sprite[i].x;
            to = (short)(SlideStep(from, target[i], 3.0f) + self->slideOffset[i]);
            self->sprite[i].x = to;
            if (x1_StepDrawReached < 1.0f) {
                record->moved = 1;
                record->from = from;
                record->to = to;
                record->shown = (short)x1_StepBetween(from, to, x1_StepDrawReached);
                self->sprite[i].x = record->shown;
            }
            x1_frame_anchor_set(i == 0 ? ZR_ANCHOR_LEFT : ZR_ANCHOR_RIGHT);
            x1_eSpriteMain(&self->sprite[i]);
            x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        }
    }
}

/*
 * The camera position of the last pass. A pass moves the camera from the position it had to the
 * one it reaches, and the picture shows the part of that step that it has reached
 * (main/step_loop.h). The next pass takes the position it reached back.
 */
static struct {
    int moved;
    Vector4 from;
    Vector4 to;
    Vector4 shown;
} agwsCameraShown;

/* Resets the AGWS camera to the preset position and rotation. */
void x1_MenuAgwsCameraSet(void) {
    AgwsCameraPreset preset = x1_cameraSetPreset;
    StudioCamera *camera;

    agwsCameraShown.moved = 0;
    camera = x1_xglStudioGetCamera2(0);
    x1_xglCameraInit(camera);
    camera->position.vector = preset.vectors[0];
    camera->state = 1;
    camera->rotation.vector = preset.vectors[1];
}

/*
 * Moves the AGWS camera a tenth of the way toward the target for the current state. The camera
 * shows the part of the step that the picture has reached. A draw run only shows it again.
 */
void x1_MenuAgwsCameraMove(void) {
    StudioCamera *camera = x1_xglStudioGetCamera2(0);
    Vector4 *position = &camera->position.vector;
    AgwsCameraTargets targets = x1_cameraMoveTargets;
    int target;

    if (x1_StepDrawRun) {
        if (agwsCameraShown.moved &&
            ((position->x == agwsCameraShown.shown.x && position->y == agwsCameraShown.shown.y &&
              position->z == agwsCameraShown.shown.z) ||
             (position->x == agwsCameraShown.to.x && position->y == agwsCameraShown.to.y &&
              position->z == agwsCameraShown.to.z))) {
            position->x = agwsCameraShown.shown.x =
                x1_StepBetweenF(agwsCameraShown.from.x, agwsCameraShown.to.x, x1_StepDrawReached);
            position->y = agwsCameraShown.shown.y =
                x1_StepBetweenF(agwsCameraShown.from.y, agwsCameraShown.to.y, x1_StepDrawReached);
            position->z = agwsCameraShown.shown.z =
                x1_StepBetweenF(agwsCameraShown.from.z, agwsCameraShown.to.z, x1_StepDrawReached);
            x1_xglCameraMove(camera);
        }
        return;
    }
    /* The camera takes back the position the last pass reached. */
    if (agwsCameraShown.moved && position->x == agwsCameraShown.shown.x && position->y == agwsCameraShown.shown.y &&
        position->z == agwsCameraShown.shown.z) {
        position->x = agwsCameraShown.to.x;
        position->y = agwsCameraShown.to.y;
        position->z = agwsCameraShown.to.z;
    }
    agwsCameraShown.moved = 0;
    agwsCameraShown.from = *position;

    switch (x1_MenuWork.agws.state) {
    case AGWS_STATE_SELECT:
    case AGWS_STATE_COMMAND:
    case AGWS_STATE_PILOT_LIST: target = 0; break;
    default: target = 1; break;
    }
    position->x += (targets.value[target][0] - position->x) * 0.1f;
    position->y += (targets.value[target][1] - position->y) * 0.1f;
    position->z += (targets.value[target][2] - position->z) * 0.1f;
    if (x1_StepDrawReached < 1.0f) {
        agwsCameraShown.moved = 1;
        agwsCameraShown.to = *position;
        position->x = agwsCameraShown.shown.x =
            x1_StepBetweenF(agwsCameraShown.from.x, agwsCameraShown.to.x, x1_StepDrawReached);
        position->y = agwsCameraShown.shown.y =
            x1_StepBetweenF(agwsCameraShown.from.y, agwsCameraShown.to.y, x1_StepDrawReached);
        position->z = agwsCameraShown.shown.z =
            x1_StepBetweenF(agwsCameraShown.from.z, agwsCameraShown.to.z, x1_StepDrawReached);
        x1_xglCameraMove(camera);
    }
}

/*
 * The turn and scale of the unit's actor in the last pass. A pass turns the model from the
 * pose it had to the one it reaches, and the picture shows the part of that step that it has
 * reached (main/step_loop.h): the model task draws the actor again on a draw run with the
 * transform the actor holds, which is the shown one. The next pass takes the pose it reached
 * back.
 */
static struct {
    const Actor *actor;
    Vector4 from[2];
    Vector4 to[2];
    Vector4 shown[2];
} agwsModelShown;

static int AgwsVectorIs(const AlignedVector4 *vector, const Vector4 *value) {
    return vector->x == value->x && vector->y == value->y && vector->z == value->z;
}

static void AgwsVectorSet(AlignedVector4 *vector, const Vector4 *value) {
    vector->x = value->x;
    vector->y = value->y;
    vector->z = value->z;
}

/* Writes the pose that the picture has reached of the step of the last pass. A turn takes the
 * short way round the circle: the control wraps its angles at a half turn. */
static void AgwsModelShow(ActorMenuControl *transform) {
    AlignedVector4 *vector[2];
    int i;

    vector[0] = &transform->rotation;
    vector[1] = &transform->scale;
    for (i = 0; i < 2; i++) {
        Vector4 from = agwsModelShown.from[i];
        const Vector4 *to = &agwsModelShown.to[i];

        if (i == 0) {
            float *component[3];
            int j;

            component[0] = &from.x;
            component[1] = &from.y;
            component[2] = &from.z;
            for (j = 0; j < 3; j++) {
                float end = j == 0 ? to->x : j == 1 ? to->y : to->z;

                if (end - *component[j] > 3.1415927f) {
                    *component[j] += 6.2831855f;
                } else if (end - *component[j] < -3.1415927f) {
                    *component[j] -= 6.2831855f;
                }
            }
        }
        agwsModelShown.shown[i].x = vector[i]->x = x1_StepBetweenF(from.x, to->x, x1_StepDrawReached);
        agwsModelShown.shown[i].y = vector[i]->y = x1_StepBetweenF(from.y, to->y, x1_StepDrawReached);
        agwsModelShown.shown[i].z = vector[i]->z = x1_StepBetweenF(from.z, to->z, x1_StepDrawReached);
    }
}

/* Keeps the rotation and scale that a step starts from. */
static void AgwsModelFrom(const ActorMenuControl *transform) {
    agwsModelShown.from[0].x = transform->rotation.x;
    agwsModelShown.from[0].y = transform->rotation.y;
    agwsModelShown.from[0].z = transform->rotation.z;
    agwsModelShown.from[1].x = transform->scale.x;
    agwsModelShown.from[1].y = transform->scale.y;
    agwsModelShown.from[1].z = transform->scale.z;
}

/* Keeps the rotation and scale that the step reached and shows the part of it that the picture
 * has reached, for a pass that shows less than its whole logic frame. */
static void AgwsModelTo(Actor *x1_actor, ActorMenuControl *transform) {
    if (x1_StepDrawReached < 1.0f) {
        agwsModelShown.actor = x1_actor;
        agwsModelShown.to[0].x = transform->rotation.x;
        agwsModelShown.to[0].y = transform->rotation.y;
        agwsModelShown.to[0].z = transform->rotation.z;
        agwsModelShown.to[1].x = transform->scale.x;
        agwsModelShown.to[1].y = transform->scale.y;
        agwsModelShown.to[1].z = transform->scale.z;
        AgwsModelShow(transform);
    }
}

/*
 * Per-frame update of one AGWS model unit: turns it toward its slot angle,
 * then runs its open, weapon-refresh and close states.
 */
void x1_MenuAgwsModelMain(MenuModelUnit *self, void *context) {
    Actor *x1_actor = self->x1_actor;
    ActorMenuControl *transform;
    int weaponIndex;

    /* A draw run shows the pose of the last pass's step at the part reached, when the control
     * still holds the pose that the picture gave it or took from it. Nothing else changes. */
    if (x1_StepDrawRun) {
        if (x1_actor != 0 && self->active != 0 && agwsModelShown.actor == x1_actor &&
            ((AgwsVectorIs(&x1_actor->menu.rotation, &agwsModelShown.shown[0]) &&
              AgwsVectorIs(&x1_actor->menu.scale, &agwsModelShown.shown[1])) ||
             (AgwsVectorIs(&x1_actor->menu.rotation, &agwsModelShown.to[0]) &&
              AgwsVectorIs(&x1_actor->menu.scale, &agwsModelShown.to[1])))) {
            AgwsModelShow(&x1_actor->menu);
        }
        return;
    }
    /* The actor takes back the pose the last pass reached. */
    if (x1_actor != 0 && agwsModelShown.actor == x1_actor) {
        if (AgwsVectorIs(&x1_actor->menu.rotation, &agwsModelShown.shown[0]) &&
            AgwsVectorIs(&x1_actor->menu.scale, &agwsModelShown.shown[1])) {
            AgwsVectorSet(&x1_actor->menu.rotation, &agwsModelShown.to[0]);
            AgwsVectorSet(&x1_actor->menu.scale, &agwsModelShown.to[1]);
        }
        agwsModelShown.actor = 0;
    }
    if (x1_actor == 0) {
        if (x1_MenuWork.agws.modelBreak != 0 || x1_MenuWork.agws.state == 0x10) {
            x1_MenuModelUnitBreak(self);
            x1_MenuWork.agws.modelBreak = 0;
        }
    }
    if (self->active == 0) {
        return;
    }
    transform = &x1_actor->menu;
    if (x1_MenuWork.agws.state == 0x22) {
        AgwsModelFrom(transform);
        x1_MenuModelControl2(self, 1);
        AgwsModelTo(x1_actor, transform);
    } else {
        /* The table holds the angles that turn the selected weapon slot to the viewer, the
         * scale goes back to one. */
        AgwsModelPositions angles = x1_modelPositionTable;
        DoublewordAlignedVector4 unitScale = x1_modelUnitScaleVector;
        AlignedVector4 *rotation = &transform->rotation;
        AlignedVector4 *scale = &transform->scale;
        Vector4 *target = &angles.position[0];

        switch (x1_MenuWork.agws.state) {
        case AGWS_STATE_WEAPON_MOUNT:
        case AGWS_STATE_WEAPON_LIST:
        case AGWS_STATE_AMMO_LIST:
            target = &angles.position[x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex]];
            break;
        }
        AgwsModelFrom(transform);
        rotation->x += (target->x - rotation->x) * 0.2f;
        rotation->y += (target->y - rotation->y) * 0.2f;
        rotation->z += (target->z - rotation->z) * 0.2f;
        scale->x += (unitScale.x - scale->x) * 0.2f;
        scale->y += (unitScale.y - scale->y) * 0.2f;
        scale->z += (unitScale.z - scale->z) * 0.2f;
        AgwsModelTo(x1_actor, transform);
    }
    if (x1_MenuWork.agws.modelBreak != 0 || x1_MenuWork.agws.state == 0x10) {
        self->extFuncFlag = 30;
        x1_MenuWork.agws.modelBreak = 0;
    }
    /* 0 opens the unit; 10 and 20 refresh a changed weapon; 30 and 31 close it. */
    switch (self->extFuncFlag) {
    case 0:
        x1_MenuModelUnitOpen(self, 2);
        if (x1_MenuEquipStealMaskCheck() == 0) {
            for (weaponIndex = 0; weaponIndex < 3; weaponIndex++) {
                x1_MenuModelWeaponCreate(self, 0, weaponIndex);
            }
        }
        self->extFuncFlag = 10;
        break;
    case 10:
        if (x1_MenuWork.agws.weaponChange != 0) {
            if (x1_MenuWork.agws.weaponHand >= 0) {
                if (x1_MenuWork.agws.weaponHand < 3) {
                    int hand = x1_MenuWork.agws.weaponHand;
                    short keptWeaponId = self->org->weapon[hand];
                    signed char keptHand = self->org->weaponMount[hand];

                    /*
                     * Change 1 builds the model for the new weapon, then restores the stored
                     * weapon.
                     */
                    if (x1_MenuWork.agws.weaponChange == 1) {
                        self->org->weapon[hand] = x1_MenuWork.agws.weaponId;
                        self->org->weaponMount[hand] = x1_MenuWork.agws.weaponHandKind;
                        x1_MenuModelWeaponCreate(self, 0, x1_MenuWork.agws.weaponHand);
                        self->org->weapon[hand] = keptWeaponId;
                        self->org->weaponMount[hand] = keptHand;
                    } else {
                        x1_MenuModelWeaponCreate(self, 0, x1_MenuWork.agws.weaponHand);
                    }
                    x1_MenuWork.agws.weaponChange = 0;
                }
            }
        }
        self->extFuncFlag = 20;
        /* fallthrough */
    case 20:
        if (x1_MenuWork.agws.weaponChange != 0) {
            self->extFuncFlag = 10;
        }
        break;
    case 30:
        x1_MenuModelUnitOpen(self, 1);
        self->extFuncFlag = 31;
        /* fallthrough */
    case 31:
        if (transform->transparency == 0.0f) {
            self->taskPhase = -1;
        }
        break;
    }
}

/*
 * Runs one frame of the equipment menu: the first frame carves the work
 * buffers, then pad input drives the state machine and the sub-screens update.
 */
/* Takes size bytes aligned to align from the menu work at *cursor and moves *cursor past them. */
static void *AgwsWorkCarve(void **cursor, size_t size, size_t align) {
    unsigned char *base = *cursor;
    unsigned char *record = base + ((align - (size_t)((uintptr_t)base % align)) % align);

    *cursor = record + size;
    return record;
}

/* The logic of a pass of the page: the first frame's setup, the state change, the camera, the
 * pad and the state machine of the page. */
static void AgwsLogic(void) {
    int occupiedMount[3];
    unsigned char previousWeaponHand;
    AgwsPasWork *pas;
    AgwsUnitOrg *temp_19_3;
    AgwsUnitOrg *temp_21_3;
    AgwsUnitOrg *temp_2_3;
    AgwsUnitOrg *temp_2_8;
    AgwsUnitOrg *temp_3_4;
    AgwsUnitOrg *temp_4_2;
    AgwsUnitOrg *temp_6_2;
    s16 temp_16_2;
    s16 temp_16_5;
    s16 temp_17_3;
    s16 temp_19_2;
    s16 temp_21;
    s16 temp_22;
    s16 temp_23_2;
    s16 temp_4_3;
    s32 temp_18_2;
    s32 temp_21_2;
    s32 temp_22_2;
    s32 temp_2_10;
    s32 temp_2_4;
    s32 temp_2_5;
    s32 temp_2_7;
    s32 temp_3_3;
    int temp_19;
    s8 temp_23;
    u16 temp_16_3;
    u16 temp_17_4;

    /* First frame: carve the work buffers and collect the party units. */
    if (x1_MenuWork.agws.state == 0) {
        void *workCursor;
        unsigned char *blockBase;
        unsigned short *acceptedAgws;
        AgwsNameWorkPrefix *name;
        AgwsMenuWork *menu;
        int windowIndex;
        s32 var_16;
        s32 var_17;

        windowIndex = AGWS_LIST_WINDOW_COUNT - 1;
        /*
         * The original carved the records at its own sizes (0x770, 0x450, 0x1E38, 0x5E10,
         * 0x71C, 0x1B8 and 0x1C4 bytes). They hold pointers and are larger on this host, so
         * each takes its real size, aligned for its type. Each starts idle.
         */
        workCursor = x1_MainMenuWorkEnd;
        pas = AgwsWorkCarve(&workCursor, sizeof(AgwsPasWork), _Alignof(AgwsPasWork));
        x1_AgwsPas = pas;
        pas->state = 0;
        x1_AgwsInfo = AgwsWorkCarve(&workCursor, sizeof(AgwsInfoWork), _Alignof(AgwsInfoWork));
        x1_AgwsInfo->state = 0;
        x1_AgwsSelect = AgwsWorkCarve(&workCursor, sizeof(AgwsSelectWork), _Alignof(AgwsSelectWork));
        x1_AgwsSelect->state = 0;
        x1_AgwsList = AgwsWorkCarve(&workCursor, sizeof(AgwsListWork), _Alignof(AgwsListWork));
        x1_AgwsList->state = 0;
        do {
            AgwsWinSP[windowIndex] = &x1_AgwsList->window[windowIndex];
            windowIndex--;
        } while (windowIndex >= 0);
        x1_AgwsStatus = AgwsWorkCarve(&workCursor, sizeof(AgwsStatusWork), _Alignof(AgwsStatusWork));
        x1_AgwsStatus->state = 0;
        x1_AgwsWeapon2 = AgwsWorkCarve(&workCursor, sizeof(AgwsWeapon2Work), _Alignof(AgwsWeapon2Work));
        blockBase = (unsigned char *)x1_AgwsWeapon2;
        *blockBase = 0;
        x1_AgwsSwitch = AgwsWorkCarve(&workCursor, sizeof(AgwsSwitchWork), _Alignof(AgwsSwitchWork));
        x1_AgwsSwitch->state = 0;
        x1_AgwsFace = AgwsWorkCarve(&workCursor, sizeof(AgwsFaceWork), _Alignof(AgwsFaceWork));
        x1_AgwsFace->state = 0;
        x1_AgwsName = AgwsWorkCarve(&workCursor, sizeof(AgwsNameWorkPrefix), _Alignof(AgwsNameWorkPrefix));
        name = x1_AgwsName;
        name->state = 0;
        x1_MenuWorkEndCheck();
        var_17 = 0;
        x1_MenuWork.agws.agwsCount = 0;
        var_16 = AGWS_FIRST_UNIT_ID;
        acceptedAgws = AgwsNo;
        for (; var_16 < AGWS_UNIT_ID_END; var_16++) {
            if (x1_PartyTakeAgwsCheck(var_16) != 0) {
                var_17 += 1;
                *acceptedAgws++ = (unsigned short)var_16;
                x1_MenuWork.agws.agwsCount++;
            }
        }
        for (; var_17 < AGWS_UNIT_MAX; var_17++)
            AgwsNo[var_17] = 0;
        x1_MenuWork.agws.chrNo = (s16)AgwsNo[0];
        x1_MenuAgwsParaSet((s32)(s16)AgwsNo[0], 0);
        x1_MenuAgwsCameraSet();
        x1_MenuModelMemorySet(AGWS_MODEL_MEMORY_ID);
        x1_MenuModelMenuMotionLoad();
        x1_MenuModelOut[0] = 0;
        x1_MenuKeepSelectReset();
        menu = &x1_MenuWork.agws;
        menu->state = 0;
        menu->flags = 0;
        menu->pendingState = AGWS_STATE_SELECT;
        menu->transitionTicks = AGWS_WAIT_SWITCH;
    }
    if (x1_MenuWork.agws.state != x1_MenuWork.agws.pendingState) {
        x1_MenuWork.agws.state = x1_MenuWork.agws.pendingState;
        x1_MenuWork.agws.flags |= MENU_FLAG_ENTER;
        x1_MenuWork.agws.commandState = x1_MenuWork.agws.pendingState;
    } else {
        x1_MenuWork.agws.flags &= ~MENU_FLAG_ENTER;
    }
    if (x1_MenuWork.agws.transitionTicks != 0) {
        x1_MenuWork.agws.transitionTicks = x1_MenuWork.agws.transitionTicks + 0xFF;
    }
    x1_MenuAgwsCameraMove();
    switch (x1_MenuWork.agws.state) {
    /*
     * Unit select: the d-pad moves between units, circle opens the command list, cross closes the
     * menu.
     */
    case AGWS_STATE_SELECT:
        if (x1_MenuWork.agws.transitionTicks == 0) {
            if (x1_PadData.mappedRepeat & (PAD_UP | PAD_RIGHT | PAD_DOWN | PAD_LEFT)) {
                switch (x1_PadData.mappedRepeat) {
                case PAD_UP: x1_MenuWork.agws.selectedAgws -= 2; break;
                case PAD_DOWN: x1_MenuWork.agws.selectedAgws += 2; break;
                case PAD_LEFT: x1_MenuWork.agws.selectedAgws--; break;
                case PAD_RIGHT: x1_MenuWork.agws.selectedAgws++; break;
                }
                {
                    AgwsMenuWork *selectionMenu = &x1_MenuWork.agws;
                    if (selectionMenu->selectedAgws < 0) {
                        int lastAgws = (unsigned char)selectionMenu->agwsCount - 1;
                        selectionMenu->selectedAgws = lastAgws;
                    }
                    if (selectionMenu->selectedAgws >= selectionMenu->agwsCount) {
                        selectionMenu->selectedAgws = 0;
                    }
                    selectionMenu->chrNo = AgwsNo[selectionMenu->selectedAgws];
                }
                x1_xglSoundEffectNormalID(SE_CURSOR, 0);
            }
            if (x1_PadData.half_2a & PAD_CIRCLE) {
                x1_MenuWork.agws.pendingState = AGWS_STATE_COMMAND;
                x1_MenuWork.agws.transitionTicks = AGWS_WAIT_COMMAND;
                x1_MenuWork.agws.weaponHand = 0;
                x1_MenuWork.agws.equipSlot = 0;
                x1_MenuWork.agws.selectedIndex = 0;
                x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                x1_MenuModelCreate(x1_MenuModelOut, x1_MenuWork.agws.chrNo);
                x1_MenuModelExtFuncSet(x1_MenuModelOut[0], x1_MenuAgwsModelMain, 0);
                x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
            }
            if (x1_PadData.half_2a & PAD_CROSS) {
                x1_MenuWork.agws.pendingState = (u8)AGWS_STATE_CLOSE;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            }
        }
        break;
    /*
     * Command list: L1 and R1 switch units, circle opens the highlighted command, cross returns to
     * unit select.
     */
    case AGWS_STATE_COMMAND:
        if (x1_MenuWork.agws.transitionTicks == 0) {
            if (x1_PadData.half_28 & (PAD_L2 | PAD_R2))
                break;
            if (x1_PadData.half_2a & (PAD_L1 | PAD_R1)) {
                unsigned short character;
                switch (x1_PadData.half_2a) {
                case PAD_L1: x1_MenuWork.agws.selectedAgws--; break;
                case PAD_R1: x1_MenuWork.agws.selectedAgws++; break;
                }
                if (x1_MenuWork.agws.selectedAgws < 0)
                    x1_MenuWork.agws.selectedAgws = x1_MenuWork.agws.selectedAgws + x1_MenuWork.agws.agwsCount;
                else if (x1_MenuWork.agws.selectedAgws >= x1_MenuWork.agws.agwsCount)
                    x1_MenuWork.agws.selectedAgws = x1_MenuWork.agws.selectedAgws - x1_MenuWork.agws.agwsCount;
                x1_MenuWork.agws.modelBreak = 1;
                x1_MenuWork.agws.weaponHand = 0;
                character = AgwsNo[x1_MenuWork.agws.selectedAgws];
                x1_MenuWork.agws.equipSlot = 0;
                x1_MenuWork.agws.chrNo = character;
                x1_MenuWork.agws.selectedIndex = 0;
                x1_MenuAgwsParaSet((short)character, 0);
                x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                x1_MenuKeepSelectReset();
                x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SCROLL;
            } else {
                int nextCursor = x1_MenuSelectMove(x1_MenuWork.agws.reserveCursor, 3, 0);
                if (x1_MenuWork.agws.reserveCursor != nextCursor) {
                    x1_MenuWork.agws.reserveCursor = nextCursor;
                } else if (x1_MenuModelOut[0] != 0) {
                    if (x1_PadData.half_2a & PAD_CIRCLE) {
                        if (x1_MenuMainAgwsCheck(x1_MenuWork.agws.chrNo) != 0) {
                            int reserve = x1_MenuWork.agws.reserveCursor;
                            if (reserve != 2) {
                                if (reserve < 3) {
                                    if (reserve >= 0)
                                        x1_MenuWork.agws.pendingState = AGWS_STATE_EQUIP;
                                }
                            } else {
                                x1_MenuWork.agws.pendingState = AGWS_STATE_PILOT_LIST;
                            }
                            x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                            if (x1_MenuCursorKeepCheck() == 0) {
                                x1_MenuWork.agws.weaponHand = 0;
                                x1_MenuWork.agws.equipSlot = 0;
                            }
                            x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                        } else {
                            x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                        }
                    } else if (x1_PadData.half_2a & PAD_CROSS) {
                        x1_MenuWork.agws.pendingState = AGWS_STATE_SELECT;
                        x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                        x1_MenuKeepSelectReset();
                        x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                    }
                }
            }
            if (x1_MenuModelOut[0] == 0) {
                x1_MenuModelCreate(x1_MenuModelOut, x1_MenuWork.agws.chrNo);
                x1_MenuModelExtFuncSet(x1_MenuModelOut[0], x1_MenuAgwsModelMain, 0);
            }
        }
        x1_MenuWork.agws.menuSelection = 1;
        break;
    /*
     * Equipment slots: the d-pad moves between hands and slots, circle opens a list or removes the
     * part, cross returns to the command list.
     */
    case AGWS_STATE_EQUIP:
        if (x1_MenuWork.agws.flags & 1 & 0xFF) {
            x1_MenuWork.agws.weaponId = 0;
            x1_MenuWork.agws.ammoId = 0;
            x1_MenuWork.agws.accessoryId = 0;
        }
        if (x1_MenuWork.agws.transitionTicks == 0) {
            temp_16_3 = x1_PadData.mappedRepeat;
            if (temp_16_3 == PAD_UP) {
                temp_6_2 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                previousWeaponHand = x1_MenuWork.agws.weaponHand;
                if (x1_MenuWork.agws.weaponHand == 3) {
                    if (x1_MenuWork.agws.equipSlot == 0) {
                        if (x1_MenuBulletCheck(temp_6_2->accessoryId[0], -1) != 0) {
                            x1_MenuWork.agws.equipSlot = 1;
                        } else {
                            x1_MenuWork.agws.equipSlot = 0;
                        }
                        x1_MenuWork.agws.weaponHand = 2;
                    } else {
                        x1_MenuWork.agws.equipSlot--;
                    }
                    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                } else if (x1_MenuWork.agws.equipSlot == 1) {
                    x1_MenuWork.agws.equipSlot = 0;
                    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                } else if (x1_MenuWork.agws.weaponHand == 0) {
                    if (x1_PadData.mappedPressed == temp_16_3) {
                        x1_MenuWork.agws.weaponHand = 3;
                        x1_MenuWork.agws.equipSlot = 2;
                    }
                } else {
                    temp_3_3 = previousWeaponHand - 1;
                    x1_MenuWork.agws.weaponHand = (s8)temp_3_3;
                    if (x1_MenuBulletCheck(temp_6_2->weaponId[x1_MenuWork.agws.weaponHand], -1) != 0) {
                        x1_MenuWork.agws.equipSlot = (s8)1;
                    }
                    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                }
            }
            temp_17_4 = x1_PadData.mappedRepeat;
            if (temp_17_4 == PAD_DOWN) {
                temp_4_2 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                if (x1_MenuWork.agws.weaponHand == 3) {
                    if (x1_MenuWork.agws.equipSlot == 2) {
                        if (x1_PadData.mappedPressed == temp_17_4) {
                            x1_MenuWork.agws.equipSlot = 0;
                            x1_MenuWork.agws.weaponHand = 0;
                        }
                    } else {
                        x1_MenuWork.agws.equipSlot = x1_MenuWork.agws.equipSlot + 1;
                        x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                    }
                } else {
                    if (x1_MenuWork.agws.equipSlot == 0 &&
                        (temp_2_10 = x1_MenuBulletCheck(temp_4_2->weaponId[x1_MenuWork.agws.weaponHand], -1)) == 1) {
                        x1_MenuWork.agws.equipSlot = (s8)temp_2_10;
                    } else {
                        x1_MenuWork.agws.equipSlot = (s8)0;
                        x1_MenuWork.agws.weaponHand = (s8)(x1_MenuWork.agws.weaponHand + 1);
                    }
                    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                }
            }
            if (x1_PadData.half_2a == PAD_CIRCLE) {
                if (x1_MenuWork.agws.reserveCursor == 0) {
                    if (x1_MenuWork.agws.weaponHand != 3) {
                        if (x1_MenuWork.agws.equipSlot == 0) {
                            AgwsMenuWork *selectionMenu = &x1_MenuWork.agws;
                            unsigned char nextState = 0x42;
                            selectionMenu->selectedWeapon = -1;
                            selectionMenu->pendingState = nextState;
                            selectionMenu->selectedIndex = 0;
                        } else {
                            x1_MenuWork.agws.pendingState = AGWS_STATE_AMMO_LIST;
                            x1_MenuWork.agws.selectedAmmo = -1;
                        }
                    } else {
                        x1_MenuWork.agws.pendingState = AGWS_STATE_ACCESSORY_LIST;
                        x1_MenuWork.agws.selectedAccessory = -1;
                    }
                    x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                } else {
                    temp_3_4 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                    if (x1_MenuWork.agws.weaponHand != 3) {
                        if (x1_MenuWork.agws.equipSlot != 1) {
                            temp_18_2 = x1_MenuRWeaponCheck2(temp_3_4->weaponId[x1_MenuWork.agws.weaponHand]);
                            temp_3_4->weaponId[x1_MenuWork.agws.weaponHand] = 0;
                            temp_3_4->hand[x1_MenuWork.agws.weaponHand] = 0;
                            if (temp_18_2 != 0) {
                                x1_dataWpnBoxInc(temp_18_2);
                            }
                            x1_MenuWork.agws.weaponChange = 1;
                            temp_16_5 = temp_3_4->ammoId[x1_MenuWork.agws.weaponHand];
                            temp_3_4->ammoId[x1_MenuWork.agws.weaponHand] = 0;
                            if ((x1_MenuBulletCheck(temp_18_2, -1) != 0) && (temp_16_5 != 0)) {
                                if ((((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(temp_18_2))->defaultAmmoId != temp_16_5) ||
                                    (x1_dataBltBoxChk(temp_16_5) == 0)) {
                                    x1_dataBltBoxInc(temp_16_5);
                                }
                            }
                        }
                    } else {
                        int accessorySlot = x1_MenuWork.agws.equipSlot;
                        temp_4_3 = temp_3_4->accessoryId[accessorySlot];
                        temp_3_4->accessoryId[accessorySlot] = 0;
                        if (temp_4_3 != 0) {
                            x1_dataAccBoxInc(temp_4_3);
                        }
                    }
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    x1_xglSoundEffectNormalID(AGWS_SE_REMOVE, 0);
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                if (x1_MenuCursorKeepCheck() == 0) {
                    x1_MenuWork.agws.reserveCursor = 0;
                }
                x1_MenuWork.agws.pendingState = AGWS_STATE_COMMAND;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            }
        }
        break;
    /*
     * Mount position: circle opens the weapon list for the chosen position, cross returns to
     * equipment.
     */
    case AGWS_STATE_WEAPON_MOUNT:
        if (x1_MenuWork.agws.flags & 1 & 0xFF) {
            AgwsUnitOrg *org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
            int hand;
            int position;

            x1_MenuWork.agws.nameRow = 0;
            for (hand = 0; hand < 3; hand++) {
                if (hand == x1_MenuWork.agws.weaponHand)
                    occupiedMount[hand] = 0;
                else
                    occupiedMount[hand] = x1_OptMntToWpnPos(org->hand[hand]);
            }
            /* Collect the mount positions that no other hand uses. */
            for (position = 1; position < 6; position++) {
                for (hand = 0; hand < 3; hand++) {
                    if (occupiedMount[hand] == position)
                        break;
                }
                if (hand == 3) {
                    x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.nameRow] = position;
                    x1_MenuWork.agws.nameRow++;
                    x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.nameRow] = 0;
                }
            }
        }
        if (x1_MenuWork.agws.transitionTicks == 0) {
            x1_MenuWork.agws.selectedIndex = (s8)x1_MenuSelectMove(x1_MenuWork.agws.selectedIndex, x1_MenuWork.agws.nameRow, 0);
            if (x1_PadData.half_2a & PAD_CROSS) {
                x1_MenuWork.agws.pendingState = (u8)AGWS_STATE_EQUIP;
                x1_MenuWork.agws.transitionTicks = (u8)AGWS_WAIT_SWITCH;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            }
            if (x1_PadData.half_2a & PAD_CIRCLE) {
                x1_MenuWork.agws.pendingState = AGWS_STATE_WEAPON_LIST;
                x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                x1_xglSoundEffectNormalID(SE_DECIDE, 0);
            }
        }
        break;
    /*
     * Weapon list: the cursor previews each weapon on the selected hand, circle equips it, cross
     * returns to the mount position.
     */
    case AGWS_STATE_WEAPON_LIST:
        if (x1_MenuWork.agws.flags & 1 & 0xFF) {
            x1_MenuAgwsListMake_Wpn();
            x1_MenuWork.agws.selectedWeapon = -1;
            x1_MenuWork.agws.weaponId = 0;
        } else if (x1_MenuWork.agws.transitionTicks == 0) {
            temp_19 = x1_WindowSPSelect(AgwsWinSP[0], x1_PadData.mappedRepeat);
            x1_WindowSPKeepSelect(AgwsWinSP[0],
                               &x1_MenuKeepSelect[x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex] * 5 - 5]);
            if (x1_MenuWork.agws.selectedWeapon != temp_19) {
                temp_2_3 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                x1_MenuWork.agws.selectedWeapon = (s8)temp_19;
                temp_2_4 = x1_MenuSortGet(0, x1_MenuWork.agws.selectedWeapon);
                x1_MenuWork.agws.weaponId = (s16)temp_2_4;
                temp_2_5 = x1_MenuWeaponEquipPosCheck(x1_MenuWork.agws.chrNo, (s16)temp_2_4,
                                                   (s32)x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex],
                                                   x1_MenuWork.agws.weaponHand);
                x1_MenuWork.agws.weaponHandKind = (short)temp_2_5;
                if (x1_MenuWork.agws.weaponHandKind != 0) {
                    temp_23 = temp_2_3->hand[x1_MenuWork.agws.weaponHand];
                    temp_22 = temp_2_3->weaponId[x1_MenuWork.agws.weaponHand];
                    temp_21 = temp_2_3->ammoId[x1_MenuWork.agws.weaponHand];
                    temp_2_3->weaponId[x1_MenuWork.agws.weaponHand] = x1_MenuWork.agws.weaponId;
                    temp_2_3->hand[x1_MenuWork.agws.weaponHand] = x1_MenuWork.agws.weaponHandKind;
                    if (temp_2_3->weaponId[x1_MenuWork.agws.weaponHand] != 0) {
                        temp_2_3->ammoId[x1_MenuWork.agws.weaponHand] = ((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(x1_MenuWork.agws.weaponId))->defaultAmmoId;
                    } else {
                        temp_2_3->ammoId[x1_MenuWork.agws.weaponHand] = 0;
                    }
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 1);
                    temp_2_3->ammoId[x1_MenuWork.agws.weaponHand] = temp_21;
                    temp_2_3->weaponId[x1_MenuWork.agws.weaponHand] = temp_22;
                    temp_2_3->hand[x1_MenuWork.agws.weaponHand] = temp_23;
                    x1_MenuWork.agws.weaponChange = 1;
                } else {
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    x1_MenuWork.agws.weaponChange = 2;
                }
                x1_MenuWork.agws.selectedWeapon = (s8)temp_19;
            }
            if ((x1_PadData.half_2a == PAD_CIRCLE) && (x1_MenuWork.agws.selectedWeapon >= 0)) {
                temp_2_7 = x1_MenuWeaponEquipPosCheck(x1_MenuWork.agws.chrNo, x1_MenuWork.agws.weaponId,
                                                   (s32)x1_MenuWork.agws.weaponSlot[x1_MenuWork.agws.selectedIndex],
                                                   x1_MenuWork.agws.weaponHand);
                if (temp_2_7 != 0) {
                    temp_2_8 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                    temp_21_2 = x1_MenuRWeaponCheck2(temp_2_8->weaponId[x1_MenuWork.agws.weaponHand]);
                    temp_19_2 = temp_2_8->ammoId[x1_MenuWork.agws.weaponHand];
                    temp_2_8->weaponId[x1_MenuWork.agws.weaponHand] = x1_MenuRWeaponCheck(x1_MenuWork.agws.weaponId, temp_2_7);
                    temp_2_8->hand[x1_MenuWork.agws.weaponHand] = temp_2_7;
                    temp_2_8->ammoId[x1_MenuWork.agws.weaponHand] = ((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(x1_MenuWork.agws.weaponId))->defaultAmmoId;
                    if (temp_21_2 != 0) {
                        x1_dataWpnBoxInc(temp_21_2);
                    }
                    x1_dataWpnBoxDec(x1_MenuWork.agws.weaponId);
                    if (temp_19_2 != 0) {
                        if (x1_MenuBulletCheck(temp_21_2, -1) != 0) {
                            if (((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(temp_21_2))->defaultAmmoId == temp_19_2) {
                                if (x1_dataBltBoxChk(temp_19_2) == 0) {
                                    x1_dataBltBoxInc(temp_19_2);
                                }
                            } else {
                                x1_dataBltBoxInc(temp_19_2);
                            }
                        }
                    }
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    x1_MenuWork.agws.pendingState = AGWS_STATE_EQUIP;
                    x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                    x1_xglSoundEffectNormalID(AGWS_SE_EQUIP, 0);
                } else {
                    x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                }
            }
            if (x1_PadData.half_2a == PAD_CROSS) {
                x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                x1_MenuWork.agws.pendingState = AGWS_STATE_WEAPON_MOUNT;
                x1_MenuWork.agws.weaponChange = 2;
                x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                if (x1_MenuCursorKeepCheck() == 0) {
                    x1_MenuWork.agws.selectedIndex = 0;
                }
                {
                    int savedSelection;
                    for (savedSelection = 0; savedSelection < 8; savedSelection++)
                        x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[savedSelection * 5]);
                }
            }
        }
        break;
    /*
     * Ammo list: the cursor previews each ammo type, circle equips it, cross returns to equipment.
     */
    case AGWS_STATE_AMMO_LIST:
        if (x1_MenuWork.agws.flags & 1 & 0xFF) {
            AgwsUnitOrg *org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
            x1_MenuWork.agws.weaponId = org->weaponId[x1_MenuWork.agws.weaponHand];
            x1_MenuAgwsListMake_Gun();
            x1_MenuWork.agws.selectedAmmo = -1;
        } else if (x1_MenuWork.agws.transitionTicks == 0) {
            int selection = x1_WindowSPSelect(AgwsWinSP[0], x1_PadData.mappedRepeat);
            x1_WindowSPKeepSelect(AgwsWinSP[0], &x1_MenuKeepSelect[0x1E]);
            if (x1_MenuWork.agws.selectedAmmo != selection) {
                AgwsUnitOrg *org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                x1_MenuWork.agws.selectedAmmo = selection;
                x1_MenuWork.agws.ammoId = x1_MenuSortGet(0, x1_MenuWork.agws.selectedAmmo);
                if (x1_MenuBulletCheck(x1_MenuWork.agws.weaponId, x1_MenuWork.agws.ammoId) != 0) {
                    short previousAmmo = org->ammoId[x1_MenuWork.agws.weaponHand];
                    org->ammoId[x1_MenuWork.agws.weaponHand] = x1_MenuWork.agws.ammoId;
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 1);
                    org->ammoId[x1_MenuWork.agws.weaponHand] = previousAmmo;
                } else {
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                }
            }
            if (x1_PadData.half_2a & PAD_CIRCLE) {
                if (x1_MenuBulletCheck(x1_MenuWork.agws.weaponId, x1_MenuWork.agws.ammoId) != 0) {
                    AgwsUnitOrg *org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                    short previousAmmo = org->ammoId[x1_MenuWork.agws.weaponHand];
                    short weapon;
                    org->ammoId[x1_MenuWork.agws.weaponHand] = x1_MenuWork.agws.ammoId;
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    if (previousAmmo != 0) {
                        weapon = org->weaponId[x1_MenuWork.agws.weaponHand];
                        if (weapon != 0) {
                            if (((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(weapon))->defaultAmmoId != previousAmmo || x1_dataBltBoxChk(previousAmmo) == 0)
                                x1_dataBltBoxInc(previousAmmo);
                        } else {
                            x1_dataBltBoxInc(previousAmmo);
                        }
                    }
                    if (x1_MenuWork.agws.ammoId != 0) {
                        weapon = org->weaponId[x1_MenuWork.agws.weaponHand];
                        if (weapon != 0 && ((WeaponWaglData *)X1_OVERLAY_CALL(1, x1_dataWpnGet)(weapon))->defaultAmmoId != x1_MenuWork.agws.ammoId)
                            x1_dataBltBoxDec(x1_MenuWork.agws.ammoId);
                    }
                    x1_MenuWork.agws.pendingState = AGWS_STATE_EQUIP;
                    x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                    x1_xglSoundEffectNormalID(AGWS_SE_EQUIP, 0);
                } else {
                    x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                }
            }
            if (x1_PadData.half_2a & PAD_CROSS) {
                x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                x1_MenuWork.agws.pendingState = AGWS_STATE_EQUIP;
                x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[0x1E]);
            }
        }
        break;
    /*
     * Accessory list: the cursor previews each accessory, circle equips it, cross returns to
     * equipment.
     */
    case AGWS_STATE_ACCESSORY_LIST:
        if (x1_MenuWork.agws.flags & 1 & 0xFF) {
            x1_MenuAgwsListMake_Acc();
            x1_MenuWork.agws.selectedAccessory = -1;
        } else if (x1_MenuWork.agws.transitionTicks == 0) {
            signed char selection = x1_WindowSPSelect(AgwsWinSP[0], x1_PadData.mappedRepeat);
            unsigned short buttons;
            x1_WindowSPKeepSelect(AgwsWinSP[0], &x1_MenuKeepSelect[0x23]);
            if (x1_MenuWork.agws.selectedAccessory != selection) {
                x1_MenuWork.agws.selectedAccessory = selection;
                x1_MenuWork.agws.accessoryId = x1_MenuSortGet(0, selection);
                if (x1_MenuAccessoryEquipCheck(x1_MenuWork.agws.chrNo, x1_MenuWork.agws.accessoryId, x1_MenuWork.agws.equipSlot) !=
                    0) {
                    AgwsUnitOrg *org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                    short previousAccessory = org->accessoryId[x1_MenuWork.agws.equipSlot];
                    org->accessoryId[x1_MenuWork.agws.equipSlot] = x1_MenuWork.agws.accessoryId;
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 1);
                    org->accessoryId[x1_MenuWork.agws.equipSlot] = previousAccessory;
                } else {
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                }
            }
            if (x1_MenuWork.agws.selectedAccessory >= 0 && x1_PadData.half_2a == PAD_CIRCLE) {
                if (x1_MenuAccessoryEquipCheck(x1_MenuWork.agws.chrNo, x1_MenuWork.agws.accessoryId, x1_MenuWork.agws.equipSlot) !=
                    0) {
                    AgwsUnitOrg *org = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.agws.chrNo);
                    short previousAccessory = org->accessoryId[x1_MenuWork.agws.equipSlot];
                    org->accessoryId[x1_MenuWork.agws.equipSlot] = x1_MenuWork.agws.accessoryId;
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    if (previousAccessory != 0)
                        x1_dataAccBoxInc(previousAccessory);
                    x1_dataAccBoxDec(x1_MenuWork.agws.accessoryId);
                    x1_MenuWork.agws.pendingState = AGWS_STATE_EQUIP;
                    x1_xglSoundEffectNormalID(AGWS_SE_EQUIP, 0);
                } else {
                    x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                }
            }
            buttons = x1_PadData.half_2a;
            if (buttons == PAD_CROSS) {
                x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                x1_MenuWork.agws.pendingState = buttons;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[0x23]);
            }
        }
        break;
    /*
     * Pilot list: circle assigns or removes the pilot for this unit, cross returns to the command
     * list.
     */
    case AGWS_STATE_PILOT_LIST:
        if (x1_MenuWork.agws.flags & 1 & 0xFF) {
            x1_MenuAgwsListMake_Pilot();
        } else {
            if (x1_MenuWork.agws.transitionTicks == 0) {
                x1_MenuWork.agws.listSelect = (s8)x1_WindowSPSelect(AgwsWinSP[0], x1_PadData.mappedRepeat);
                x1_WindowSPKeepSelect(AgwsWinSP[0], x1_MenuKeepSelect + 0x28);
                temp_22_2 = x1_MenuAgwsPilotCheck(x1_MenuWork.agws.chrNo);
                temp_23_2 = x1_MenuSortGet(0, x1_MenuWork.agws.listSelect);
                temp_21_3 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(temp_22_2);
                temp_19_3 = X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(temp_23_2);
                temp_17_3 = temp_21_3->agwsId;
                temp_16_2 = temp_19_3->agwsId;
                temp_21_3->agwsId = 0;
                temp_19_3->agwsId = x1_MenuWork.agws.chrNo;
                x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 1);
                temp_19_3->agwsId = temp_16_2;
                temp_21_3->agwsId = temp_17_3;
                if (x1_PadData.half_2a & PAD_CIRCLE) {
                    if (temp_22_2 == 0) {
                        if (temp_19_3->agwsId == 0) {
                            temp_19_3->agwsId = x1_MenuWork.agws.chrNo;
                            x1_xglSoundEffectNormalID(AGWS_SE_PILOT_SET, 0);
                            x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                        } else {
                            x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                        }
                    } else if (temp_22_2 == temp_23_2) {
                        temp_19_3->agwsId = 0;
                        x1_xglSoundEffectNormalID(AGWS_SE_PILOT_REMOVE, 0);
                        x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    } else {
                        if (temp_19_3->agwsId == 0) {
                            temp_19_3->agwsId = x1_MenuWork.agws.chrNo;
                            temp_21_3->agwsId = 0;
                            x1_xglSoundEffectNormalID(AGWS_SE_PILOT_SET, 0);
                            x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                        } else {
                            x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                        }
                    }
                    x1_MenuAgwsListMake_Pilot();
                }
                if (x1_PadData.half_2a & PAD_CROSS) {
                    x1_MenuAgwsParaSet(x1_MenuWork.agws.chrNo, 0);
                    x1_MenuWork.agws.pendingState = AGWS_STATE_COMMAND;
                    x1_MenuWork.agws.transitionTicks = AGWS_WAIT_SWITCH;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                    if (x1_MenuCursorKeepCheck() == 0) {
                        x1_MenuWork.agws.reserveCursor = 0;
                    }
                    x1_WindowSPKeepSelectCheck(x1_MenuKeepSelect + 0x28);
                }
            } else {
                x1_MenuWork.agws.listSelect = (s8)x1_WindowSPSelect(AgwsWinSP[0], 0U);
                x1_WindowSPKeepSelect(AgwsWinSP[0], x1_MenuKeepSelect + 0x28);
            }
        }
        break;
    /* Close: start the closing transition, wait for it, then leave the menu. */
    case AGWS_STATE_CLOSE:
        x1_MenuWork.agws.state = (u8)AGWS_STATE_CLOSE_WAIT;
        x1_MenuWork.agws.pendingState = (u8)AGWS_STATE_CLOSE_WAIT;
        x1_MenuWork.agws.transitionTicks = (u8)AGWS_WAIT_LEAVE;
        /* fallthrough */
    case AGWS_STATE_CLOSE_WAIT:
        if (x1_MenuWork.agws.transitionTicks != 0)
            break;
        x1_MenuWork.agws.state = (u8)AGWS_STATE_EXIT;
        /* fallthrough */
    case AGWS_STATE_EXIT:
        x1_ChangeTopLevel(0);
        x1_MenuModelAllBreak();
        break;
    }
}

/*
 * One frame of the page. A draw run (main/step_loop.h) runs no logic: it shows the camera and
 * draws every part of the page where the last pass left it, with what slides at the part of the
 * step reached.
 */
void x1_MenuAgws(void) {
    if (x1_StepDrawRun)
        x1_MenuAgwsCameraMove();
    else
        AgwsLogic();
    /* Update the sub-screens for this frame. */
    x1_AgwsPasMain();
    x1_AgwsInfoMain();
    x1_AgwsSelectMain();
    x1_AgwsListMain();
    x1_AgwsStatusMain();
    x1_AgwsWeapon2Main();
    x1_AgwsSwitchMain();
    x1_AgwsFaceMain();
    x1_AgwsNameMain();
    /* Debug text overlay with the current menu values. */
    x1_xglFontDebugPrintf(0, 0x38, x1_agwsTitleText);
    x1_xglFontDebugHex(0, 0x48, x1_MenuWork.agws.state, 2);
    x1_xglFontDebugHex(0, 0x60, x1_MenuWork.agws.menuSelection, 2);
    x1_xglFontDebugHex(0, 0x68, x1_MenuWork.agws.selectedAgws, 2);
    x1_xglFontDebugHex(0, 0x70, x1_MenuWork.agws.listKind, 1);
    x1_xglFontDebugHex(0, 0x78, x1_MenuWork.agws.reserveCursor, 2);
    x1_xglFontDebugHex(0, 0x80, x1_MenuWork.agws.weaponHand, 2);
    x1_xglFontDebugHex(0, 0x88, x1_MenuWork.agws.equipSlot, 2);
    x1_xglFontDebugHex(0, 0x90, x1_MenuWork.agws.agwsCount, 1);
    x1_xglFontDebugPrintf(0x40, 0x50, x1_paddedNumberFormat, x1_MenuWork.agws.selectedWeapon);
    x1_xglFontDebugPrintf(0x40, 0x58, x1_paddedNumberFormat, x1_MenuWork.agws.selectedAmmo);
    x1_xglFontDebugPrintf(0x40, 0x60, x1_paddedNumberFormat, x1_MenuWork.agws.selectedAccessory);
    x1_xglFontDebugPrintf(0x40, 0x68, x1_paddedNumberFormat, x1_MenuWork.agws.listSelect);
    x1_xglFontDebugPrintf(0x40, 0x78, x1_equipPosFormat, x1_MenuWork.agws.pilotId);
}

/*
 * 1 while the page can run as a draw run (main/step_loop.h): every part of it is past its setup.
 * The list window draws in a draw run in every state of the list, the states that set the list
 * up only have it hidden.
 */
int x1_MenuAgwsDrawable(void) {
    if (x1_MenuWork.agws.state == 0 || x1_MenuWork.agws.state == AGWS_STATE_EXIT)
        return 0;
    return x1_AgwsPas != 0 && x1_AgwsPas->state == AGWS_PAS_SLIDE && x1_AgwsInfo != 0 && x1_AgwsInfo->state == 2 &&
           x1_AgwsSelect != 0 && x1_AgwsSelect->state == 2 && x1_AgwsList != 0 && x1_AgwsList->state != 0 &&
           x1_AgwsStatus != 0 && x1_AgwsStatus->state == AGWS_STATUS_SLIDE &&
           x1_AgwsWeapon2 != 0 && x1_AgwsWeapon2->panels.state == AGWS_WEAPON2_MAIN && x1_AgwsSwitch != 0 &&
           x1_AgwsSwitch->state == 2 && x1_AgwsFace != 0 && x1_AgwsFace->state == 2 && x1_AgwsName != 0 &&
           x1_AgwsName->state != 0;
}

const char x1_equipPosFormat[16] = "equip_pos %4d";

const char x1_infoClearText[8] = "";

char x1_leftAltText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_LEFT_ALT_TEXT);

char x1_rightAltText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_RIGHT_ALT_TEXT);

char x1_leftArmText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_LEFT_ARM_TEXT);

char x1_rightArmText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_RIGHT_ARM_TEXT);

char x1_menuAgwsParaSetYesNoText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_MENU_AGWS_PARA_SET_YES_NO_TEXT);

char x1_okayQuestionText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_OKAY_QUESTION_TEXT);

char x1_menuWindowTitleText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_MENU_WINDOW_TITLE_TEXT);

char x1_selectWindowTitleText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_SELECT_WINDOW_TITLE_TEXT);

const char x1_emptyMessageText[8] = "";

const AgwsWeapon2MountSide x1_weapon2MountSideTable[2] = {{.icon = {799, 800}}, {.icon = {0, 0}}};

/* Text: {reset}AGWS */
char x1_agwsTitleText[8] = "\013AGWS";

char x1_paddedNumberFormat[4] = "%4d";

AgwsInfoWork *x1_AgwsInfo = 0;

AgwsSelectWork *x1_AgwsSelect = 0;

AgwsWeapon2Work *x1_AgwsWeapon2 = 0;

AgwsNameWorkPrefix *x1_AgwsName = 0;

AgwsWeapon2MountRow x1_weapon2MountRowTable[1] = {{{0x031c, 0x031e, 0x031d}}};

/* TEXT: cells of the tables of this file that x1_text_mount fills. */
static const X1TextCell x1_text_cells[] = {
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[0], X1_TEXT_MAIN_MENU_AGWS_NAME_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[1], X1_TEXT_MAIN_MENU_AGWS_EQUIP_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[2], X1_TEXT_MAIN_MENU_AGWS_UNEQUIP_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[3], X1_TEXT_MAIN_MENU_AGWS_PILOT_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[4], X1_TEXT_MAIN_MENU_AGWS_LIST_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[5], X1_TEXT_MAIN_MENU_AGWS_RIGHT_ARM_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[6], X1_TEXT_MAIN_MENU_AGWS_LEFT_ARM_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[7], X1_TEXT_MAIN_MENU_AGWS_RIGHT_SHOULDER_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[8], X1_TEXT_MAIN_MENU_AGWS_LEFT_SHOULDER_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[9], X1_TEXT_MAIN_MENU_AGWS_RIGHT_ALT_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[10], X1_TEXT_MAIN_MENU_AGWS_LEFT_ALT_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[11], X1_TEXT_MAIN_MENU_AGWS_AMMO_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[12], X1_TEXT_MAIN_MENU_AGWS_ACCESSORY_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[13], X1_TEXT_MAIN_MENU_AGWS_ASSIGN_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[14], X1_TEXT_MAIN_MENU_AGWS_REMOVE_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[15], X1_TEXT_MAIN_MENU_AGWS_ENGINE_UNIT_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg00_0_0036D940[16], X1_TEXT_MAIN_MENU_AGWS_ASSIGN_PILOT_COMMAND_LABEL),
    X1_TEXT_POINTER_CELL(msg_10[0], X1_TEXT_MAIN_MENU_AGWS_PARA_SET_FHP_TEXT),
    X1_TEXT_POINTER_CELL(msg_10[1], X1_TEXT_MAIN_DPOW_TEXT),
    X1_TEXT_POINTER_CELL(msg_10[2], X1_TEXT_MAIN_PARM_TEXT),
    X1_TEXT_POINTER_CELL(msg_10[3], X1_TEXT_MAIN_EARM_TEXT),
    X1_TEXT_POINTER_CELL(msg_10[4], X1_TEXT_MAIN_AGL_TEXT),
    X1_TEXT_POINTER_CELL(msg_10[5], X1_TEXT_MAIN_WAG_TEXT),
    X1_TEXT_POINTER_CELL(msg_10[6], X1_TEXT_MAIN_MENU_AGWS_PARA_SET_WEIGHT_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036D988[0], X1_TEXT_MAIN_MENU_AGWS_SELECT_PROMPT_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036D990[0], X1_TEXT_MAIN_MENU_AGWS_EQUIP_HELP_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036D990[1], X1_TEXT_MAIN_MENU_AGWS_UNEQUIP_HELP_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036D990[2], X1_TEXT_MAIN_MENU_AGWS_ASSIGN_HELP_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036D990[3], X1_TEXT_MAIN_MENU_AGWS_VIEW_HELP_TEXT),
    X1_TEXT_POINTER_CELL(msg02_3_0036D9A0[0], X1_TEXT_MAIN_MENU_AGWS_RIGHT_ARM_LABEL),
    X1_TEXT_POINTER_CELL(msg02_3_0036D9A0[1], X1_TEXT_MAIN_MENU_AGWS_LEFT_ARM_LABEL),
    X1_TEXT_POINTER_CELL(msg02_3_0036D9A0[2], X1_TEXT_MAIN_MENU_AGWS_RIGHT_SHOULDER_LABEL),
    X1_TEXT_POINTER_CELL(msg02_3_0036D9A0[3], X1_TEXT_MAIN_MENU_AGWS_LEFT_SHOULDER_LABEL),
    X1_TEXT_POINTER_CELL(msg02_3_0036D9A0[4], X1_TEXT_MAIN_MENU_AGWS_RIGHT_ALT_LABEL),
    X1_TEXT_POINTER_CELL(msg02_3_0036D9A0[5], X1_TEXT_MAIN_MENU_AGWS_LEFT_ALT_LABEL),
    X1_TEXT_POINTER_CELL(msg03_4_0036D9B8[0], X1_TEXT_MAIN_MENU_AGWS_SEPARATOR_TEXT),
    X1_TEXT_POINTER_CELL(msg03_4_0036D9B8[1], X1_TEXT_MAIN_MENU_AGWS_WEAPON_AVAILABLE_TEXT),
    X1_TEXT_POINTER_CELL(msg03_4_0036D9B8[2], X1_TEXT_MAIN_MENU_AGWS_NOTHING_EQUIPPED_TEXT),
    X1_TEXT_POINTER_CELL(msg03_4_0036D9B8[3], X1_TEXT_MAIN_MENU_AGWS_AMMO_REMOVE_BLOCKED_TEXT),
    X1_TEXT_POINTER_CELL(msg03_4_0036D9B8[4], X1_TEXT_MAIN_MENU_AGWS_ACCESSORY_AVAILABLE_TEXT),
    X1_TEXT_POINTER_CELL(msg04_5[0], X1_TEXT_MAIN_MENU_AGWS_AND_EQUIP_ANOTHER_TEXT),
    X1_TEXT_POINTER_CELL(msg04_5[1], X1_TEXT_MAIN_MENU_AGWS_REMOVE_WEAPON_FROM_TEXT),
    X1_TEXT_POINTER_CELL(msg04_5[2], X1_TEXT_MAIN_MENU_AGWS_AND_EQUIP_ON_TEXT),
    X1_TEXT_POINTER_CELL(msg04_5[3], X1_TEXT_MAIN_MENU_AGWS_EQUIP_WEAPON_ON_TEXT),
    X1_TEXT_POINTER_CELL(msg05_6[0], X1_TEXT_MAIN_ASSIGN_VERB_TEXT),
    X1_TEXT_POINTER_CELL(msg05_6[1], X1_TEXT_MAIN_REMOVE_VERB_TEXT),
    X1_TEXT_POINTER_CELL(msg05_6[2], X1_TEXT_MAIN_MENU_AGWS_IS_ASSIGNED_TO_TEXT),
    X1_TEXT_POINTER_CELL(msg05_6[3], X1_TEXT_MAIN_MENU_AGWS_PARA_SET_PERIOD_TEXT),
    X1_TEXT_POINTER_CELL(msg05_6[4], X1_TEXT_MAIN_MENU_AGWS_AS_PILOT_OF_THIS_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[1], X1_TEXT_MAIN_MENU_AGWS_EQUIP_UNEQUIP_PILOT_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[2], X1_TEXT_MAIN_MENU_AGWS_EQUIP_UNEQUIP_CANCEL_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[3], X1_TEXT_MAIN_MENU_AGWS_EQUIP_UNEQUIP_CANCEL_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[4], X1_TEXT_MAIN_MENU_AGWS_PILOT_CHOICES_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[5], X1_TEXT_MAIN_MENU_AGWS_CONFIRM_PROMPT_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[7], X1_TEXT_MAIN_MENU_AGWS_GRAYED_SLOT_CHOICES_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[8], X1_TEXT_MAIN_MENU_AGWS_ARM_SLOT_CHOICES_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[9], X1_TEXT_MAIN_MENU_AGWS_SHOULDER_SLOT_CHOICES_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[10], X1_TEXT_MAIN_MENU_AGWS_ALT_SLOT_CHOICES_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[13], X1_TEXT_MAIN_MENU_AGWS_RIGHT_SHOULDER_SLOT_TEXT),
    X1_TEXT_POINTER_CELL(msg_7_0036D9F8[14], X1_TEXT_MAIN_MENU_AGWS_LEFT_SHOULDER_SLOT_TEXT),
    X1_TEXT_POINTER_CELL(msg01_8_0036DA40[0], X1_TEXT_MAIN_MENU_AGWS_ASSIGN_REMOVE_CANCEL_TEXT),
    X1_TEXT_ARRAY_CELL(x1_leftAltText, X1_TEXT_MAIN_LEFT_ALT_TEXT),
    X1_TEXT_ARRAY_CELL(x1_rightAltText, X1_TEXT_MAIN_RIGHT_ALT_TEXT),
    X1_TEXT_ARRAY_CELL(x1_leftArmText, X1_TEXT_MAIN_LEFT_ARM_TEXT),
    X1_TEXT_ARRAY_CELL(x1_rightArmText, X1_TEXT_MAIN_RIGHT_ARM_TEXT),
    X1_TEXT_ARRAY_CELL(x1_menuAgwsParaSetYesNoText, X1_TEXT_MAIN_MENU_AGWS_PARA_SET_YES_NO_TEXT),
    X1_TEXT_ARRAY_CELL(x1_okayQuestionText, X1_TEXT_MAIN_OKAY_QUESTION_TEXT),
    X1_TEXT_ARRAY_CELL(x1_menuWindowTitleText, X1_TEXT_MAIN_MENU_WINDOW_TITLE_TEXT),
    X1_TEXT_ARRAY_CELL(x1_selectWindowTitleText, X1_TEXT_MAIN_SELECT_WINDOW_TITLE_TEXT),
};
X1_TEXT_CELLS(x1_text_cells)
