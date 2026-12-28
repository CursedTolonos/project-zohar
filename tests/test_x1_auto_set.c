/* Learned abilities of Episode I set in a free slot by themselves (field.auto_set): the rules of the three set
 * menus, and the settlement, the story and the mails that teach. On synthetic battle data. */
#include "x1_auto_set.h"
#include "x1_overlay.h"
#include "main/chara_record.h"
#include "main/menu_1.h"
#include "main/party.h"
#include "main/sdv.h"
#include "ov01/actor.h"
#include "ov01/calc.h"
#include "ov01/data_unit_org_get.h"
#include "zohar/zgame.h"
#include "ztest.h"

#include <stddef.h>
#include <string.h>

#undef printf

#define EXPERIENCE_STEP 100000 /* of each level, so that a small reward raises one level */

extern short x1_UmnKosmosSpecialBox[4];

void *x1_dataUnitOrgGet(int entry);
void *x1_dataPlChaGet(int cid);
EthRecord *x1_dataEthGet(int entry);
TecRecord *x1_dataTecGet(int entry);
void *x1_dataSpecTblGet(int entry);
void x1_dataEtherTecSet(int selector);
int x1_dataEtherLearnGet(int cid, int techniqueId);
short x1_dataSpecLearnGet(int cid, int specialId);
void x1_UmnkosmosSpecialSet(void);
int x1_calcResult(int *results);
int x1_unitTblSet(int side, BattleUnit *unit);
int x1_unitTblRemove(BattleUnit *unit);
void x1_monsGainInit(void);

/* The session of the test, whose setting the game code reads. The tests link with the first definition winning. */
static bool setting;
static bool auto_set_on(void *user) {
    (void)user;
    return setting;
}
static ZGameRunArgs run_args;
const ZGameRunArgs *x1_session(void) {
    return &run_args;
}

static UnitOrgRecord *unit_of(int character) {
    return (UnitOrgRecord *)x1_dataUnitOrgGet(character);
}

/* A character with nothing learned and nothing set. */
static UnitOrgRecord *clear_character(int character) {
    UnitOrgRecord *unit = unit_of(character);

    memset(unit, 0, sizeof(*unit));
    memset(x1_dataPlChaGet(character), 0, sizeof(PlayerRecord));
    ((CalcUnitParam *)unit)->charaId = (short)character;
    ((CalcUnitParam *)unit)->baseCharaId = (short)character;
    ((CalcUnitParam *)unit)->level = 1;
    return unit;
}

static void init_battle_data(void) {
    memset(&x1_batDatBuf, 0, sizeof(x1_batDatBuf));
    x1_batDatBuf.header.techniqueOffset = (int)offsetof(BattleDataStorage, techniqueBytes);
    x1_batDatBuf.header.ethOffset = (int)offsetof(BattleDataStorage, ethBytes);
    x1_batDatBuf.header.accessoryOffset = (int)offsetof(BattleDataStorage, accessories);
    x1_batDatBuf.header.skillOffset = (int)offsetof(BattleDataStorage, skillBytes);
    x1_batDatBuf.header.experienceOffset = (int)offsetof(BattleDataStorage, levelData.experience);
    x1_batDatBuf.header.parameterOffset = (int)offsetof(BattleDataStorage, levelData.parameters);
    x1_batDatBuf.header.specialTableOffset = (int)offsetof(BattleDataStorage, specialTableBytes);
    for (int level = 0; level < 99; level++) {
        const int step = EXPERIENCE_STEP;
        memcpy(&x1_batDatBuf.levelData.experience[level], &step, sizeof(step));
    }
}

static void test_skills(void) {
    UnitOrgRecord *unit = clear_character(3);

    setting = false;
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 5), 0);
    ZTEST_CHECK_EQ(unit->skillId[0], 0);
    setting = true;
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 5), 1);
    ZTEST_CHECK_EQ(unit->skillId[0], 5);
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 5), 0); /* once each */
    ZTEST_CHECK_EQ(unit->skillId[1], 0);
    /* The free slot between two others, and none left after it. */
    unit->skillId[2] = 7;
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 6), 1);
    ZTEST_CHECK_EQ(unit->skillId[1], 6);
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 8), 0);
    ZTEST_CHECK(unit->skillId[0] == 5 && unit->skillId[1] == 6 && unit->skillId[2] == 7);
    /* Ids the menu does not list, and a character it does not show. */
    unit = clear_character(3);
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 0), 0);
    ZTEST_CHECK_EQ(x1_auto_set_skill(3, 91), 0);
    ZTEST_CHECK_EQ(unit->skillId[0], 0);
    clear_character(10);
    ZTEST_CHECK_EQ(x1_auto_set_skill(10, 5), 0);
}

