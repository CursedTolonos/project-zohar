#include <stdarg.h>

#include "common.h"
#include "shared.h"
#include "main/e_message.h"
#include "main/menu_1.h"
#include "main/xgl_task.h"
#include "main/xgl_2.h"
#include "create_evt_item_get_task.h"
#include "main/exm_2.h"
#include "main/init_uwamono_sys.h"
#include "main/data.h"
#include "main/karakama_test.h"
#include "main/nml_model_set.h"
#include "main/outer_product.h"
#include "main/xgl_flags.h"
#include "main/xgl_sound.h"
#include "ov01/data_eth_name_get.h"
#include "main/game_loop_state.h"
#include "main/res_get_path.h"
#include "main/script.h"
#include "main/sef.h"
#include "nml_model_set.h"
#include "x1_overlay.h"
#include "x1_text.h"
#include "x1_item_key.h"

#define UNIT_ITEM_SPIN_STEP (0.05f)
#define UNIT_ITEM_SYMBOL_SPIN_STEP (0.05f)
#define UNIT_ITEM_PICKUP_DISTANCE (0.8f)

/* GameLoopState->flags bit set while an item-get window is on screen. */
#define GAME_LOOP_FLAG_ITEM_WINDOW 0x20000

#define ITEM_COUNT_DISPLAY_MAX DATA_BOX_QUANTITY_MAX
#define ITEM_MESSAGE_SIZE 256

/* ItemBoxTbl is indexed by itemNo; itemNo values from ITEM_NO_LIMIT up are
 * serial errors. Each item's collected flag is ITEM_COLLECTED_FLAG_BASE + itemNo. */
#define ITEM_NO_LIMIT 602
#define ITEM_COLLECTED_FLAG_BASE 0x79EC7


/* uwares_tbl/xtxres_tbl entries (model and texture) used by the field items. */
#define UWARES_ITEM_BOX 4
#define UWARES_MONEY_SYMBOL 8
#define UWARES_EVENT_SYMBOL 13

/* Serial numbers of the field item units. */
#define ITEM_SERIAL_BOX 0x7005
#define ITEM_SERIAL_BOX_SPECIAL 0x7008
#define ITEM_SERIAL_SYMBOL_FROM_TABLE 0x7000 /* symbol whose model depends on ItemBoxTbl */
#define ITEM_SERIAL_SYMBOL_MONEY 0x7009
#define ITEM_SERIAL_SPECIAL_SYMBOL_FIRST 0x7033
#define ITEM_SERIAL_SPECIAL_SYMBOL_COUNT 5

#define ITEM_BOX_SE 6          /* opening sound of the default box */
#define ITEM_BOX_SPECIAL_SE 57 /* opening sound of the 0x7008 box */
#define ITEM_PICKUP_SE 6       /* pickup sound of the item symbol */

/* Opening animation of an item box lasts until sequenceNo reaches ITEM_OPEN_SEQUENCE_END;
 * boxes that were already opened start at the frame before. */
#define ITEM_OPEN_SEQUENCE_END 17
#define ITEM_OPENED_SEQUENCE (ITEM_OPEN_SEQUENCE_END - 1)

#define ITEM_SYMBOL_RISE_STEP 0.03f
#define ITEM_SYMBOL_SCALE_STEP 0.06
#define ITEM_SYMBOL_PLAYER_HEIGHT 1.2f /* height above the player a collected symbol flies to */

extern MapUnitRecord x1_MapUnit[MAP_UNIT_COUNT];
const char *x1_GetItemName(int category, int item);
extern void x1_sefDeleteEffectCf(SchedulerState *scheduler);
extern void x1_nmlModelEntry(NmlModel *model);

void x1_MAP_updateUnitSpecialSymbol(MapUnitRecord *unit);
void x1_MAP_updateUnitItemSymbol(MapUnitRecord *unit);
void x1_SetItemSymbolRsrc(MapUnitRecord *unit);
void x1_MAP_updateUnitItemBox(MapUnitRecord *unit);
void x1_MAP_drawUnitItemBox(MapUnitRecord *unit);
static int taskItemGet(XglTaskPrefix *entry);

/* The map model, whose parts an item unit blinks. */
static NmlModel *itemMapModel(void) {
    SubMapLoadState *map = x1_GameLoopState.map;

    return map != 0 ? map->lex_file : 0;
}



