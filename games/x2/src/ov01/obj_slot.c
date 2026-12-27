#include "common.h"
#include "shared.h"
#include "main/xgl_2.h"
#include "ov01/ov01_slot.h"
#include "ov01/ov01_task.h"
#include "ov01/mons_slot_run.h"
#include "ov01/unit_side_table.h"
#include "ov01/data_obj_table.h"
#include "ov01/obj_slot.h"
#include "ov01/obj.h"
#include "ov01/gr_gp_init.h"
#include "ov01/data_unit_org_get.h"
#include "ov01/unit_cmd.h"
#include "main/xgl_thread.h"
#include "x2_frame.h"

#include "x2_step_audit.h"

#include <math.h>
#include <string.h>

/* A lookup item holds a whole command record (see struct DataLookupItem). */
_Static_assert(sizeof(struct DataLookupItem) == sizeof(Ov01Command), "a lookup item holds one Ov01Command");

#define OBJ_SLOT_COUNT 64 /* slots in objSlotTable */

struct ObjSlot;

/* One slot of the 64-slot table objSlotTable: OBJ_SLOT_BYTES bytes (obj_slot.h), aligned for the vectors of the
 * records that callers keep in it.
 * flags bit 0x1: in use (the claim in objSlotAlloc sets it, ov01SlotClear clears the word);
 * bit 0x2 skips the update pass (objSlotRunUpdate), bit 0x4 skips the draw pass (objSlotRunDraw). */
struct ObjSlot {
    _Alignas(16) int flags;
    void (*update)(struct ObjSlot *); /* first callback, run by the update pass */
    void (*draw)(struct ObjSlot *);   /* second callback, run by the draw pass */
    unsigned char unmodeled_rest[OBJ_SLOT_BYTES - 3 * sizeof(void *)];
};
_Static_assert(sizeof(struct ObjSlot) == OBJ_SLOT_BYTES, "an object slot is OBJ_SLOT_BYTES bytes");

/* Releases the data object (dataObjRelease): its only caller is objCurRemove (battle_init.c), which clears dataObject
 * after the call. Byte-identical to objSlotRelease (same body, same callee); the caller tells them apart. */
void x2_dataObjRelease(void *object) {
    x2_ov01SlotRelease(object);
}

static struct ObjSlot objSlotTable[OBJ_SLOT_COUNT];

/* objSlotClearAll: clears all OBJ_SLOT_COUNT slots. */
void x2_objSlotClearAll(void) {
    int i;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        x2_ov01SlotClear(&objSlotTable[i]);
    }
}

/* objSlotRunUpdate: calls the update callback of each slot that has one and is not suspended (flags bit 0x2). */
void x2_objSlotRunUpdate(void) {
    int i;
    struct ObjSlot *slot;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        slot = &objSlotTable[i];
        if (slot->update != 0 && !(slot->flags & OV01_SLOT_SKIP_UPDATE)) {
            slot->update(slot);
        }
    }
}

/* objSlotRunDraw: calls the draw callback of each slot that has one and is not skipped (flags bit 0x4). */
void x2_objSlotRunDraw(void) {
    int i;
    struct ObjSlot *slot;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        slot = &objSlotTable[i];
        if (slot->draw != 0 && !(slot->flags & OV01_SLOT_SKIP_DRAW)) {
            slot->draw(slot);
        }
    }
}

/*
 * PORT: the values of the objects between two logic frames. A frame shorter than a logic frame
 * (zstep.h) draws the objects of the table in every picture, and their updates run once per logic
 * frame. A picture at the part r below 1 of a logic frame (x2_StepShown) shows each value that an
 * object named on its way from the value that the draw of the logic frame before read to the logic
 * frame's: the place of its slide block (named by objStdInit) and the values its kind adds with
 * x2_objSlotShowValue. The draw of a logic frame keeps what it reads (objSlotShowDrawn); the update
 * pass of the next logic frame takes that as the start of each value that nothing else wrote in
 * between (x2_objSlotShowStart), and the object's own update moves it from there
 * (objSlotShowMoved). A value that other code wrote (an object put somewhere else, before or after
 * the update), a place that jumps further than OBJ_SHOW_JUMP, a count that goes down (it started
 * over) and the values of an object allocated anew show at once. The logic frame's values come back after the
 * draws, each only while it still holds the value put in, so the game's code only sees them.
 */
