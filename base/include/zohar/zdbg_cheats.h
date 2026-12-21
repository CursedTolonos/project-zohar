/* The runtime cheats of a game: the Cheats panel of the F1 overlay menu bar (ZDBG_GROUP_CHEATS) and the
 * same cheats as rows, for the Cheats tab of the settings page over a game.
 *
 * Games declare their supported toggles, reward multipliers, global currencies, per-member
 * progression points, base stats, and party heal callbacks via ZdbgCheatsBackend and call
 * zdbg_cheats_register() from register_debug. The panel is always available under F1 -> Cheats
 * without requiring debug.tester_tools, starts with all cheats off each session (never persisted
 * to settings.toml), and notes overrides via zdbg_note_session_change() and zlog. */
#ifndef ZOHAR_ZDBG_CHEATS_H
#define ZOHAR_ZDBG_CHEATS_H

#include "zohar/zbase.h"
#include "zohar/zdbg_content.h"

#include <stddef.h>

ZOHAR_EXTERN_C_BEGIN

typedef enum ZdbgCheatSection {
    ZDBG_CHEAT_COMBAT = 0,
    ZDBG_CHEAT_LOOT = 1,
    ZDBG_CHEAT_FIELD = 2
} ZdbgCheatSection;

typedef struct ZdbgCheatToggle {
    const char *id;
    const char *label_key;
    const char *help_key;
    ZdbgCheatSection section;
    bool (*get)(void *user);
    void (*set)(void *user, bool enabled);
} ZdbgCheatToggle;

typedef struct ZdbgCheatMultiplier {
    const char *id;
    const char *label_key;
    const char *help_key;
    int min_value;
    int max_value;
    int (*get)(void *user);
    void (*set)(void *user, int value);
} ZdbgCheatMultiplier;

typedef struct ZdbgCheatGlobalValue {
    const char *id;
    const char *label_key;
    const char *help_key;
    int64_t min_value;
    int64_t max_value;
    int default_step;
    bool (*read)(void *user, int64_t *out_value);
    bool (*adjust)(void *user, int64_t delta);
} ZdbgCheatGlobalValue;

typedef struct ZdbgCheatMember {
    int id;
    const char *name;
    bool in_party;
} ZdbgCheatMember;

typedef struct ZdbgCheatMemberValue {
    const char *id;
    const char *label_key;
    const char *help_key;
    bool add_only;
    int64_t min_value;
    int64_t max_value;
    int default_step;
    bool (*read)(void *user, int member_id, int64_t *out_value);
    bool (*adjust)(void *user, int member_id, int64_t delta);
} ZdbgCheatMemberValue;

typedef struct ZdbgCheatStat {
    const char *id;
    const char *label_key;
    int min_value;
    int max_value;
    int default_step;
    bool (*read)(void *user, int member_id, int *out_value);
    bool (*adjust)(void *user, int member_id, int delta);
} ZdbgCheatStat;

typedef struct ZdbgCheatsBackend {
    const char *panel_id;
    const char *title_key;
    const char *help_key;
    void *user;

    const ZdbgCheatToggle *toggles;
    int toggle_count;

    const ZdbgCheatMultiplier *multipliers;
    int multiplier_count;

    ZdbgUnavailable values_unavailable;

    const ZdbgCheatGlobalValue *globals;
    int global_count;

    int (*list_members)(void *user, ZdbgCheatMember *out, int max);

    const ZdbgCheatMemberValue *member_values;
    int member_value_count;

    const ZdbgCheatStat *stats;
    int stat_count;

    bool (*heal_available)(void *user);
    bool (*heal_party)(void *user);
} ZdbgCheatsBackend;

/* Copies the descriptor tables and registers a single tabbed Cheats panel under ZDBG_GROUP_CHEATS
 * (flags = 0, visible to all players without debug.tester_tools). Main thread. */
void zdbg_cheats_register(const ZdbgCheatsBackend *backend);

/* ---- The cheats as rows, for a screen of another kind than the panel ----
 *
 * The rows are those of the cheats registered last, in the panel's order and with its party target.
 * Main thread. A value changes at the game's next turn, so it reads as before until then. */

typedef enum ZdbgCheatRowKind {
    ZDBG_CHEAT_ROW_NONE = 0,
    ZDBG_CHEAT_ROW_HEAD,              /* the title of a section */
    ZDBG_CHEAT_ROW_NOTE,              /* a line to read: why there are no values */
    ZDBG_CHEAT_ROW_TOGGLE,            /* steps between off and on */
    ZDBG_CHEAT_ROW_MULTIPLIER,        /* steps by one */
    ZDBG_CHEAT_ROW_TARGET,            /* steps through the whole party and each member */
    ZDBG_CHEAT_ROW_GLOBAL,            /* a value that steps by zdbg_cheat_amount */
    ZDBG_CHEAT_ROW_MEMBER,            /* the same, of the target */
    ZDBG_CHEAT_ROW_STAT,              /* the same, a base stat */
    ZDBG_CHEAT_ROW_TOGGLES_OFF,       /* zdbg_cheat_run turns every toggle off */
    ZDBG_CHEAT_ROW_MULTIPLIERS_RESET, /* sets every multiplier to 1 */
    ZDBG_CHEAT_ROW_HEAL               /* heals the party */
} ZdbgCheatRowKind;

typedef struct ZdbgCheatRow {
    ZdbgCheatRowKind kind;
    int index;
    const char *label_key;
    const char *help_key; /* may be null */
} ZdbgCheatRow;

/* Whether a game has registered cheats. */
bool zdbg_cheats_present(void);
/* Writes up to max rows and returns how many there are. The texts live until the next registration. */
int zdbg_cheats_rows(ZdbgCheatRow *out, int max);
/* Whether the row can be changed or run now. */
bool zdbg_cheat_enabled(const ZdbgCheatRow *row);
/* The value of a toggle (0 or 1), a multiplier or a value. False when there is none to show, as for a
 * member's value while the whole party is the target. */
bool zdbg_cheat_value(const ZdbgCheatRow *row, int64_t *out_value);
/* What one step of a value adds, 0 for the other rows. add_only (may be null): it cannot be lowered. */
int zdbg_cheat_amount(const ZdbgCheatRow *row, bool *add_only);
/* The name of the target. */
void zdbg_cheat_target_name(char *out, size_t size);
/* Whether a step to the left (negative) or right changes something, and that step: direction counts how
 * many at once. */
bool zdbg_cheat_can_step(const ZdbgCheatRow *row, int direction);
void zdbg_cheat_step(const ZdbgCheatRow *row, int direction);
/* A toggle back to off, a multiplier to 1, the target to the whole party. A value has no default. */
bool zdbg_cheat_can_reset(const ZdbgCheatRow *row);
void zdbg_cheat_reset(const ZdbgCheatRow *row);
/* Does what a row of the last three kinds says. */
void zdbg_cheat_run(const ZdbgCheatRow *row);

ZOHAR_EXTERN_C_END

#endif
