/*
 * Regression tests for Episode II battle script / Orgulla crash guards (#150):
 *  - bat.plDirInit(4, 0) and bat.plPosInit(4, 0) ignore out-of-range party indices (returning 1)
 *    instead of clobbering x2_unitCommandTable[1] (x2_unitCmdSetPhase) right after x2_ov01PartyTable.
 *  - x2_unitPtrGet rejects index < 0 and index >= count (off-by-one fix).
 *  - x2_boost / x2_counterBoost tolerate a removed/NULL unit (e.g., bos030 after Manes ends).
 *  - x2_handleAddressGet / x2_handleFree / x2_handleStateSet / x2_handleStateGet reject invalid
 *    handles (including INT_MIN) without UB or writing outside x2_handleSlots.
 *  - x2_sefReleaseUnitRecords clears departing actor pointers on surviving kind >= 400 records,
 *    x2_sefActorMulLocalVector / x2_sefActorMulLocalMatrix handle actor == NULL cleanly, and
 *    x2_sefGetKindMatrix / x2_sefGetKindMatrixSecondHalf handle NULL kindXTable cleanly.
 *  - Effect slot in-use queries: x2_sefIsFinishEffect2 canonical matching, x2_sefHasEntryId,
 *    x2_MSeObjHasImageMapper, x2_sdvAlterHasLayer, and x2_sdvResourceHasTypeList.
 *  - x2_dataLookupAppend enforces DATA_LOOKUP_CAPACITY without incrementing lastIndex past capacity.
 */
#include "main/m_se_obj.h"
#include "main/sdv.h"
#include "main/sef.h"
#include "ov01/choice_menu.h"
#include "ov01/handle_state.h"
#include "ov01/handle_table.h"
#include "ov01/obj_slot.h"
#include "ov01/sb_vm.h"
#include "ov01/unit_cmd.h"
#include "ov01/unit_tbl.h"
#include "ztest.h"

#include <limits.h>
#include <string.h>

extern int x2_plPosInit(SbThread *call);
extern int x2_plDirInit(SbThread *call);
extern int x2_boost(SbThread *call);
extern int x2_counterBoost(SbThread *call);
extern int (*x2_unitCommandTable[UNIT_COMMAND_COUNT])(BattleUnit *, Ov01Command *);
extern void x2_sefGetKindMatrix(Matrix4 *dest, const void *unused, int matrixIndex, int kind);
extern void x2_sefGetKindMatrixSecondHalf(Matrix4 *dest, const void *unused, int matrixIndex, int kind);
extern struct ResourceSlot x2_sefResourceTable;

static void setup_call_1(SbThread *thread, int *stack, int arg1) {
    memset(thread, 0, sizeof(*thread));
    stack[0] = arg1;
    stack[1] = 0;
    stack[2] = 1;
    thread->stack = stack;
    thread->sp = 3;
    thread->stackLimit = 16;
}

static void setup_call_2(SbThread *thread, int *stack, int arg1, int arg2) {
    memset(thread, 0, sizeof(*thread));
    stack[0] = arg1;
    stack[1] = 0;
    stack[2] = arg2;
    stack[3] = 0;
    stack[4] = 2;
    thread->stack = stack;
    thread->sp = 5;
    thread->stackLimit = 16;
}

static void test_party_init_bounds(void) {
    int (*saved[UNIT_COMMAND_COUNT])(BattleUnit *, Ov01Command *);
    TgtSlot *entries;
    SbThread thread;
    int stack[16];
    int i;

    memcpy(saved, x2_unitCommandTable, sizeof(saved));
    entries = x2_ov01PartyListGet();
    memset(entries, 0, 4 * sizeof(*entries));

    /* Valid party indices 0..2 still update position and direction. */
    setup_call_2(&thread, stack, 1, 7);
    ZTEST_CHECK_EQ(x2_plPosInit(&thread), 1);
    ZTEST_CHECK_EQ(entries[1].position, 7);

    setup_call_2(&thread, stack, 2, -90);
    ZTEST_CHECK_EQ(x2_plDirInit(&thread), 1);
    ZTEST_CHECK_EQ(entries[2].direction, 270);

    /* Orgulla's Manes Awakens (index 3) and Manes Restraint Program (index 4) must be silent no-ops. */
    setup_call_2(&thread, stack, 3, 0);
    ZTEST_CHECK_EQ(x2_plDirInit(&thread), 1);
    setup_call_2(&thread, stack, 4, 0);
    ZTEST_CHECK_EQ(x2_plDirInit(&thread), 1);
    setup_call_2(&thread, stack, -1, 180);
    ZTEST_CHECK_EQ(x2_plDirInit(&thread), 1);

    setup_call_2(&thread, stack, 3, 12);
    ZTEST_CHECK_EQ(x2_plPosInit(&thread), 1);
    setup_call_2(&thread, stack, 4, 12);
    ZTEST_CHECK_EQ(x2_plPosInit(&thread), 1);
    setup_call_2(&thread, stack, -1, 12);
    ZTEST_CHECK_EQ(x2_plPosInit(&thread), 1);

    /* Valid slots must not have been overwritten by out-of-range calls. */
    ZTEST_CHECK_EQ(entries[1].position, 7);
    ZTEST_CHECK_EQ(entries[2].direction, 270);

    /* Every handler in x2_unitCommandTable must remain intact (especially [1] = x2_unitCmdSetPhase). */
    for (i = 0; i < UNIT_COMMAND_COUNT; i++) {
        ZTEST_CHECK(x2_unitCommandTable[i] == saved[i]);
    }
}