static void test_ethers(void) {
    UnitOrgRecord *unit = clear_character(3);

    x1_dataEthGet(1)->capCost = 5;
    x1_dataEthGet(2)->capCost = 5;
    x1_dataEthGet(3)->capCost = 3;
    x1_dataEthGet(4)->capCost = 2;
    setting = false;
    ZTEST_CHECK_EQ(x1_auto_set_ether(3, 2), 0);
    ZTEST_CHECK_EQ(unit->etherId[0], 0);
    setting = true;
    /* The record's total does not count the ether of the start yet. The weight is added up from the slots. */
    unit->etherId[0] = 1;
    unit->capUsed = 0;
    ZTEST_CHECK_EQ(x1_auto_set_ether(3, 2), 1);
    ZTEST_CHECK_EQ(unit->etherId[1], 2);
    ZTEST_CHECK_EQ(unit->capUsed, 10);
    ZTEST_CHECK_EQ(x1_auto_set_ether(3, 2), 0); /* once each */
    ZTEST_CHECK_EQ(x1_auto_set_ether(3, 3), 0); /* 13 is over the limit */
    ZTEST_CHECK_EQ(unit->etherId[2], 0);
    ZTEST_CHECK_EQ(unit->capUsed, 10);
    ZTEST_CHECK_EQ(x1_auto_set_ether(3, 4), 1); /* 12 is the limit */
    ZTEST_CHECK_EQ(unit->etherId[2], 4);
    ZTEST_CHECK_EQ(unit->capUsed, 12);
    /* Twelve slots, all filled with ethers of no weight. */
    unit = clear_character(3);
    for (int slot = 0; slot < UNIT_ORG_ETHER_SLOTS; slot++)
        unit->etherId[slot] = (short)(20 + slot);
    ZTEST_CHECK_EQ(x1_auto_set_ether(3, 4), 0);
    ZTEST_CHECK_EQ(unit->etherId[11], 31);
}

/* Slots 0 and 1 are the high-speed ones. Slots 1 and 4 take a far range, or every slot for character 7. */
static void test_techs(void) {
    UnitOrgRecord *unit = clear_character(6);
    TecInitEntry *saved = &x1_PartyDataGet()->tech_records[5];

    x1_dataTecGet(85)->attr = 1; /* far */
    x1_dataTecGet(88)->attr = 0;
    memset(saved, 2, sizeof(*saved));
    setting = false;
    ZTEST_CHECK_EQ(x1_auto_set_tech(6, 85), 0);
    ZTEST_CHECK_EQ(unit->techniqueId[4], 0);
    setting = true;
    ZTEST_CHECK_EQ(x1_auto_set_tech(6, 85), 1);
    ZTEST_CHECK_EQ(unit->techniqueId[4], 85);
    ZTEST_CHECK_EQ(unit->techniqueId[1], 0);
    ZTEST_CHECK_EQ(x1_auto_set_tech(6, 85), 0); /* once each */
    ZTEST_CHECK_EQ(x1_auto_set_tech(6, 88), 1);
    ZTEST_CHECK_EQ(unit->techniqueId[0], 0);
    ZTEST_CHECK_EQ(unit->techniqueId[2], 88);
    /* The slots of its range filled: nothing is replaced, not even one of two that hold the same. */
    unit = clear_character(6);
    unit->techniqueId[2] = unit->techniqueId[3] = unit->techniqueId[5] = 83;
    ZTEST_CHECK_EQ(x1_auto_set_tech(6, 88), 0);
    ZTEST_CHECK(unit->techniqueId[2] == 83 && unit->techniqueId[3] == 83 && unit->techniqueId[5] == 83);
    ZTEST_CHECK(unit->techniqueId[0] == 0 && unit->techniqueId[1] == 0 && unit->techniqueId[4] == 0);
    /* No tech attack. */
    ZTEST_CHECK_EQ(x1_auto_set_tech(6, 0), 0);
}