#define OBJ_SHOW_VALUES 12
/* A place that moves further than this in one logic frame, in pixels, was put there. */
#define OBJ_SHOW_JUMP 256.0f

typedef struct ObjSlotShowValue {
    unsigned short offset; /* from the start of the slot */
    unsigned char kind;    /* OBJ_SHOW_ */
    unsigned char started; /* the value has a start in the logic frame fromFrame */
    float drawn;           /* what the draw of the logic frame drawnFrame read */
    float from;            /* the start of the logic frame fromFrame */
    float put;             /* the value a picture put in */
    float logic;           /* the logic frame's value while a picture shows another */
    float shown;           /* what the last picture showed (the pose check) */
    float moved;           /* what the object's own update made of the value */
} ObjSlotShowValue;

typedef struct ObjSlotShow {
    unsigned int serial; /* the allocation of the slot that the values belong to */
    int count;
    int putActive;
    uint64_t drawnFrame; /* the logic frame, plus one, whose draw read the values */
    uint64_t fromFrame;  /* the logic frame, plus one, that took the starts */
    uint64_t shownFrame; /* the logic frame, plus one, of the last picture */
    float shownPart;     /* the part of its logic frame that the last picture showed */
    ObjSlotShowValue values[OBJ_SHOW_VALUES];
} ObjSlotShow;

static ObjSlotShow objSlotShows[OBJ_SLOT_COUNT];
static unsigned int objSlotShowSerial;

static float objSlotShowRead(const struct ObjSlot *slot, const ObjSlotShowValue *value) {
    const unsigned char *at = (const unsigned char *)slot + value->offset;

    switch (value->kind) {
    case OBJ_SHOW_COUNT: return (float)*(const int *)at;
    case OBJ_SHOW_BYTE_COUNT: return (float)*(const signed char *)at;
    default: return *(const float *)at;
    }
}

static void objSlotShowWrite(struct ObjSlot *slot, const ObjSlotShowValue *value, float shown) {
    unsigned char *at = (unsigned char *)slot + value->offset;

    switch (value->kind) {
    case OBJ_SHOW_COUNT: *(int *)at = (int)floorf(shown + 0.5f); break;
    case OBJ_SHOW_BYTE_COUNT: *(signed char *)at = (signed char)(int)(floorf(shown + 0.5f)); break;
    default: *(float *)at = shown; break;
    }
}

/* The value as it is written: a count is put in as a whole number. */
static float objSlotShowStored(const ObjSlotShowValue *value, float shown) {
    return value->kind == OBJ_SHOW_COUNT || value->kind == OBJ_SHOW_BYTE_COUNT ? floorf(shown + 0.5f) : shown;
}

static int objSlotIndex(const void *address) {
    const unsigned char *at = address;
    const unsigned char *first = (const unsigned char *)objSlotTable;

    if (at < first || at >= first + sizeof(objSlotTable)) {
        return -1;
    }
    return (int)((size_t)(at - first) / sizeof(struct ObjSlot));
}

void x2_objSlotShowValue(void *slot, void *value, int kind) {
    const int index = objSlotIndex(slot);
    ObjSlotShow *show;
    size_t offset;
    int i;

    if (index < 0 || objSlotIndex(value) != index) {
        return;
    }
    show = &objSlotShows[index];
    offset = (size_t)((unsigned char *)value - (unsigned char *)&objSlotTable[index]);
    for (i = 0; i < show->count; i++) {
        if (show->values[i].offset == offset) {
            return;
        }
    }
    if (show->count >= OBJ_SHOW_VALUES) {
        return;
    }
    memset(&show->values[show->count], 0, sizeof(show->values[0]));
    show->values[show->count].offset = (unsigned short)offset;
    show->values[show->count].kind = (unsigned char)kind;
    show->count++;
}

float x2_objSlotShowLogic(const void *slot, const float *value) {
    const int index = objSlotIndex(slot);
    const ObjSlotShow *show;
    int i;

    if (index < 0 || !objSlotShows[index].putActive) {
        return *value;
    }
    show = &objSlotShows[index];
    for (i = 0; i < show->count; i++) {
        if ((const unsigned char *)&objSlotTable[index] + show->values[i].offset == (const unsigned char *)value &&
            show->values[i].kind != OBJ_SHOW_COUNT && show->values[i].kind != OBJ_SHOW_BYTE_COUNT &&
            *value == show->values[i].put) {
            return show->values[i].logic;
        }
    }
    return *value;
}