static void test_unit_ptr_and_boost_null_guards(void) {
    SbThread thread;
    int stack[16];
    int count = x2_unitNumGet(UNIT_SIDE_ALL);

    ZTEST_CHECK(x2_unitPtrGet(-1) == NULL);
    ZTEST_CHECK(x2_unitPtrGet(count) == NULL);
    ZTEST_CHECK(x2_unitPtrGet(count + 4) == NULL);

    /* Hardcoded bat.boost(4) / bat.counterBoost(4) when unit 4 is absent must not crash. */
    setup_call_1(&thread, stack, 4);
    ZTEST_CHECK_EQ(x2_boost(&thread), 0);
    setup_call_1(&thread, stack, 4);
    ZTEST_CHECK_EQ(x2_counterBoost(&thread), 0);
}

static void test_handle_table_bounds(void) {
    int h;

    x2_handleTableInit();
    h = x2_handleAlloc(0, 0x1000);
    ZTEST_CHECK_EQ(h, HANDLE_BASE);
    ZTEST_CHECK(x2_handleAddressGet(h) != 0);

    /* Out-of-range handles (including INT_MIN) return 0 cleanly without signed-overflow UB. */
    ZTEST_CHECK_EQ(x2_handleAddressGet(0), 0);
    ZTEST_CHECK_EQ(x2_handleAddressGet(INT_MIN), 0);
    ZTEST_CHECK_EQ(x2_handleAddressGet(HANDLE_BASE - 1), 0);
    ZTEST_CHECK_EQ(x2_handleAddressGet(HANDLE_BASE + HANDLE_SLOT_COUNT), 0);
    ZTEST_CHECK_EQ(x2_handleFree(0), 0);
    ZTEST_CHECK_EQ(x2_handleFree(INT_MIN), 0);
    ZTEST_CHECK_EQ(x2_handleFree(HANDLE_BASE - 1), 0);
    ZTEST_CHECK_EQ(x2_handleFree(HANDLE_BASE + HANDLE_SLOT_COUNT), 0);
    ZTEST_CHECK_EQ(x2_handleStateGet((unsigned int)-5), 0);
    ZTEST_CHECK_EQ(x2_handleStateGet(0), 0);
    ZTEST_CHECK_EQ(x2_handleStateGet(HANDLE_BASE - 1), 0);
    ZTEST_CHECK_EQ(x2_handleStateGet(HANDLE_BASE + HANDLE_SLOT_COUNT), 0);
    ZTEST_CHECK_EQ(x2_handleStateSet(-5), 0);
    ZTEST_CHECK_EQ(x2_handleStateSet(INT_MIN), 0);
    ZTEST_CHECK_EQ(x2_handleStateSet(HANDLE_BASE + HANDLE_SLOT_COUNT), 0);

    /* Valid handle still works and frees cleanly (returns byte offset of slot). */
    ZTEST_CHECK_EQ(x2_handleStateSet(h), 0);
    ZTEST_CHECK_EQ(x2_handleStateGet(h), 1);
    ZTEST_CHECK_EQ(x2_handleFree(h), 1);
    ZTEST_CHECK_EQ(x2_handleStateGet(h), 0);
}