static const char itemBoxSerialErrorFormat[32] = "ItemBox serial error!! %d\n";

static const char itemSymbolSerialErrorFormat[32] = "ItemSymbol serial error!! %d\n";

static const char unitDeleteFormat[48] = "unit koware delete id=0x%x serial=%d\n";

const char x1_illegalGroupFormat[16] = "Illegal grp %d\n";

/* The digits of the item counts, "0" to "9", from the text table. */
static const X1TextId strnoText[10] = {
    X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT0_TEXT, X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT1_TEXT,
    X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT2_TEXT, X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT3_TEXT,
    X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT4_TEXT, X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT5_TEXT,
    X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT6_TEXT, X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT7_TEXT,
    X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT8_TEXT, X1_TEXT_MAIN_CREATE_EVT_ITEM_GET_DIGIT9_TEXT};

static const char *strno(int digit) {
    return x1_text(strnoText[digit]);
}

ItemBoxEntry x1_ItemBoxTbl[ITEM_BOX_COUNT] = {{0}};

char x1_EvtItemTbl[EVT_ITEM_COUNT * EVT_ITEM_NAME_SIZE] = {0};

/* PORT: formats a PS2-encoded item-get message without splitting a font control code
 * (such as FONT_OP_COLOR) or a 2-byte glyph at dst_size - 1. */
static void formatItemMessage(char *dst, size_t dst_size, const char *fmt, ...) {
    char formatted[ITEM_MESSAGE_SIZE * 2];
    va_list args;
    int written;
    size_t len;

    if (dst == 0 || dst_size == 0) {
        return;
    }
    if (fmt == 0) {
        dst[0] = '\0';
        return;
    }
    va_start(args, fmt);
    written = vsnprintf(formatted, sizeof(formatted), fmt, args);
    va_end(args);
    if (written <= 0) {
        dst[0] = '\0';
        return;
    }
    len = (size_t)written < sizeof(formatted) ? (size_t)written : sizeof(formatted) - 1;
    x1_eMessageCpyNN(dst, dst_size, formatted, len);
}

/* Definitions follow their callers so references remain address-based. */
/*
 * Item-get task. On the first run it builds the window message (money, a count or
 * a name), marks the item as collected and opens the window. When the window
 * closes it runs the owner's item-get method and removes the task.
 */
static int taskItemGet(XglTaskPrefix *entry) {
    EventItemTask *task = (EventItemTask *)entry;
    ItemBoxEntry *table;
    ItemBoxEntry *item;
    MapUnitRecord *unit;
    UwamonoWork *info;
    char message[ITEM_MESSAGE_SIZE];
    int item_id;
    int item_index;
    int count;
    x1_GameLoopState.event_sub_id = 0;
    /* First run: build the message, collect the item and create the window. */
    if (task->window_created == 0) {
        memset(message, 0, sizeof(message));
        table = x1_ItemBoxTbl;
        item_index = task->item_no;
        item = &table[item_index];
        task->category = item->category;
        item_id = item->index;
        task->count = item->count;
        task->chance = item->chance;
        task->money = x1_ItemBoxTbl[item_index].money;
        x1_xglFlagsSet1(item_index + ITEM_COLLECTED_FLAG_BASE, 1);
        task->window_created = 1;
        if (task->money != 0) {
            formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_OBTAINED_MONEY_FORMAT), task->money);
            x1_dataMoneyBoxInc(task->money);
        } else if (task->count == 1) {
            const char *item_name;

            task->item_name = x1_GetItemName(task->category, item_id);
            item_name = task->item_name ? task->item_name : "";
            if (task->category == ITEM_CATEGORY_EVENT) {
                formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_EVT_ITEM_FORMAT_SPECIAL), item_name);
            } else {
                formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_EVT_ITEM_FORMAT_NORMAL), item_name);
            }
            x1_dataBoxInc(task->category, item_id);
        } else {
            const char *item_name;

            count = task->count;
            if (count > ITEM_COUNT_DISPLAY_MAX)
                count = ITEM_COUNT_DISPLAY_MAX;
            task->item_name = x1_GetItemName(task->category, item_id);
            item_name = task->item_name ? task->item_name : "";
            if (task->count < 10) {
                if (task->category == ITEM_CATEGORY_EVENT) {
                    formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_OBTAINED_COLORED_ITEM_FORMAT),
                                      strno(count), item_name);
                } else {
                    formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_OBTAINED_ITEM_FORMAT),
                                      strno(count), item_name);
                }
            } else if (task->category == ITEM_CATEGORY_EVENT) {
                formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_OBTAINED_COLORED_COUNT_ITEM_FORMAT),
                                  strno(count / 10), strno(count % 10), item_name);
            } else {
                formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_OBTAINED_COUNT_ITEM_FORMAT),
                                  strno(count / 10), strno(count % 10), item_name);
            }
            if (count > 0) {
                do {
                    count--;
                    x1_dataBoxInc(task->category, item_id);
                } while (count != 0);
            }
        }
        task->window = x1_createItemGetWin(message);
        x1_GameLoopState.flags |= GAME_LOOP_FLAG_ITEM_WINDOW;
    }
    /* Window closed: run the owner's item-get method, clear its action and end the task. */
    if (task->window->state == 2) {
        unit = task->owner_unit;
        info = &unit->uwamono;
        x1_GameLoopState.flags &= ~GAME_LOOP_FLAG_ITEM_WINDOW;
        if (info->methodArg != -1) {
            x1_CallMethod_I("itemget", info->methodArg);
        }
        if (info->linkUnit >= 0 && info->linkUnit < MAP_UNIT_COUNT) {
            x1_MapUnit[info->linkUnit].actionSub = 5;
        }
        x1_xglTaskWaitRemove(entry);
    }
    return 0;
}