/* The pose check (X2_STEP_POSE): the last picture of a logic frame shows each value as the logic frame left it. */
static unsigned int objSlotStepChecks;

static void objSlotStepAudit(uint64_t frame) {
    int i;
    int v;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        const ObjSlotShow *show = &objSlotShows[i];

        if (!(objSlotTable[i].flags & OV01_SLOT_CLAIM) || show->drawnFrame + 1 != frame ||
            show->shownFrame != show->drawnFrame) {
            continue;
        }
        for (v = 0; v < show->count; v++) {
            if (show->values[v].shown != show->values[v].drawn) {
                x2_step_pose_mismatch(X2_STEP_POSE_INTERFACE, i * OBJ_SHOW_VALUES + v, frame - 1, show->shownPart,
                                      fabsf(show->values[v].shown - show->values[v].drawn), 0.0f);
            }
            x2_step_pose_count(X2_STEP_POSE_INTERFACE, ++objSlotStepChecks);
        }
    }
}

void x2_objSlotShowStart(void) {
    const uint64_t frame = x2_xglStepLogicFrame() + 1;
    int i;
    int v;

    if (x2_step_pose() && !x2_step_freeze()) {
        objSlotStepAudit(frame);
    }
    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        ObjSlotShow *show = &objSlotShows[i];
        const int paired =
            (objSlotTable[i].flags & OV01_SLOT_CLAIM) && show->drawnFrame != 0 && show->drawnFrame + 1 == frame;

        show->fromFrame = frame;
        for (v = 0; v < show->count; v++) {
            ObjSlotShowValue *value = &show->values[v];

            value->started = paired && objSlotShowRead(&objSlotTable[i], value) == value->drawn;
            value->from = value->drawn;
        }
    }
}

/* What the objects' own updates made of the values: a value that other code writes after them is put there. */
static void objSlotShowMoved(void) {
    int i;
    int v;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        ObjSlotShow *show = &objSlotShows[i];

        for (v = 0; v < show->count; v++) {
            show->values[v].moved = objSlotShowRead(&objSlotTable[i], &show->values[v]);
        }
    }
}

/* What the draw of the logic frame reads, for the start of the next one. */
static void objSlotShowDrawn(uint64_t frame) {
    int i;
    int v;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        ObjSlotShow *show = &objSlotShows[i];

        if (!(objSlotTable[i].flags & OV01_SLOT_CLAIM)) {
            continue;
        }
        show->drawnFrame = frame;
        for (v = 0; v < show->count; v++) {
            show->values[v].drawn = objSlotShowRead(&objSlotTable[i], &show->values[v]);
        }
    }
}

/* Puts in the values of the picture at the part r of the logic frame. */
static void objSlotShowPut(uint64_t frame, float r) {
    int i;
    int v;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        ObjSlotShow *show = &objSlotShows[i];

        show->putActive = 0;
        if (!(objSlotTable[i].flags & OV01_SLOT_CLAIM) || show->fromFrame != frame) {
            continue;
        }
        for (v = 0; v < show->count; v++) {
            ObjSlotShowValue *value = &show->values[v];
            float logic;
            float shown;

            if (!value->started) {
                continue;
            }
            logic = objSlotShowRead(&objSlotTable[i], value);
            if (logic == value->from || logic != value->moved) {
                continue;
            }
            if (value->kind == OBJ_SHOW_PLACE && fabsf(logic - value->from) > OBJ_SHOW_JUMP) {
                continue;
            }
            if ((value->kind == OBJ_SHOW_COUNT || value->kind == OBJ_SHOW_BYTE_COUNT) && logic < value->from) {
                continue;
            }
            shown = value->from + (logic - value->from) * r;
            value->logic = logic;
            value->put = objSlotShowStored(value, shown);
            objSlotShowWrite(&objSlotTable[i], value, shown);
            show->putActive = 1;
        }
    }
}

/* What the picture shows, for the pose check. */
static void objSlotShowShown(uint64_t frame, float r) {
    int i;
    int v;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        ObjSlotShow *show = &objSlotShows[i];

        if (!(objSlotTable[i].flags & OV01_SLOT_CLAIM)) {
            continue;
        }
        show->shownFrame = frame;
        show->shownPart = r;
        for (v = 0; v < show->count; v++) {
            show->values[v].shown = objSlotShowRead(&objSlotTable[i], &show->values[v]);
        }
    }
}

