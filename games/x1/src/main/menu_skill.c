#include "common.h"
#include "x1_auto_set.h"
#include "main/step_loop.h"
#include "main/menu_pages_draw.h"
#include "shared.h"
#include "main/party.h"
#include "menu_skill.h"
#include "main/menu_skill.h"
#include "main/menu_system.h"
#include "x1_frame.h"
#include "x1_text.h"

/* Slide targets that hide a window outside the wide picture: the original places moved out by the extension. */
#undef SKILL_OFFSCREEN_RIGHT
#define SKILL_OFFSCREEN_RIGHT (528 + x1_frame_picture_extend())
#define SKILL_OFFSCREEN_LEFT(x) ((x) - x1_frame_picture_extend())
#define SKILL_STATUS_HIDDEN_X(i) (((i) & 1) ? 544 + x1_frame_picture_extend() : -272 - x1_frame_picture_extend())

static const char *msg_0_0036DD58[3] = {X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SKILL_TITLE_TEXT),
                                        X1_TEXT_CELL(X1_TEXT_MAIN_SKILL_EXTRACT_COMMAND_TEXT),
                                        X1_TEXT_CELL(X1_TEXT_MAIN_MENU_SKILL_SET_SUFFIX_TEXT)};

static short MenuSkillParty[SKILL_PARTY_MAX];

/* Parts of the list window code (e_battle_win_open.c) that only lay out and draw. */
void x1_subMWPosSet(WindowSPCursor *list);
void x1_subMWDraw(WindowSPCursor *list);

/*
 * Drawing between passes (main/step_loop.h). The fields that the slides move show the value
 * reached of the step while the picture is between two passes, so a test on where a slide
 * stands reads its value after the step through this.
 */
static short skillSlideLogical(short *field) {
    short logical = x1_StepShownLogical(field);

    x1_StepShownAgain(field);
    return logical;
}

/* Whether each message line of the skill window is drawn, as the last pass decided. */
static int skillPasShown[SKILL_PAS_MESSAGE_COUNT];
/* The values of the arrows and icons before the step of the last pass. */
static short skillArrowFrom[2];
static int skillCategoryPulseFrom;
static int skillCategoryEdgeFrom[2];

unsigned int x1_SkillSetLvGet(int skill_id) {
    int skill_index = (unsigned short)skill_id;
    MenuSkillData *skill_data = x1_SkillDataBuf;

    if (skill_index <= 0)
        return 0;
    return skill_data->level_cap_by_skill_id[skill_index - 1];
}

int x1_SkillGetPtGet(int skill_id) {
    int skill_index = (unsigned short)skill_id;
    MenuSkillData *skill_data = x1_SkillDataBuf;

    if (skill_index <= 0)
        return 0;
    return skill_data->point_cost_by_skill_id[skill_index];
}

unsigned short x1_SkillNextLvGet(int level) {
    return x1_SkillDataBuf->next_level_points[level];
}

unsigned int x1_SkillCharSkillLvGet(int character_id) {
    PartyDataPrefix *party = x1_PartyDataGet();
    PartySkillLevelArray *skill_levels = &party->skill_levels;
    int character_index = (unsigned short)character_id;

    if (character_index == 0)
        return 0;
    if (character_index >= SKILL_CHARACTER_ID_END)
        return 0;
    return skill_levels->level_by_character[character_id - 1];
}

/*
 * Spends point_delta skill points of a character toward its next skill level.
 * Reaching the threshold plays the decide sound and raises the level. Returns 1
 * when the level is already at its maximum, otherwise 0.
 */
int x1_SkillCharPointPlus(int character_id, int point_delta) {
    int character_index = (unsigned short)character_id;
    PlayerRecord *character;
    PartyDataPrefix *party;
    unsigned char *level_by_character;
    PartySkillPoints *points_to_next_level;
    int level;
    int character_points;
    int remaining_points;
    PartySkillPoints next_level_points;

    if (character_index == 0 || character_index >= SKILL_CHARACTER_ID_END)
        return 0;

    character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(character_index);
    party = x1_PartyDataGet();
    character_points = character->skill_points - point_delta;
    if (character_points < 0)
        character_points = 0;
    character->skill_points = character_points;

    level_by_character = &party->skill_levels.level_by_character[character_id - 1];
    if (*level_by_character >= SKILL_LEVEL_MAX)
        return 1;

    points_to_next_level = &party->next_level_points[character_id - 1];
    remaining_points = *points_to_next_level;
    remaining_points -= point_delta;
    if (remaining_points <= 0) {
        x1_xglSoundEffectNormalID(SE_DECIDE, 0);
        level = *level_by_character + 1;
        *level_by_character = level;
        if ((unsigned char)level < SKILL_LEVEL_MAX) {
            next_level_points = x1_SkillNextLvGet(*level_by_character);
            *points_to_next_level = next_level_points;
            if (remaining_points < 0)
                *points_to_next_level = next_level_points - -remaining_points;
        } else {
            *points_to_next_level = 0;
        }
    } else {
        *points_to_next_level = remaining_points;
    }
    return 0;
}

/*
 * Runs the skill message window: opens it on the first call, then slides it and
 * its message lines in or out for the current menu state.
 */
void x1_MenuSkillPasMain(void) {
    SkillPasWork *work = x1_MenuSkillPas;
    int length[SKILL_PAS_MESSAGE_COUNT];
    short target[SKILL_PAS_MESSAGE_COUNT];
    short windowTarget;
    int i;

    for (i = 0; i < SKILL_PAS_MESSAGE_COUNT; i++)
        length[i] = x1_StepDrawRun ? 0 : x1_MenuPasLengthGet(msg_0_0036DD58[i]);

    switch (work->state) {
    case SKILL_BLOCK_INIT:
        if (x1_StepDrawRun)
            return;
        work->color = SKILL_STYLE_WINDOW;
        x1_WindowDXSet(&work->window);
        work->window.x = SKILL_OFFSCREEN_LEFT(-288);
        work->window.y = 8;
        work->window.style = work->color;
        work->window.width = 272;
        work->window.height = 30;
        work->window.close_callback = x1_MenuPasWindow;
        work->window.close_callback_arg = work->callbackWork;
        work->window.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(&work->window);
        work->window.state = WINDOWDX_STATE_READY;
        for (i = 0; i < SKILL_PAS_MESSAGE_COUNT; i++) {
            x1_eMessageSet(&work->message[i], msg_0_0036DD58[i]);
            work->message[i].mode = E_MODE_SHOW_START;
            work->message[i].x = 288;
            work->message[i].y = 11;
            work->message[i].draw_parameter = work->color + 2;
        }
        work->state = SKILL_BLOCK_RUN;
        /* fallthrough */
    case SKILL_BLOCK_RUN: break;
    default: return;
    }

    /* Choose the slide target of the window and each message line from the menu state. */
    windowTarget = -16;
    for (i = 0; i < SKILL_PAS_MESSAGE_COUNT; i++)
        target[i] = 288;
    switch (x1_MenuWork.state) {
    case SKILL_CHARACTER:
    case SKILL_COMMAND: target[0] = 16; break;
    case SKILL_LEARN:
    case SKILL_CONFIRM:
    case SKILL_EXTRACT:
        target[0] = 16;
        target[1] = length[0] + 16;
        break;
    case SKILL_EQUIP:
        target[0] = 16;
        target[2] = length[0] + 16;
        break;
    default: windowTarget = SKILL_OFFSCREEN_LEFT(-288); break;
    }
    x1_MoveSlide(&work->window.x, &windowTarget, 3.0f);
    x1_WindowDXMain(&work->window);
    if (work->window.state == WINDOWDX_STATE_READY) {
        work->box.x = work->window.x + 3;
        work->box.y = work->window.y + 3;
        work->box.color = work->color;
        work->box.width = work->window.width - 6;
        work->box.height = work->window.height - 6;
        x1_endPrintExtFunc(work->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_SET, &work->box);
        for (i = 0; i < SKILL_PAS_MESSAGE_COUNT; i++) {
            x1_MoveSlide(&work->message[i].x, &target[i], 5.0f);
            if (!x1_StepDrawRun)
                skillPasShown[i] = skillSlideLogical(&work->message[i].x) < 256;
            if (skillPasShown[i])
                x1_eMessageMain(&work->message[i]);
        }
        x1_endPrintExtFunc(work->color, END_PRINT_CMD_EXT_BASE + END_PRINT_EXT_SCISSOR_RESET, 0);
    }
}

/*
 * Runs the help line of the skill menu: opens its window on the first call, then
 * selects the help text for the current menu state and slides the window.
 */