/* Event item-get task: shows the item name in a window and removes the task when the window closes. */
static int taskEvtItemGet(XglTaskPrefix *entry) {
    EventItemTask *task = (EventItemTask *)entry;
    char message[ITEM_MESSAGE_SIZE];
    x1_GameLoopState.event_sub_id = 0;
    if (task->window_created == 0) {
        const char *item_name = task->item_name ? task->item_name : "";

        memset(message, 0, ITEM_MESSAGE_SIZE);
        task->window_created = 1;
        if (task->category == ITEM_CATEGORY_EVENT) {
            formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_EVT_ITEM_FORMAT_SPECIAL), item_name);
        } else {
            formatItemMessage(message, sizeof(message), x1_text(X1_TEXT_MAIN_EVT_ITEM_FORMAT_NORMAL), item_name);
        }
        task->window = x1_createItemGetWin(message);
    }
    if (task->window->state == 2) {
        x1_GameLoopState.flags &= ~GAME_LOOP_FLAG_ITEM_WINDOW;
        x1_xglTaskWaitRemove(&task->task);
    }
    return 0;
}

/*
 * Calls dataBoxInc for item and count; when that returns nonzero, queues a
 * taskEvtItemGet task for the item name. Returns 1 when a task was queued, else 0.
 */
int x1_CreateEvtItemGetTask(int item, int count) {
    XglTaskScheduler *scheduler;
    EventItemTask *task;

    if (x1_dataBoxInc(item, count) == 0) {
        return 0;
    }
    scheduler = x1_GameLoopState.scheduler;
    task = (EventItemTask *)x1_xglTaskEntryNext(scheduler, taskEvtItemGet,
                                             scheduler != 0 ? scheduler->active_tail : 0);
    /* The original wrote into the task without a check: a full scheduler shows no window. */
    if (task == 0) {
        return 0;
    }
    task->zero_word_10 = 0;
    task->zero_word_14 = 0;
    task->category = item;
    task->window_created = 0;
    task->item_name = x1_GetItemName(item, count);
    x1_GameLoopState.flags |= GAME_LOOP_FLAG_ITEM_WINDOW;
    return 1;
}

/*
 * Returns the name of item in category: categories 0 to 3 use the menu text tables
 * and ITEM_CATEGORY_EVENT uses the event item table. Falls back to "NULL" when no
 * name is found; an unknown category prints an error and returns 0.
 */