/* Gives back the logic frame's values after the draws. */
static void objSlotShowTake(void) {
    int i;
    int v;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        ObjSlotShow *show = &objSlotShows[i];

        if (!show->putActive) {
            continue;
        }
        show->putActive = 0;
        for (v = 0; v < show->count; v++) {
            ObjSlotShowValue *value = &show->values[v];

            if (value->started && objSlotShowRead(&objSlotTable[i], value) == value->put) {
                objSlotShowWrite(&objSlotTable[i], value, value->logic);
            }
            value->put = value->logic = 0.0f;
        }
    }
}

/* PORT: the draw pass of the object table at the part of the logic frame that the picture shows. */
static void objSlotRunDrawShown(void) {
    const uint64_t frame = x2_xglStepPictureLogicFrame() + 1;
    const float r = x2_StepShown;

    if (!x2_StepDrawRun) {
        objSlotShowDrawn(frame);
    }
    if (r < 1.0f && zstep_active()) {
        objSlotShowPut(frame, r);
    }
    objSlotShowShown(frame, r);
    x2_objSlotRunDraw();
    objSlotShowTake();
}

/* objSlotAlloc: returns the first slot that the claim (ov01SlotClaim) takes, or 0. */
void *x2_objSlotAlloc(void) {
    int i;

    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        if (x2_ov01SlotClaim(&objSlotTable[i].flags)) {
            /* PORT: a new object has no values of a logic frame before. */
            memset(&objSlotShows[i], 0, sizeof(objSlotShows[i]));
            objSlotShows[i].serial = ++objSlotShowSerial;
            return &objSlotTable[i];
        }
    }
    return 0;
}

/* Byte-identical to dataObjRelease; objSlotRelease is the slot's release, used by the menu panel steps. It is int
 * because menuComboPanelExtraStep returns its value. The original returned whatever ov01SlotRelease left in the
 * return register; here it returns 0. */
int x2_objSlotRelease(void *slot) {
    x2_ov01SlotRelease(slot);
    return 0;
}

/* ov01ClearTables: clears the other ov01 tables, then the object table. monsSlotClearAll is defined in
 * mons_slot_run.c. */
void x2_ov01ClearTables(void) {
    x2_ov01TaskClearAll();
    x2_monsSlotClearAll();
    x2_unitSideClearAll();
    x2_dataObjResetAll();
    x2_objSlotClearAll();
}

/* ov01ResetAll: clears the two-slot callback table of ov01_slot.c, then every table (ov01ClearTables). */
void x2_ov01ResetAll(void) {
    x2_ov01CallbackSlotsClear();
    x2_ov01ClearTables();
}

/* ov01UpdateAll: first callbacks of the five tables, then the object table (objSlotRunUpdate). */
void x2_ov01UpdateAll(void) {
    x2_ov01CallbackSlotsRunUpdate();
    x2_ov01TaskRunUpdate();
    x2_monsSlotRunUpdate();
    x2_unitSideRunUpdate();
    x2_dataObjUpdateAll();
    /* PORT: the values that the objects show between two logic frames: their starts, and what their own updates
     * made of them. */
    x2_objSlotShowStart();
    x2_objSlotRunUpdate();
    objSlotShowMoved();
}

/* ov01DrawAll: the second callbacks of the five tables, then the object table's draw pass (objSlotRunDraw). It is the
 * scene's draw hook (sRender.battle_draw_callback, set by ov01SceneInit) and does not use the hook's packet. The
 * original first masked the depth writes of the draws that follow; in the port every packet of gr_gp_init.c starts
 * with a state that does not write depth (grGpInit).
 *
 * PORT: the hook runs in every picture. The object table draws at the part of the logic frame that the picture shows
 * (objSlotRunDrawShown), also in a draw run between two logic frames (x2_StepDrawRun). The data objects (the target
 * cursor) draw again in every picture: their draws only read, and they place the cursor on the screen with the
 * picture's camera. The other tables draw what their logic frame holds and change state as they draw (a finished
 * fade releases its task), so the logic frame's draws of them are kept and a draw run draws those again in their
 * place. */