void x1_MenuSkillInfoMain(void) {
    MenuSkillInfoWork **workSlot = &x1_MenuSkillInfo;
    const char *characterHelp[] = {x1_text(X1_TEXT_MAIN_MENU_SKILL_SELECT_A_CHARACTER),
                             x1_text(X1_TEXT_MAIN_MENU_SKILL_CANNOT_BE_SELECTED)};
    const char *commandHelp[] = {x1_text(X1_TEXT_MAIN_MENU_SKILL_EXTRACT_SKILLS_FROM_ACCESSORIES),
                           x1_text(X1_TEXT_MAIN_MENU_SKILL_ALLOCATE_SKILLS), x1_text(X1_TEXT_MAIN_MENU_SKILL_CANCEL)};
    const char *skillHelp[] = {x1_text(X1_TEXT_MAIN_MENU_SKILL_SKILL), x1_text(X1_TEXT_MAIN_MENU_SKILL_EFFECT),
                         /* Text:  has been extracted. \x1F */
                         x1_text(X1_TEXT_MAIN_MENU_SKILL_HAS_BEEN_EXTRACTED)};
    const char *learnHelp[] = {x1_text(X1_TEXT_MAIN_MENU_SKILL_SKILL_HAS_ALREADY_BEEN_EXTRACTED),
                         x1_text(X1_TEXT_MAIN_MENU_SKILL_SKILL_CANNOT_BE_EXTRACTED_FROM)};
    MenuSkillInfoWork *work = *workSlot;
    short target;

    switch (work->state) {
    case SKILL_BLOCK_INIT:
        if (x1_StepDrawRun)
            return;
        work->color = SKILL_STYLE_WINDOW;
        x1_WindowDXSet(&work->window);
        work->window.x = -16;
        work->window.style = work->color;
        work->window.y = 480;
        work->window.width = 544;
        work->window.height = 54;
        work->window.close_callback = x1_MenuInfoWindow;
        work->window.close_callback_arg = &work->info;
        work->info.x = 0;
        work->info.y = 0;
        work->info.text = 0;
        work->window.state = WINDOWDX_STATE_OPEN;
        x1_frame_anchor_set(ZR_ANCHOR_SPAN);
        x1_WindowDXMain(&work->window);
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        work->window.state = WINDOWDX_STATE_READY;
        work->selected = -1;
        work->opened = 1;
        work->reasonShown = 0;
        memset(work->message, 0, sizeof(work->message));
        work->state = SKILL_BLOCK_RUN;
        /* fallthrough */
    case SKILL_BLOCK_RUN: break;
    default: return;
    }
    target = 386;
    /* A draw run keeps the text and the cursor state of the last pass. */
    if (!x1_StepDrawRun) {
        if (x1_MenuWork.flags & MENU_FLAG_ENTER)
            work->reasonShown = 0;
        if (work->reasonShown == 0) {
            if (x1_PadData[0].pressed & PAD_CIRCLE)
                work->reasonShown = 1;
        } else if (x1_PadData[0].direction_repeated != 0) {
            work->reasonShown = 0;
        }
        /* Help text for the current menu state. */
        switch (x1_MenuWork.state) {
        case SKILL_CHARACTER:
            x1_eMessageCpyN(work->message, sizeof(work->message), characterHelp[0]);
            if (work->reasonShown != 0 && x1_MenuWork.char_denied != 0) {
                x1_eMessageCpyN(work->message, sizeof(work->message), x1_MenuCharNameGet(x1_MenuWork.characterNo));
                x1_eMessageCatN(work->message, sizeof(work->message), characterHelp[1]);
            }
            break;
        case SKILL_COMMAND:
            x1_eMessageCpyN(work->message, sizeof(work->message), commandHelp[x1_MenuWork.commandCursor]);
            break;
        case SKILL_LEARN:
        case SKILL_CONFIRM:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER)
                work->selected = -1;
            if (x1_MenuWork.list_select < 0) {
                x1_eMessageCpyN(work->message, sizeof(work->message), x1_skillEmptyText);
            } else if ((short)x1_MenuSortGet(0, x1_MenuWork.list_select) != 0) {
                SkillRecord *skill =
                    (SkillRecord *)X1_OVERLAY_CALL(1, x1_dataAccGet)((short)x1_MenuSortGet(0, x1_MenuWork.list_select));

                if (work->reasonShown == 0) {
                    x1_eMessageCpyN(work->message, sizeof(work->message), skillHelp[0]);
                    if (skill->prerequisite != 0)
                        x1_eMessageCatN(work->message, sizeof(work->message),
                                        X1_OVERLAY_CALL(1, x1_dataSklNameGet)(skill->prerequisite)[0]);
                    x1_eMessageCatN(work->message, sizeof(work->message), skillHelp[1]);
                    if (skill->prerequisite != 0)
                        x1_eMessageCatN(work->message, sizeof(work->message),
                                        X1_OVERLAY_CALL(1, x1_dataSklNameGet)(skill->prerequisite)[1]);
                } else if (x1_MenuWork.list_accessory != 0) {
                    if (((SkillRecord *)X1_OVERLAY_CALL(1, x1_dataAccGet)(x1_MenuWork.list_accessory))->prerequisite ==
                        0)
                        x1_eMessageCpyN(work->message, sizeof(work->message), learnHelp[1]);
                    else if (X1_OVERLAY_CALL(1, x1_dataSkillLearnGet)(x1_MenuWork.characterNo, skill->prerequisite) !=
                             0)
                        x1_eMessageCpyN(work->message, sizeof(work->message), learnHelp[0]);
                }
            }
            break;
        case SKILL_EXTRACT:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                SkillRecord *skill =
                    (SkillRecord *)X1_OVERLAY_CALL(1, x1_dataAccGet)((short)x1_MenuSortGet(0, x1_MenuWork.list_select));

                x1_eMessageCpyN(work->message, sizeof(work->message), skillHelp[0]);
                if (skill->prerequisite != 0)
                    x1_eMessageCatN(work->message, sizeof(work->message),
                                    X1_OVERLAY_CALL(1, x1_dataSklNameGet)(skill->prerequisite)[0]);
                x1_eMessageCatN(work->message, sizeof(work->message), skillHelp[2]);
            }
            break;
        case SKILL_EQUIP:
            if (x1_MenuWork.list_select >= 0)
                x1_eMessageCpyN(work->message, sizeof(work->message),
                                x1_MenuTextGet(x1_MenuSortGet(0, x1_MenuWork.list_select))->auxiliary);
            else
                x1_eMessageCpyN(work->message, sizeof(work->message), x1_skillEmptyText);
            break;
        default: target = SKILL_OFFSCREEN_BOTTOM; break;
        }
        work->info.text = work->message;
    }
    x1_MoveSlide(&work->window.y, &target, 3.0f);
    /* The help bar crosses the picture: its ends go to the picture's edges. */
    x1_frame_anchor_set(ZR_ANCHOR_SPAN);
    x1_WindowDXMain(&work->window);
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

/* Runs the party status panels of the skill menu and moves them for the current menu state. */
void x1_MenuSkillStatusMain(void) {
    MenuSkillStatusWork *status = x1_MenuSkillStatus;
    short targetX[SKILL_PARTY_MAX];
    short targetY[SKILL_PARTY_MAX];
    short targetWidth[SKILL_PARTY_MAX];
    short targetHeight[SKILL_PARTY_MAX];
    short targetOffset[SKILL_PARTY_MAX];
    int i;

    switch (status->state) {
    case SKILL_BLOCK_INIT:
        if (x1_StepDrawRun)
            return;
        status->color = SKILL_STYLE_STATUS;
        for (i = 0; i < x1_MenuWork.partyCount; i++) {
            short chrNo = MenuSkillParty[i];

            x1_WindowDXSet(&status->window[i]);
            status->window[i].x = SKILL_STATUS_HIDDEN_X(i);
            status->window[i].y = (i / 2) * 104 + 64;
            status->window[i].style = status->color;
            status->window[i].width = 240;
            status->window[i].height = 82;
            status->window[i].ribbon_initialized = 1;
            if (x1_PartyAttackerCheck(chrNo) != 0) {
                status->window[i].tag_id = x1_MenuTagTextGet(1);
            } else {
                status->window[i].tag_id = x1_MenuTagTextGet(2);
            }
            status->window[i].close_callback = x1_MenuStatusDisp;
            status->window[i].close_callback_arg = &status->panel[i];
            status->panel[i].offsetX = 0;
            status->panel[i].chrNo = chrNo;
            status->panel[i].enabled = 0;
            status->panel[i].offsetY = 0;
            status->window[i].state = WINDOWDX_STATE_OPEN;
            x1_WindowDXMain(&status->window[i]);
            status->window[i].state = WINDOWDX_STATE_READY;
        }
        for (i = 0; i < 1; i++) {
            x1_eCursolSet(&status->x1_cursor[i], 0);
            status->x1_cursor[i].state = 0;
            status->x1_cursor[i].work = SKILL_STYLE_SPRITE;
        }
        status->cursorOn = 0;
        status->flags = 0;
        status->subState = 0;
        status->moveVert = 0;
        status->lastCursor = x1_MenuWork.partyCursor;
        status->state = SKILL_BLOCK_RUN;
        /* fall through */
    case SKILL_BLOCK_RUN:
        for (i = 0; i < x1_MenuWork.partyCount; i++) {
            targetX[i] = SKILL_STATUS_HIDDEN_X(i);
            targetY[i] = (i / 2) * 104 + 64;
            targetWidth[i] = 240;
            targetHeight[i] = 82;
            targetOffset[i] = 0;
        }
        /* Per-state cursor and panel placement. A draw run leaves the placement of the last pass. */
        if (!x1_StepDrawRun) {
            switch (x1_MenuWork.state) {
            case SKILL_CHARACTER:
                if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                    status->x1_cursor[0].state = E_MODE_SHOW_START;
                    status->cursorOn = 1;
                    status->moveVert = 1;
                    if ((status->flags & SKILL_STATUS_FLAG_SLID) != 0) {
                        if (i != x1_MenuWork.partyCursor) {
                            status->window[i].x = SKILL_STATUS_HIDDEN_X(i);
                            status->window[i].y = 24;
                        }
                        status->flags &= ~SKILL_STATUS_FLAG_SLID;
                    }
                }
                for (i = 0; i < x1_MenuWork.partyCount; i++) {
                    targetX[i] = (i & 1) * 240 + 16;
                }
                break;
            case SKILL_COMMAND:
                if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                    status->x1_cursor[0].state = 0;
                    status->lastCursor = x1_MenuWork.partyCursor;
                }
                /* fall through */
            case SKILL_LEARN:
            case SKILL_CONFIRM:
            case SKILL_EXTRACT:
            case SKILL_EQUIP:
                if (status->lastCursor != x1_MenuWork.partyCursor) {
                    status->window[x1_MenuWork.partyCursor].x = 264;
                    status->window[x1_MenuWork.partyCursor].y = 32;
                    status->lastCursor = x1_MenuWork.partyCursor;
                }
                if ((status->flags & SKILL_STATUS_FLAG_SLID) != 0) {
                    for (i = 0; i < x1_MenuWork.partyCount; i++) {
                        if (i == x1_MenuWork.partyCursor) {
                            targetX[i] = 264;
                            targetY[i] = 32;
                        } else {
                            targetX[i] = SKILL_STATUS_HIDDEN_X(i);
                            status->window[i].x = targetX[i];
                        }
                    }
                } else {
                    for (i = 0; i < x1_MenuWork.partyCount; i++) {
                        if (i == x1_MenuWork.partyCursor) {
                            targetX[i] = 264;
                            targetY[i] = 32;
                        }
                    }
                    if (targetY[x1_MenuWork.partyCursor] == status->window[x1_MenuWork.partyCursor].y) {
                        status->flags |= SKILL_STATUS_FLAG_SLID;
                    }
                }
                status->cursorOn = 0;
                status->moveVert = 0;
                break;
            }
        }
        for (i = 0; i < x1_MenuWork.partyCount; i++) {
            if (status->moveVert == 0) {
                x1_MoveSlide(&status->window[i].width, &targetWidth[i], 3.0f);
                x1_MoveSlide(&status->window[i].height, &targetHeight[i], 3.0f);
                x1_MoveSlide(&status->panel[i].offsetX, &targetOffset[i], 3.0f);
                x1_MoveSlide(&status->window[i].x, &targetX[i], 3.0f);
                if (x1_StepDrawRun || skillSlideLogical(&status->window[i].x) == targetX[i]) {
                    x1_MoveSlide(&status->window[i].y, &targetY[i], 3.0f);
                }
            } else {
                x1_MoveSlide(&status->window[i].y, &targetY[i], 3.0f);
                if (x1_StepDrawRun || skillSlideLogical(&status->window[i].y) == targetY[i]) {
                    x1_MoveSlide(&status->window[i].width, &targetWidth[i], 3.0f);
                    x1_MoveSlide(&status->panel[i].offsetX, &targetOffset[i], 3.0f);
                    x1_MoveSlide(&status->window[i].x, &targetX[i], 3.0f);
                }
            }
            if (i == x1_MenuWork.partyCursor) {
                status->window[i].style = SKILL_STYLE_STATUS_SELECTED;
            } else {
                status->window[i].style = SKILL_STYLE_STATUS_IDLE;
            }
            x1_WindowDXMain(&status->window[i]);
        }
        status->x1_cursor[0].x = status->window[x1_MenuWork.partyCursor].x + 3;
        status->x1_cursor[0].y =
            status->window[x1_MenuWork.partyCursor].y + status->window[x1_MenuWork.partyCursor].height / 2 - 4;
        status->x1_cursor[0].work = SKILL_STYLE_SPRITE;
        x1_eCursolMain(&status->x1_cursor[0]);
        break;
    }
}

