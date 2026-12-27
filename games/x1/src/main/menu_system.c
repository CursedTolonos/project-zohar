#include "common.h"
#include "shared.h"
#include "main/e_battle_win_open.h"
#include "main/party.h"
#include "main/xgl_hdd.h"
#include "main/window_tex_load.h"
#include "main/menu_top_command_check.h"
#include "main/xgl_thread.h"
#include "main/step_loop.h"
#include "main/menu_pages_draw.h"
#include "main/menu_system.h"
#include "main/end_print.h"
#include "main/menu_model.h"
#include "main/open_close_main.h"
#include "main/ssd_set.h"
#include "main/tya_display_setting.h"
#include "main/xgl_font.h"
#include "main/xgl_sound.h"
#include "main/xgl_pad.h"
#include "menu_1.h"
#include "main/file.h"
#include "main/e_number_main.h"
#include "x1_frame.h"
#include "x1_options.h"
#include "zohar/zgame.h"
#include "zohar/zsettings_page.h"
#include "x1_text.h"

/* Rows of the system-options list; also the index into MenuWork.options. */
enum {
    MENU_SYSTEM_OPTION_SOUND_OUTPUT,
    MENU_SYSTEM_OPTION_CURSOR_MEMORY,
    MENU_SYSTEM_OPTION_VIBRATION,
    MENU_SYSTEM_OPTION_RADAR,
    MENU_SYSTEM_OPTION_MONITOR,
    MENU_SYSTEM_OPTION_HDD,
    MENU_SYSTEM_OPTION_DEFAULT,
    MENU_SYSTEM_OPTION_COUNT
};

/* MenuWork.state of the system-options screen: the list and one sub-state per
 * option (optionStateTable maps a row to its sub-state). */
enum {
    MENU_SYSTEM_STATE_LIST = 0x10,
    MENU_SYSTEM_STATE_SOUND_OUTPUT = 0x20,
    MENU_SYSTEM_STATE_RADAR = 0x30,
    MENU_SYSTEM_STATE_VIBRATION = 0x40,
    MENU_SYSTEM_STATE_CURSOR_MEMORY = 0x50,
    MENU_SYSTEM_STATE_DEFAULT = 0x60,
    MENU_SYSTEM_STATE_HDD = 0x70,
    MENU_SYSTEM_STATE_CLOSE = 0xf0,
    MENU_SYSTEM_STATE_DONE = 0xff
};

/* MenuWork.menuState steps of MenuSystem. */
enum { MENU_SYSTEM_TASK_INIT = 0, MENU_SYSTEM_TASK_RUN = 2, MENU_SYSTEM_TASK_EXIT = 4 };

/* MenuWork.inputDelay frames. */
enum { MENU_SYSTEM_DELAY_CHOICE = 8, MENU_SYSTEM_DELAY_OPEN = 12, MENU_SYSTEM_DELAY_CLOSE = 16 };

/* State of the panel, info and menu blocks drawn by the options screen. */
enum { MENU_SYSTEM_BLOCK_INIT = 0, MENU_SYSTEM_BLOCK_RUN = 2 };

#define MENU_SYSTEM_WINDOW_STYLE 0xfffff0
#define MENU_SYSTEM_CHOICE_COUNT 2 /* entries of every choice window */
#define MENU_SYSTEM_CHOICE_ROWS 3  /* text rows of the choice window */
#define MENU_SYSTEM_ROW_HEIGHT 24
#define MENU_SYSTEM_DISABLED_GRAY 64 /* dimmed HDD row without a mounted HDD */
#define MENU_SYSTEM_VIBRATION_TEST_STRENGTH 128
#define MENU_SYSTEM_VIBRATION_TEST_DURATION 32
#define MENU_SYSTEM_TEX_ASYNC 0x10000 /* WindowTexLoad request: load asynchronously */

/* These names are entries of the contiguous options array. */
#define soundOutput options[MENU_SYSTEM_OPTION_SOUND_OUTPUT]

#define padMode options[MENU_SYSTEM_OPTION_CURSOR_MEMORY]
#define radarMode options[MENU_SYSTEM_OPTION_VIBRATION]
#define displayMode options[MENU_SYSTEM_OPTION_RADAR]
#define hddActive options[MENU_SYSTEM_OPTION_HDD]

/* Shared state of the system-options screen; options[] holds one value per row. */
typedef struct MenuSystemWork {
    unsigned char unmodeled_00[3];
    unsigned char menuState;
    unsigned char unmodeled_04[0x10 - 4];
    unsigned char flags;
    unsigned char state;
    unsigned char nextState;
    unsigned char inputDelay;
    unsigned char unmodeled_14[0x20 - 0x14];
    signed char messageIndex;
    signed char choiceIndex;
    signed char hddMounted; /* +0x22 */
    unsigned char unmodeled_23[0x0d];
    unsigned char options[MENU_SYSTEM_OPTION_COUNT];
    unsigned char unmodeled_37[0x80 - 0x30 - MENU_SYSTEM_OPTION_COUNT];
} MenuSystemWork;
_Static_assert(offsetof(MenuSystemWork, options) == 0x30, "the options of the system screen");
_Static_assert(sizeof(MenuSystemWork) == 0x80, "MenuSystemWork matches MenuWorkState size");

typedef struct MenuSystemInfoBlock {
    unsigned char state;
    unsigned char active;
    unsigned char unmodeled_02[2];
    int color;
    WindowDX window;
    MenuTopInfoPanel bar; /* the argument of the window's callback MenuInfoWindow */
    char text[512];
} MenuSystemInfoBlock;

typedef struct MenuSystemMessageTable {
    const char *messages[MENU_SYSTEM_OPTION_COUNT];
} MenuSystemMessageTable;

typedef struct MenuSystemPanelBox {
    short x;
    short y;
    int color;
    short width;
    short height;
} MenuSystemPanelBox;

typedef struct MenuSystemPasBlock {
    unsigned char state;
    unsigned char unmodeled_01[3];
    int color;
    WindowDX window;
    EMessageParam message[1];
    unsigned char unmodeled_1e0[0x334 - 0x1e0];
    MenuSystemPanelBox box;
} MenuSystemPasBlock;

typedef struct MenuSystemWindow {
    short x;
    short y;
    int previousColor;
    short width;
    short height;
    const char *title;
    unsigned char transition;
    unsigned char unmodeled_11[3];
    void (*window)(struct MenuSystemWindow *window, void *work);
    void *subwindow;
    unsigned char unmodeled_1c[0x194 - 0x1c];
} MenuSystemWindow;

typedef struct MenuSystemMenuBlock {
    unsigned char state;
    unsigned char unmodeled_01[3];
    int color;
    WindowDX titleWindow;
    EMessageParam label[8];
    EMessageParam value[8];
    ECursolMainData labelCursor;
    WindowDX choiceWindow;
    EMessageParam choiceLabel[MENU_SYSTEM_CHOICE_ROWS];
    ECursolMainData choiceCursor;
    WindowDX confirmWindow;
    MenuSelectBar confirm; /* the argument of the confirm window's callback MenuSelectWindow */
} MenuSystemMenuBlock;

typedef const char *MenuSystemOptionNames[2];

extern unsigned char *x1_MainMenuWorkEnd;

/* Holds the HDD mount result. */
extern int x1_MenuHddCheck;

extern MenuSystemWork x1_MenuWork;
/* The vibration option is the pending actuator byte of both pads. */
extern XglPadRecord x1_PadData[2];
extern MenuSystemInfoBlock *x1_MenuSystemInfo;
extern MenuSystemPasBlock *x1_MenuSystemPas;
extern MenuSystemMenuBlock *x1_MenuSystemMenu;
static const char *msg01_2_0036DD20[];
static const char *msg02_3_0036DD28[];
static const char *msg03_4_0036DD30[];
extern MenuSystemOptionNames *const x1_settingLabelNames[];
extern unsigned char *x1_MenuModelWorkTop;
extern unsigned char x1_optionStateTable[];
extern int x1_outputModeTable[];
extern int x1_displayModeTable[];
extern int x1_vibrationModeTable[];
extern int x1_padModeTable[];
extern int x1_hddModeTable[];
extern char x1_systemText[];
extern char x1_messageDelayFormat[];
extern void x1_subMenuSystemInit(unsigned char *workEnd);
extern void x1_subMenuSystemMain(void);
static void menuSystemOptionsStore(void);

/*
 * PORT: the program's settings in tabs after the game's own list (zsettings_page_page.h). L1 and R1
 * change the tab, a program tab is a list of up to MENU_SYSTEM_TAB_ROWS rows at a time that
 * scrolls with the cursor, left and right (or Circle) change the value. The texts are built in the
 * passes, and a draw run shows them as the last pass left them.
 */
#define MENU_SYSTEM_STATE_TAB 0x80
/* PORT: the choices of an option of choices, in a window over the tab like the game's choices. */
#define MENU_SYSTEM_STATE_TAB_CHOICE 0x81
#define MENU_SYSTEM_TAB_CHOICES 32
#define MENU_SYSTEM_TAB_CHOICE_ROWS 6
/* The choice window opens on the values' column, which it hides, and may reach the picture's edge. */
#define MENU_SYSTEM_TAB_CHOICE_X (16 + 270)
#define MENU_SYSTEM_TAB_CHOICE_WIDTH_MAX (512 - MENU_SYSTEM_TAB_CHOICE_X - 2)
#define MENU_SYSTEM_TAB_ROWS 7
#define MENU_SYSTEM_TAB_OPTIONS 64
static int menuSystemTab;
static int menuSystemTabCursor;
static int menuSystemTabScroll;
static int menuSystemTabCount;
static ZcfgOption *menuSystemTabOptions[MENU_SYSTEM_TAB_OPTIONS];
static char menuSystemTabLabel[MENU_SYSTEM_TAB_ROWS][64];
static char menuSystemTabValue[MENU_SYSTEM_TAB_ROWS][40];
static char menuSystemTabHelp[1024];

/*
 * PORT: the strip of the tabs above the lists, drawn as the item menu's tab strip: the scroll
 * arrows of its header at both ends with the L1 and R1 that change it, nudged out when the tab
 * changes, and the tabs' names, the open one bright. A program tab's list shows the game lists' up and
 * down marks while rows lie above or below the window.
 */
typedef struct MenuSystemStripSprite {
    unsigned char state;
    unsigned char unmodeled_01[3];
    short x;
    short y;
    int style;
    signed char red;
    signed char green;
    signed char blue;
    unsigned char alpha;
    unsigned char unmodeled_10[0x28 - 0x10];
} MenuSystemStripSprite;