const char *x1_GetItemName(int category, int item) {
    static char deb[5] = "NULL";

    MenuTextEntry *record;
    char *name;
    if (item == 0) {
        return deb;
    }
    switch (category) {
    case 0:
        record = (MenuTextEntry *)X1_OVERLAY_CALL(1, x1_dataItmNameGet)(item);
        name = deb;
        if (record != 0)
            return record->name;
        return name;
    case 1:
        record = (MenuTextEntry *)X1_OVERLAY_CALL(1, x1_dataWepNameGet)(item);
        name = deb;
        if (record != 0)
            return record->name;
        return name;
    case 2:
        record = (MenuTextEntry *)X1_OVERLAY_CALL(1, x1_dataBltNameGet)(item);
        name = deb;
        if (record != 0)
            return record->name;
        return name;
    case 3:
        record = (MenuTextEntry *)X1_OVERLAY_CALL(1, x1_dataAccNameGet)(item);
        name = deb;
        if (record != 0)
            return record->name;
        return name;
    case ITEM_CATEGORY_EVENT: name = x1_dataEvtItmNameGet(item); return name != 0 ? name : deb;
    default: printf(x1_illegalGroupFormat, category); return 0;
    }
}

/* Returns the name slot of event item index, which is numbered from 1. The original computed
 * the slot of any index; one outside the table gives null here. */
char *x1_dataEvtItmNameGet(int index) {
    if (index < 1 || index > EVT_ITEM_COUNT) {
        return 0;
    }
    return x1_EvtItemTbl + index * EVT_ITEM_NAME_SIZE - EVT_ITEM_NAME_SIZE;
}

static int Pow(int base, int exponent) {
    int count = 1;
    int result = base;

    if (count < exponent) {
        count = exponent - 1;
        do {
            count--;
            result *= base;
        } while (count != 0);
    }

    return result;
}

/*
 * Appends the decimal digits of value to result, using the strno digit strings,
 * and returns the digit count. A negative value appends nothing and returns 1.
 */
int x1_HexToStr(int value, char *result) {
    int x1_digits = 1;

    if (value < 0) {
        return 1;
    }
    {
        int exponent = 1;

        while (exponent < 16 && value >= Pow(10, exponent)) {
            x1_digits++;
            exponent++;
        }
        if (x1_digits == 1) {
            strcat(result, strno(value % 10));
            return 1;
        }
        exponent = x1_digits;
        while (exponent > 1) {
            int power = Pow(10, exponent - 1);
            strcat(result, strno((value / power) % 10));
            exponent--;
        }
        strcat(result, strno(value % 10));
    }
    return x1_digits;
}

/* The turn of each item box's lid (sequenceNo) when its last logic frame began, by unit slot, and
 * whether it is known. The part of the logic frame reached by the picture (set by the field loop
 * in x1_MapPartsShow) says how far the lid has turned from it. */
static short sItemBoxLidFrom[MAP_UNIT_COUNT];
static unsigned char sItemBoxLidKnown[MAP_UNIT_COUNT];
extern float x1_MapPartsReached;

/*
 * Sets up a field item box: its model and texture from the serial, its
 * placement matrix and update callbacks. A box whose item was already collected
 * starts in the opened state.
 */
