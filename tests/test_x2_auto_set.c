/* Learned skills of Episode II set in a free place of the equip list by themselves (field.auto_set): the rules of
 * the equip page, and the skills page that takes a skill. */
#include "x2_auto_set.h"
#include "main/menu_scene.h"
#include "main/menu_selection.h"
#include "main/pt_member.h"
#include "ov01/calc.h"
#include "zohar/zgame.h"
#include "ztest.h"

#include <string.h>

/* Records of the skill tree. */
#define RECORD_ETHER 1
#define RECORD_ALWAYS_ON 2 /* a skill that works without a place */
#define RECORD_SKILL 6     /* skills of the equip list, from here */
#define RECORD_SKILL_2 7
#define RECORD_SKILL_3 10
#define RECORD_SKILL_4 11
#define RECORD_SKILL_5 14

extern int x2_menuChoiceOpenFlag;

/* A slot of the main menu, as main/menu_scene.c declares it for itself. */
typedef struct ControlSlot {
    void (*callback)(struct ControlSlot *slot);
    int (*step)(struct ControlSlot *slot);
    ListCursor *link;
    unsigned short value;
    u8 state;
    u8 flag;
    u8 flags;
    u8 unmodeled_11[3];
} ControlSlot;
int x2_menuSkillChargeStep(ControlSlot *slot);

static PartyMember member;
static PartyMemberExpPoints limits;
static PartyTakenBits taken;

/* The session of the test, whose setting the game code reads, and the answer to the page's question. The tests
 * link with the first definition winning. */
static bool setting;
static bool auto_set_on(void *user) {
    (void)user;
    return setting;
}
static ZGameRunArgs run_args;
const ZGameRunArgs *x2_session(void) {
    return &run_args;
}
static int answer;
int x2_choiceGetResult(void) {
    return answer;
}

static void clear_member(int id) {
    StatBlock *block = x2_battleSlotGet(id);

    memset(&member, 0, sizeof(member));
    memset(&limits, 0, sizeof(limits));
    memset(&taken, 0, sizeof(taken));
    member.id = id;
    member.limits = &limits;
    member.buffer = &taken;
    memset(block, 0, sizeof(*block));
    block->key = (short)id;
    memset(x2_slotRecordByIndex(id), 0, sizeof(SlotRecord));
}

static void take(int record) {
    taken.cells[record >> 5][(record >> 2) & 7] |= 1 << (record & 3);
}

static int take_and_set(int record) {
    take(record);
    return x2_auto_set_skill(&member, record);
}

static void test_rules(void) {
    clear_member(1);
    setting = false;
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL), 0);
    ZTEST_CHECK_EQ(taken.entry_count, 0);
    setting = true;
    ZTEST_CHECK_EQ(x2_auto_set_skill(&member, RECORD_SKILL_2), 0); /* not taken */
    ZTEST_CHECK_EQ(take_and_set(RECORD_ETHER), 0);
    ZTEST_CHECK_EQ(take_and_set(RECORD_ALWAYS_ON), 0);
    ZTEST_CHECK_EQ(taken.entry_count, 0);
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL), 1);
    ZTEST_CHECK_EQ(taken.entry_count, 1);
    ZTEST_CHECK_EQ(taken.entries[0], RECORD_SKILL);
    ZTEST_CHECK_EQ(x2_battleSlotGet(1)->effectCode[0], x2_selectionRecordTable[RECORD_SKILL].dispatch_value);
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL), 0); /* once each */
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL_2), 1);
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL_3), 1);
    /* Three places. */
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL_4), 0);
    ZTEST_CHECK_EQ(taken.entry_count, 3);
    ZTEST_CHECK_EQ(taken.entries[3], 0);
    ZTEST_CHECK_EQ(x2_battleSlotGet(1)->effectCode[3], 0);
    /* The skill that adds a place takes none itself. */
    ZTEST_CHECK_EQ(take_and_set(x2_selectionRecordIndex(1, 7, 1)), 0);
    ZTEST_CHECK_EQ(taken.entry_count, 3);
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL_5), 1);
    ZTEST_CHECK_EQ(taken.entries[3], RECORD_SKILL_5);
    ZTEST_CHECK_EQ(x2_battleSlotGet(1)->effectCode[3], x2_selectionRecordTable[RECORD_SKILL_5].dispatch_value);
    ZTEST_CHECK(taken.entries[0] == RECORD_SKILL && taken.entries[1] == RECORD_SKILL_2 &&
                taken.entries[2] == RECORD_SKILL_3);
    /* No member, and records outside the table. */
    ZTEST_CHECK_EQ(x2_auto_set_skill(NULL, RECORD_SKILL), 0);
    ZTEST_CHECK_EQ(x2_auto_set_skill(&member, -1), 0);
    ZTEST_CHECK_EQ(x2_auto_set_skill(&member, 128), 0);
    /* An E.S. unit keeps accessories in its places. */
    clear_member(11);
    ZTEST_CHECK_EQ(take_and_set(RECORD_SKILL), 0);
    ZTEST_CHECK_EQ(taken.entry_count, 0);
}

/* The skills page at its question, with the cursors on the first record, made a skill of the equip list. */
static void answer_page(int result) {
    ControlSlot slot;

    clear_member(1);
    limits.skillPoints = 1000;
    taken.header[0] = 1;
    memset(&x2_ptState, 0, sizeof(x2_ptState));
    x2_ptState.slots[0] = &member;
    memset(&slot, 0, sizeof(slot));
    slot.flags = 1;
    slot.state = 6;
    x2_menuChoiceOpenFlag = 1;
    answer = result;
    x2_menuSkillChargeStep(&slot);
    ZTEST_CHECK_EQ(x2_menuChoiceOpenFlag, 0);
}

static void test_page(void) {
    const SelectionRecord first = x2_selectionRecordTable[0];

    x2_selectionRecordTable[0].kind = 1;
    setting = true;
    answer_page(1); /* no */
    ZTEST_CHECK_EQ(taken.cells[0][0], 0);
    ZTEST_CHECK_EQ(taken.entry_count, 0);
    answer_page(0); /* yes */
    ZTEST_CHECK_EQ(taken.cells[0][0], 1);
    ZTEST_CHECK_EQ(limits.skillPoints, 1000 - first.value);
    ZTEST_CHECK(x2_dataEtherLearnGet(1, first.dispatch_value) != 0);
    ZTEST_CHECK_EQ(taken.entry_count, 1);
    ZTEST_CHECK_EQ(x2_battleSlotGet(1)->effectCode[0], first.dispatch_value);
    setting = false;
    answer_page(0);
    ZTEST_CHECK_EQ(taken.cells[0][0], 1);
    ZTEST_CHECK_EQ(taken.entry_count, 0);
    x2_selectionRecordTable[0] = first;
}

int main(void) {
    run_args.auto_set_on = auto_set_on;
    test_rules();
    test_page();
    ZTEST_END();
}