void x2_ov01DrawAll(struct XglPacket *hookPacket) {
    if (x2_StepDrawRun) {
        x2_frame_keep_replay(X2_KEEP_BATTLE_TABLES);
        x2_dataObjDrawAll();
        objSlotRunDrawShown();
        x2_frame_keep_replay(X2_KEEP_BATTLE_TASKS);
        return;
    }
    x2_frame_keep_begin();
    x2_monsSlotRunDraw();
    x2_unitSideRunDraw();
    x2_frame_keep_end(X2_KEEP_BATTLE_TABLES);
    x2_dataObjDrawAll();
    objSlotRunDrawShown();
    x2_frame_keep_begin();
    x2_ov01TaskRunDraw();
    x2_frame_keep_end(X2_KEEP_BATTLE_TASKS);
}

/* ov01StackNew: takes a save stack from ov01CallbackSlotClaim (ov01_slot.h) and resets its depth and top. */
struct SaveStack *x2_ov01StackNew(void) {
    struct SaveStack *stack;

    stack = x2_ov01CallbackSlotClaim();
    if (stack != 0) {
        stack->count = 0;
        stack->top = 0;
        stack->draw = 0;
    }
    return stack;
}

/* Sets the successor step of a battle step context (ov01StepSetNext, obj_slot.c): stores nextStep at +0x04.
 * Its callers pass step functions. */
void x2_ov01StepSetNext(struct SaveStack *stack, SaveStackStep nextStep) {
    stack->step = nextStep;
}

/* ov01StackPush: keeps the top in the cell below the new level and makes value the top.
 * The depth stops at SAVE_STACK_LEVELS - 1; a push that reaches the limit leaves the top alone. */
void x2_ov01StackPush(struct SaveStack *stack, SaveStackStep value) {
    int index;
    intptr_t *savedTop;

    index = stack->count;
    stack->count = index + 1;
    savedTop = &stack->cells[index * SAVE_STACK_LEVEL_CELLS];
    *savedTop = stack->top;
    if (index + 1 >= SAVE_STACK_LEVELS) {
        stack->count = SAVE_STACK_LEVELS - 1;
        return;
    }
    stack->step = value;
}

/* ov01StackPop: restores the top kept by the last push. */
void x2_ov01StackPop(struct SaveStack *stack) {
    int index;
    intptr_t *savedTop;

    index = stack->count - 1;
    stack->count = index;
    if (index < 0) {
        stack->count = 0;
        return;
    }
    savedTop = &stack->cells[index * SAVE_STACK_LEVEL_CELLS];
    stack->top = *savedTop;
}

/* ov01StackSetSlot: writes value to slot of the current level; returns the cell's byte offset from the first slot
 * cell. */
int x2_ov01StackSetSlot(struct SaveStack *stack, int slot, int value) {
    int cellIndex;
    intptr_t *cell;

    cellIndex = stack->count * SAVE_STACK_LEVEL_CELLS + slot;
    cell = &stack->cells[cellIndex + 1];
    *cell = value;
    return cellIndex * (int)sizeof(stack->cells[0]);
}

/* ov01StackGetSlot: reads slot of the current level. */
int x2_ov01StackGetSlot(struct SaveStack *stack, int slot) {
    intptr_t *cell = &stack->cells[stack->count * SAVE_STACK_LEVEL_CELLS + slot + 1];
    return (int)*cell;
}

/* fifoInit: an empty ring over `capacity` slots (X1 fifoInit in obj.c builds the same ring). */
void x2_fifoInit(struct FifoRing *ring, int capacity) {
    ring->maxIndex = capacity - 1;
    ring->base = 0;
    ring->readIndex = 0;
    ring->writeIndex = 0;
    ring->count = 0;
}

/* fifoPush: reserves the next write slot, or returns -1 when the ring is full. */
int x2_fifoPush(struct FifoRing *ring) {
    int nextWriteIndex;

    if (ring->count >= ring->maxIndex - ring->base + 1) {
        return -1;
    }
    ring->count++;
    nextWriteIndex = ring->writeIndex + 1;
    ring->writeIndex = nextWriteIndex;
    if (ring->maxIndex < nextWriteIndex) {
        ring->writeIndex = ring->base;
    }
    return ring->writeIndex;
}

/* fifoPop: releases the read slot and returns the new read index, or -1 when the ring is empty. */
int x2_fifoPop(struct FifoRing *ring) {
    int nextReadIndex;

    if (ring->count <= 0) {
        return -1;
    }
    nextReadIndex = ring->readIndex + 1;
    ring->count--;
    ring->readIndex = nextReadIndex;
    if (ring->maxIndex < nextReadIndex) {
        ring->readIndex = ring->base;
    }
    return ring->readIndex;
}