static void test_sef_release_and_null_guards(void) {
    SefEffectRecord *records = x2_sefGetScheduler();
    SefLinkedContext *context = x2_sefGetBattleData();
    int dummyInUse = 1;
    int departingActor = 2;
    int otherActor = 3;
    Vector4 vec = {1.0f, 2.0f, 3.0f, 1.0f};
    Matrix4 mat;
    int kind;

    /* Surviving kind >= 400 record must have every reference to departingActor cleared. */
    memset(&records[0], 0, sizeof(records[0]));
    records[0].inUse = (struct SefEffectLoadEntry *)&dummyInUse;
    records[0].ownerKey = (400 << 12) | 1;
    records[0].owner = &departingActor;
    records[0].ownerHigh = &departingActor;
    records[0].object = &departingActor;
    records[0].values[0] = &departingActor;
    records[0].values[1] = &otherActor;
    records[0].values[2] = &departingActor;
    records[0].requestTail = &departingActor;

    x2_sefReleaseUnitRecords(&departingActor, 0);

    ZTEST_CHECK(records[0].inUse == (struct SefEffectLoadEntry *)&dummyInUse);
    ZTEST_CHECK(records[0].owner == NULL);
    ZTEST_CHECK(records[0].ownerHigh == NULL);
    ZTEST_CHECK(records[0].object == NULL);
    ZTEST_CHECK(records[0].values[0] == NULL);
    ZTEST_CHECK(records[0].values[1] == &otherActor);
    ZTEST_CHECK(records[0].values[2] == NULL);
    ZTEST_CHECK(records[0].requestTail == NULL);
    memset(&records[0], 0, sizeof(records[0]));

    /* Null actor guards in sefActorMulLocalVector and sefActorMulLocalMatrix. */
    memset(&mat, 0, sizeof(mat));
    ZTEST_CHECK_EQ(x2_sefActorMulLocalVector(NULL, 0, &vec, 1), 0);
    ZTEST_CHECK_EQ(x2_sefActorMulLocalMatrix(NULL, 0, &mat, 1), 0);

    /* Null kindXTable guards in sefGetKindMatrix and sefGetKindMatrixSecondHalf for all kinds 0..6. */
    memset(context, 0, sizeof(*context));
    for (kind = 0; kind <= 6; kind++) {
        memset(&mat, 0, sizeof(mat));
        x2_sefGetKindMatrix(&mat, NULL, 0, kind);
        if (kind == 2 || kind == 3 || kind == 4 || kind == 6) {
            ZTEST_CHECK_EQ(mat[0][0], 1.0f);
            ZTEST_CHECK_EQ(mat[1][1], 1.0f);
            ZTEST_CHECK_EQ(mat[2][2], 1.0f);
            ZTEST_CHECK_EQ(mat[3][3], 1.0f);
        }

        memset(&mat, 0, sizeof(mat));
        x2_sefGetKindMatrixSecondHalf(&mat, NULL, 0, kind);
        if (kind == 2 || kind == 3 || kind == 4 || kind == 6) {
            ZTEST_CHECK_EQ(mat[0][0], 1.0f);
            ZTEST_CHECK_EQ(mat[1][1], 1.0f);
            ZTEST_CHECK_EQ(mat[2][2], 1.0f);
            ZTEST_CHECK_EQ(mat[3][3], 1.0f);
        }
    }
}

