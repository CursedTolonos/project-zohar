/* Where the settings show each option, shared by every screen that lists them: the program's
 * settings (app/settings_rows.h) and a game's own options screen.
 *
 * An option has a category, which follows what a player looks for (display, graphics, audio,
 * input, game, ui, mods, advanced), a section in it and a rank that orders the options of a
 * section. Some options only act under a choice of another, and some are left out of the lists.
 * None of this changes the keys or the settings file. Any thread. */
#ifndef ZOHAR_ZSETTINGS_H
#define ZOHAR_ZSETTINGS_H

#include "zohar/zbase.h"
#include "zohar/zcfg.h"

ZOHAR_EXTERN_C_BEGIN

/* The categories in their order: their ids, null past the last. */
const char *zsettings_group_id(int index);
/* The listed sections of a category in their order: their ids, null past the last. A category with
 * one section and no title has "" as its only section. Sections of games ("game.x1") and of other
 * namespaces ("other.zz") come after the listed ones. */
const char *zsettings_group_section(int group, int index);
/* The category of an option, and its section, written to section (empty for none). */
const char *zsettings_group(const ZcfgOption *o, char *section, size_t size);
/* The rank of an option in its section: lower first, options without a rank of their own last. */
int zsettings_rank(const ZcfgOption *o);
/* False for an option the lists leave out: the settings file and the command line set it, an option
 * of a picture addition the running game does not call for, and field.auto_set in a game without
 * abilities to set. */
bool zsettings_listed(const ZcfgOption *o);
/* The picture additions of the running game (ZGameModule.picture_additions): the lists leave out the
 * options of the others. All of them until it is set, as in the launcher, which serves every game. */
void zsettings_set_picture_additions(unsigned additions);
/* Whether the running game has abilities to set (ZGameModule.abilities_to_set). True until it is set,
 * as in the launcher. */
void zsettings_set_abilities_to_set(bool has);
/* True for an option that only acts under a choice of another: the lists show it under that one. */
bool zsettings_dependent(const ZcfgOption *o);
/* False for an option that does nothing under the present choice of the one it depends on. */
bool zsettings_enabled(ZcfgRegistry *r, const ZcfgOption *o);
/* True for a choice of an enumeration that the lists do not offer while it is not the value: the
 * vertex stage's comparison, a tool for developers. */
bool zsettings_choice_hidden(const ZcfgOption *o, int value);

ZOHAR_EXTERN_C_END

#endif
