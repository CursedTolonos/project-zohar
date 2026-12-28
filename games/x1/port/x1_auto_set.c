/* Learned abilities of Episode I set in a free slot by themselves, see x1_auto_set.h. */
#include "x1_auto_set.h"

#include "x1_module.h"
#include "x1_port.h"
#include "main/chara_record.h"
#include "main/menu_1.h"
#include "ov01/data_unit_org_get.h"

#include "zohar/zgame.h"

/* The last ids the menus list (main/menu_1.c: MENU_SKILL_ID_END, MENU_ETHER_ID_END). One past them could not be taken
 * out again. */
#define SKILL_ID_LAST 90
#define ETHER_ID_LAST 79
#define ETHER_WEIGHT_MAX 12 /* main/menu_ether.c: ETHER_CAP_MAX */

void *x1_dataUnitOrgGet(int entry);
EthRecord *x1_dataEthGet(int entry);
int x1_calcSpecEquipOrg(int charaId, int slot, int specialId);
int x1_BitToTecNo(int bit);
int x1_MenuTecSlotAccepts(int chrNo, int slot, int tecNo);

/* Whether the setting is on and the character is one whose slots the menus show. */
static int auto_set_for(int character) {
    const ZGameRunArgs *session = x1_session();

    return session && session->auto_set_on && session->auto_set_on(session->service_user) &&
           x1_MenuMainCharCheck(character);
}

int x1_auto_set_skill(int character, int skill) {
    if (!auto_set_for(character) || skill < 1 || skill > SKILL_ID_LAST ||
        x1_MenuSkillEquipCheck((short)character, (short)skill) != 0)
        return 0;
    /* The first empty slot. Nothing changes when all are filled. */
    x1_MenuSkillEquip((short)character, (short)skill, -1);
    return x1_MenuSkillEquipCheck((short)character, (short)skill) != 0;
}

int x1_auto_set_ether(int character, int ether) {
    UnitOrgRecord *unit;
    int free_slot = -1;
    int weight;

    if (!auto_set_for(character) || ether < 1 || ether > ETHER_ID_LAST)
        return 0;
    unit = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(character);
    /* The weight is added up here: the record's own total is brought up to date only when the ether menu opens. */
    weight = (unsigned char)X1_OVERLAY_CALL(1, x1_dataEthGet)(ether)->capCost;
    for (int slot = 0; slot < UNIT_ORG_ETHER_SLOTS; slot++) {
        const int set = unit->etherId[slot];

        if (set == ether)
            return 0;
        if (set != 0)
            weight += (unsigned char)X1_OVERLAY_CALL(1, x1_dataEthGet)(set)->capCost;
        else if (free_slot < 0)
            free_slot = slot;
    }
    if (free_slot < 0 || weight > ETHER_WEIGHT_MAX)
        return 0;
    unit->etherId[free_slot] = (short)ether;
    unit->capUsed = (signed char)weight;
    return 1;
}

int x1_auto_set_tech(int character, int tech) {
    UnitOrgRecord *unit;
    int slot;

    if (!auto_set_for(character) || x1_BitToTecNo(tech) < 0)
        return 0;
    unit = (UnitOrgRecord *)X1_OVERLAY_CALL(1, x1_dataUnitOrgGet)(character);
    for (slot = 0; slot < UNIT_ORG_TECHNIQUE_SLOTS; slot++) {
        if (unit->techniqueId[slot] == tech)
            return 0;
    }
    for (slot = 0; slot < UNIT_ORG_TECHNIQUE_SLOTS; slot++) {
        if (unit->techniqueId[slot] == 0 && x1_MenuTecSlotAccepts(character, slot, tech))
            return X1_OVERLAY_CALL(1, x1_calcSpecEquipOrg)(character, slot, tech);
    }
    return 0;
}