/* The story's lessons: 5 teaches character 6 the ether 43 and the tech attack 90. */
static void test_script_lesson(void) {
    UnitOrgRecord *unit = clear_character(6);

    x1_dataEthGet(43)->capCost = 2;
    x1_dataTecGet(90)->attr = 1;
    setting = false;
    x1_dataEtherTecSet(5);
    ZTEST_CHECK(x1_dataEtherLearnGet(6, 43) != 0 && x1_dataSpecLearnGet(6, 90) == 90);
    ZTEST_CHECK(unit->etherId[0] == 0 && unit->techniqueId[4] == 0);
    unit = clear_character(6);
    setting = true;
    x1_dataEtherTecSet(5);
    ZTEST_CHECK(x1_dataEtherLearnGet(6, 43) != 0 && x1_dataSpecLearnGet(6, 90) == 90);
    ZTEST_CHECK(unit->etherId[0] == 43 && unit->techniqueId[4] == 90);
    /* Taken out by the player and taught again: it stays out. */
    unit->etherId[0] = 0;
    unit->techniqueId[4] = 0;
    x1_dataEtherTecSet(5);
    ZTEST_CHECK(unit->etherId[0] == 0 && unit->techniqueId[4] == 0);
}

/* The mails that teach character 2 tech attacks. */
static void test_mail_lesson(void) {
    UnitOrgRecord *unit = clear_character(2);

    x1_dataTecGet(55)->attr = 0;
    memset(x1_UmnKosmosSpecialBox, 0, sizeof(x1_UmnKosmosSpecialBox));
    x1_UmnKosmosSpecialBox[0] = 55;
    setting = true;
    x1_UmnkosmosSpecialSet();
    ZTEST_CHECK_EQ(x1_dataSpecLearnGet(2, 55), 55);
    ZTEST_CHECK_EQ(unit->techniqueId[2], 55);
    unit->techniqueId[2] = 0;
    x1_UmnkosmosSpecialSet();
    ZTEST_CHECK_EQ(unit->techniqueId[2], 0);
}

/* A won battle that raises character 1, who fought, and character 3, who sat out, to the level of a tech attack. */
static void settle_battle(void) {
    static struct {
        BattleUnit unit;
        BattleWork work;
        CalcUnitParam up;
    } fighter;
    PartyDataPrefix *party = x1_PartyDataGet();
    unsigned short *lessons;
    int results[45];

    memset(party, 0, sizeof(*party));
    party->attack_slots[0].party_id = 1;
    party->friend_mask = (1u << 0) | (1u << 2);
    clear_character(1);
    clear_character(3);
    lessons = (unsigned short *)x1_dataSpecTblGet(1);
    lessons[0] = 47;
    lessons[1] = 2;
    lessons = (unsigned short *)x1_dataSpecTblGet(3);
    lessons[0] = 62;
    lessons[1] = 2;
    x1_dataTecGet(47)->attr = 0;
    x1_dataTecGet(62)->attr = 1;
    memset(&fighter, 0, sizeof(fighter));
    fighter.unit.work = &fighter.work;
    fighter.work.up = &fighter.up;
    fighter.up.charaId = 1;
    fighter.up.baseCharaId = 1;
    x1_unitTblSet(0, &fighter.unit);
    x1_monsGainInit();
    x1_monsGainPtrGet()->exp = 100;
    memset(results, 0, sizeof(results));
    ZTEST_CHECK_EQ(x1_calcResult(results), 1);
    ZTEST_CHECK_EQ(x1_dataSpecLearnGet(1, 47), 47);
    ZTEST_CHECK_EQ(x1_dataSpecLearnGet(3, 62), 62);
    ZTEST_CHECK_EQ(results[14], 1);
    ZTEST_CHECK_EQ(results[8], 47);
    x1_unitTblRemove(&fighter.unit);
}

static void test_settlement(void) {
    setting = false;
    settle_battle();
    for (int slot = 0; slot < UNIT_ORG_TECHNIQUE_SLOTS; slot++)
        ZTEST_CHECK(unit_of(1)->techniqueId[slot] == 0 && unit_of(3)->techniqueId[slot] == 0);
    setting = true;
    settle_battle();
    ZTEST_CHECK_EQ(unit_of(1)->techniqueId[2], 47);
    ZTEST_CHECK_EQ(unit_of(3)->techniqueId[4], 62);
}

int main(void) {
    run_args.auto_set_on = auto_set_on;
    x1_overlay_init();
    x1_overlay_load(1);
    init_battle_data();
    test_skills();
    test_ethers();
    test_techs();
    test_script_lesson();
    test_mail_lesson();
    test_settlement();
    ZTEST_END();
}
