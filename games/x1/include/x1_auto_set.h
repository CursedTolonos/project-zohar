/* Learned abilities of Episode I set in a free slot by themselves (the setting field.auto_set). Called where a
 * character learns something in play, after the ability is recorded as learned, and never from the functions that
 * record it: a new game's tables, the debug tools and the ether tree's preview of a transfer go through those too. */
#ifndef X1_AUTO_SET_H
#define X1_AUTO_SET_H

/* Each sets the ability as its menu would and returns 1, or returns 0 and changes nothing when the setting
 * is off, the ability is set already or no free slot takes it. */
int x1_auto_set_skill(int character, int skill);
int x1_auto_set_ether(int character, int ether);
int x1_auto_set_tech(int character, int tech);

#endif