static void test_effect_slot_in_use_queries(void) {
    SefEffectRecord *records = x2_sefGetScheduler();
    SefEffectRecord *resourceSlot0 = (SefEffectRecord *)(void *)&x2_sefResourceTable;
    int dummyInUse = 1;
    MSeObj *obj;
    short alterKeys[2 * 28];
    SdvSequence seq;

    /* 1. x2_sefIsFinishEffect2 canonical key matching & x2_sefHasEntryId. */
    memset(&records[0], 0, sizeof(records[0]));
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(0x12C001), 1);
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(SEF_SPAWN_ID_BASE), 1);
    ZTEST_CHECK_EQ(x2_sefHasEntryId(17), 0);

    records[0].inUse = (struct SefEffectLoadEntry *)&dummyInUse;
    records[0].ownerKey = 0x12C005; /* canonicalises to 0x12C001 */
    records[0].entryId = 17;
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(0x12C005), 0);
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(0x12C001), 0);
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(0x12C011), 1);
    ZTEST_CHECK_EQ(x2_sefHasEntryId(17), 1);
    ZTEST_CHECK_EQ(x2_sefHasEntryId(18), 0);

    records[0].ownerKey = 0x100C801D; /* alias -> 0x100C8399 -> SEF_SPAWN_ID_BASE */
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(SEF_SPAWN_ID_BASE), 0);
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(0x100C8385), 0);

    memset(&records[0], 0, sizeof(records[0]));
    ZTEST_CHECK_EQ(x2_sefIsFinishEffect2(SEF_SPAWN_ID_BASE), 1);
    ZTEST_CHECK_EQ(x2_sefHasEntryId(17), 0);

    /* 2. x2_MSeObjHasImageMapper. */
    x2_MSeObjInit();
    ZTEST_CHECK_EQ(x2_MSeObjHasImageMapper(19), 0);
    obj = x2_MSeObjAlloc();
    ZTEST_CHECK(obj != NULL);
    obj->imageMapper = 19;
    ZTEST_CHECK_EQ(x2_MSeObjHasImageMapper(19), 1);
    ZTEST_CHECK_EQ(x2_MSeObjHasImageMapper(20), 0);
    ZTEST_CHECK_EQ(x2_MSeObjHasImageMapper(0), 0);
    x2_MSeObjShutdown();
    ZTEST_CHECK_EQ(x2_MSeObjHasImageMapper(19), 0);

    /* 3. x2_sdvAlterHasLayer. */
    x2_sdvInitAlters();
    ZTEST_CHECK_EQ(x2_sdvAlterHasLayer(21), 0);
    memset(alterKeys, 0, sizeof(alterKeys));
    alterKeys[0] = 0;  /* frame 0 */
    alterKeys[1] = 10; /* life */
    alterKeys[14] = -1;
    alterKeys[15] = -1;
    alterKeys[16] = -1;
    alterKeys[17] = -1;
    alterKeys[28] = 0x400; /* SDV_KEY_END */
    seq.keys = alterKeys;
    seq.elapsed = 0;
    seq.position = 0;
    seq.stride = 28;
    x2_sdvScheduleAlter(&seq, NULL, 21, 0);
    ZTEST_CHECK_EQ(x2_sdvAlterHasLayer(21), 1);
    ZTEST_CHECK_EQ(x2_sdvAlterHasLayer(22), 0);
    x2_sdvDestroyAlters();
    ZTEST_CHECK_EQ(x2_sdvAlterHasLayer(21), 0);

    /* 4. x2_sdvResourceHasTypeList (ResourceSlot shares head offsets with SefEffectRecord). */
    x2_sefResetResourceTable();
    ZTEST_CHECK_EQ(x2_sdvResourceHasTypeList(15), 0);
    resourceSlot0->inUse = (struct SefEffectLoadEntry *)&dummyInUse;
    resourceSlot0->entryId = 15;
    ZTEST_CHECK_EQ(x2_sdvResourceHasTypeList(15), 1);
    ZTEST_CHECK_EQ(x2_sdvResourceHasTypeList(16), 0);
    x2_sefResetResourceTable();
    ZTEST_CHECK_EQ(x2_sdvResourceHasTypeList(15), 0);
}

static void test_data_lookup_append_capacity(void) {
    struct DataLookup lookup;
    struct DataLookupItem item;
    struct DataLookupItem *appended;
    int i;

    memset(&lookup, 0, sizeof(lookup));
    x2_objCmdClear(&lookup);
    ZTEST_CHECK_EQ(lookup.lastIndex, -1);

    for (i = 0; i < DATA_LOOKUP_CAPACITY; i++) {
        memset(&item, 0, sizeof(item));
        item.command = 100 + i;
        item.next.word = 999;
        appended = x2_dataLookupAppend(&lookup, &item);
        ZTEST_CHECK(appended == &lookup.items[i]);
        ZTEST_CHECK_EQ(lookup.lastIndex, i);
        ZTEST_CHECK_EQ(appended->command, 100 + i);
        ZTEST_CHECK_EQ(appended->next.word, 0);
    }

    /* Appending past DATA_LOOKUP_CAPACITY must fail and leave lastIndex capped. */
    memset(&item, 0, sizeof(item));
    item.command = 999;
    ZTEST_CHECK(x2_dataLookupAppend(&lookup, &item) == NULL);
    ZTEST_CHECK_EQ(lookup.lastIndex, DATA_LOOKUP_CAPACITY - 1);
    ZTEST_CHECK(x2_dataLookupAppend(&lookup, &item) == NULL);
    ZTEST_CHECK_EQ(lookup.lastIndex, DATA_LOOKUP_CAPACITY - 1);
}

int main(void) {
    test_party_init_bounds();
    test_unit_ptr_and_boost_null_guards();
    test_handle_table_bounds();
    test_sef_release_and_null_guards();
    test_effect_slot_in_use_queries();
    test_data_lookup_append_capacity();
    ZTEST_END();
}