/*
 * Runs the command panel and the item-list panel of the skill menu. Each panel
 * slides in or out for the current menu state.
 */
void x1_MenuSkillMenuMain(void) {
    MenuSkillMenuWork *self = x1_MenuSkillMenu;
    short target[SKILL_MENU_PANEL_COUNT];
    int i;

    switch (self->state) {
    case SKILL_BLOCK_INIT:
        if (x1_StepDrawRun)
            return;
        self->color = SKILL_STYLE_WINDOW;
        for (i = 0; i < SKILL_MENU_PANEL_COUNT; i++) {
            x1_WindowDXSet(&self->window[i]);
            self->window[i].x = SKILL_OFFSCREEN_RIGHT;
            self->window[i].width = 129;
            self->window[i].height = 78;
            self->window[i].style = self->color;
            self->window[i].tag_id = x1_text(X1_TEXT_MAIN_SKILL_MENU_TEXT);
            self->window[i].close_callback = x1_MenuSelectWindow;
            self->window[i].close_callback_arg = &self->list[i];
            self->list[i].x1_cursor = 0;
            if (i != 1) {
                self->list[i].rows = 0;
                self->list[i].text = msg00_1_0036DD68[0];
            } else {
                self->window[i].x = SKILL_OFFSCREEN_LEFT(-182);
                self->window[i].width = 169;
                self->window[i].height = 102;
                self->list[i].rows = 1;
                self->list[i].text = msg01_2_0036DD70[0];
                self->list[i].heading = msg01_2_0036DD70[1];
            }
            self->window[i].state = WINDOWDX_STATE_OPEN;
            x1_WindowDXMain(&self->window[i]);
            self->window[i].state = WINDOWDX_STATE_READY;
        }
        self->window[0].y = 176;
        self->window[1].y = 160;
        self->state = SKILL_BLOCK_RUN;
        self->subState = 0;
        /* fall through */
    case SKILL_BLOCK_RUN:
        target[0] = SKILL_OFFSCREEN_RIGHT;
        target[1] = SKILL_OFFSCREEN_LEFT(-182);
        switch (x1_MenuWork.state) {
        case SKILL_COMMAND:
            target[0] = 272;
            if (!x1_StepDrawRun)
                self->list[0].x1_cursor = x1_MenuWork.commandCursor;
            break;
        case SKILL_CONFIRM:
            target[1] = 36;
            if (!x1_StepDrawRun)
                self->list[1].x1_cursor = x1_MenuWork.itemCursor;
            break;
        }
        for (i = 0; i < SKILL_MENU_PANEL_COUNT; i++) {
            x1_MoveSlide(&self->window[i].x, &target[i], 3.0f);
            x1_WindowDXMain(&self->window[i]);
        }
        break;
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */

/*
 * Runs the two skill ribbons, their tags and numbers, and the message line of the
 * skill menu. The message is drawn dim when no row is selected or the character
 * has no skills set.
 */
void x1_MenuSkillExMain(void) {
    MenuSkillExWork *work = x1_MenuSkillEx;
    short ribbonTarget[2];
    short messageTarget;
    int i;
    UnitOrgRecord *unit;
    char *messageColor;

    switch (work->state) {
    case SKILL_BLOCK_INIT:
        if (x1_StepDrawRun)
            return;
        work->color = SKILL_STYLE_WINDOW;
        for (i = 0; i < 2; i++) {
            x1_eRibbonSet(&work->ribbon[i], 3);
            work->ribbon[i].x = SKILL_OFFSCREEN_LEFT(-272);
            work->ribbon[i].y = 48 + i * 32;
            work->ribbon[i].work = work->color;
            work->ribbon[i].width = 256;
            work->ribbon[i].height = 24;
            x1_eTagFontSet(&work->tag[i], msg00_3_0036DD78[i]);
            work->tag[i].work = work->color + 2;
            x1_eNumberSet(&work->number[i], 0);
            work->number[i].work = work->color + 2;
        }
        x1_eMessageSet(&work->message, msg00_3_0036DD78[2]);
        work->message.mode = E_MODE_SHOW_START;
        work->message.x = SKILL_OFFSCREEN_RIGHT;
        work->message.y = 120;
        work->message.draw_parameter = work->color + 2;
        work->state = SKILL_BLOCK_RUN;
        /* fallthrough */
    case SKILL_BLOCK_RUN: break;
    default: return;
    }
    /* Ribbon and message slide targets for the current menu state. */
    ribbonTarget[1] = SKILL_OFFSCREEN_LEFT(-272);
    ribbonTarget[0] = SKILL_OFFSCREEN_LEFT(-272);
    messageTarget = SKILL_OFFSCREEN_RIGHT;
    switch (x1_MenuWork.state) {
    case SKILL_EQUIP:
        messageTarget = 288;
        /* fallthrough */
    case SKILL_COMMAND:
    case SKILL_LEARN:
    case SKILL_CONFIRM:
    case SKILL_EXTRACT:
        ribbonTarget[1] = 0;
        ribbonTarget[0] = 0;
        break;
    }
    for (i = 0; i < 2; i++) {
        x1_MoveSlide(&work->ribbon[i].x, &ribbonTarget[i], 3.0f);
        x1_eRibbonMain(&work->ribbon[i]);
        work->tag[i].x = work->ribbon[i].x + work->ribbon[i].width - 68;
        work->tag[i].y = work->ribbon[i].y + 4;
        x1_eTagFontMain(&work->tag[i]);
        work->number[i].x = work->ribbon[i].x + work->ribbon[i].width - 60;
        work->number[i].y = work->ribbon[i].y + 4;
        work->number[i].format = 0;
        if (i == 0) {
            work->number[i].x1_digits = 1;
            work->number[i].value = x1_SkillCharSkillLvGet(x1_MenuWork.characterNo);
        } else {
            PlayerRecord *character;

            work->number[i].x1_digits = 4;
            character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);
            work->number[i].value = character->skill_points;
        }
        x1_eNumberMain(&work->number[i]);
    }
    /* Writes the colour escape bytes of this message string in place, although it is read-only data. */
    messageColor = (char *)msg00_3_0036DD78[2] + 1;
    unit = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.characterNo);
    if (x1_StepDrawRun) {
        /* The bytes keep the colour of the last pass. */
    } else if (x1_MenuWork.list_select < 0 || unit->skillId[0] + unit->skillId[1] + unit->skillId[2] == 0) {
        messageColor[2] = SKILL_TINT_DIM;
        messageColor[1] = SKILL_TINT_DIM;
        messageColor[0] = SKILL_TINT_DIM;
    } else {
        messageColor[2] = SKILL_TINT_BRIGHT;
        messageColor[1] = SKILL_TINT_BRIGHT;
        messageColor[0] = SKILL_TINT_BRIGHT;
    }
    x1_MoveSlide(&work->message.x, &messageTarget, 3.0f);
    x1_eMessageMain(&work->message);
}

