/* Learned skills of Episode II set in a free place of the equip list by themselves (the setting field.auto_set). */
#ifndef X2_AUTO_SET_H
#define X2_AUTO_SET_H

#include "main/pt_member.h"

/* Sets the skill of a record of the skill tree (x2_selectionRecordIndex) that the member has just taken, as the
 * equip page would, and returns 1. Returns 0 and changes nothing when the setting is off, the record is none that
 * goes in the list, the skill is set already or no place is free. Called from the skills page only: the debug tools and
 * the tutorial take skills too. */
int x2_auto_set_skill(PartyMember *member, int record);

#endif