extern void x1_eSpriteSet(void *sprite, short spriteId);
void x1_endSpriteSet(void *sprite, int mode);
extern void x1_eSpriteMain(void *sprite);

#define MENU_SYSTEM_STRIP_Y 52
#define MENU_SYSTEM_STRIP_X 16
#define MENU_SYSTEM_STRIP_X_HIDDEN (-512 - x1_frame_picture_extend())
#define MENU_SYSTEM_STRIP_WIDTH 480
#define MENU_SYSTEM_STRIP_HEIGHT 28
/* The sprites of the item menu's header arrows, pointing left and right, their places in the
 * strip and their width. The tab names share the room between them with equal gaps, the first
 * and the last as far from their arrow as the names are from each other. */
#define MENU_SYSTEM_STRIP_ARROW_LEFT 0x0112
#define MENU_SYSTEM_STRIP_ARROW_RIGHT 0x0110
#define MENU_SYSTEM_STRIP_ARROW_LEFT_X 10
#define MENU_SYSTEM_STRIP_ARROW_RIGHT_X (MENU_SYSTEM_STRIP_WIDTH - 38)
#define MENU_SYSTEM_STRIP_ARROW_WIDTH 30
/* The help bar's line height, the lines of a page and the lowest edge the bar reaches. A longer
 * help turns its pages with R2 and shows the more mark of the game's help bars, as the bars that
 * MenuInfoWindow draws do. */
#define MENU_SYSTEM_HELP_LINE 24
#define MENU_SYSTEM_HELP_PAGE_LINES 4
/* Text starts at window.x + 35 (19) and the R2 page mark sits at window.x + width - 64 (464),
 * leaving 445 px in 4:3; 436 keeps a clean gap before R2 across every picture width. */
#define MENU_SYSTEM_HELP_WIDTH 436
#define MENU_SYSTEM_HELP_BOTTOM 440
#define MENU_SYSTEM_HELP_MORE_MARK 0x10D
static char menuSystemTabHelpPage[1024];
/* How much wider than the original's the help bar was when the help was last laid out. */
static int menuSystemTabHelpWiden;
static int menuSystemTabHelpPageIndex;
static int menuSystemTabHelpPages;
static int menuSystemTabHelpLines;
static unsigned char menuSystemTabHelpBlink;
static MenuInfoScrollSprite menuSystemTabHelpMore;
static int menuSystemStripReady;
static WindowDX menuSystemStrip;
static EMessageParam menuSystemStripName[ZSETTINGS_PAGE_TAB_COUNT];
static MenuSystemStripSprite menuSystemStripArrow[2];
static signed char menuSystemStripNudge[2];
static ECursolMainData menuSystemTabMore[2];

static int menuSystemTabChoiceReady;
static WindowDX menuSystemTabChoice;
static EMessageParam menuSystemTabChoiceLabel[MENU_SYSTEM_TAB_CHOICE_ROWS];
static char menuSystemTabChoiceText[MENU_SYSTEM_TAB_CHOICE_ROWS][48];
static ECursolMainData menuSystemTabChoiceCursor;
static ECursolMainData menuSystemTabChoiceMore[2];
static ZcfgOption *menuSystemTabChoiceOption;
static int menuSystemTabChoiceValues[MENU_SYSTEM_TAB_CHOICES];
static int menuSystemTabChoiceCount;
static int menuSystemTabChoiceIndex;
static int menuSystemTabChoiceScroll;
static short menuSystemTabChoiceWidth;
static short menuSystemTabChoiceY;

/* A program tab, with or without its choice window open. */
static int menuSystemInTab(void) {
    return x1_MenuWork.state == MENU_SYSTEM_STATE_TAB || x1_MenuWork.state == MENU_SYSTEM_STATE_TAB_CHOICE;
}

/* The windows show a program tab: the open tab is one, in the tab states or in the pass between
 * the game's list and a tab, where the state follows the tab one pass later. */
static int menuSystemShowsTab(void) {
    return menuSystemTab != ZSETTINGS_PAGE_TAB_GAME &&
           (menuSystemInTab() || x1_MenuWork.state == MENU_SYSTEM_STATE_LIST);
}

/* Slides a window of the screen to target. A window that has gone out past the right edge stays
 * at the edge's place, also when a wider picture moves that place, instead of sliding to it in
 * sight. */
static unsigned char menuSystemTitleParked;
static unsigned char menuSystemChoiceParked;
static unsigned char menuSystemConfirmParked;
static unsigned char menuSystemTabChoiceParked;

static void menuSystemSlide(short *x, short target, unsigned char *parked) {
    if (target >= 528 && *parked) {
        *x = target;
        return;
    }
    x1_MoveSlide(x, &target, 3.0f);
    *parked = target >= 528 && *x == target;
}

/* The choices in sight, the chosen one kept in sight. */
static void menuSystemTabChoiceRefresh(void) {
    int row;

    if (menuSystemTabChoiceIndex < menuSystemTabChoiceScroll)
        menuSystemTabChoiceScroll = menuSystemTabChoiceIndex;
    if (menuSystemTabChoiceIndex >= menuSystemTabChoiceScroll + MENU_SYSTEM_TAB_CHOICE_ROWS)
        menuSystemTabChoiceScroll = menuSystemTabChoiceIndex - MENU_SYSTEM_TAB_CHOICE_ROWS + 1;
    for (row = 0; row < MENU_SYSTEM_TAB_CHOICE_ROWS; row++) {
        int index = menuSystemTabChoiceScroll + row;

        menuSystemTabChoiceText[row][0] = '\0';
        if (index < menuSystemTabChoiceCount)
            zsettings_page_choice_text(menuSystemTabChoiceOption, menuSystemTabChoiceValues[index],
                                    menuSystemTabChoiceText[row], sizeof(menuSystemTabChoiceText[row]));
    }
}

/* Opens the choices of option beside its row, on the one it has. */
static void menuSystemTabChoiceOpen(ZcfgOption *option) {
    char text[48];
    int longest = 0;
    int rows;
    int i;

    menuSystemTabChoiceOption = option;
    menuSystemTabChoiceCount = zsettings_page_choices(option, menuSystemTabChoiceValues, MENU_SYSTEM_TAB_CHOICES);
    menuSystemTabChoiceIndex = 0;
    menuSystemTabChoiceScroll = 0;
    for (i = 0; i < menuSystemTabChoiceCount; i++) {
        int length;

        if (menuSystemTabChoiceValues[i] == zsettings_page_current(option))
            menuSystemTabChoiceIndex = i;
        zsettings_page_choice_text(option, menuSystemTabChoiceValues[i], text, sizeof(text));
        length = (int)strlen(text);
        if (length > longest)
            longest = length;
    }
    rows = menuSystemTabChoiceCount < MENU_SYSTEM_TAB_CHOICE_ROWS ? menuSystemTabChoiceCount
                                                                   : MENU_SYSTEM_TAB_CHOICE_ROWS;
    menuSystemTabChoiceWidth = (short)(longest * 8 + 44);
    if (menuSystemTabChoiceWidth < 113)
        menuSystemTabChoiceWidth = 113;
    if (menuSystemTabChoiceWidth > MENU_SYSTEM_TAB_CHOICE_WIDTH_MAX)
        menuSystemTabChoiceWidth = MENU_SYSTEM_TAB_CHOICE_WIDTH_MAX;
    menuSystemTabChoice.height = (short)(rows * MENU_SYSTEM_ROW_HEIGHT + 6);
    /* Beside the option's row, above the help bar. */
    menuSystemTabChoiceY = (short)(104 + (menuSystemTabCursor - menuSystemTabScroll) * MENU_SYSTEM_ROW_HEIGHT);
    if (menuSystemTabChoiceY + menuSystemTabChoice.height > 320)
        menuSystemTabChoiceY = (short)(320 - menuSystemTabChoice.height);
    menuSystemTabChoiceRefresh();
}

/* The page of the help that the bar shows: its lines from the page's first. */
static void menuSystemTabHelpPaginate(void) {
    const char *scan = menuSystemTabHelp;
    int line = 0;
    size_t n = 0;

    menuSystemTabHelpLines = 1;
    for (; *scan; scan++)
        menuSystemTabHelpLines += *scan == '\n';
    menuSystemTabHelpPages = (menuSystemTabHelpLines + MENU_SYSTEM_HELP_PAGE_LINES - 1) / MENU_SYSTEM_HELP_PAGE_LINES;
    if (menuSystemTabHelpPageIndex >= menuSystemTabHelpPages)
        menuSystemTabHelpPageIndex = 0;
    for (scan = menuSystemTabHelp; *scan && n + 1 < sizeof(menuSystemTabHelpPage); scan++) {
        int first = menuSystemTabHelpPageIndex * MENU_SYSTEM_HELP_PAGE_LINES;

        if (*scan == '\n') {
            line++;
            if (line > first && line < first + MENU_SYSTEM_HELP_PAGE_LINES)
                menuSystemTabHelpPage[n++] = '\n';
            continue;
        }
        if (line >= first && line < first + MENU_SYSTEM_HELP_PAGE_LINES)
            menuSystemTabHelpPage[n++] = *scan;
    }
    menuSystemTabHelpPage[n] = '\0';
}