/*
 * Runs the L1 and R1 arrow sprites of the skill command menu. They slide in while
 * the command state is active, and pressing L1 or R1 kicks the matching arrow.
 */
void x1_MenuSkillL1R1Main(void) {
    MenuSkillL1R1Work *self = x1_MenuSkillL1R1;
    /* separate load keeps the sprite slide offsets in their own register */
    signed char *slide_offset_reference;
    int side_index;

    switch (self->state) {
    case SKILL_BLOCK_INIT: {
        SkillL1R1SpriteIdPair spriteIds = x1_skillL1R1SpriteTable[0];

        if (x1_StepDrawRun)
            return;

        self->spriteWork = SKILL_STYLE_SPRITE;
        for (side_index = 0; side_index < 2; side_index++) {
            x1_eSpriteSet(&self->sprite[side_index], spriteIds.id[side_index]);
            self->sprite[side_index].work = self->spriteWork;
            self->sprite[side_index].y = 214;
        }
        self->sprite[0].x = SKILL_OFFSCREEN_LEFT(-45);
        self->sprite[1].x = SKILL_OFFSCREEN_RIGHT;
        slide_offset_reference = self->slideOffset;
        self->slideOffset[1] = 0;
        self->slideOffset[0] = 0;
        /* separate load keeps the active screen state in the loop index register */
        side_index = SKILL_BLOCK_RUN;
        self->state = side_index;
        break;
    }
    case SKILL_BLOCK_RUN: slide_offset_reference = self->slideOffset; break;
    default: return;
    }

    /* Slide targets for the two arrows; pressing L1 or R1 adds a kick to the matching offset. */
    {
        short target[2];
        int menuState = x1_MenuWork.state;

        target[0] = SKILL_OFFSCREEN_LEFT(-45);
        target[1] = SKILL_OFFSCREEN_RIGHT;
        if (menuState == SKILL_COMMAND) {
            target[0] = 8;
            target[1] = 475;
            if (!x1_StepDrawRun) {
                if (x1_PadData[0].pressed & PAD_L1) {
                    self->slideOffset[0] = -SKILL_ARROW_KICK;
                } else if (x1_PadData[0].pressed & PAD_R1) {
                    self->slideOffset[1] = SKILL_ARROW_KICK;
                }
            }
        }

        if (!x1_StepDrawRun) {
            SkillL1R1SlideStep step = x1_skillL1R1SlideStep[0];
            const float reached = x1_StepDrawReached;

            for (side_index = 0; side_index < 2; side_index++) {
                if (self->slideOffset[side_index] != 0) {
                    self->slideOffset[side_index] = self->slideOffset[side_index] + step.side[side_index];
                }
            }

            /* The arrow's position carries its own offset into the next step, so the step is
             * made whole here and the picture is drawn between the positions before and after. */
            x1_StepDrawReached = 1.0f;
            for (side_index = 0; side_index < 2; side_index++) {
                skillArrowFrom[side_index] = self->sprite[side_index].x;
                x1_MoveSlide(&self->sprite[side_index].x, &target[side_index], 3.0f);
                self->sprite[side_index].x = self->sprite[side_index].x + slide_offset_reference[side_index];
            }
            x1_StepDrawReached = reached;
        }

        for (side_index = 0; side_index < 2; side_index++) {
            short kept = self->sprite[side_index].x;

            self->sprite[side_index].x = (short)x1_StepBetween(skillArrowFrom[side_index], kept, x1_StepDrawReached);
            x1_eSpriteMain(&self->sprite[side_index]);
            self->sprite[side_index].x = kept;
        }
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */

/*
 * Runs the set-skill list window, which slides in for the command and equip
 * states and lists the character's three set skills.
 */
void x1_MenuSkillSetListMain(void) {
    MenuSkillSetListWork *self = x1_MenuSkillSetList;
    UnitOrgRecord *unit;
    short targetX;
    int i;

    switch (self->state) {
    case SKILL_BLOCK_INIT:
        if (x1_StepDrawRun)
            return;
        self->color = SKILL_STYLE_WINDOW;
        x1_WindowDXSet(&self->window);
        self->window.x = SKILL_OFFSCREEN_LEFT(-222);
        self->window.style = self->color;
        self->window.y = 280;
        self->window.width = 209;
        self->window.height = 78;
        self->window.tag_id = x1_text(X1_TEXT_MAIN_SKILL_SET_LIST_TEXT);
        self->window.state = WINDOWDX_STATE_OPEN;
        x1_WindowDXMain(&self->window);
        self->window.state = WINDOWDX_STATE_READY;
        for (i = 0; i < 4; i++) {
            x1_eMessageSet(&self->message[i], 0);
            self->message[i].mode = E_MODE_SHOW_START;
            self->message[i].draw_parameter = self->color + 2;
        }
        self->message[3].text = msg00_4_0036DD88[0];
        self->state = SKILL_BLOCK_RUN;
        /* fall through */
    case SKILL_BLOCK_RUN:
        targetX = SKILL_OFFSCREEN_LEFT(-222);
        if (x1_MenuWork.state == SKILL_COMMAND || x1_MenuWork.state == SKILL_EQUIP)
            targetX = 16;
        x1_MoveSlide(&self->window.x, &targetX, 3.0f);
        x1_WindowDXMain(&self->window);
        unit = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(x1_MenuWork.characterNo);
        for (i = 0; i < 3; i++) {
            if (unit->skillId[i] != 0) {
                self->message[i].x = self->window.x + 43;
                self->message[i].y = self->window.y + i * SKILL_ROW_HEIGHT + 3;
                self->message[i].text = x1_MenuTextGet(SKILL_TEXT_TYPE + (unsigned short)unit->skillId[i])->name;
                x1_eMessageMain(&self->message[i]);
            }
        }
        self->message[3].x = self->window.x + 3;
        self->message[3].y = self->window.y + 3;
        x1_eMessageMain(&self->message[3]);
        break;
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */
const SkillCategoryIconIds x1_skillCategoryIconTable = {.id = {265, 266, 772, 773, 774}};

/*
 * Runs the category icons of the skill menu. The icons are lit in the learn
 * state, where left and right move the edge deltas of the arrows.
 */
void x1_MenuSkillCategoryMain(void) {
    MenuSkillCategoryWork *work = x1_MenuSkillCategory;
    /* separate load keeps the category edge offsets in their own register */
    signed char *edge_delta_reference;
    int icon_index;
    float pulse;

    switch (work->state) {
    case SKILL_BLOCK_INIT: {
        SkillCategoryIconIds ids = x1_skillCategoryIconTable;

        if (x1_StepDrawRun)
            return;
        work->iconResetWork = SKILL_STYLE_ICON;
        for (icon_index = 0; icon_index < SKILL_CATEGORY_ICON_COUNT; icon_index++) {
            x1_eSpriteSet(&work->icons[icon_index].sprite, ids.id[icon_index]);
            work->icons[icon_index].sprite.work = work->iconResetWork;
        }
        work->pulseCounter = SKILL_PULSE_MAX;
        work->icons[0].flashStep = 1;
        work->phase = 0;
        work->tickCounter = 0;
        work->icons[0].flashLevel = 0;
        work->pendingReset = 0;
        edge_delta_reference = work->edgeDelta;
        work->edgeDelta[1] = 0;
        edge_delta_reference[0] = 0;
        /* separate load keeps the active screen state in the loop index register */
        icon_index = SKILL_BLOCK_RUN;
        work->state = icon_index;
    } break;
    case SKILL_BLOCK_RUN: edge_delta_reference = work->edgeDelta; break;
    default: return;
    }

    {
        /* A draw run keeps the colours, counters and offsets of the last pass. */
        if (!x1_StepDrawRun) {
            skillCategoryPulseFrom = work->pulseCounter;
            skillCategoryEdgeFrom[0] = (signed char)edge_delta_reference[0];
            skillCategoryEdgeFrom[1] = (signed char)edge_delta_reference[1];
            /* Dim every icon first; the learn state lights them again below. */
            for (icon_index = 0; icon_index < SKILL_CATEGORY_ARROW_COUNT; icon_index++) {
                SkillCategoryIcon *icon = &work->icons[icon_index];

                icon->sprite.color[2] = SKILL_TINT_DIM;
                icon->sprite.color[1] = SKILL_TINT_DIM;
                icon->sprite.color[0] = SKILL_TINT_DIM;
            }

            switch (x1_MenuWork.state) {
            case SKILL_LEARN:
                for (icon_index = 0; icon_index < SKILL_CATEGORY_ARROW_COUNT; icon_index++) {
                    SkillCategoryIcon *icon = &work->icons[icon_index];

                    icon->sprite.color[2] = SKILL_TINT_BRIGHT;
                    icon->sprite.color[1] = SKILL_TINT_BRIGHT;
                    icon->sprite.color[0] = SKILL_TINT_BRIGHT;
                }
                if (x1_PadData[0].direction_repeated & PAD_LEFT) {
                    work->edgeDelta[0] = -SKILL_ARROW_KICK;
                } else if (x1_PadData[0].direction_repeated & PAD_RIGHT) {
                    work->edgeDelta[1] = SKILL_ARROW_KICK;
                }
                /* fall through */
            case SKILL_CONFIRM:
            case SKILL_EXTRACT:
                if (work->pulseCounter != 0) {
                    work->pulseCounter--;
                }
                work->icons[0].flashStep = 1;
                break;
            default:
                if (work->pulseCounter != SKILL_PULSE_MAX) {
                    work->pulseCounter++;
                }
                work->icons[0].flashStep = 0;
                break;
            }

            {
                SkillCategoryEdgeStep step = x1_skillCategoryEdgeStep[0];

                for (icon_index = 0; icon_index < SKILL_CATEGORY_ARROW_COUNT; icon_index++) {
                    if (work->edgeDelta[icon_index] != 0) {
                        work->edgeDelta[icon_index] = work->edgeDelta[icon_index] + step.side[icon_index];
                    }
                }
            }

            if (work->tickCounter & 1) {
                work->icons[0].flashLevel += work->icons[0].flashStep;
                if (work->icons[0].flashLevel >= SKILL_FLASH_MAX) {
                    work->icons[0].flashStep = -work->icons[0].flashStep;
                }
            }
            work->tickCounter++;
        }

        /* The pulse and the arrows' edges are drawn between their values before and after the
         * last step (main/step_loop.h). */
        pulse = x1_StepBetweenF((float)skillCategoryPulseFrom, (float)work->pulseCounter, x1_StepDrawReached);

        for (icon_index = 0; icon_index < SKILL_CATEGORY_ARROW_COUNT; icon_index++) {
            float cosVal;
            float negTwicePulse;
            unsigned char edge;

            work->icons[icon_index].sprite.x = 288 + icon_index * 110;
            cosVal = x1_xglCos((float)icon_index * 3.1415927f);
            negTwicePulse = -(pulse * 2.0f);
            work->icons[icon_index].sprite.x =
                (short)(int)((float)work->icons[icon_index].sprite.x + cosVal * negTwicePulse);
            edge = (unsigned char)x1_StepBetween(skillCategoryEdgeFrom[icon_index], (signed char)edge_delta_reference[icon_index],
                                                 x1_StepDrawReached);
            work->icons[icon_index].sprite.y = 120;
            work->icons[icon_index].sprite.x += (signed char)edge;
            work->icons[icon_index].sprite.alpha = (unsigned char)zgs_console_to_uint(128.0f - pulse * 0.125f * 128.0f);
        }

        for (icon_index = SKILL_CATEGORY_ARROW_COUNT; icon_index < SKILL_CATEGORY_ICON_COUNT; icon_index++) {
            float cosVal;
            float negTwicePulse;
            short x;

            work->icons[icon_index].sprite.x = 324 + (icon_index - 2) * 24;
            cosVal = x1_xglCos((float)(icon_index - 2) * 1.0471976f);
            negTwicePulse = -(pulse * 2.0f);
            work->icons[icon_index].sprite.y = 119;
            x = (short)(int)((float)work->icons[icon_index].sprite.x + cosVal * negTwicePulse);
            work->icons[icon_index].sprite.x = x;
            work->icons[icon_index].sprite.alpha = (unsigned char)zgs_console_to_uint(128.0f - pulse * 0.125f * 128.0f);
            {
                SkillCategoryIcon *icon = &work->icons[icon_index];

                if (icon_index - 2 == x1_MenuWork.mode) {
                    icon->sprite.color[2] = SKILL_TINT_BRIGHT;
                    icon->sprite.color[1] = SKILL_TINT_BRIGHT;
                    icon->sprite.color[0] = SKILL_TINT_BRIGHT;
                } else {
                    icon->sprite.color[2] = SKILL_TINT_DIM;
                    icon->sprite.color[1] = SKILL_TINT_DIM;
                    icon->sprite.color[0] = SKILL_TINT_DIM;
                }
            }
        }

        for (icon_index = 0; icon_index < SKILL_CATEGORY_ICON_COUNT; icon_index++) {
            x1_eSpriteMain(&work->icons[icon_index].sprite);
        }
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */

/*
 * Fills the learn list for the current tab. A row gets flag 1 (drawn dim) when it
 * has no prerequisite, is already extracted, or the character's skill level or
 * skill points are too low.
 */
static int MenuSkillListChange00(void) {
    int *sortRow = x1_MenuSortAddrGet(0);
    MenuListEntry *rows = x1_MenuListGet(0);
    WindowSPCursor *window = &x1_MenuSkillList->window;
    PlayerRecord *character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);
    int count;
    int i;

    x1_MenuSortSet(0, 16, x1_MenuWork.mode + 256);
    x1_MenuListMake(0, 0);
    count = x1_MenuSortCheck(0);
    for (i = 0; i < count; i++) {
        short skillId = sortRow[i];
        SkillRecord *record = (SkillRecord *)X1_OVERLAY_CALL(1, x1_dataAccGet)(skillId);
        int cost = x1_SkillGetPtGet(skillId);
        int characterLevel = x1_SkillCharSkillLvGet(x1_MenuWork.characterNo);

        rows[i].amount = cost;
        rows[i].status = x1_SkillSetLvGet(skillId);
        rows[i].flag = 0;
        if (record->prerequisite == 0)
            rows[i].flag = 1;
        else if (X1_OVERLAY_CALL(1, x1_dataSkillLearnGet)(x1_MenuWork.characterNo, record->prerequisite) != 0)
            rows[i].flag = 1;
        if (characterLevel < rows[i].status)
            rows[i].flag = 1;
        if (character->skill_points < cost)
            rows[i].flag = 1;
    }
    window->title = x1_text(X1_TEXT_MAIN_SKILL_LIST_HEADER_TEXT);
    window->draw_flags = 7;
    window->columns = 1;
    window->rows = SKILL_LIST_ROWS;
    window->width = 276;
    window->height = 198;
    window->items = x1_MenuListGet(0);
    x1_WindowSPItemChange(window);
    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[x1_MenuWork.mode * SKILL_KEEP_SLOT_SIZE]);
    window->mode = 4;
    return x1_WindowSPSelect(window, 0);
}

/* Fills the equip list with the character's skills and marks the ones already equipped. */
static int MenuSkillListChange01(void) {
    int *sortRow = x1_MenuSortAddrGet(0);
    MenuListEntry *rows = x1_MenuListGet(0);
    WindowSPCursor *window = &x1_MenuSkillList->window;
    int count;
    int i;

    x1_MenuSortSet(0, 64, x1_MenuWork.characterNo);
    x1_MenuListMake(0, 0);
    count = x1_MenuSortCheck(0);
    for (i = 0; i < count; i++) {
        rows[i].amount = x1_SkillSetLvGet(sortRow[i]);
        if (x1_MenuSkillEquipCheck(x1_MenuWork.characterNo, sortRow[i]) != 0)
            rows[i].status = 1;
        else
            rows[i].status = 0;
    }
    window->title = x1_text(X1_TEXT_MAIN_SKILL_SET_TEXT);
    window->draw_flags = 3;
    window->columns = 1;
    window->rows = SKILL_LIST_ROWS;
    window->width = 256;
    window->height = 198;
    window->items = x1_MenuListGet(0);
    x1_WindowSPItemChange(window);
    x1_WindowSPSetSelect(window, &x1_MenuKeepSelect[KEEP_EQUIP * SKILL_KEEP_SLOT_SIZE]);
    return x1_WindowSPSelect(window, 0);
}

/*
 * Runs the skill list window. It slides in for the learn and equip states, and
 * draws the level numbers (learn) or the equipped markers (equip) of its rows.
 */
void x1_MenuSkillListMain(void) {
    MenuSkillListWork *work = x1_MenuSkillList;
    short target;
    int equippedCount;
    int i;

    if (x1_StepDrawRun) {
        /* A draw run shows the slide of the last pass again and moves no state. */
        target = SKILL_OFFSCREEN_RIGHT;
        x1_MoveSlide(&work->window.x, &target, 3.0f);
    } else {
        switch (work->state) {
        case SKILL_BLOCK_INIT: {
            work->window.x = SKILL_OFFSCREEN_RIGHT;
            work->window.y = 64;
            work->color = SKILL_STYLE_LIST;
            work->window.style = SKILL_STYLE_LIST;
            work->window.draw_flags = 7;
            work->window.title = x1_skillEmptyText;
            work->window.rows = 11;
            work->window.height = 270;
            work->window.state = 0;
            work->window.items = 0;
            x1_WindowSPSet(&work->window);
            work->window.state = 17;
            for (equippedCount = 0; equippedCount < 3; equippedCount++) {
                x1_eSpriteSet(&work->equipped[equippedCount], 1546);
                work->equipped[equippedCount].work = SKILL_STYLE_SPRITE;
            }
            for (equippedCount = 0; equippedCount < SKILL_LIST_ROWS; equippedCount++) {
                x1_eNumberSet(&work->levelNumber[equippedCount], 0);
                work->levelNumber[equippedCount].work = SKILL_STYLE_LEVEL_NUMBER;
            }
            work->resetPending = 0;
            work->state = SKILL_BLOCK_RUN;
            work->visible = 0;
            work->displayMode = SKILL_LIST_DISPLAY_NONE;
            /* fallthrough */
        }
        case SKILL_BLOCK_RUN:
            work->visible = 0;
            work->displayMode = SKILL_LIST_DISPLAY_NONE;
            switch (x1_MenuWork.state) {
            case SKILL_LEARN: work->state = SKILL_LIST_LEARN_OPEN; break;
            case SKILL_EQUIP: work->state = SKILL_LIST_EQUIP_OPEN; break;
            }
            break;
        case SKILL_LIST_LEARN_OPEN:
        case SKILL_LIST_EQUIP_OPEN:
            work->window.x = SKILL_OFFSCREEN_RIGHT;
            work->window.y = 160;
            work->visible = 1;
            if (work->state == SKILL_LIST_LEARN_OPEN) {
                MenuSkillListChange00();
                work->displayMode = SKILL_LIST_DISPLAY_LEARN;
                work->state = SKILL_LIST_LEARN_IN;
            } else {
                MenuSkillListChange01();
                work->displayMode = SKILL_LIST_DISPLAY_EQUIP;
                work->state = SKILL_LIST_EQUIP_IN;
            }
            work->window.state = 17;
            /* fallthrough */
        case SKILL_LIST_LEARN_IN:
        case SKILL_LIST_OUT:
        case SKILL_LIST_EQUIP_IN:
            target = SKILL_OFFSCREEN_RIGHT;
            /* Slide the list window in or out. */
            switch (work->state) {
            case SKILL_LIST_LEARN_IN: target = 220; break;
            case SKILL_LIST_EQUIP_IN: target = 240; break;
            }
            x1_MoveSlide(&work->window.x, &target, 3.0f);
            if (skillSlideLogical(&work->window.x) == target) {
                switch (work->state) {
                case SKILL_LIST_LEARN_IN:
                case SKILL_LIST_EQUIP_IN: work->state = SKILL_LIST_SHOWN; break;
                case SKILL_LIST_OUT: work->state = SKILL_BLOCK_RUN; break;
                }
            }
            break;
        case SKILL_LIST_SHOWN:
            if (x1_MenuWork.state == SKILL_COMMAND)
                work->state = SKILL_LIST_OUT;
            break;
        }
    }
    if (work->visible == 0)
        return;
    if (x1_StepDrawRun) {
        /* The list as the last pass left it: its rows and cursors are not moved or rebuilt. */
        if (work->window.items != 0 && (work->window.state & 0xf) == WINDOWSP_STATE_ACTIVE) {
            x1_subMWPosSet(&work->window);
            x1_subMWDraw(&work->window);
        }
    } else {
        x1_WindowSPMain(&work->window);
    }
    /* Learn rows show their level number (bright when learnable); equip rows show a marker when equipped. */
    if (work->displayMode != SKILL_LIST_DISPLAY_NONE) {
        equippedCount = 0;
        if (work->window.item_count > 0) {
            for (i = 0; i < SKILL_LIST_ROWS; i++) {
                int row = work->window.current_row + i;
                if (row < work->window.item_count) {
                    if (work->displayMode == SKILL_LIST_DISPLAY_LEARN) {
                        work->levelNumber[i].x = work->window.x + work->window.width - 85;
                        work->levelNumber[i].y = work->window.y + i * SKILL_ROW_HEIGHT + 8;
                        work->levelNumber[i].x1_digits = 1;
                        work->levelNumber[i].format = 0;
                        work->levelNumber[i].value = work->window.items[row].status;
                        if (work->window.items[row].flag == 0) {
                            work->levelNumber[i].color_b = SKILL_TINT_BRIGHT;
                            work->levelNumber[i].color_g = SKILL_TINT_BRIGHT;
                            work->levelNumber[i].color_r = SKILL_TINT_BRIGHT;
                        } else {
                            work->levelNumber[i].color_b = SKILL_TINT_DIM;
                            work->levelNumber[i].color_g = SKILL_TINT_DIM;
                            work->levelNumber[i].color_r = SKILL_TINT_DIM;
                        }
                        x1_eNumberMain(&work->levelNumber[i]);
                    } else if (work->window.items[row].status != 0) {
                        work->equipped[equippedCount].x = work->window.x + work->window.width - 39;
                        work->equipped[equippedCount].y = work->window.y + i * SKILL_ROW_HEIGHT + 3;
                        x1_eSpriteMain(&work->equipped[equippedCount]);
                        equippedCount++;
                    }
                }
            }
        }
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */
const char x1_skillEmptyText[1] = "";

/* Text: \x01S.Pts */
char x1_skillPointsText[7] = X1_TEXT_ARRAY(X1_TEXT_MAIN_SKILL_POINTS_TEXT);

/* Text: \x01S.Lv */
char x1_skillLevelText[6] = X1_TEXT_ARRAY(X1_TEXT_MAIN_SKILL_LEVEL_TEXT);

const SkillL1R1SpriteIdPair x1_skillL1R1SpriteTable[1] = {{.id = {274, 272}}};

const SkillL1R1SlideStep x1_skillL1R1SlideStep[1] = {{.side = {1, -1}}};

const SkillCategoryEdgeStep x1_skillCategoryEdgeStep[1] = {{.side = {1, -1}}};

const char x1_skillDataPath[30] = "data\\endou\\skill\\skilldat.bin";

/* Runs the skill menu for one frame: the character, command, learn, confirm, extract and equip states. */
void x1_MenuSkill(void) {
    /* A draw run (main/step_loop.h) draws the sub-menus as the last pass left them: the entry, the
     * state changes and the input handling are the pass's alone. */
    if (!x1_StepDrawRun) {
        /* Menu entry (state 0): load the skill data, lay out the sub-menu work areas and build the party list. */
        if (x1_MenuWork.state == 0) {
            void *heap;
            PartyAttackPosition *slot;
            int i;
            int id;

            heap = x1_MainMenuWorkEnd;
            x1_SkillDataBuf = __builtin_align_up(heap, SKILL_ALIGN);
            x1_xglCdReadFile(x1_skillDataPath, x1_SkillDataBuf, 0, 1);
            heap = (unsigned char *)x1_SkillDataBuf + SKILL_DATA_SIZE;
            /* Each block starts at the alignment its 64-bit pointers need. */
            x1_MenuSkillPas = __builtin_align_up(heap, __alignof__(*x1_MenuSkillPas));
            heap = x1_MenuSkillPas + 1;
            x1_MenuSkillPas->state = SKILL_BLOCK_INIT;
            x1_MenuSkillInfo = __builtin_align_up(heap, __alignof__(*x1_MenuSkillInfo));
            heap = x1_MenuSkillInfo + 1;
            x1_MenuSkillInfo->state = SKILL_BLOCK_INIT;
            x1_MenuSkillStatus = __builtin_align_up(heap, __alignof__(*x1_MenuSkillStatus));
            heap = x1_MenuSkillStatus + 1;
            x1_MenuSkillStatus->state = SKILL_BLOCK_INIT;
            x1_MenuSkillMenu = __builtin_align_up(heap, __alignof__(*x1_MenuSkillMenu));
            heap = x1_MenuSkillMenu + 1;
            x1_MenuSkillMenu->state = SKILL_BLOCK_INIT;
            x1_MenuSkillEx = __builtin_align_up(heap, __alignof__(*x1_MenuSkillEx));
            heap = x1_MenuSkillEx + 1;
            x1_MenuSkillEx->state = SKILL_BLOCK_INIT;
            x1_MenuSkillL1R1 = __builtin_align_up(heap, __alignof__(*x1_MenuSkillL1R1));
            heap = x1_MenuSkillL1R1 + 1;
            x1_MenuSkillL1R1->state = SKILL_BLOCK_INIT;
            x1_MenuSkillSetList = __builtin_align_up(heap, __alignof__(*x1_MenuSkillSetList));
            heap = x1_MenuSkillSetList + 1;
            x1_MenuSkillSetList->state = SKILL_BLOCK_INIT;
            x1_MenuSkillCategory = __builtin_align_up(heap, __alignof__(*x1_MenuSkillCategory));
            heap = x1_MenuSkillCategory + 1;
            x1_MenuSkillCategory->state = SKILL_BLOCK_INIT;
            x1_MenuSkillList = __builtin_align_up(heap, __alignof__(*x1_MenuSkillList));
            x1_MenuSkillList->state = SKILL_BLOCK_INIT;
            x1_MenuWork.next_state = SKILL_CHARACTER;
            x1_MenuWork.wait = SKILL_WAIT_OPEN;
            x1_MenuWork.flags = 0;
            x1_MenuWork.partyCursor = 0;
            x1_MenuWork.partyCount = 0;
            x1_MenuKeepSelectReset();
            slot = x1_PartyDataGet()->attack_slots;
            for (i = 0; i < 3; i++, slot++) {
                id = slot->party_id;
                if (id != 0) {
                    MenuSkillParty[x1_MenuWork.partyCount] = x1_MenuMaryIdChange(id);
                    x1_MenuWork.partyCount++;
                }
            }
            for (id = 1; id < 8; id++) {
                if (x1_PartyFriendLockCheck(id, 1) != 0 && x1_PartyAttackerCheck(id) == 0) {
                    MenuSkillParty[x1_MenuWork.partyCount] = x1_MenuMaryIdChange(id);
                    x1_MenuWork.partyCount++;
                }
            }
        }

        /* Apply a requested state change and set the enter flag for that frame. */
        if (x1_MenuWork.state != x1_MenuWork.next_state) {
            x1_MenuWork.state = x1_MenuWork.next_state;
            x1_MenuWork.flags |= MENU_FLAG_ENTER;
        } else {
            x1_MenuWork.flags &= ~MENU_FLAG_ENTER;
        }
        if (x1_MenuWork.wait != 0) {
            x1_MenuWork.wait--;
        }

        switch (x1_MenuWork.state) {
        /* Pick the character. */
        case SKILL_CHARACTER:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                x1_MenuWork.commandCursor = 0;
                x1_MenuWork.characterNo = MenuSkillParty[x1_MenuWork.partyCursor];
            }
            if (x1_MenuWork.wait != 0) {
                break;
            }
            if (x1_PadData[0].direction_repeated & (PAD_UP | PAD_RIGHT | PAD_DOWN | PAD_LEFT)) {
                if (x1_MenuWork.partyCount == 1) {
                    break;
                }
                switch (x1_PadData[0].direction_repeated) {
                case PAD_UP: x1_MenuWork.partyCursor -= 2; break;
                case PAD_DOWN: x1_MenuWork.partyCursor += 2; break;
                case PAD_LEFT: x1_MenuWork.partyCursor -= 1; break;
                case PAD_RIGHT: x1_MenuWork.partyCursor += 1; break;
                }
                if (x1_MenuWork.partyCursor < 0) {
                    x1_MenuWork.partyCursor += x1_MenuWork.partyCount;
                }
                if (x1_MenuWork.partyCursor >= x1_MenuWork.partyCount) {
                    x1_MenuWork.partyCursor -= x1_MenuWork.partyCount;
                }
                x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                x1_MenuWork.characterNo = MenuSkillParty[x1_MenuWork.partyCursor];
            } else if (x1_PadData[0].pressed == PAD_CIRCLE) {
                if (x1_MenuMainCharCheck(x1_MenuWork.characterNo) != 0) {
                    x1_MenuWork.next_state = SKILL_COMMAND;
                    x1_MenuWork.wait = SKILL_WAIT_COMMAND;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    x1_MenuWork.char_denied = 0;
                } else {
                    x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                    x1_MenuWork.char_denied = 1;
                }
            } else if (x1_PadData[0].pressed == PAD_CROSS) {
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.next_state = SKILL_LEAVE;
            }
            break;

        /* The command menu: learn, equip or back; L1/R1 page the character. */
        case SKILL_COMMAND:
            if (x1_MenuWork.wait != 0) {
                break;
            }
            if (x1_PadData[0].pressed == PAD_L1) {
                int i;

                for (i = 0; i < x1_MenuWork.partyCount; i++) {
                    if (x1_MenuWork.partyCursor == 0) {
                        x1_MenuWork.partyCursor = x1_MenuWork.partyCount - 1;
                    } else {
                        x1_MenuWork.partyCursor--;
                    }
                    x1_MenuWork.characterNo = MenuSkillParty[x1_MenuWork.partyCursor];
                    if (x1_MenuMainCharCheck(x1_MenuWork.characterNo) != 0) {
                        break;
                    }
                }
                x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                x1_MenuKeepSelectReset();
            }
            if (x1_PadData[0].pressed == PAD_R1) {
                int i;

                for (i = 0; i < x1_MenuWork.partyCount; i++) {
                    if (x1_MenuWork.partyCursor == x1_MenuWork.partyCount - 1) {
                        x1_MenuWork.partyCursor = 0;
                    } else {
                        x1_MenuWork.partyCursor++;
                    }
                    x1_MenuWork.characterNo = MenuSkillParty[x1_MenuWork.partyCursor];
                    if (x1_MenuMainCharCheck(x1_MenuWork.characterNo) != 0) {
                        break;
                    }
                }
                x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                x1_MenuKeepSelectReset();
            }
            x1_MenuWork.commandCursor = x1_MenuSelectMove(x1_MenuWork.commandCursor, SKILL_COMMAND_COUNT, 0);
            if (x1_PadData[0].pressed == PAD_CIRCLE) {
                unsigned char command_state[SKILL_COMMAND_COUNT] = {SKILL_LEARN, SKILL_EQUIP, SKILL_CHARACTER};

                x1_MenuWork.list_select = -1;
                x1_MenuWork.next_state = command_state[x1_MenuWork.commandCursor];
                if (x1_MenuWork.next_state == SKILL_CHARACTER) {
                    x1_MenuWork.wait = SKILL_WAIT_OPEN;
                    x1_MenuKeepSelectReset();
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                } else {
                    x1_MenuWork.wait = SKILL_WAIT_CHOICE;
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
            }
            if (x1_PadData[0].pressed == PAD_CROSS) {
                x1_MenuWork.next_state = SKILL_CHARACTER;
                x1_MenuWork.wait = SKILL_WAIT_OPEN;
                x1_MenuKeepSelectReset();
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
            }
            break;

        /* The accessory list: Circle asks for confirmation before the skill is extracted. */
        case SKILL_LEARN:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                x1_MenuWork.list_accessory = 0;
                MenuSkillListChange00();
            }
            if (x1_MenuWork.wait == 0) {
                x1_MenuWork.list_select = x1_WindowSPSelect(&x1_MenuSkillList->window, x1_PadData[0].direction_repeated);
                if (x1_MenuWork.list_select >= 0) {
                    x1_WindowSPKeepSelect(&x1_MenuSkillList->window, &x1_MenuKeepSelect[x1_MenuWork.mode * SKILL_KEEP_SLOT_SIZE]);
                    x1_MenuWork.list_accessory = x1_MenuSortGet(0, x1_MenuWork.list_select);
                }
                if (x1_PadData[0].direction_repeated == PAD_LEFT) {
                    if (x1_MenuWork.mode == 0) {
                        x1_MenuWork.mode = SKILL_LIST_TAB_COUNT - 1;
                    } else {
                        x1_MenuWork.mode--;
                    }
                    x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[x1_MenuWork.mode * SKILL_KEEP_SLOT_SIZE]);
                    x1_MenuWork.list_select = MenuSkillListChange00();
                    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                }
                if (x1_PadData[0].direction_repeated == PAD_RIGHT) {
                    if (x1_MenuWork.mode == SKILL_LIST_TAB_COUNT - 1) {
                        x1_MenuWork.mode = 0;
                    } else {
                        x1_MenuWork.mode++;
                    }
                    x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[x1_MenuWork.mode * SKILL_KEEP_SLOT_SIZE]);
                    x1_MenuWork.list_select = MenuSkillListChange00();
                    x1_xglSoundEffectNormalID(SE_CURSOR, 0);
                }
                if (x1_PadData[0].pressed == PAD_CIRCLE && x1_MenuWork.list_select >= 0) {
                    short accessory = x1_MenuSortGet(0, x1_MenuWork.list_select);
                    SkillRecord *data = (SkillRecord *)X1_OVERLAY_CALL(1, x1_dataAccGet)(accessory);
                    PlayerRecord *character = (PlayerRecord *)X1_OVERLAY_CALL(1, x1_dataPlChaGet)(x1_MenuWork.characterNo);
                    int cost = x1_SkillGetPtGet(accessory);

                    if (data->prerequisite != 0 && x1_SkillCharSkillLvGet(x1_MenuWork.characterNo) >= x1_SkillSetLvGet(accessory) &&
                        X1_OVERLAY_CALL(1, x1_dataSkillLearnGet)(x1_MenuWork.characterNo, data->prerequisite) == 0 && character->skill_points >= cost) {
                        x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                        x1_MenuWork.next_state = SKILL_CONFIRM;
                        x1_MenuWork.wait = SKILL_WAIT_CHOICE;
                    } else {
                        x1_xglSoundEffectNormalID(SE_BUZZER, 0);
                    }
                    x1_MenuWork.list_select = MenuSkillListChange00();
                }
                if (x1_PadData[0].pressed == PAD_CROSS) {
                    x1_MenuWork.next_state = SKILL_COMMAND;
                    x1_MenuWork.wait = SKILL_WAIT_CHOICE;
                    if (x1_MenuCursorKeepCheck() == 0) {
                        x1_MenuWork.commandCursor = 0;
                    }
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                }
            } else {
                x1_MenuWork.list_select = x1_WindowSPSelect(&x1_MenuSkillList->window, 0);
                x1_MenuWork.list_accessory = x1_MenuSortGet(0, x1_MenuWork.list_select);
            }
            break;

        /* Yes/No before the extraction. */
        case SKILL_CONFIRM:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                x1_MenuWork.itemCursor = 0;
            }
            if (x1_MenuWork.wait != 0) {
                break;
            }
            x1_MenuWork.itemCursor = x1_MenuSelectMove(x1_MenuWork.itemCursor, SKILL_CONFIRM_CHOICE_COUNT, 0);
            if (x1_PadData[0].pressed == PAD_CIRCLE) {
                if (x1_MenuWork.itemCursor == 0) {
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                    x1_MenuWork.next_state = SKILL_EXTRACT;
                } else {
                    x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                    x1_MenuWork.next_state = SKILL_LEARN;
                }
            }
            if (x1_PadData[0].pressed == PAD_CROSS) {
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.next_state = SKILL_LEARN;
            }
            break;

        /* The extraction: the skill is learned and its points are spent. */
        case SKILL_EXTRACT:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                short accessory = x1_MenuSortGet(0, x1_MenuWork.list_select);
                SkillRecord *data = (SkillRecord *)X1_OVERLAY_CALL(1, x1_dataAccGet)(accessory);
                int cost = x1_SkillGetPtGet(accessory);

                X1_OVERLAY_CALL(1, x1_dataSkillLearnSet)(x1_MenuWork.characterNo, data->prerequisite);
                x1_auto_set_skill(x1_MenuWork.characterNo, data->prerequisite); /* PORT: field.auto_set */
                x1_SkillCharPointPlus(x1_MenuWork.characterNo, cost);
                x1_xglSoundEffectNormalID(SE_LEARN, 0);
            }
            if (x1_MenuWork.wait == 0 && x1_PadData[0].pressed == PAD_CIRCLE) {
                x1_MenuWork.next_state = SKILL_LEARN;
            }
            break;

        /* The equip list: Circle sets or removes the skill, Square jumps to the
         * next marked row. */
        case SKILL_EQUIP:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                MenuSkillListChange01();
            }
            if (x1_MenuWork.wait != 0) {
                break;
            }
            x1_MenuWork.list_select = x1_WindowSPSelect(&x1_MenuSkillList->window, x1_PadData[0].direction_repeated);
            if (x1_MenuWork.list_select >= 0) {
                x1_WindowSPKeepSelect(&x1_MenuSkillList->window, &x1_MenuKeepSelect[KEEP_EQUIP * SKILL_KEEP_SLOT_SIZE]);
            }
            if (x1_PadData[0].direction_repeated == PAD_SQUARE && x1_MenuWork.list_select >= 0) {
                int x1_start = x1_MenuWork.list_select + 1;
                int count = x1_MenuSortCheck(0);
                MenuListEntry *rows = x1_MenuListGet(0);
                int row = 0;
                int i;

                for (i = 0; i < count; i++) {
                    row = (x1_start + i) % count;
                    if (rows[row].status != 0) {
                        break;
                    }
                }
                x1_WindowSPSelectJump(&x1_MenuSkillList->window, row);
                x1_xglSoundEffectNormalID(SE_DECIDE, 0);
            }
            if (x1_PadData[0].pressed == PAD_CIRCLE && x1_MenuWork.list_select >= 0) {
                short accessory = x1_MenuSortGet(0, x1_MenuWork.list_select);
                int slot = x1_MenuSkillEquipCheck(x1_MenuWork.characterNo, accessory);

                if (slot != 0) {
                    x1_MenuSkillEquip(x1_MenuWork.characterNo, 0, slot - 1);
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                } else {
                    x1_MenuSkillEquip(x1_MenuWork.characterNo, accessory, -1);
                    x1_xglSoundEffectNormalID(SE_DECIDE, 0);
                }
                x1_MenuWork.list_select = MenuSkillListChange01();
            }
            if (x1_PadData[0].pressed == PAD_CROSS) {
                x1_xglSoundEffectNormalID(SE_CANCEL, 0);
                x1_MenuWork.next_state = SKILL_COMMAND;
                x1_MenuWork.wait = SKILL_WAIT_CHOICE;
                x1_WindowSPKeepSelectCheck(&x1_MenuKeepSelect[KEEP_EQUIP * SKILL_KEEP_SLOT_SIZE]);
                if (x1_MenuCursorKeepCheck() == 0) {
                    x1_MenuWork.commandCursor = 0;
                }
            }
            break;

        /* Leaving the menu. */
        case SKILL_LEAVE:
            if (x1_MenuWork.flags & MENU_FLAG_ENTER) {
                x1_MenuWork.wait = SKILL_WAIT_LEAVE;
            }
            if (x1_MenuWork.wait == 0) {
                x1_MenuWork.next_state = SKILL_EXIT;
            }
            break;

        case SKILL_EXIT: x1_ChangeTopLevel(0); break;
        }
    }

    /* Run the sub-menus; each one draws its own part of the screen. */
    if (!x1_StepDrawRun)
        x1_MenuWork.flags |= MENU_FLAG_DRAW;
    x1_MenuSkillStatusMain();
    /* The title panel hugs the left edge of the screen, which cuts its end: it stays at the edge. */
    x1_frame_anchor_set(ZR_ANCHOR_LEFT);
    x1_MenuSkillPasMain();
    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
    x1_MenuSkillInfoMain();
    x1_MenuSkillMenuMain();
    x1_MenuSkillExMain();
    x1_MenuSkillL1R1Main();
    x1_MenuSkillSetListMain();
    x1_MenuSkillCategoryMain();
    x1_MenuSkillListMain();
    /* Text: {reset}skill */
    x1_xglFontDebugPrintf(0, 64, "\x0bskill");
}