void x1_InitItemBox(MapUnitRecord *unit) {
    UwamonoWork *info = &unit->uwamono;
    NmlModel *header;
    MapUnitRecord *owner;
    Matrix4 *matrix;
    int i;

    switch (unit->serial) {
    case ITEM_SERIAL_BOX:
        unit->model = x1_uwares_tbl[UWARES_ITEM_BOX];
        unit->resourceStatus = x1_xtxres_tbl[UWARES_ITEM_BOX];
        info->soundId = ITEM_BOX_SE;
        break;
    case ITEM_SERIAL_BOX_SPECIAL:
        unit->model = x1_uwares_tbl[7];
        unit->resourceStatus = x1_xtxres_tbl[7];
        info->soundId = ITEM_BOX_SPECIAL_SE;
        break;
    default:
        unit->model = x1_uwares_tbl[UWARES_ITEM_BOX];
        unit->resourceStatus = x1_xtxres_tbl[UWARES_ITEM_BOX];
        break;
    }
    /* The lid is the second part matrix of the box model: save it and copy its translation.
     * Without the resident model (its file was not read) the box has no lid to move. */
    header = unit->model;
    if (header != 0) {
        matrix = (Matrix4 *)((unsigned char *)header + header->weightedMatrixOffset) + 1;
        unit->part_matrix = matrix;
        unit->savedPosition.x = (*matrix)[3][0];
        unit->savedPosition.y = (*matrix)[3][1];
        unit->savedPosition.z = (*matrix)[3][2];
        unit->savedPosition.w = 1.0f;
        x1_xglMatrixStackUnit();
        x1_xglMatrixStackTrans(&unit->savedPosition.x);
        x1_xglMatrixStackSave(*unit->part_matrix);
    } else {
        unit->part_matrix = 0;
    }
    if (info->shape == -1) {
        info->shape = UWAMONO_SHAPE_BOX;
    }
    info->aimMask = 0;
    unit->flags |= MAP_UNIT_NO_DRAW;
    /* Box extent, then the placement matrix from the unit's position and rotation. */
    unit->dimensions.x = 0.3f;
    unit->dimensions.y = 0.5f;
    unit->dimensions.z = 0.2f;
    x1_xglMatrixStackUnit();
    x1_xglMatrixStackTrans(&unit->position.x);
    x1_xglMatrixStackRotX(unit->rotation.x);
    x1_xglMatrixStackRotY(unit->rotation.y);
    x1_xglMatrixStackRotZ(unit->rotation.z);
    x1_xglMatrixStackSave(unit->matrix);
    unit->basis = unit->matrix;
    unit->update = x1_MAP_updateUnitItemBox;
    unit->draw = x1_MAP_drawUnitItemBox;
    unit->flags |= MAP_UNIT_ACTIVE;
    unit->flags |= MAP_UNIT_ITEM_BOX;
    unit->actionNo = 0;
    unit->sequenceNo = 0;
    unit->sequenceSub = 0;
    unit->actionSub = 0;
    sItemBoxLidKnown[unit->slot] = 0;
    if (info->linkUnit >= 0 && info->linkUnit < MAP_UNIT_COUNT) {
        owner = &x1_MapUnit[info->linkUnit];
        owner->flags |= MAP_UNIT_NO_DRAW;
        owner->position = unit->position;
    }
    /* An item number at or above the table limit makes the box invalid. */
    if (info->itemNo >= ITEM_NO_LIMIT) {
        unit->serial = -1;
        unit->update = 0;
        unit->draw = 0;
        printf(itemBoxSerialErrorFormat, (short)info->itemNo);
        return;
    }
    /* Already collected: start in the opened state and stop its effects. The original
     * deleted them and kept the handles. */
    if (x1_xglFlagsGet1(ITEM_COLLECTED_FLAG_BASE + (short)info->itemNo) == 1) {
        unit->sequenceNo = ITEM_OPENED_SEQUENCE;
        unit->actionSub = 3;
        for (i = 0; i < 3; i++) {
            if (unit->effectCf[i] != 0) {
                x1_sefDeleteEffectCf(unit->effectCf[i]);
                unit->effectCf[i] = 0;
            }
        }
    }
}

/* The placement matrix of a symbol from its position and rotation, which is also its basis. */
static void itemSymbolMatrix(MapUnitRecord *unit) {
    x1_xglMatrixStackUnit();
    x1_xglMatrixStackTrans(&unit->position.x);
    x1_xglMatrixStackRotX(unit->rotation.x);
    x1_xglMatrixStackRotY(unit->rotation.y);
    x1_xglMatrixStackRotZ(unit->rotation.z);
    x1_xglMatrixStackSave(unit->matrix);
    unit->basis = unit->matrix;
}

/*
 * Sets up a field item symbol: its placement, update callback and model resource.
 * Special symbols and already collected items are handled before the resource.
 */
void x1_InitItemSymbol(MapUnitRecord *unit) {
    UwamonoWork *info = &unit->uwamono;
    int i;

    itemSymbolMatrix(unit);
    if (info->shape == -1) {
        info->shape = 0;
    }
    unit->update = x1_MAP_updateUnitItemSymbol;
    unit->flags |= MAP_UNIT_ACTIVE;
    unit->flags |= MAP_UNIT_ITEM_SYMBOL;
    if ((unsigned int)(unit->serial - ITEM_SERIAL_SPECIAL_SYMBOL_FIRST) < ITEM_SERIAL_SPECIAL_SYMBOL_COUNT) {
        unit->update = x1_MAP_updateUnitSpecialSymbol;
        return;
    }
    if (info->itemNo >= ITEM_NO_LIMIT) {
        unit->draw = 0;
        unit->update = 0;
        unit->serial = -1;
        printf(itemSymbolSerialErrorFormat, (short)info->itemNo);
        return;
    }
    if (x1_xglFlagsGet1(ITEM_COLLECTED_FLAG_BASE + (short)info->itemNo) == 1) {
        unit->serial = -1;
        unit->update = 0;
        for (i = 0; i < 3; i++) {
            if (unit->effectCf[i] != 0) {
                x1_sefDeleteEffectCf(unit->effectCf[i]);
                unit->effectCf[i] = 0;
            }
        }
        return;
    }
    x1_SetItemSymbolRsrc(unit);
}