/* The rows of the tab, the cursor kept on them and in sight, and the texts to show. */
static void menuSystemTabRefresh(void) {
    ZcfgOption *at = menuSystemTabCursor < menuSystemTabCount ? menuSystemTabOptions[menuSystemTabCursor] : NULL;
    int row;

    menuSystemTabCount = zsettings_page_rows(x1_frame_session() ? x1_frame_session()->config : NULL, menuSystemTab, menuSystemTabOptions, MENU_SYSTEM_TAB_OPTIONS);
    /* The cursor stays on its option when rows that depend on another come or go. */
    for (row = 0; row < menuSystemTabCount; row++) {
        if (menuSystemTabOptions[row] == at) {
            menuSystemTabCursor = row;
            break;
        }
    }
    if (menuSystemTabCursor >= menuSystemTabCount)
        menuSystemTabCursor = menuSystemTabCount > 0 ? menuSystemTabCount - 1 : 0;
    if (menuSystemTabScroll > menuSystemTabCursor)
        menuSystemTabScroll = menuSystemTabCursor;
    if (menuSystemTabCursor >= menuSystemTabScroll + MENU_SYSTEM_TAB_ROWS)
        menuSystemTabScroll = menuSystemTabCursor - MENU_SYSTEM_TAB_ROWS + 1;
    if (menuSystemTabScroll > 0 && menuSystemTabScroll + MENU_SYSTEM_TAB_ROWS > menuSystemTabCount)
        menuSystemTabScroll =
            menuSystemTabCount > MENU_SYSTEM_TAB_ROWS ? menuSystemTabCount - MENU_SYSTEM_TAB_ROWS : 0;
    for (row = 0; row < MENU_SYSTEM_TAB_ROWS; row++) {
        int index = menuSystemTabScroll + row;

        menuSystemTabLabel[row][0] = '\0';
        menuSystemTabValue[row][0] = '\0';
        if (index >= menuSystemTabCount)
            continue;
        zsettings_page_label(menuSystemTabOptions[index], menuSystemTabLabel[row], sizeof(menuSystemTabLabel[row]));
        zsettings_page_value(menuSystemTabOptions[index], menuSystemTabValue[row], sizeof(menuSystemTabValue[row]));
    }
    menuSystemTabHelp[0] = '\0';
    if (menuSystemTabCursor < menuSystemTabCount)
        zsettings_page_help(menuSystemTabOptions[menuSystemTabCursor], menuSystemTabHelp, sizeof(menuSystemTabHelp));
    /* A little inside the bar's own wrap width, so that the lines are those it draws, and as much
     * wider as the bar spans a wider picture. */
    x1_eMessageWrapLines(menuSystemTabHelp, MENU_SYSTEM_HELP_WIDTH + menuSystemTabHelpWiden);
    menuSystemTabHelpPaginate();
}

/* The tab strip: built on the first pass, in sight in the lists and their choices. */
static void menuSystemStripDraw(void) {
    WindowDX *strip = &menuSystemStrip;
    short target = MENU_SYSTEM_STRIP_X_HIDDEN;
    int style = MENU_SYSTEM_WINDOW_STYLE;
    int i;

    if (!menuSystemStripReady) {
        if (x1_StepDrawRun)
            return;
        x1_WindowDXSet(strip);
        strip->x = MENU_SYSTEM_STRIP_X_HIDDEN;
        strip->y = MENU_SYSTEM_STRIP_Y;
        strip->style = style;
        strip->width = MENU_SYSTEM_STRIP_WIDTH;
        strip->height = MENU_SYSTEM_STRIP_HEIGHT;
        strip->state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(strip);
        strip->state = WINDOWDX_STATE_READY;
        for (i = 0; i < ZSETTINGS_PAGE_TAB_COUNT; i++) {
            x1_eMessageSet(&menuSystemStripName[i], zsettings_page_tab_name(i));
            menuSystemStripName[i].mode = E_MODE_SHOW_START;
            menuSystemStripName[i].draw_parameter = style + 2;
        }
        for (i = 0; i < 2; i++) {
            x1_eSpriteSet(&menuSystemStripArrow[i], i == 0 ? MENU_SYSTEM_STRIP_ARROW_LEFT : MENU_SYSTEM_STRIP_ARROW_RIGHT);
            menuSystemStripArrow[i].style = style;
            menuSystemStripArrow[i].red = menuSystemStripArrow[i].green = menuSystemStripArrow[i].blue = -128;
            menuSystemStripArrow[i].alpha = 128;
            menuSystemStripNudge[i] = 0;
        }
        menuSystemStripReady = 1;
    }
    switch (x1_MenuWork.state) {
    case MENU_SYSTEM_STATE_TAB_CHOICE:
    case MENU_SYSTEM_STATE_TAB:
    case MENU_SYSTEM_STATE_LIST:
    case MENU_SYSTEM_STATE_SOUND_OUTPUT:
    case MENU_SYSTEM_STATE_RADAR:
    case MENU_SYSTEM_STATE_VIBRATION:
    case MENU_SYSTEM_STATE_CURSOR_MEMORY:
    case MENU_SYSTEM_STATE_DEFAULT:
    case MENU_SYSTEM_STATE_HDD: target = MENU_SYSTEM_STRIP_X; break;
    default: break;
    }
    /* The nudge of an arrow eases back each pass. */
    if (!x1_StepDrawRun) {
        for (i = 0; i < 2; i++) {
            if (menuSystemStripNudge[i] > 0)
                menuSystemStripNudge[i]--;
            else if (menuSystemStripNudge[i] < 0)
                menuSystemStripNudge[i]++;
        }
    }
    x1_MoveSlide(&strip->x, &target, 3.0f);
    x1_WindowDXMain(strip);
    if (strip->x <= MENU_SYSTEM_STRIP_X_HIDDEN + 8)
        return;
    menuSystemStripArrow[0].x = strip->x + MENU_SYSTEM_STRIP_ARROW_LEFT_X + menuSystemStripNudge[0];
    menuSystemStripArrow[1].x = strip->x + MENU_SYSTEM_STRIP_ARROW_RIGHT_X + menuSystemStripNudge[1];
    for (i = 0; i < 2; i++) {
        menuSystemStripArrow[i].y = strip->y + 5;
        x1_eSpriteMain(&menuSystemStripArrow[i]);
    }
    {
        const int start = MENU_SYSTEM_STRIP_ARROW_LEFT_X + MENU_SYSTEM_STRIP_ARROW_WIDTH;
        const int room = MENU_SYSTEM_STRIP_ARROW_RIGHT_X - start;
        int widths[ZSETTINGS_PAGE_TAB_COUNT];
        int names_width = 0;
        int x;

        for (i = 0; i < ZSETTINGS_PAGE_TAB_COUNT; i++) {
            widths[i] = x1_eMessageTextWidth(zsettings_page_tab_name(i));
            names_width += widths[i];
        }
        x = 0;
        for (i = 0; i < ZSETTINGS_PAGE_TAB_COUNT; i++) {
            EMessageParam *name = &menuSystemStripName[i];
            unsigned char shade = i == menuSystemTab ? 0x80 : 0x38;

            /* The gaps before this name, of the room the names leave, rounded the same way for
             * every name so that they add up to the whole room. */
            name->x = strip->x + start + x + (room - names_width) * (i + 1) / (ZSETTINGS_PAGE_TAB_COUNT + 1);
            x += widths[i];
            name->y = strip->y + 3;
            name->color_r = name->color_g = name->color_b = shade;
            x1_eMessageMain(name);
        }
    }
}

/* L1 or R1: the tab before or after, the game's own list as the first. */
static int menuSystemTabInput(void) {
    int direction = 0;

    if (x1_PadData[0].pressed & PAD_L1)
        direction = -1;
    else if (x1_PadData[0].pressed & PAD_R1)
        direction = 1;
    if (direction == 0)
        return 0;
    menuSystemTab = (menuSystemTab + direction + ZSETTINGS_PAGE_TAB_COUNT) % ZSETTINGS_PAGE_TAB_COUNT;
    menuSystemTabCursor = 0;
    menuSystemTabScroll = 0;
    menuSystemTabHelpPageIndex = 0;
    menuSystemStripNudge[direction < 0 ? 0 : 1] = (signed char)(direction * 6);
    x1_MenuWork.nextState = menuSystemTab == ZSETTINGS_PAGE_TAB_GAME ? MENU_SYSTEM_STATE_LIST : MENU_SYSTEM_STATE_TAB;
    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
    menuSystemTabRefresh();
    return 1;
}
extern void x1_MenuBibrationSet(unsigned char pad, unsigned char mode, unsigned char strength, unsigned char duration);

extern void x1_MenuSystemMenuMain(void);
/* The message bar's help text of each option row. */
MenuSystemMessageTable x1_messageTexts = {{
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_SET_ALL_SOUND_OUTPUT_DURING),
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_REMEMBER_CURSOR_LOCATION_DEFAULT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_SET_VIBRATION_ON_OFF_DEFAULT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_SET_RADAR_DISPLAY_ON_OFF),
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_ADJUST_GAME_DISPLAY_POSITION_ON),
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_SET_DATA_LOCATION_ON_HARD),
    X1_TEXT_CELL(X1_TEXT_MAIN_MESSAGE_TEXTS_RETURN_TO_DEFAULT_SETTINGS),
}};

static const char *msg00_0_0036DCF8[] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_OPTION_HELP_TEXT)};

static const char *msg00_1_0036DD00[MENU_SYSTEM_OPTION_COUNT];

static const char *msg00_1_0036DD00[MENU_SYSTEM_OPTION_COUNT] = {
    X1_TEXT_CELL(X1_TEXT_MAIN_SOUND_OUTPUT_TEXT),       X1_TEXT_CELL(X1_TEXT_MAIN_CURSOR_LOCATION_MEMORY_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_VIBRATION_TEXT),          X1_TEXT_CELL(X1_TEXT_MAIN_RADAR_DISPLAY_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MONITOR_SETTINGS_TEXT),   X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_HDD_TEXT),
    X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_DEFAULT_TEXT)};

static const char *msg01_2_0036DD20[] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_STEREO_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_MONO_TEXT)};

static const char *msg02_3_0036DD28[] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_ON_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_OFF_TEXT)};

static const char *msg03_4_0036DD30[] = {X1_TEXT_CELL(X1_TEXT_MAIN_PROCEED_QUESTION_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SYSTEM_YES_NO_TEXT)};

/*
 * Draws the help-text panel of the system-options screen for one frame. The
 * panel slides in while MenuWork.state shows a list or option row, and out
 * otherwise.
 */
