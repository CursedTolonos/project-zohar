/* The automatic save of Episode II (x2_autosave.h). */
#include "x2_autosave.h"

#include "x2_debug_actions.h"
#include "x2_module.h"
#include "x2_save_picture.h"
#include "x2_saves.h"
#include "x2_text.h"
#include "main/game_data.h"
#include "main/game_map_object.h"
#include "main/get_ladder.h"
#include "main/gr_screen.h"
#include "main/xgl_mc_request.h"
#include "main/xgl_render.h"
#include "main/xgl_studio.h"
#include "engine/zgs_sound_clock.h"

#include "zohar/zlog.h"
#include "zohar/zsv.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* Bits of gameWork.control under which the field loop does not look at the pad for its menus: the frozen field
 * (1), the field without its map objects (0x200), the bits the menu check refuses (0x40008400) and the screens of
 * the save and the menus (0x04000000, 0x20000000). */
#define CONTROL_NO_MENU (1u | 0x200u | 0x40008400u | 0x04000000u | 0x20000000u)

const char *x2_autosave_wait_reason(void) {
    const char *reason = x2_debug_gate_wait_reason();

    if (reason != 0)
        return reason;
    /* The conditions under which the field loop would open its menu or a save point's screen. */
    if ((x2_gameWork.control & CONTROL_NO_MENU) != 0 || x2_uwamonoSquareWaitCount > 0 || x2_uwamonoLadderState.state != 0 ||
        zgs_sound_clock_following() || x2_StudioEntrySkip != 0)
        return "x2.debug.wait.script";
    if (x2_gameWork.fadeTimer != 0 || x2_sRender.fade_update_callback != 0)
        return "x2.debug.wait.loading";
    return 0;
}

int x2_autosave_write(void) {
    static unsigned char image[sizeof(struct x2_SaveData)];
    ZsvStore *store = x2_saves_store();
    ZsvSection sections[1];
    int result;
    int count;

    if (!store)
        return Z_ERROR_NOT_FOUND;
    x2_saveAutosaveBuild(image);
    /* The sharper picture taken with the image's thumbnail (x2_save_picture.h), then forgotten. */
    count = zgs_save_picture_sections(x2_save_picture_game(), image, sizeof(image), sections, 1);
    result = zsv_slot_write_sections(store, ZSV_SLOT_AUTOSAVE, image, sizeof(image), sections, count);
    zgs_save_picture_release(x2_save_picture_game());
    if (result != Z_OK)
        zlog_write(zlog_channel("x2"), ZLOG_ERROR, "autosave: the save cannot be written (%d)", result);
    return result;
}

int x2_autosave_slot_state(uint64_t *write_time) {
    ZsvStore *store = x2_saves_store();
    ZsvSlotInfo info;

    if (write_time)
        *write_time = 0;
    if (!store || zsv_slot_info(store, ZSV_SLOT_AUTOSAVE, &info) != Z_OK)
        return ZSV_SLOT_ABSENT;
    if (write_time)
        *write_time = info.write_time;
    return info.state;
}

int x2_autosave_entry_shown(void) {
    const ZGameRunArgs *session = x2_session();

    if (x2_autosave_slot_state(0) != ZSV_SLOT_ABSENT)
        return 1;
    return session && session->autosave_on && session->autosave_on(session->service_user);
}

int x2_save_anywhere_on(void) {
    const ZGameRunArgs *session = x2_session();

    return session && session->save_anywhere_on && session->save_anywhere_on(session->service_user);
}

const unsigned char *x2_save_anywhere_help(void) {
    return (const unsigned char *)x2_text(X2_TEXT_MAIN_SAVE_ANYWHERE_MENU_HELP);
}

int x2_autosave_read(void *image, unsigned size) {
    ZsvStore *store = x2_saves_store();

    if (!store)
        return Z_ERROR_NOT_FOUND;
    return zsv_slot_read(store, ZSV_SLOT_AUTOSAVE, image, size);
}

int x2_autosave_newer_than(int slot) {
    ZsvStore *store = x2_saves_store();
    ZsvSlotInfo info;
    uint64_t written;

    if (x2_autosave_slot_state(&written) != ZSV_SLOT_VALID)
        return 0;
    /* The list's slot n is the card's save n + 1, the store's slot of that number. */
    if (!store || zsv_slot_info(store, slot + 1, &info) != Z_OK || info.state != ZSV_SLOT_VALID)
        return 1;
    return written >= info.write_time;
}

/* The texts drawn inside the game are the game's own, from its text tables (games/x2/text), not the program's
 * interface strings: they do not follow the interface language. */
void x2_autosave_entry_texts(unsigned char *label, unsigned char *empty, unsigned char *locked, int size) {
    snprintf((char *)label, (size_t)size, "%s", x2_text(X2_TEXT_MAIN_AUTOSAVE_SLOT_LABEL));
    snprintf((char *)empty, (size_t)size, "%s", x2_text(X2_TEXT_MAIN_AUTOSAVE_SLOT_EMPTY));
    snprintf((char *)locked, (size_t)size, "%s", x2_text(X2_TEXT_MAIN_AUTOSAVE_SLOT_LOCKED));
}

void x2_autosave_age_text(unsigned char *out, int size) {
    char *text = (char *)out;
    uint64_t written;
    uint64_t now = (uint64_t)time(0);
    uint64_t age;

    out[0] = 0;
    if (size < 2 || x2_autosave_slot_state(&written) != ZSV_SLOT_VALID)
        return;
    age = now > written ? now - written : 0;
    if (age < 60)
        snprintf(text, (size_t)size, "%s", x2_text(X2_TEXT_MAIN_AUTOSAVE_AGE_NOW));
    else if (age < 3600)
        snprintf(text, (size_t)size, x2_text(X2_TEXT_MAIN_AUTOSAVE_AGE_MINUTES), (int)(age / 60));
    else if (age < 86400)
        snprintf(text, (size_t)size, x2_text(X2_TEXT_MAIN_AUTOSAVE_AGE_HOURS), (int)(age / 3600));
    else
        snprintf(text, (size_t)size, x2_text(X2_TEXT_MAIN_AUTOSAVE_AGE_DAYS), (int)(age / 86400));
}
