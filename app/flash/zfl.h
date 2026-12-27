/* The Flash player module (zohar-flash): an isolated shared library holding Ruffle's core,
 * offscreen wgpu renderer, software H.263 video decoder and audio mixer, loaded dynamically by
 * the Flash session (app/flash/flash_module.h).
 *
 * Threading:
 *   - All functions except zfl_audio_mix are called on the session's main thread.
 *   - zfl_audio_mix may be called concurrently from the audio output thread (za_dev) without
 *     blocking on frame ticks or GPU readback.
 *   - The caller must close the audio output (stopping all zfl_audio_mix calls) before calling
 *     zfl_destroy. */
#ifndef ZOHAR_APP_FLASH_ZFL_H
#define ZOHAR_APP_FLASH_ZFL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZFL_INTERFACE_VERSION 1

enum {
    ZFL_TICK_DIRTY = 1 << 0, /* at least one frame rendered or stage dirtied */
    ZFL_TICK_QUIT = 1 << 1   /* the movie requested exit via fscommand("quit") */
};

enum { ZFL_CURSOR_DEFAULT = 0, ZFL_CURSOR_POINTER = 1, ZFL_CURSOR_TEXT = 2 };

typedef struct ZflPlayer ZflPlayer;

typedef struct ZflConfig {
    /* Root folder the offline navigator is confined to. Relative fetches outside this folder
     * and all network requests are refused. */
    const char *root_dir;
    /* Path to the SWF file to load (absolute inside root_dir, or relative to root_dir). */
    const char *entry_swf;
    /* Folder for Flash SharedObject (.sol) persistence, or null for in-memory storage only. */
    const char *save_dir;
    /* Optional URL query string ("k=v&k2=v2") passed as FlashVars, or null. */
    const char *flashvars;
    /* Optional bundled fallback fonts (TTF/OTF paths): Japanese Gothic for _ゴシック/CJK,
     * condensed sans for Arial Narrow, and Latin sans for general device fonts. Any may be null. */
    const char *cjk_font_path;
    const char *latin_condensed_font_path;
    const char *latin_sans_font_path;
    uint32_t viewport_width;
    uint32_t viewport_height;
    float scale_factor;
    uint32_t sample_rate;    /* output sample rate in Hz (48000) */
    uint32_t max_exec_ms;    /* ActionScript execution limit per tick (0 = 15000 ms) */
    int prefer_software_gpu; /* non-zero to prefer fallback software adapter (for headless tests) */
} ZflConfig;

int zfl_interface_version(void);
ZflPlayer *zfl_create(const ZflConfig *config, char *error_out, size_t error_size);
void zfl_destroy(ZflPlayer *player);

void zfl_stage_size(const ZflPlayer *player, float *out_width, float *out_height);
float zfl_frame_rate(const ZflPlayer *player);
void zfl_set_viewport(ZflPlayer *player, uint32_t width, uint32_t height, float scale_factor);

/* Advances the Flash clock by dt_ms and pumps local async tasks. Returns ZFL_TICK_* flags. */
int zfl_tick(ZflPlayer *player, double dt_ms);

/* Renders the current stage to RGBA8 straight-alpha pixels when dirty or force != 0.
 * dst must hold at least dst_stride * height bytes with dst_stride >= width * 4.
 * Returns 1 when pixels were written, 0 when the frame was unchanged, or -1 on error. */
int zfl_render_rgba(ZflPlayer *player, uint8_t *dst, uint32_t dst_stride, uint32_t width, uint32_t height, int force);

/* Mixes `frames` stereo 16-bit interleaved PCM frames into dst_stereo (2 * frames int16_t).
 * Safe to call from the audio thread concurrently with main-thread calls. */
void zfl_audio_mix(const ZflPlayer *player, int16_t *dst_stereo, uint32_t frames);

/* Pointer coordinates are in viewport pixels (0..viewport_width, 0..viewport_height).
 * button: 1 = left, 2 = middle, 3 = right. */
void zfl_mouse_move(ZflPlayer *player, double x, double y);
void zfl_mouse_button(ZflPlayer *player, int button, int down, double x, double y);
void zfl_mouse_leave(ZflPlayer *player);
void zfl_mouse_wheel(ZflPlayer *player, double dx, double dy);

/* Keyboard and text input. sdl_scancode is an SDL3 scancode value. */
void zfl_key_event(ZflPlayer *player, int sdl_scancode, int down);
void zfl_text_input(ZflPlayer *player, const char *utf8_text);
void zfl_focus(ZflPlayer *player, int focused);

int zfl_cursor(const ZflPlayer *player);
int zfl_mouse_visible(const ZflPlayer *player);
int zfl_missing_cjk_font(const ZflPlayer *player);

#ifdef __cplusplus
}
#endif

#endif