static void menuSystemPasDraw(void) {
    MenuSystemPasBlock *panel = x1_MenuSystemPas;
    short messageTarget[8];
    short windowTarget[8];
    int row;

    if (panel->state != MENU_SYSTEM_BLOCK_INIT) {
        if (panel->state != MENU_SYSTEM_BLOCK_RUN)
            return;
    } else {
        panel->color = MENU_SYSTEM_WINDOW_STYLE;
        x1_WindowDXSet(&panel->window);
        panel->window.x = -288;
        panel->window.style = panel->color;
        panel->window.y = 8;
        panel->window.width = 272;
        panel->window.height = 30;
        panel->window.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(&panel->window);
        panel->window.state = WINDOWDX_STATE_READY;
        for (row = 0; row < 1; row++) {
            x1_eMessageSet(&panel->message[row], msg00_0_0036DCF8[row]);
            panel->message[row].mode = E_MODE_SHOW_START;
            panel->message[row].x = 288;
            panel->message[row].y = 11;
            panel->message[row].draw_parameter = panel->color + 2;
        }
        panel->state = MENU_SYSTEM_BLOCK_RUN;
    }
    windowTarget[0] = -16;
    messageTarget[0] = 288;
    switch (x1_MenuWork.state) {
    case MENU_SYSTEM_STATE_TAB:
    case MENU_SYSTEM_STATE_TAB_CHOICE:
    case MENU_SYSTEM_STATE_LIST:
    case MENU_SYSTEM_STATE_SOUND_OUTPUT:
    case MENU_SYSTEM_STATE_RADAR:
    case MENU_SYSTEM_STATE_VIBRATION:
    case MENU_SYSTEM_STATE_CURSOR_MEMORY:
    case MENU_SYSTEM_STATE_DEFAULT:
    case MENU_SYSTEM_STATE_HDD: messageTarget[0] = 16; break;
    default: windowTarget[0] = -288; break;
    }
    x1_MoveSlide(&panel->window.x, windowTarget, 3.0f);
    x1_WindowDXMain(&panel->window);
    if (panel->window.state == WINDOWDX_STATE_READY) {
        panel->box.x = panel->window.x + 3;
        panel->box.y = panel->window.y + 3;
        panel->box.width = panel->window.width - 6;
        panel->box.height = panel->window.height - 6;
        panel->box.color = panel->color;
        x1_endPrintExtFunc(panel->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_SET, &panel->box);
        x1_MoveSlide(&panel->message[0].x, messageTarget, 5.0f);
        if (panel->message[0].x < 256)
            x1_eMessageMain(&panel->message[0]);
        x1_endPrintExtFunc(panel->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_RESET, 0);
    }
}

