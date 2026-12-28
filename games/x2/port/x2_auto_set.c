/* Learned skills of Episode II set in a free place of the equip list by themselves, see x2_auto_set.h. */
#include "x2_auto_set.h"

#include "x2_module.h"
#include "main/menu_selection.h"

#include "zohar/zgame.h"

/* SelectionRecord.kind of the skills that the first tab of the equip page lists. */
#define KIND_EQUIP_LIST 1
/* The characters. The E.S. units, with the ids after them, keep accessories in their places. */
#define CHARACTER_ID_LAST 10

/* main/menu_scene.c: writes a record in a place of the equip list. The caller counts it. */
void x2_menuPlaceKey(PartyMember *context, int key, int count);

int x2_auto_set_skill(PartyMember *member, int record) {
    const ZGameRunArgs *session = x2_session();
    int places;

    if (!member || !member->buffer || record < 0 || record >= 128)
        return 0;
    if (!session || !session->auto_set_on || !session->auto_set_on(session->service_user))
        return 0;
    if (member->id < 1 || member->id > CHARACTER_ID_LAST || x2_selectionRecordTable[record].kind != KIND_EQUIP_LIST ||
        !x2_selectionHolderHasEntry(member, record))
        return 0;
    /* Three places, and a fourth with the skill that adds it, as the equip page counts them. */
    places = 3 + x2_selectionSubIsTaken(member, 1, 7, 1);
    if (member->buffer->entry_count >= places || x2_selectionFindIndex(member, record) != -1)
        return 0;
    x2_menuPlaceKey(member, record, member->buffer->entry_count);
    member->buffer->entry_count++;
    return 1;
}
