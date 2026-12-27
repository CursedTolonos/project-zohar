/* Dynamic loader for the Flash player module (zohar-flash.so / .dylib / .dll). */
#ifndef ZOHAR_APP_FLASH_MODULE_H
#define ZOHAR_APP_FLASH_MODULE_H

#include "zfl.h"

#define FLASH_MODULE_FUNCTIONS(F)                                                                                      \
    F(zfl_interface_version)                                                                                           \
    F(zfl_create)                                                                                                      \
    F(zfl_destroy)                                                                                                     \
    F(zfl_stage_size)                                                                                                  \
    F(zfl_frame_rate)                                                                                                  \
    F(zfl_set_viewport)                                                                                                \
    F(zfl_tick)                                                                                                        \
    F(zfl_render_rgba)                                                                                                 \
    F(zfl_audio_mix)                                                                                                   \
    F(zfl_mouse_move)                                                                                                  \
    F(zfl_mouse_button)                                                                                                \
    F(zfl_mouse_leave)                                                                                                 \
    F(zfl_mouse_wheel)                                                                                                 \
    F(zfl_key_event)                                                                                                   \
    F(zfl_text_input)                                                                                                  \
    F(zfl_focus)                                                                                                       \
    F(zfl_cursor)                                                                                                      \
    F(zfl_mouse_visible)                                                                                               \
    F(zfl_missing_cjk_font)

struct FlashModule {
#define FLASH_MODULE_FIELD(name) decltype(&::name) name = nullptr;
    FLASH_MODULE_FUNCTIONS(FLASH_MODULE_FIELD)
#undef FLASH_MODULE_FIELD
};

/* Loads zohar-flash from beside the executable (or from ZOHAR_FLASH_MODULE in the environment,
 * for tests and development). Cached for the process; returns null when unavailable. */
const FlashModule *flash_module(int log);

/* True when the shared library file exists beside the executable (or at ZOHAR_FLASH_MODULE). */
bool flash_module_available();

#endif