/* Reads the write index (+0x0C, the tail) of the command fifo ring (fifoEdGet): cmdListSet indexes cmdList
 * with it before fifoPush. */
int x2_fifoEdGet(struct FifoRing *ring) {
    return ring->writeIndex;
}

/* Reads the read index (+0x08, the head) of the command fifo ring (fifoStGet): battleExecNorm indexes
 * cmdList with it before fifoPop. */
int x2_fifoStGet(struct FifoRing *ring) {
    return ring->readIndex;
}

/* Reads the count (+0x10) of the command fifo ring (fifoNumGet): battleExecNorm returns when it is zero. */
int x2_fifoNumGet(struct FifoRing *ring) {
    return ring->count;
}

/* objCmdClear: empties the block (lastIndex = -1, cursor = 0). */
void x2_objCmdClear(struct DataLookup *lookup) {
    lookup->lastIndex = -1;
    lookup->cursor = 0;
    lookup->flag = 0;
}

/* objCmdPtrGet: the item at the cursor, or 0 when the cursor is past lastIndex. */
void *x2_objCmdPtrGet(struct DataLookup *lookup) {
    if (lookup->lastIndex < lookup->cursor) {
        return 0;
    }
    return &lookup->items[lookup->cursor];
}

/* dataLookupAppend: stores the record (one item) at the next index and returns its item.
 * Past DATA_LOOKUP_CAPACITY items it returns 0 without advancing lastIndex. */
struct DataLookupItem *x2_dataLookupAppend(struct DataLookup *lookup, void *record) {
    struct DataLookupItem *source = record;
    struct DataLookupItem *item;

    if (lookup->lastIndex + 1 >= DATA_LOOKUP_CAPACITY) {
        return 0;
    }
    lookup->lastIndex++;
    *(lookup->items + lookup->lastIndex) = *source;
    item = lookup->items + lookup->lastIndex;
    item->next.word = 0;
    return lookup->items + lookup->lastIndex;
}

/* objCmdNext: advances the cursor; past lastIndex, resets the block and returns 0. */
void *x2_objCmdNext(struct DataLookup *lookup) {
    int nextIndex;
    int exhausted;

    nextIndex = lookup->cursor + 1;
    exhausted = lookup->lastIndex < nextIndex;
    lookup->cursor = nextIndex;
    if (exhausted) {
        x2_objCmdClear(lookup);
        return 0;
    }
    lookup->flag = 0;
    return &lookup->items[nextIndex];
}

/* dataLookupIsEmpty: 1 when the block's lastIndex word is negative (empty, after a reset); the sign bit is read as an
 * unsigned shift, so the index is viewed unsigned. */
u32 x2_dataLookupIsEmpty(struct DataLookup *lookup) {
    return (u32)lookup->lastIndex >> 31;
}

/* rnd: uniform integer in 0..max. The same name and signature are extern in the other ov01 TUs and in X1. */
int x2_rnd(int max) {
    return x2_xglSRand() % (max + 1);
}

/* ov01RollPercent: 1 with probability percent/100 (rnd(99) + 1 is 1..100). */
int x2_ov01RollPercent(int percent) {
    if (percent < x2_rnd(99) + 1) {
        return 0;
    }
    return 1;
}

/* objStdInit: zeroes the 0x80-byte slide block, then sets position.w and the four scale values to 1.0; the reason
 * for that pattern is not shown in this TU. */
void x2_objStdInit(SlideBlock *block) {
    memset(block, 0, sizeof(*block));
    block->position.w = 1.0f;
    block->scale.w = 1.0f;
    block->scale.z = 1.0f;
    block->scale.y = 1.0f;
    block->scale.x = 1.0f;
    /* PORT: the place of an object's slide block is shown between two logic frames. */
    x2_objSlotShowValue(block, &block->position.x, OBJ_SHOW_PLACE);
    x2_objSlotShowValue(block, &block->position.y, OBJ_SHOW_PLACE);
    x2_objSlotShowValue(block, &block->position.z, OBJ_SHOW_PLACE);
}

/* Overlay heap range (ov01HeapInit sets it, data_unit_org_get.c reads it). */
struct Ov01HeapRange x2_ov01HeapStart;