/* Sets up a special symbol unit: its placement, its update callback and its model resource. */
void x1_InitSpecialSymbol(MapUnitRecord *unit) {
    UwamonoWork *info = &unit->uwamono;

    itemSymbolMatrix(unit);
    if (info->shape == -1) {
        info->shape = 0;
    }
    unit->update = x1_MAP_updateUnitSpecialSymbol;
    unit->flags |= MAP_UNIT_ACTIVE | MAP_UNIT_NO_DRAW;
    unit->flags |= MAP_UNIT_ITEM_SYMBOL;
    x1_SetItemSymbolRsrc(unit);
}

/* Gives a symbol resident model number `index` and its texture set. */
static void itemSymbolModel(MapUnitRecord *unit, int index) {
    unit->model = x1_uwares_tbl[index];
    unit->resourceStatus = x1_xtxres_tbl[index];
}

/*
 * Chooses the model and texture of a symbol unit from its serial. The table symbol
 * (ITEM_SERIAL_SYMBOL_FROM_TABLE) takes them from its item's category and count,
 * and a money item switches the unit to the money symbol.
 */
void x1_SetItemSymbolRsrc(MapUnitRecord *unit) {
    UwamonoWork *info = &unit->uwamono;
    ItemBoxEntry *item;
    int category;
    int count;

    if (unit->serial != ITEM_SERIAL_SYMBOL_FROM_TABLE) {
        switch (unit->serial) {
        case ITEM_SERIAL_SYMBOL_MONEY: itemSymbolModel(unit, UWARES_MONEY_SYMBOL); return;
        case 0x700a: itemSymbolModel(unit, 9); return;
        case 0x700b: itemSymbolModel(unit, 10); return;
        case 0x700c: itemSymbolModel(unit, 11); return;
        case 0x700d: itemSymbolModel(unit, 12); return;
        case 0x700e: itemSymbolModel(unit, 13); return;
        default: return;
        }
    }
    /* The original read the table at the signed item number. A symbol with a number outside
     * the table keeps no model here. */
    if ((short)info->itemNo < 0 || (short)info->itemNo >= ITEM_BOX_COUNT) {
        return;
    }
    item = &x1_ItemBoxTbl[(short)info->itemNo];
    category = item->category;
    count = item->count;
    if (item->money != 0) {
        unit->serial = ITEM_SERIAL_SYMBOL_MONEY;
        itemSymbolModel(unit, UWARES_MONEY_SYMBOL);
        return;
    }
    switch (category) {
    case 0: itemSymbolModel(unit, count < 15 ? 9 : 10); return;
    case 1: itemSymbolModel(unit, count < 70 ? 11 : 12); return;
    case 2: itemSymbolModel(unit, 12); return;
    case 3: itemSymbolModel(unit, count < 128 ? 11 : 12); return;
    case ITEM_CATEGORY_EVENT: itemSymbolModel(unit, UWARES_EVENT_SYMBOL); return;
    default: return;
    }
}

/* Queues the item-get task for a unit's item, after the last active task. Null when the
 * scheduler has no free task. */
static EventItemTask *queueItemGet(MapUnitRecord *unit) {
    XglTaskScheduler *scheduler = x1_GameLoopState.scheduler;
    EventItemTask *task;

    task = (EventItemTask *)x1_xglTaskEntryNext(scheduler, taskItemGet, scheduler != 0 ? scheduler->active_tail : 0);
    if (task == 0) {
        return 0;
    }
    task->item_no = unit->uwamono.itemNo;
    task->zero_word_10 = 0;
    task->zero_word_14 = 0;
    task->owner_unit = unit;
    task->window_created = 0;
    return task;
}

/*
 * Per-frame update of an item box. State 0 waits for the signal, state 1 queues
 * taskItemGet for the item, state 2 runs the opening sequence and state 3 clears
 * the effects.
 */