/*
 * 1 while the skill menu can run as a draw run (main/step_loop.h): its entry has run, every
 * block is past its first setup, and the list is not between its opening steps.
 */
int x1_MenuSkillDrawable(void) {
    if (x1_MenuWork.state == 0) {
        return 0;
    }
    if (x1_MenuSkillPas == 0 || x1_MenuSkillInfo == 0 || x1_MenuSkillStatus == 0 || x1_MenuSkillMenu == 0 ||
        x1_MenuSkillEx == 0 || x1_MenuSkillL1R1 == 0 || x1_MenuSkillSetList == 0 || x1_MenuSkillCategory == 0 ||
        x1_MenuSkillList == 0) {
        return 0;
    }
    if (x1_MenuSkillPas->state != SKILL_BLOCK_RUN || x1_MenuSkillInfo->state != SKILL_BLOCK_RUN ||
        x1_MenuSkillStatus->state != SKILL_BLOCK_RUN || x1_MenuSkillMenu->state != SKILL_BLOCK_RUN ||
        x1_MenuSkillEx->state != SKILL_BLOCK_RUN || x1_MenuSkillL1R1->state != SKILL_BLOCK_RUN ||
        x1_MenuSkillSetList->state != SKILL_BLOCK_RUN || x1_MenuSkillCategory->state != SKILL_BLOCK_RUN) {
        return 0;
    }
    switch (x1_MenuSkillList->state) {
    case SKILL_BLOCK_RUN:
    case SKILL_LIST_LEARN_IN:
    case SKILL_LIST_EQUIP_IN:
    case SKILL_LIST_SHOWN:
    case SKILL_LIST_OUT: break;
    default: return 0;
    }
    /* A visible list is drawn from its active state. */
    if (x1_MenuSkillList->visible != 0 && (x1_MenuSkillList->window.state & 0xf) != WINDOWSP_STATE_ACTIVE) {
        return 0;
    }
    return 1;
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */
/* Defined after MenuSkill: the original .sdata holds it at 0x004DB658, after
 * MenuSkill's "\x0bskill" literal at 0x004DB650. */
MenuSkillData *x1_SkillDataBuf = 0;

static const char *msg00_1_0036DD68[] = {X1_TEXT_CELL(X1_TEXT_MAIN_SKILL_EXTRACT_SET_CANCEL_TEXT)};

static const char *msg01_2_0036DD70[] = {X1_TEXT_CELL(X1_TEXT_MAIN_SKILL_YES_NO_TEXT),
                                         X1_TEXT_CELL(X1_TEXT_MAIN_SKILL_EXTRACT_QUESTION_TEXT)};

static const char *msg00_3_0036DD78[3] = {x1_skillLevelText, x1_skillPointsText,
                                          X1_TEXT_CELL(X1_TEXT_MAIN_SKILL_SET_SEARCH_TEXT)};

static const char *msg00_4_0036DD88[] = {X1_TEXT_CELL(X1_TEXT_MAIN_SKILL_NUMBERED_LIST_TEXT)};

SkillPasWork *x1_MenuSkillPas = 0;

MenuSkillInfoWork *x1_MenuSkillInfo = 0;

MenuSkillStatusWork *x1_MenuSkillStatus = 0;

MenuSkillMenuWork *x1_MenuSkillMenu = 0;

MenuSkillExWork *x1_MenuSkillEx = 0;

MenuSkillL1R1Work *x1_MenuSkillL1R1 = 0;

MenuSkillSetListWork *x1_MenuSkillSetList = 0;

MenuSkillCategoryWork *x1_MenuSkillCategory = 0;

MenuSkillListWork *x1_MenuSkillList = 0;

/* TEXT: cells of the tables of this file that x1_text_mount fills. */
static const X1TextCell x1_text_cells[] = {
    X1_TEXT_POINTER_CELL(msg_0_0036DD58[0], X1_TEXT_MAIN_MENU_SKILL_TITLE_TEXT),
    X1_TEXT_POINTER_CELL(msg_0_0036DD58[1], X1_TEXT_MAIN_SKILL_EXTRACT_COMMAND_TEXT),
    X1_TEXT_POINTER_CELL(msg_0_0036DD58[2], X1_TEXT_MAIN_MENU_SKILL_SET_SUFFIX_TEXT),
    X1_TEXT_ARRAY_CELL(x1_skillPointsText, X1_TEXT_MAIN_SKILL_POINTS_TEXT),
    X1_TEXT_ARRAY_CELL(x1_skillLevelText, X1_TEXT_MAIN_SKILL_LEVEL_TEXT),
    X1_TEXT_POINTER_CELL(msg00_1_0036DD68[0], X1_TEXT_MAIN_SKILL_EXTRACT_SET_CANCEL_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036DD70[0], X1_TEXT_MAIN_SKILL_YES_NO_TEXT),
    X1_TEXT_POINTER_CELL(msg01_2_0036DD70[1], X1_TEXT_MAIN_SKILL_EXTRACT_QUESTION_TEXT),
    X1_TEXT_POINTER_CELL(msg00_3_0036DD78[2], X1_TEXT_MAIN_SKILL_SET_SEARCH_TEXT),
    X1_TEXT_POINTER_CELL(msg00_4_0036DD88[0], X1_TEXT_MAIN_SKILL_NUMBERED_LIST_TEXT),
};
X1_TEXT_CELLS(x1_text_cells)