/* The panel hugs the left edge and slides in from it, so it and its text and scissor are anchored left. */
void x1_MenuSystemPasMain(void) {
    x1_frame_anchor_set(ZR_ANCHOR_LEFT);
    menuSystemPasDraw();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/*
 * Draws the message bar: it slides up in the list and option states, copying
 * the selected row's message into it, and slides away otherwise.
 */
static void menuSystemInfoDraw(void) {
    MenuSystemInfoBlock *info = x1_MenuSystemInfo;
    MenuSystemMessageTable messageTable = x1_messageTexts;
    short targetY;
    short targetHeight;

    if (info->state != MENU_SYSTEM_BLOCK_INIT) {
        if (info->state != MENU_SYSTEM_BLOCK_RUN)
            return;
    } else {
        info->color = MENU_SYSTEM_WINDOW_STYLE;
        x1_WindowDXSet(&info->window);
        info->window.x = -16;
        info->window.y = 480;
        info->window.width = 544;
        info->window.height = 78;
        info->window.style = info->color;
        info->window.close_callback_arg = &info->bar;
        info->bar.x = 0;
        info->window.close_callback = x1_MenuInfoWindow;
        info->window.state = WINDOWDX_STATE_OPEN;
        info->bar.y = 0;
        info->bar.text = 0;
        x1_WindowDXMain(&info->window);
        info->window.state = WINDOWDX_STATE_READY;
        info->bar.inputLock = 1;
        info->active = (info->window.state == WINDOWDX_STATE_READY);
        memset(info->text, 0, sizeof(info->text));
        info->state = MENU_SYSTEM_BLOCK_RUN;
    }

    targetY = 362;
    targetHeight = 78;
    switch (menuSystemShowsTab() ? MENU_SYSTEM_STATE_TAB : x1_MenuWork.state) {
    case MENU_SYSTEM_STATE_TAB:
    case MENU_SYSTEM_STATE_TAB_CHOICE: {
        /* PORT: the bar grows upward to hold the whole help of the setting. */
        int lines = menuSystemTabHelpLines < MENU_SYSTEM_HELP_PAGE_LINES ? menuSystemTabHelpLines
                                                                         : MENU_SYSTEM_HELP_PAGE_LINES;

        targetHeight = (short)(lines * MENU_SYSTEM_HELP_LINE + 12);
        if (targetHeight < 78)
            targetHeight = 78;
        targetY = (short)(MENU_SYSTEM_HELP_BOTTOM - targetHeight);
        break;
    }
    case MENU_SYSTEM_STATE_LIST:
    case MENU_SYSTEM_STATE_SOUND_OUTPUT:
    case MENU_SYSTEM_STATE_RADAR:
    case MENU_SYSTEM_STATE_VIBRATION:
    case MENU_SYSTEM_STATE_CURSOR_MEMORY:
    case MENU_SYSTEM_STATE_DEFAULT:
    case MENU_SYSTEM_STATE_HDD:
        /* A draw run shows the text the last pass copied. */
        if (!x1_StepDrawRun)
            x1_eMessageCpyN(info->text, sizeof(info->text), messageTable.messages[x1_MenuWork.messageIndex]);
        break;
    default: targetY = 512; break;
    }
    x1_MoveSlide(&info->window.y, &targetY, 3.0f);
    x1_MoveSlide(&info->window.height, &targetHeight, 3.0f);
    info->bar.text = menuSystemShowsTab() ? menuSystemTabHelpPage : info->text;
    x1_WindowDXMain(&info->window);
    /* PORT: the more mark of a help with pages, where and as the game's help bars blink it, at the
     * bar's right end. */
    if (menuSystemShowsTab() && menuSystemTabHelpPages > 1 &&
        info->window.state == WINDOWDX_STATE_READY) {
        int outerAnchor = x1_frame_anchor();

        x1_frame_anchor_set(ZR_ANCHOR_RIGHT);
        menuSystemTabHelpMore.x1_image = MENU_SYSTEM_HELP_MORE_MARK;
        x1_endSpriteSet(&menuSystemTabHelpMore, 255);
        menuSystemTabHelpMore.r = menuSystemTabHelpMore.g = menuSystemTabHelpMore.b =
            (unsigned char)(((menuSystemTabHelpBlink * 4) & 24) + 72);
        menuSystemTabHelpMore.color = info->window.style;
        menuSystemTabHelpMore.x = info->window.x + info->window.width - 64;
        menuSystemTabHelpMore.y = info->window.y + info->window.height - 30;
        if (!x1_StepDrawRun)
            menuSystemTabHelpBlink++;
        x1_endPrintExtFunc(info->window.style, END_PRINT_CMD_SPRITE, &menuSystemTabHelpMore);
        x1_frame_anchor_set(outerAnchor);
    }
}

/* The message bar crosses the whole picture and slides in from below, so it spans the wide picture.
 * The help of a setting is laid out again when the bar's width has changed with the picture's. */
void x1_MenuSystemInfoMain(void) {
    if (menuSystemShowsTab() && menuSystemTabHelpWiden != x1_frame_span_widening()) {
        menuSystemTabHelpWiden = x1_frame_span_widening();
        menuSystemTabRefresh();
    }
    x1_frame_anchor_set(ZR_ANCHOR_SPAN);
    menuSystemInfoDraw();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/*
 * Draws the options screen: the title window with the option labels and
 * values, plus the choice and confirm windows that slide in for the current
 * MenuWork.state.
 */
/* Where the option, choice and confirm windows wait, past the right edge of a wider picture too. */
#define MENU_SYSTEM_MENU_X_HIDDEN (528 + x1_frame_picture_extend())
/* PORT: the option window keeps the one size of the tabs, wider than the game's, and stays where
 * it is while a choice is open. The choice window opens over its right end, past the values, and
 * the confirm window of Default over the rows without a value, beside Default. The game slid the
 * option window left to make room beside it. */
#define MENU_SYSTEM_CHOICE_X 390
#define MENU_SYSTEM_CONFIRM_X 321
#define MENU_SYSTEM_CONFIRM_Y 216

/* PORT: rows shown in the game's Options tab: omits Monitor Settings (CRT display centering, a no-op
 * on PC) and the PS2 HDD option. */
static const signed char menuSystemVisibleRows[] = {
    MENU_SYSTEM_OPTION_SOUND_OUTPUT,
    MENU_SYSTEM_OPTION_CURSOR_MEMORY,
    MENU_SYSTEM_OPTION_VIBRATION,
    MENU_SYSTEM_OPTION_RADAR,
    MENU_SYSTEM_OPTION_DEFAULT,
};
#define MENU_SYSTEM_VISIBLE_COUNT ((int)(sizeof(menuSystemVisibleRows) / sizeof(menuSystemVisibleRows[0])))

static int menuSystemVisibleSlot(int option) {
    for (int i = 0; i < MENU_SYSTEM_VISIBLE_COUNT; i++) {
        if (menuSystemVisibleRows[i] == option)
            return i;
    }
    return 0;
}

static void menuSystemMenuDraw(void) {
    MenuSystemMenuBlock *menu = x1_MenuSystemMenu;
    short titleTarget;
    short choiceTarget;
    short confirmTarget;
    int row;
    ECursolMainData *labelCursor;
    WindowDX *confirmWindow;
    WindowDX *choiceWindow;
    ECursolMainData *choiceCursor;

    /* INIT builds the windows once; RUN only reuses the blocks. */
    switch (menu->state) {
    case MENU_SYSTEM_BLOCK_INIT:
        menu->color = MENU_SYSTEM_WINDOW_STYLE;
        x1_WindowDXSet(&menu->titleWindow);
        menu->titleWindow.x = MENU_SYSTEM_MENU_X_HIDDEN;
        menu->titleWindow.y = 116;
        menu->titleWindow.style = menu->color;
        menu->titleWindow.width = 397;
        menu->titleWindow.height = 174;
        menu->titleWindow.tag_id = x1_text(X1_TEXT_MAIN_CONFIGURATION_TEXT);
        menu->titleWindow.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(&menu->titleWindow);
        menu->titleWindow.state = WINDOWDX_STATE_READY;
        /* PORT: every row of the blocks, also the one only a program tab shows. */
        for (row = 0; row < (int)(sizeof(menu->label) / sizeof(menu->label[0])); row++) {
            x1_eMessageSet(&menu->label[row], 0);
            menu->label[row].mode = E_MODE_SHOW_START;
            menu->label[row].draw_parameter = menu->color + 2;
            x1_eMessageSet(&menu->value[row], 0);
            menu->value[row].mode = E_MODE_SHOW_START;
            menu->value[row].draw_parameter = menu->color + 2;
        }
        if (x1_MenuWork.hddMounted == 0) {
            menu->label[MENU_SYSTEM_OPTION_HDD].color_b = MENU_SYSTEM_DISABLED_GRAY;
            menu->label[MENU_SYSTEM_OPTION_HDD].color_g = MENU_SYSTEM_DISABLED_GRAY;
            menu->label[MENU_SYSTEM_OPTION_HDD].color_r = MENU_SYSTEM_DISABLED_GRAY;
            menu->value[MENU_SYSTEM_OPTION_HDD].color_b = MENU_SYSTEM_DISABLED_GRAY;
            menu->value[MENU_SYSTEM_OPTION_HDD].color_g = MENU_SYSTEM_DISABLED_GRAY;
            menu->value[MENU_SYSTEM_OPTION_HDD].color_r = MENU_SYSTEM_DISABLED_GRAY;
        }
        labelCursor = &menu->labelCursor;
        choiceWindow = &menu->choiceWindow;
        x1_eCursolSet(labelCursor, 0);
        menu->labelCursor.work = menu->color + 2;
        labelCursor->state = E_MODE_SHOW_START;
        x1_WindowDXSet(choiceWindow);
        choiceWindow->x = MENU_SYSTEM_MENU_X_HIDDEN;
        menu->choiceWindow.y = 116;
        menu->choiceWindow.style = menu->color;
        menu->choiceWindow.width = 113;
        menu->choiceWindow.height = 70;
        menu->choiceWindow.tag_id = x1_text(X1_TEXT_MAIN_SELECTION_TEXT);
        menu->choiceWindow.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(choiceWindow);
        menu->choiceWindow.state = WINDOWDX_STATE_READY;
        for (row = 0; row < MENU_SYSTEM_CHOICE_ROWS; row++) {
            x1_eMessageSet(&menu->choiceLabel[row], msg01_2_0036DD20[0]);
            menu->choiceLabel[row].mode = E_MODE_SHOW_START;
            menu->choiceLabel[row].draw_parameter = menu->color + 2;
        }
        choiceCursor = &menu->choiceCursor;
        confirmWindow = &menu->confirmWindow;
        x1_eCursolSet(choiceCursor, 0);
        menu->choiceCursor.work = menu->color + 2;
        choiceCursor->state = E_MODE_SHOW_START;
        x1_WindowDXSet(confirmWindow);
        confirmWindow->x = MENU_SYSTEM_MENU_X_HIDDEN + 16;
        menu->confirmWindow.y = MENU_SYSTEM_CONFIRM_Y;
        menu->confirmWindow.style = menu->color;
        menu->confirmWindow.width = 169;
        menu->confirmWindow.height = 102;
        menu->confirmWindow.tag_id = x1_text(X1_TEXT_MAIN_SELECTION_TEXT);
        menu->confirm.text = msg03_4_0036DD30[1];
        menu->confirmWindow.close_callback = x1_MenuSelectWindow;
        menu->confirmWindow.close_callback_arg = &menu->confirm;
        menu->confirm.heading = msg03_4_0036DD30[0];
        menu->confirm.x1_cursor = 0;
        menu->confirmWindow.state = menu->confirm.rows = 1;
        x1_WindowDXMain(confirmWindow);
        menu->confirmWindow.state = WINDOWDX_STATE_READY;
        menu->state = MENU_SYSTEM_BLOCK_RUN;
        break;
    case MENU_SYSTEM_BLOCK_RUN:
        labelCursor = &menu->labelCursor;
        choiceWindow = &menu->choiceWindow;
        choiceCursor = &menu->choiceCursor;
        confirmWindow = &menu->confirmWindow;
        break;
    default: return;
    }

    /* Target x of each window for the current MenuWork.state. */
    titleTarget = MENU_SYSTEM_MENU_X_HIDDEN;
    choiceTarget = MENU_SYSTEM_MENU_X_HIDDEN;
    confirmTarget = MENU_SYSTEM_MENU_X_HIDDEN;
    {
        const int tab = menuSystemShowsTab();
        const char *tag = tab ? zsettings_page_tab_name(menuSystemTab) : x1_text(X1_TEXT_MAIN_CONFIGURATION_TEXT);

        short targetY = 104;

        /* Every tab's window has one size, the game's list in it too, so that changing the tab
         * changes only the rows. */
        menu->titleWindow.width = 480;
        menu->titleWindow.height = MENU_SYSTEM_TAB_ROWS * MENU_SYSTEM_ROW_HEIGHT + 6;
        x1_MoveSlide(&menu->titleWindow.y, &targetY, 3.0f);
        /* The title's letters are laid out when it is set. */
        if (!x1_StepDrawRun && menu->titleWindow.tag_id != tag) {
            menu->titleWindow.tag_id = tag;
            x1_eTagFontSet(&menu->titleWindow.title_font, tag);
        }
    }
    switch (x1_MenuWork.state) {
    case MENU_SYSTEM_STATE_TAB:
    case MENU_SYSTEM_STATE_TAB_CHOICE: titleTarget = 16; break;
    case MENU_SYSTEM_STATE_LIST: titleTarget = 16; break;
    case MENU_SYSTEM_STATE_SOUND_OUTPUT:
        if (!x1_StepDrawRun && (unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER)) {
            menu->choiceWindow.height = 54;
            menu->choiceLabel[0].text = msg01_2_0036DD20[0];
            menu->choiceLabel[1].text = msg01_2_0036DD20[1];
            menu->choiceLabel[2].text = 0;
        }
        titleTarget = 16;
        choiceTarget = MENU_SYSTEM_CHOICE_X;
        break;
    case MENU_SYSTEM_STATE_RADAR:
    case MENU_SYSTEM_STATE_VIBRATION:
    case MENU_SYSTEM_STATE_CURSOR_MEMORY:
    case MENU_SYSTEM_STATE_HDD:
        if (!x1_StepDrawRun && (unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER)) {
            menu->choiceWindow.height = 54;
            menu->choiceLabel[0].text = msg02_3_0036DD28[0];
            menu->choiceLabel[1].text = msg02_3_0036DD28[1];
            menu->choiceLabel[2].text = 0;
        }
        titleTarget = 16;
        choiceTarget = MENU_SYSTEM_CHOICE_X;
        break;
    case MENU_SYSTEM_STATE_DEFAULT:
        titleTarget = 16;
        confirmTarget = MENU_SYSTEM_CONFIRM_X;
        break;
    }
    for (row = 0; row < 1; row++) {
        WindowDX *titleWindow = &menu->titleWindow + row;
        menuSystemSlide(&titleWindow->x, titleTarget, &menuSystemTitleParked);
        x1_WindowDXMain(titleWindow);
    }
    if (menuSystemShowsTab()) {
        /* PORT: the rows of the program's tab, all in the colour of the first row. */
        for (row = 0; row < MENU_SYSTEM_TAB_ROWS; row++) {
            menu->label[row].color_r = menu->value[row].color_r = menu->label[0].color_r;
            menu->label[row].color_g = menu->value[row].color_g = menu->label[0].color_g;
            menu->label[row].color_b = menu->value[row].color_b = menu->label[0].color_b;
            menu->label[row].x = menu->titleWindow.x + 19;
            menu->label[row].y = menu->titleWindow.y + row * MENU_SYSTEM_ROW_HEIGHT + 3;
            menu->label[row].text = menuSystemTabLabel[row];
            x1_eMessageMain(&menu->label[row]);
            menu->value[row].x = menu->titleWindow.x + 280;
            menu->value[row].y = menu->titleWindow.y + row * MENU_SYSTEM_ROW_HEIGHT + 3;
            menu->value[row].text = menuSystemTabValue[row];
            if (x1_MenuWork.state != MENU_SYSTEM_STATE_TAB_CHOICE)
                x1_eMessageMain(&menu->value[row]);
        }
        menu->labelCursor.x = menu->titleWindow.x + 3;
        menu->labelCursor.y =
            menu->titleWindow.y + (menuSystemTabCursor - menuSystemTabScroll) * MENU_SYSTEM_ROW_HEIGHT + 7;
        x1_eCursolMain(labelCursor);
        /* The marks of rows above and below the window, where the game's lists show them. */
        if (!x1_StepDrawRun) {
            if (menuSystemTabScroll > 0)
                x1_eCursolModeChange(&menuSystemTabMore[0], E_MODE_RUN_START);
            else
                menuSystemTabMore[0].state = E_MODE_HIDE_START;
            if (menuSystemTabScroll + MENU_SYSTEM_TAB_ROWS < menuSystemTabCount)
                x1_eCursolModeChange(&menuSystemTabMore[1], E_MODE_RUN_START);
            else
                menuSystemTabMore[1].state = E_MODE_HIDE_START;
        }
        for (row = 0; row < 2; row++) {
            menuSystemTabMore[row].x = menu->titleWindow.x + menu->titleWindow.width - 17;
            menuSystemTabMore[row].work = menu->color + 2;
            x1_eCursolMain(&menuSystemTabMore[row]);
        }
        menuSystemTabMore[0].y = menu->titleWindow.y + 4;
        menuSystemTabMore[1].y = menu->titleWindow.y + menu->titleWindow.height - 19;
    } else {
        MenuSystemOptionNames *settingLabels[MENU_SYSTEM_OPTION_COUNT];
        __builtin_memcpy(settingLabels, x1_settingLabelNames, sizeof(settingLabels));
        for (int slot = 0; slot < MENU_SYSTEM_VISIBLE_COUNT; slot++) {
            row = menuSystemVisibleRows[slot];
            menu->label[row].x = menu->titleWindow.x + 19;
            menu->label[row].text = msg00_1_0036DD00[row];
            menu->label[row].y = menu->titleWindow.y + slot * MENU_SYSTEM_ROW_HEIGHT + 3;
            x1_eMessageMain(&menu->label[row]);
            if (row != MENU_SYSTEM_OPTION_DEFAULT) {
                menu->value[row].text = (*settingLabels[row])[x1_MenuWork.options[row]];
                menu->value[row].x = menu->titleWindow.x + 303;
                menu->value[row].y = menu->titleWindow.y + slot * MENU_SYSTEM_ROW_HEIGHT + 3;
                x1_eMessageMain(&menu->value[row]);
            }
        }
        menu->labelCursor.x = menu->titleWindow.x + 3;
        menu->labelCursor.y =
            menu->titleWindow.y + menuSystemVisibleSlot(x1_MenuWork.messageIndex) * MENU_SYSTEM_ROW_HEIGHT + 7;
        x1_eCursolMain(labelCursor);
    }
    menuSystemSlide(&choiceWindow->x, choiceTarget, &menuSystemChoiceParked);
    x1_WindowDXMain(choiceWindow);
    for (row = 0; row < MENU_SYSTEM_CHOICE_ROWS; row++) {
        menu->choiceLabel[row].x = menu->choiceWindow.x + 19;
        menu->choiceLabel[row].y = menu->choiceWindow.y + row * MENU_SYSTEM_ROW_HEIGHT + 3;
        x1_eMessageMain(&menu->choiceLabel[row]);
    }
    menu->choiceCursor.x = menu->choiceWindow.x + 3;
    menu->choiceCursor.y = menu->choiceWindow.y + x1_MenuWork.choiceIndex * MENU_SYSTEM_ROW_HEIGHT + 7;
    x1_eCursolMain(choiceCursor);
    menuSystemSlide(&confirmWindow->x, confirmTarget, &menuSystemConfirmParked);
    menu->confirm.x1_cursor = x1_MenuWork.choiceIndex;
    x1_WindowDXMain(confirmWindow);
}

/* PORT: the choice window of a program tab's option: built on the first pass, it slides in over
 * the right end of the tab's window as the game's choice window does. */
static void menuSystemTabChoiceDraw(void) {
    WindowDX *window = &menuSystemTabChoice;
    short target = MENU_SYSTEM_MENU_X_HIDDEN;
    int style = MENU_SYSTEM_WINDOW_STYLE;
    int row;

    if (!menuSystemTabChoiceReady) {
        short height = window->height;

        if (x1_StepDrawRun)
            return;
        x1_WindowDXSet(window);
        window->x = MENU_SYSTEM_MENU_X_HIDDEN;
        window->y = 116;
        window->style = style;
        window->width = 113;
        window->height = height > 0 ? height : 54;
        window->tag_id = x1_text(X1_TEXT_MAIN_SELECTION_TEXT);
        window->state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(window);
        window->state = WINDOWDX_STATE_READY;
        for (row = 0; row < MENU_SYSTEM_TAB_CHOICE_ROWS; row++) {
            x1_eMessageSet(&menuSystemTabChoiceLabel[row], menuSystemTabChoiceText[row]);
            menuSystemTabChoiceLabel[row].mode = E_MODE_SHOW_START;
            menuSystemTabChoiceLabel[row].draw_parameter = style + 2;
        }
        x1_eCursolSet(&menuSystemTabChoiceCursor, 0);
        menuSystemTabChoiceCursor.work = style + 2;
        menuSystemTabChoiceCursor.state = E_MODE_SHOW_START;
        x1_eCursolSet(&menuSystemTabChoiceMore[0], 1);
        x1_eCursolSet(&menuSystemTabChoiceMore[1], 2);
        menuSystemTabChoiceReady = 1;
    }
    if (x1_MenuWork.state == MENU_SYSTEM_STATE_TAB_CHOICE)
        target = MENU_SYSTEM_TAB_CHOICE_X;
    window->width = menuSystemTabChoiceWidth > 0 ? menuSystemTabChoiceWidth : 113;
    window->y = menuSystemTabChoiceY > 0 ? menuSystemTabChoiceY : 116;
    menuSystemSlide(&window->x, target, &menuSystemTabChoiceParked);
    x1_WindowDXMain(window);
    if (window->x >= MENU_SYSTEM_MENU_X_HIDDEN - 4)
        return;
    for (row = 0; row < MENU_SYSTEM_TAB_CHOICE_ROWS; row++) {
        menuSystemTabChoiceLabel[row].x = window->x + 19;
        menuSystemTabChoiceLabel[row].y = window->y + row * MENU_SYSTEM_ROW_HEIGHT + 3;
        menuSystemTabChoiceLabel[row].text = menuSystemTabChoiceText[row];
        x1_eMessageMain(&menuSystemTabChoiceLabel[row]);
    }
    menuSystemTabChoiceCursor.x = window->x + 3;
    menuSystemTabChoiceCursor.y =
        window->y + (menuSystemTabChoiceIndex - menuSystemTabChoiceScroll) * MENU_SYSTEM_ROW_HEIGHT + 7;
    x1_eCursolMain(&menuSystemTabChoiceCursor);
    if (!x1_StepDrawRun) {
        if (menuSystemTabChoiceScroll > 0)
            x1_eCursolModeChange(&menuSystemTabChoiceMore[0], E_MODE_RUN_START);
        else
            menuSystemTabChoiceMore[0].state = E_MODE_HIDE_START;
        if (menuSystemTabChoiceScroll + MENU_SYSTEM_TAB_CHOICE_ROWS < menuSystemTabChoiceCount)
            x1_eCursolModeChange(&menuSystemTabChoiceMore[1], E_MODE_RUN_START);
        else
            menuSystemTabChoiceMore[1].state = E_MODE_HIDE_START;
    }
    for (row = 0; row < 2; row++) {
        menuSystemTabChoiceMore[row].x = window->x + window->width - 17;
        menuSystemTabChoiceMore[row].y = row == 0 ? window->y + 4 : window->y + window->height - 19;
        menuSystemTabChoiceMore[row].work = style + 2;
        x1_eCursolMain(&menuSystemTabChoiceMore[row]);
    }
}

/* The option, choice and confirm windows wait past the right edge of the picture and slide in from
 * it. They move as one group, and stand where they stand in the 4:3 picture, at its centre. */
void x1_MenuSystemMenuMain(void) {
    menuSystemMenuDraw();
    menuSystemTabChoiceDraw();
}

/* Resets the system options to their defaults and applies them to the sound,
 * radar, vibration and HDD settings. */
void x1_MenuSystemInitSet(void) {
    PartyDataPrefix *party;

    x1_SsdSetOutputMode(1);
    x1_SaveData[SAVE_DATA_SOUND_OUTPUT] = 1;
    x1_MenuWork.soundOutput = 0;
    x1_SaveData[SAVE_DATA_CURSOR_MEMORY] = 0;
    x1_MenuWork.padMode = 0;
    x1_SaveData[SAVE_DATA_VIBRATION] = 0;
    x1_PadData[0].actuator_pending = 0;
    x1_PadData[1].actuator_pending = 0;
    x1_MenuWork.radarMode = 0;
    x1_PartyRadarDispSet(1);
    party = x1_PartyDataGet();
    x1_MenuWork.displayMode = party->radar_disp ^ 1;
    x1_tyaDisplaySetting(TYA_DISPLAY_RESET);
    if (x1_MenuWork.hddMounted != 0) {
        x1_SaveData[SAVE_DATA_HDD] = 0;
        x1_xglHddActivate(1);
        x1_MenuWork.hddActive = x1_SaveData[SAVE_DATA_HDD];
    }
    menuSystemOptionsStore();
}

/*
 * PORT: the options of this screen are settings of the program for every save (x1_options.h),
 * not values of the save. Writes them into the save data where the game reads them and applies
 * them to the sound, the pads, the radar and the display, as the original did with the values
 * of a loaded save (GamePopSaveDataUser).
 */
void x1_MenuSystemOptionsApply(void) {
    X1SystemOptions values;
    short screen;
    int vibration;

    x1_system_options_get(&values);
    x1_SaveData[SAVE_DATA_SOUND_OUTPUT] = values.stereo ? 1 : 0;
    x1_SsdSetOutputMode(x1_SaveData[SAVE_DATA_SOUND_OUTPUT]);
    /* The save keeps 0 for the cursors kept and 0 for the vibration on. */
    x1_SaveData[SAVE_DATA_CURSOR_MEMORY] = values.cursor_memory ? 0 : 1;
    vibration = values.vibration ? 0 : 1;
    x1_SaveData[SAVE_DATA_VIBRATION] = vibration;
    x1_PadData[0].actuator_pending = vibration;
    x1_PadData[1].actuator_pending = vibration;
    x1_PartyRadarDispSet(values.radar ? 1 : 0);
    screen = 0;
    memcpy(&x1_SaveData[X1_SAVE_DISPLAY_X], &screen, sizeof(screen));
    memcpy(&x1_SaveData[X1_SAVE_DISPLAY_Y], &screen, sizeof(screen));
    x1_tyaDisplaySetting(TYA_DISPLAY_APPLY);
}

/* PORT: keeps the values the player chose on this screen as the program's settings. */
static void menuSystemOptionsStore(void) {
    X1SystemOptions values;

    values.stereo = x1_SaveData[SAVE_DATA_SOUND_OUTPUT] != 0;
    values.cursor_memory = x1_SaveData[SAVE_DATA_CURSOR_MEMORY] == 0;
    values.vibration = x1_SaveData[SAVE_DATA_VIBRATION] == 0;
    values.radar = x1_PartyDataGet()->radar_disp != 0;
    x1_system_options_set(&values);
}

/*
 * Advances the options screen by one frame: applies the pending state change,
 * handles the pad input of the current state, then draws the panel, info and
 * menu blocks.
 */
void x1_subMenuSystemMain(void) {
    unsigned char optionStates[7];
    int outputModes[2];
    int displayModes[2];
    int vibrationModes[2];
    int padModes[2];
    int hddModes[2];

    /* A draw run (main/step_loop.h) draws the blocks as the last pass left them and changes nothing. */
    if (!x1_StepDrawRun) {
        if (x1_MenuWork.state != x1_MenuWork.nextState) {
            x1_MenuWork.state = x1_MenuWork.nextState;
            x1_MenuWork.flags |= MENU_FLAG_ENTER;
        } else {
            x1_MenuWork.flags &= ~MENU_FLAG_ENTER;
        }
        if (x1_MenuWork.inputDelay != 0)
            x1_MenuWork.inputDelay--;

        /* Pad input of the current state; each choice sets nextState. */
        switch (x1_MenuWork.state) {
        case MENU_SYSTEM_STATE_LIST:
            /* PORT: L1 and R1 go to the program's tabs. */
            if (x1_MenuWork.inputDelay == 0 && menuSystemTabInput())
                break;
            if (x1_MenuWork.inputDelay == 0) {
                int slot = menuSystemVisibleSlot(x1_MenuWork.messageIndex);
                slot = x1_MenuSelectMove(slot, MENU_SYSTEM_VISIBLE_COUNT, 0);
                x1_MenuWork.messageIndex = menuSystemVisibleRows[slot];
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    __builtin_memcpy(optionStates, x1_optionStateTable, sizeof(optionStates));
                    if (optionStates[x1_MenuWork.messageIndex] != 0) {
                        x1_MenuWork.nextState = optionStates[x1_MenuWork.messageIndex];
                        x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                        x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    }
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_CLOSE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        case MENU_SYSTEM_STATE_SOUND_OUTPUT:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.choiceIndex = 0;
            if (x1_MenuWork.inputDelay != 0)
                break;
            {
                x1_MenuWork.choiceIndex = x1_MenuSelectMove(x1_MenuWork.choiceIndex, MENU_SYSTEM_CHOICE_COUNT, 0);
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    __builtin_memcpy(outputModes, x1_outputModeTable, sizeof(outputModes));
                    x1_SsdSetOutputMode(outputModes[x1_MenuWork.choiceIndex]);
                    x1_SaveData[SAVE_DATA_SOUND_OUTPUT] = outputModes[x1_MenuWork.choiceIndex];
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_MenuWork.soundOutput = x1_SaveData[SAVE_DATA_SOUND_OUTPUT] ^ 1;
                    menuSystemOptionsStore();
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        case MENU_SYSTEM_STATE_RADAR:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.choiceIndex = 0;
            if (x1_MenuWork.inputDelay != 0)
                break;
            {
                x1_MenuWork.choiceIndex = x1_MenuSelectMove(x1_MenuWork.choiceIndex, MENU_SYSTEM_CHOICE_COUNT, 0);
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    PartyDataPrefix *party;
                    __builtin_memcpy(displayModes, x1_displayModeTable, sizeof(displayModes));
                    x1_PartyRadarDispSet(displayModes[x1_MenuWork.choiceIndex]);
                    party = x1_PartyDataGet();
                    x1_MenuWork.displayMode = party->radar_disp ^ 1;
                    menuSystemOptionsStore();
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        case MENU_SYSTEM_STATE_VIBRATION:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.choiceIndex = 0;
            if (x1_MenuWork.inputDelay != 0)
                break;
            {
                x1_MenuWork.choiceIndex = x1_MenuSelectMove(x1_MenuWork.choiceIndex, MENU_SYSTEM_CHOICE_COUNT, 0);
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    __builtin_memcpy(vibrationModes, x1_vibrationModeTable, sizeof(vibrationModes));
                    x1_PadData[0].actuator_pending = vibrationModes[x1_MenuWork.choiceIndex];
                    x1_SaveData[SAVE_DATA_VIBRATION] = vibrationModes[x1_MenuWork.choiceIndex];
                    x1_PadData[1].actuator_pending = vibrationModes[x1_MenuWork.choiceIndex];
                    x1_MenuWork.radarMode = vibrationModes[x1_MenuWork.choiceIndex];
                    menuSystemOptionsStore();
                    if (vibrationModes[x1_MenuWork.choiceIndex] == 0)
                        x1_MenuBibrationSet(0, 1, MENU_SYSTEM_VIBRATION_TEST_STRENGTH, MENU_SYSTEM_VIBRATION_TEST_DURATION);
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        case MENU_SYSTEM_STATE_CURSOR_MEMORY:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.choiceIndex = 0;
            if (x1_MenuWork.inputDelay != 0)
                break;
            {
                x1_MenuWork.choiceIndex = x1_MenuSelectMove(x1_MenuWork.choiceIndex, MENU_SYSTEM_CHOICE_COUNT, 0);
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    __builtin_memcpy(padModes, x1_padModeTable, sizeof(padModes));
                    x1_SaveData[SAVE_DATA_CURSOR_MEMORY] = padModes[x1_MenuWork.choiceIndex];
                    x1_MenuWork.padMode = padModes[x1_MenuWork.choiceIndex];
                    menuSystemOptionsStore();
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        case MENU_SYSTEM_STATE_DEFAULT:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.choiceIndex = 0;
            if (x1_MenuWork.inputDelay != 0)
                break;
            {
                x1_MenuWork.choiceIndex = x1_MenuSelectMove(x1_MenuWork.choiceIndex, MENU_SYSTEM_CHOICE_COUNT, 0);
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    if (x1_MenuWork.choiceIndex == 0) {
                        x1_MenuSystemInitSet();
                        x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                        x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                        x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    } else {
                        x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                        x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                        x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                    }
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        case MENU_SYSTEM_STATE_HDD:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.choiceIndex = 0;
            if (x1_MenuWork.inputDelay != 0)
                break;
            {
                x1_MenuWork.choiceIndex = x1_MenuSelectMove(x1_MenuWork.choiceIndex, MENU_SYSTEM_CHOICE_COUNT, 0);
                if (x1_PadData[0].pressed & PAD_CIRCLE) {
                    __builtin_memcpy(hddModes, x1_hddModeTable, sizeof(hddModes));
                    x1_SaveData[SAVE_DATA_HDD] = hddModes[x1_MenuWork.choiceIndex] ^ 1;
                    x1_xglHddActivate(hddModes[x1_MenuWork.choiceIndex]);
                    x1_MenuWork.hddActive = x1_SaveData[SAVE_DATA_HDD];
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
                if (x1_PadData[0].pressed & PAD_CROSS) {
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            }
            break;
        /* PORT: a tab of the program's settings. */
        case MENU_SYSTEM_STATE_TAB:
            if (x1_MenuWork.inputDelay != 0 || menuSystemTabInput())
                break;
            menuSystemTabRefresh();
            {
                int previous = menuSystemTabCursor;

                menuSystemTabCursor = x1_MenuSelectMove(menuSystemTabCursor, menuSystemTabCount, 0);
                if (menuSystemTabCursor != previous)
                    menuSystemTabHelpPageIndex = 0;
            }
            if ((x1_PadData[0].pressed & PAD_R2) && menuSystemTabHelpPages > 1) {
                menuSystemTabHelpPageIndex = (menuSystemTabHelpPageIndex + 1) % menuSystemTabHelpPages;
                x1_xglSoundEffectNormalID(SE_CURSOR, 0);
            }
            if (menuSystemTabCursor < menuSystemTabCount) {
                ZcfgOption *option = menuSystemTabOptions[menuSystemTabCursor];
                int direction = 0;

                /* Circle opens the choices of an option of choices or of a range, as the game's
                 * list does. */
                if ((x1_PadData[0].pressed & PAD_CIRCLE) && zsettings_page_choices(option, NULL, 0) > 0) {
                    menuSystemTabChoiceOpen(option);
                    x1_MenuWork.nextState = MENU_SYSTEM_STATE_TAB_CHOICE;
                    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    break;
                }
                if (x1_PadData[0].direction_repeated == PAD_LEFT)
                    direction = -1;
                else if (x1_PadData[0].direction_repeated == PAD_RIGHT ||
                         ((x1_PadData[0].pressed & PAD_CIRCLE) && zcfg_type(option) == ZCFG_BOOL))
                    direction = 1;
                if (direction != 0)
                    x1_xglSoundEffectNormalID(zsettings_page_step(option, direction) ? SE_CURSOR : SE_BUZZER, 0);
            }
            if (x1_PadData[0].pressed & PAD_CROSS) {
                x1_MenuWork.nextState = MENU_SYSTEM_STATE_CLOSE;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            }
            menuSystemTabRefresh();
            break;
        /* PORT: the choice window of a program tab's option. */
        case MENU_SYSTEM_STATE_TAB_CHOICE:
            if (x1_MenuWork.inputDelay != 0)
                break;
            menuSystemTabChoiceIndex = x1_MenuSelectMove(menuSystemTabChoiceIndex, menuSystemTabChoiceCount, 0);
            menuSystemTabChoiceRefresh();
            if (x1_PadData[0].pressed & PAD_CIRCLE) {
                if (menuSystemTabChoiceIndex < menuSystemTabChoiceCount)
                    zsettings_page_set(menuSystemTabChoiceOption, menuSystemTabChoiceValues[menuSystemTabChoiceIndex]);
                x1_MenuWork.nextState = MENU_SYSTEM_STATE_TAB;
                x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                menuSystemTabRefresh();
            } else if (x1_PadData[0].pressed & PAD_CROSS) {
                x1_MenuWork.nextState = MENU_SYSTEM_STATE_TAB;
                x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CHOICE;
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            }
            break;
        /* Waits for the close delay, then moves to the done state. */
        case MENU_SYSTEM_STATE_CLOSE:
            if ((unsigned char)(x1_MenuWork.flags & MENU_FLAG_ENTER))
                x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_CLOSE;
            if (x1_MenuWork.inputDelay == 0)
                x1_MenuWork.nextState = MENU_SYSTEM_STATE_DONE;
            break;
        }
    }
    x1_MenuSystemPasMain();
    x1_MenuSystemInfoMain();
    x1_MenuSystemMenuMain();
    menuSystemStripDraw();
    x1_xglFontDebugPrintf(0, 64, x1_systemText);
    x1_xglFontDebugPrintf(0, 80, x1_messageDelayFormat, x1_MenuWork.messageIndex);
}

/* Places the option blocks after workEnd, loads the saved option values and
 * checks for a mounted HDD. */
void x1_subMenuSystemInit(unsigned char *workEnd) {
    PartyDataPrefix *party;
    unsigned char *x1_cursor = workEnd + (-(uintptr_t)workEnd & 127);

    x1_MenuSystemPas = (MenuSystemPasBlock *)x1_cursor;
    x1_cursor += sizeof(*x1_MenuSystemPas);
    x1_MenuSystemPas->state = MENU_SYSTEM_BLOCK_INIT;
    x1_MenuSystemInfo = (MenuSystemInfoBlock *)x1_cursor;
    x1_cursor += sizeof(*x1_MenuSystemInfo);
    x1_MenuSystemInfo->state = MENU_SYSTEM_BLOCK_INIT;
    x1_MenuSystemMenu = (MenuSystemMenuBlock *)x1_cursor;
    x1_cursor += sizeof(*x1_MenuSystemMenu);
    x1_MenuSystemMenu->state = MENU_SYSTEM_BLOCK_INIT;
    /* PORT: the screen shows the program's settings, which a change of the settings page may have
     * made other than those in the save data. */
    x1_MenuSystemOptionsApply();
    x1_MenuWork.nextState = MENU_SYSTEM_STATE_LIST;
    /* PORT: the screen opens on the game's own list. */
    menuSystemTab = ZSETTINGS_PAGE_TAB_GAME;
    menuSystemTabCursor = 0;
    menuSystemTabScroll = 0;
    menuSystemStripReady = 0;
    menuSystemTabChoiceReady = 0;
    menuSystemTitleParked = menuSystemChoiceParked = menuSystemConfirmParked = menuSystemTabChoiceParked = 0;
    x1_eCursolSet(&menuSystemTabMore[0], 1);
    x1_eCursolSet(&menuSystemTabMore[1], 2);
    menuSystemTabRefresh();
    x1_MenuWork.flags = 0;
    x1_MenuWork.messageIndex = menuSystemVisibleRows[menuSystemVisibleSlot(x1_MenuWork.messageIndex)];
    x1_MenuWork.soundOutput = x1_SaveData[SAVE_DATA_SOUND_OUTPUT] ^ 1;
    x1_MenuWork.inputDelay = MENU_SYSTEM_DELAY_OPEN;
    x1_MenuWork.padMode = x1_SaveData[SAVE_DATA_CURSOR_MEMORY];
    x1_MenuWork.radarMode = x1_SaveData[SAVE_DATA_VIBRATION];
    party = x1_PartyDataGet();
    x1_MenuWork.displayMode = party->radar_disp ^ 1;
    x1_MenuHddCheck = x1_xglHddMount();
    if (x1_MenuHddCheck == 1 && x1_xglHddActivate(-1) != 0) {
        x1_MenuWork.hddMounted = 1;
        x1_MenuWork.hddActive = x1_SaveData[SAVE_DATA_HDD];
    } else {
        x1_MenuWork.hddActive = 1;
        x1_MenuWork.hddMounted = 0;
    }
}

/* 1 while the options screen runs its list and option states: a draw run (main/step_loop.h) can
 * draw its blocks. The display adjust screen runs inside a pass with its own loop, so no draw run
 * happens while it is open. */
int x1_MenuSystemDrawable(void) {
    return x1_MenuWork.menuState == MENU_SYSTEM_TASK_RUN && x1_MenuWork.state != MENU_SYSTEM_STATE_DONE &&
           x1_MenuSystemPas != 0 && x1_MenuSystemPas->state == MENU_SYSTEM_BLOCK_RUN && x1_MenuSystemInfo != 0 &&
           x1_MenuSystemInfo->state == MENU_SYSTEM_BLOCK_RUN && x1_MenuSystemMenu != 0 &&
           x1_MenuSystemMenu->state == MENU_SYSTEM_BLOCK_RUN;
}

/* Runs the options menu task: init, one main step per frame, then leaves to
 * the top level. A draw run only draws. */
void x1_MenuSystem(void) {
    if (x1_StepDrawRun) {
        if (x1_MenuSystemDrawable())
            x1_subMenuSystemMain();
        return;
    }
    switch (x1_MenuWork.menuState) {
        /* Both completion paths share this do { } while (0) scope. */
        do {
        case MENU_SYSTEM_TASK_INIT:
            x1_subMenuSystemInit(x1_MainMenuWorkEnd);
            x1_MenuWork.menuState = MENU_SYSTEM_TASK_RUN;
            /* fall through */
        case MENU_SYSTEM_TASK_RUN:
            x1_subMenuSystemMain();
            if (x1_MenuWork.state != MENU_SYSTEM_STATE_DONE)
                break;
            x1_MenuWork.menuState = MENU_SYSTEM_TASK_EXIT;
            /* fall through */
        case MENU_SYSTEM_TASK_EXIT: x1_ChangeTopLevel(0); break;
        } while (0);
    }
}

/*
 * PORT: runs the options screen from the title until it closes. The original had the screen
 * only in the main menu, and kept, unused, a way to run it for a caller that polls it
 * (MenuSystem2Init and MenuSystem2), which this replaces. The title's picture stays behind the
 * screen as the load and save screen shows it there (MenuFileMain): the screen takes the menu
 * background, the menu font and the window sheets, and gives them back when it closes.
 */
void x1_MenuSystemTitle(void) {
    X1StepPass pass = X1_STEP_PASS_INIT;
    unsigned char *workEnd;

    x1_xglSleep();
    x1_endPrintInit();
    x1_MenuCfTaikiPush();
    x1_endBackTexDraw((unsigned char *)-1);
    x1_xglSleep();
    memset(&x1_MenuWork, 0, 0x80);
    workEnd = x1_MenuBgTaskInit(x1_MenuWorkEndGet(), 1);
    x1_MenuLoadInit();
    x1_MenuBibrationInit();
    x1_MenuFontLoad(1, 1);
    x1_WindowTexLoad(0, MENU_SYSTEM_TEX_ASYNC | 1);
    x1_WindowTexLoad(0, MENU_SYSTEM_TEX_ASYNC | 2);
    /* One pass per logic frame while the reads end, the background running. */
    for (;;) {
        int run = x1_StepPassBegin(&pass);

        x1_StepPassDrawable(&pass, 1);
        if (!run && !x1_StepDrawRun) {
            x1_StepPassEnd(&pass);
            continue;
        }
        if (run && x1_MenuLoadSync() == 0)
            break;
        x1_MenuBgTaskMain();
        x1_StepPassEnd(&pass);
    }
    x1_StepPassLeave(&pass);
    pass = (X1StepPass)X1_STEP_PASS_INIT;

    x1_subMenuSystemInit(workEnd);
    x1_MenuWork.menuState = MENU_SYSTEM_TASK_RUN;
    /* One pass per logic frame, run at once for a press (main/step_loop.h). The frames between
     * passes draw the screen as the last pass left it. */
    for (;;) {
        int run = x1_StepPassBegin(&pass);

        x1_StepPassDrawable(&pass, x1_MenuSystemDrawable());
        if (!run && !x1_StepDrawRun) {
            x1_StepPassEnd(&pass);
            continue;
        }
        if (run && x1_MenuWork.state == MENU_SYSTEM_STATE_DONE)
            break;
        x1_subMenuSystemMain();
        x1_endPrintExtFunc(0, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_FLUSH, 0);
        x1_MenuBgTaskMain();
        x1_StepPassEnd(&pass);
    }
    x1_StepPassLeave(&pass);
    x1_MenuWork.menuState = MENU_SYSTEM_TASK_INIT;
    x1_MenuBgTaskBreak();
    x1_MenuCfTaikiPop();
    x1_MenuFontLoad(0, 0);
    x1_WindowTexLoad(0, 0);
}

/* Defined here, not with the data above: moving it before the functions that use it changes the original code or data
 * order. */
MenuSystemOptionNames *const x1_settingLabelNames[MENU_SYSTEM_OPTION_COUNT] = {
    &msg01_2_0036DD20, &msg02_3_0036DD28, &msg02_3_0036DD28, &msg02_3_0036DD28,
    &msg02_3_0036DD28, &msg02_3_0036DD28, &msg02_3_0036DD28};

unsigned char x1_optionStateTable[8] = {0x20, 0x50, 0x40, 0x30, 0x00, 0x70, 0x60, 0x00};

int x1_outputModeTable[2] = {1, 0};

int x1_displayModeTable[2] = {1, 0};

int x1_vibrationModeTable[2] = {0, 1};

int x1_padModeTable[2] = {0, 1};

int x1_hddModeTable[2] = {1, 0};

/* Text: {reset}system */
char x1_systemText[8] = X1_TEXT_ARRAY(X1_TEXT_MAIN_SYSTEM_TEXT);

/* Text: {reset}ms %2d */
char x1_messageDelayFormat[8] = "\013ms %2d";

MenuSystemPasBlock *x1_MenuSystemPas = 0;

MenuSystemInfoBlock *x1_MenuSystemInfo = 0;

MenuSystemMenuBlock *x1_MenuSystemMenu = 0;

XglClock x1__CountTime = {0};

/* TEXT: cells of the tables of this file that x1_text_mount fills. */
static const X1TextCell x1_text_cells[] = {
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[0], X1_TEXT_MAIN_MESSAGE_TEXTS_SET_ALL_SOUND_OUTPUT_DURING),
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[1], X1_TEXT_MAIN_MESSAGE_TEXTS_REMEMBER_CURSOR_LOCATION_DEFAULT),
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[2], X1_TEXT_MAIN_MESSAGE_TEXTS_SET_VIBRATION_ON_OFF_DEFAULT),
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[3], X1_TEXT_MAIN_MESSAGE_TEXTS_SET_RADAR_DISPLAY_ON_OFF),
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[4], X1_TEXT_MAIN_MESSAGE_TEXTS_ADJUST_GAME_DISPLAY_POSITION_ON),
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[5], X1_TEXT_MAIN_MESSAGE_TEXTS_SET_DATA_LOCATION_ON_HARD),
    X1_TEXT_POINTER_CELL(x1_messageTexts.messages[6], X1_TEXT_MAIN_MESSAGE_TEXTS_RETURN_TO_DEFAULT_SETTINGS),
    X1_TEXT_POINTER_CELL(msg00_0_0036DCF8[0], X1_TEXT_MAIN_MENU_SYSTEM_OPTION_HELP_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[0], X1_TEXT_MAIN_SOUND_OUTPUT_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[1], X1_TEXT_MAIN_CURSOR_LOCATION_MEMORY_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[2], X1_TEXT_MAIN_VIBRATION_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[3], X1_TEXT_MAIN_RADAR_DISPLAY_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[4], X1_TEXT_MAIN_MONITOR_SETTINGS_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[5], X1_TEXT_MAIN_MENU_SYSTEM_HDD_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD00[6], X1_TEXT_MAIN_MENU_SYSTEM_DEFAULT_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036DD20[0], X1_TEXT_MAIN_MENU_SYSTEM_STEREO_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036DD20[1], X1_TEXT_MAIN_MENU_SYSTEM_MONO_TEXT),
    X1_TEXT_POINTER_CELL(msg02_3_0036DD28[0], X1_TEXT_MAIN_MENU_SYSTEM_ON_TEXT),
    X1_TEXT_POINTER_CELL(msg02_3_0036DD28[1], X1_TEXT_MAIN_MENU_SYSTEM_OFF_TEXT),
    X1_TEXT_POINTER_CELL(msg03_4_0036DD30[0], X1_TEXT_MAIN_PROCEED_QUESTION_TEXT),
    X1_TEXT_POINTER_CELL(msg03_4_0036DD30[1], X1_TEXT_MAIN_MENU_SYSTEM_YES_NO_TEXT),
    X1_TEXT_ARRAY_CELL(x1_systemText, X1_TEXT_MAIN_SYSTEM_TEXT),
};
X1_TEXT_CELLS(x1_text_cells)