void x1_MAP_updateUnitItemBox(MapUnitRecord *unit) {
    UwamonoWork *info = &unit->uwamono;
    MapUnitRecord *owner;

    sItemBoxLidFrom[unit->slot] = unit->sequenceNo;
    sItemBoxLidKnown[unit->slot] = 1;
    unit->flags |= MAP_UNIT_NO_DRAW;
    x1_UwamonoCommonFunc(unit);
    switch (unit->actionSub) {
    case 0:
        if (info->signal == 1) {
            unit->actionSub = 1;
            x1_xglSoundEffectNormalID(info->soundId, 0);
            x1_ClearUwamonoEffect(unit);
        }
        return;
    case 1:
        unit->sequenceNo++;
        /* The original wrote into the task without a check: a full scheduler loses the item. */
        queueItemGet(unit);
        unit->actionSub = 2;
        if (info->linkUnit < 0 || info->linkUnit >= MAP_UNIT_COUNT) {
            break;
        }
        owner = &x1_MapUnit[info->linkUnit];
        owner->uwamono.signal = 1;
        owner->position = unit->position;
        return;
    case 2:
        if (++unit->sequenceNo >= ITEM_OPEN_SEQUENCE_END) {
            unit->actionSub = 3;
            return;
        }
        break;
    case 3: x1_ClearUwamonoEffect(unit); break;
    }
}

/* Draws an item box: the lid turned by the opening sequence (sequenceNo / 9 radians about
 * X), then the box model, then the lid matrix back at rest. */
void x1_MAP_drawUnitItemBox(MapUnitRecord *unit) {
    if (unit->model == 0 || unit->part_matrix == 0) {
        return;
    }
    x1_xglMatrixStackUnit();
    x1_xglMatrixStackTrans(&unit->savedPosition.x);
    if (x1_MapPartsReached < 1.0f && sItemBoxLidKnown[unit->slot] && sItemBoxLidFrom[unit->slot] != unit->sequenceNo) {
        /* The lid turned a step in the last logic frame: it is drawn at the part reached. */
        float from = (float)sItemBoxLidFrom[unit->slot];

        x1_xglMatrixStackRotX((from + ((float)unit->sequenceNo - from) * x1_MapPartsReached) / 9.0f);
    } else {
        x1_xglMatrixStackRotX((float)unit->sequenceNo / 9.0f);
    }
    x1_xglMatrixStackSave(*unit->part_matrix);
    x1_nmlModelSetTexture(unit->resourceStatus);
    x1_nmlModelSetPlace(&unit->matrix);
    x1_nmlModelSetClip(1);
    X1_KEY_OWNER(X1_KEY_MENU, X1_KEY_MENU_ITEM);
    x1_nmlModelEntry(unit->model);
    X1_KEY_OWNER_END();
    x1_xglMatrixStackUnit();
    x1_xglMatrixStackTrans(&unit->savedPosition.x);
    x1_xglMatrixStackSave(*unit->part_matrix);
}

/*
 * Spins an item symbol. When the player comes within pickup distance and no item
 * window is open, queues taskItemGet for it and removes the unit.
 */
void x1_MAP_updateUnitItemSymbol(MapUnitRecord *unit) {
    unit->rotation.y += UNIT_ITEM_SYMBOL_SPIN_STEP;
    x1_UwamonoCommonFunc(unit);
    switch (unit->actionSub) {
    case 0:
        if (x1_CheckDist3D(&x1_GameLoopState.controlled_actor->position, &unit->position) < UNIT_ITEM_PICKUP_DISTANCE &&
            (x1_GameLoopState.flags & GAME_LOOP_FLAG_ITEM_WINDOW) == 0) {
            queueItemGet(unit);
            unit->actionSub = 1;
            unit->flags |= MAP_UNIT_NO_DRAW;
            x1_xglSoundEffectNormalID(ITEM_PICKUP_SE, 0);
            x1_GameLoopState.flags |= GAME_LOOP_FLAG_ITEM_WINDOW;
        }
        break;
    case 1:
        unit->update = 0;
        unit->serial = -1;
        break;
    }
}

/*
 * Animates a special symbol: once triggered it grows and rises, then spins. When
 * its action is set to 5 it moves toward the player and shrinks away.
 */
void x1_MAP_updateUnitSpecialSymbol(MapUnitRecord *unit) {
    UwamonoWork *info = &unit->uwamono;
    AlignedVector4 targetBlock;
    Vector4 *target = &targetBlock;

    switch (unit->actionSub) {
    case 0:
        if (info->signal == 1) {
            unit->actionSub = 1;
            unit->scale.x = unit->scale.y = unit->scale.z = 0.0f;
            unit->flags &= ~MAP_UNIT_NO_DRAW;
            unit->sequenceNo = 0;
        }
        break;
    case 1:
        unit->rotation.y += UNIT_ITEM_SYMBOL_SPIN_STEP;
        unit->position.y += ITEM_SYMBOL_RISE_STEP;
        unit->sequenceNo++;
        unit->scale.x = unit->scale.y = unit->scale.z = ZGS_DOUBLE_TO_FLOAT(unit->sequenceNo * ITEM_SYMBOL_SCALE_STEP);
        unit->scale.w = 1.0f;
        if (unit->scale.x > 1.0f) {
            unit->scale.x = unit->scale.y = unit->scale.z = 1.0f;
            unit->actionSub = 2;
            unit->savedPosition = unit->position;
            unit->sequenceSub = unit->sequenceNo;
        }
        break;
    case 2: unit->rotation.y += UNIT_ITEM_SYMBOL_SPIN_STEP; break;
    case 5:
        targetBlock = x1_GameLoopState.controlled_actor->position;
        target->y += ITEM_SYMBOL_PLAYER_HEIGHT;
        unit->position.x =
            target->x + zgs_console_div((unit->savedPosition.x - target->x) * unit->sequenceNo, unit->sequenceSub);
        unit->position.y =
            target->y + zgs_console_div((unit->savedPosition.y - target->y) * unit->sequenceNo, unit->sequenceSub);
        unit->position.z =
            target->z + zgs_console_div((unit->savedPosition.z - target->z) * unit->sequenceNo, unit->sequenceSub);
        unit->rotation.y += UNIT_ITEM_SYMBOL_SPIN_STEP;
        unit->scale.x = unit->scale.y = unit->scale.z =
            ZGS_DOUBLE_TO_FLOAT(--unit->sequenceNo * ITEM_SYMBOL_SCALE_STEP);
        if (unit->scale.x < 0.0f) {
            unit->update = 0;
            unit->serial = -1;
        }
        break;
    }
}

/*
 * Per-frame update of an item unit. It does nothing while its owner unit still has
 * a serial; once the owner is gone the unit spins and, when triggered, blinks its
 * parts and removes itself after the opening sequence.
 */
void x1_MAP_updateUnitItem(MapUnitRecord *unit) {
    unsigned short nextSequenceNo;
    NmlModel *model = itemMapModel();

    if (unit->item_owner < 0 || unit->item_owner >= MAP_UNIT_COUNT || x1_MapUnit[unit->item_owner].serial != -1) {
        return;
    }
    unit->flags &= ~MAP_UNIT_NO_DRAW;
    x1_DrawActiveCursol(unit);
    unit->rotation.y = unit->rotation.y + UNIT_ITEM_SPIN_STEP;
    switch (unit->actionSub) {
    case 0:
        if (unit->actionNo == 1) {
            unit->actionSub = 1;
        }
        break;
    case 1:
        unit->sequenceNo++;
        nextSequenceNo = unit->sequenceNo;
        if (model != 0) {
            x1_nmlModelSetPartsVisible(model, unit->serial, (nextSequenceNo & 1) != 0);
        }
        if (unit->sequenceNo < 4) {
            return;
        }
        if (unit->sequenceNo < ITEM_OPEN_SEQUENCE_END) {
            return;
        }
        if (model != 0) {
            x1_nmlModelSetPartsVisible(model, unit->serial, 0);
        }
        if (x1_printflg != 0) {
            printf(unitDeleteFormat, unit->serial, unit->slot);
        }
        unit->update = 0;
        unit->flags = 0;
        unit->serial = -1;
        break;
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */
/* JP: 上物用デバッグメニュー
 * EN: Field object debug menu */
const char x1_PauseMenuFieldObjectLabel[24] =
    "\276\345\312\252\315\321\245\307\245\320\245\303\245\260\245\341\245\313\245\345\241\274";
