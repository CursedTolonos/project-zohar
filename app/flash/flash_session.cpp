#include "flash_session.h"

#include "app.h"
#include "audio_options.h"
#include "display.h"
#include "flash_library.h"
#include "flash_module.h"
#include "problem_report.h"
#include "ui_glow.h"
#include "ui_plate.h"
#include "ui_strings.h"

#include "zohar/za.h"
#include "zohar/za_dev.h"
#include "zohar/zcfg.h"
#include "zohar/zi.h"
#include "zohar/zlog.h"
#include "zohar/zp.h"
#include "zohar/zr_gpu.h"
#include "zohar/zstr.h"
#include "zohar/zui.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace {

const uint32_t kMaxFlashWidth = 1440;
const uint32_t kMaxFlashHeight = 1080;
const float kVirtualCursorSpeedPxPerSec = 680.0f;
const int kStickDeadzone = 6500;
const int kMenuStickThreshold = 16000;
const uint64_t kMenuStickInitialDelayNs = 350000000ull;
const uint64_t kMenuStickRepeatNs = 130000000ull;
const uint64_t kToastDurationNs = 2600000000ull;

std::filesystem::path utf8_path(const std::string &s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(s.data()), s.size()));
}

int source_code(const char *text) {
    ZiBinding b = {};
    return zi_source_parse(text, &b) == Z_OK ? b.code : -1;
}

struct FlashCodes {
    int key_up, key_down, key_left, key_right, key_enter, key_kp_enter, key_escape, key_f11;
    int pad_up, pad_down, pad_left, pad_right, pad_south, pad_east, pad_start, pad_guide, pad_lb, pad_rb;
    int axis_lx, axis_ly;
};

FlashCodes read_codes() {
    FlashCodes c = {};
    c.key_up = source_code("key:Up");
    c.key_down = source_code("key:Down");
    c.key_left = source_code("key:Left");
    c.key_right = source_code("key:Right");
    c.key_enter = source_code("key:Return");
    c.key_kp_enter = source_code("key:KeypadEnter");
    c.key_escape = source_code("key:Escape");
    c.key_f11 = source_code("key:F11");
    c.pad_up = source_code("pad:dpup");
    c.pad_down = source_code("pad:dpdown");
    c.pad_left = source_code("pad:dpleft");
    c.pad_right = source_code("pad:dpright");
    c.pad_south = source_code("pad:south");
    c.pad_east = source_code("pad:east");
    c.pad_start = source_code("pad:start");
    c.pad_guide = source_code("pad:guide");
    c.pad_lb = source_code("pad:leftshoulder");
    c.pad_rb = source_code("pad:rightshoulder");
    c.axis_lx = source_code("axis:leftx+");
    c.axis_ly = source_code("axis:lefty+");
    return c;
}

int parse_backend(const std::string &name) {
    if (name == "vulkan")
        return ZR_GPU_BACKEND_VULKAN;
    if (name == "metal")
        return ZR_GPU_BACKEND_METAL;
    if (name == "dx12")
        return ZR_GPU_BACKEND_DX12;
    return ZR_GPU_BACKEND_DEFAULT;
}

std::string executable_path(const char *rel) {
    char base[1024] = {};
    zp_path(ZP_PATH_EXECUTABLE, base, sizeof(base));
    return std::string(base) + rel;
}

std::string existing_font(const char *rel) {
    const std::string p = executable_path(rel);
    std::error_code ec;
    if (std::filesystem::is_regular_file(utf8_path(p), ec))
        return p;
    return {};
}

void show_fatal_error(const AppArgs &args, const char *msg) {
    if (!args.hidden && msg && msg[0])
        zp_message_box(ui_text("launcher.amy.title"), msg, true);
}

struct AudioPullContext {
    const FlashModule *mod = nullptr;
    const ZflPlayer *player = nullptr;
};

int flash_audio_pull(void *user, int16_t *stereo_out, int frames) {
    auto *ctx = static_cast<AudioPullContext *>(user);
    if (!ctx || !ctx->mod || !ctx->player || frames <= 0) {
        if (stereo_out && frames > 0)
            std::memset(stereo_out, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
        return frames > 0 ? frames : 0;
    }
    ctx->mod->zfl_audio_mix(ctx->player, stereo_out, static_cast<uint32_t>(frames));
    return frames;
}

struct DestRect {
    int x = 0, y = 0, w = 0, h = 0;
};

DestRect compute_dest_rect(int win_w, int win_h, float stage_w, float stage_h) {
    DestRect r = {};
    if (win_w <= 0 || win_h <= 0)
        return r;
    const float aspect = (stage_w > 0.0f && stage_h > 0.0f) ? (stage_w / stage_h) : (4.0f / 3.0f);
    const float win_aspect = static_cast<float>(win_w) / static_cast<float>(win_h);
    if (win_aspect >= aspect) {
        r.h = win_h;
        r.w = std::max(1, static_cast<int>(std::lround(static_cast<float>(win_h) * aspect)));
        r.x = (win_w - r.w) / 2;
        r.y = 0;
    } else {
        r.w = win_w;
        r.h = std::max(1, static_cast<int>(std::lround(static_cast<float>(win_w) / aspect)));
        r.x = 0;
        r.y = (win_h - r.h) / 2;
    }
    return r;
}

void compute_offscreen_size(const DestRect &dest, float stage_w, float stage_h, uint32_t &out_w, uint32_t &out_h) {
    uint32_t w = static_cast<uint32_t>(std::max(1, dest.w));
    uint32_t h = static_cast<uint32_t>(std::max(1, dest.h));
    if (w > kMaxFlashWidth || h > kMaxFlashHeight) {
        const float aspect = (stage_w > 0.0f && stage_h > 0.0f) ? (stage_w / stage_h) : (4.0f / 3.0f);
        if (static_cast<float>(kMaxFlashWidth) / static_cast<float>(kMaxFlashHeight) >= aspect) {
            h = kMaxFlashHeight;
            w = std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(h) * aspect)));
        } else {
            w = kMaxFlashWidth;
            h = std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(w) / aspect)));
        }
    }
    out_w = w;
    out_h = h;
}

float compute_offscreen_scale(float content_scale, const DestRect &dest, uint32_t tex_w) {
    const float base = content_scale > 0.0f ? content_scale : 1.0f;
    if (dest.w <= 0)
        return base;
    const float eff = base * (static_cast<float>(tex_w) / static_cast<float>(dest.w));
    return std::max(0.25f, eff);
}

struct FlashMenuClick;

struct FlashSession {
    int log = 0;
    const FlashModule *mod = nullptr;
    FlashLibrary library;
    std::string save_dir;
    bool persist_state = false;
    size_t current_index = 0;

    ZpWindow *window = nullptr;
    ZrGpuDevice *gpu = nullptr;
    ZrGpuTexture *stage_tex = nullptr;
    uint32_t tex_w = 0, tex_h = 0;
    float tex_scale = 1.0f;
    std::vector<uint8_t> rgba_buf;

    ZflPlayer *player = nullptr;
    float stage_w = 400.0f, stage_h = 300.0f;
    float stage_fps = 30.0f;

    ZaBank *audio_bank = nullptr;
    ZaDevice *audio_dev = nullptr;
    AudioRuntime *audio_rt = nullptr;
    AudioPullContext audio_ctx;

    Zui *ui = nullptr;
    Rml::ElementDocument *doc = nullptr;
    FlashMenuClick *click_listener = nullptr;

    FlashCodes codes = {};
    int win_w = 0, win_h = 0;
    float content_scale = 1.0f;
    DestRect dest = {};

    bool menu_open = false;
    bool paused = false;
    bool muted = false;
    bool unfocused = false;
    bool prefer_software_gpu = false;
    bool quit = false;
    int exit_code = Z_EXIT_QUIT;

    /* Cursor state tracking. */
    bool cursor_visible = true;
    int last_cursor = -1;

    /* Menu navigation: col 0 = actions (0..6), col 1 = chapters (0..entries-1). */
    int menu_col = 0;
    int menu_action = 0;
    int menu_chapter = 0;
    int menu_stick_x = 0, menu_stick_y = 0;
    int menu_stick_dir_x = 0, menu_stick_dir_y = 0;
    uint64_t menu_stick_next_ns = 0;
    bool using_gamepad = false;

    /* Virtual cursor driven by the left gamepad stick. */
    bool vcursor_active = false;
    float vcursor_x = 0.0f, vcursor_y = 0.0f;
    int stick_x = 0, stick_y = 0;
    bool vcursor_down = false;
    int vcursor_button = 0;

    /* Temporary chapter toast. */
    std::string toast_text;
    uint64_t toast_until_ns = 0;

    /* Bundled fallback font paths. */
    std::string cjk_font;
    std::string condensed_font;
    std::string sans_font;

    /* Pending menu action triggered by RmlUi click. */
    std::string pending_btn;
    int pending_chapter = -1;
};

struct FlashMenuClick final : public Rml::EventListener {
    FlashSession *s = nullptr;
    void ProcessEvent(Rml::Event &event) override {
        if (!s || !s->menu_open)
            return;
        Rml::Element *el = event.GetCurrentElement();
        if (!el)
            return;
        const std::string id = el->GetId();
        if (event.GetId() == Rml::EventId::Mouseover) {
            static const char *const kBtnIds[7] = {"btn-resume",     "btn-pause",    "btn-mute",   "btn-restart",
                                                   "btn-fullscreen", "btn-launcher", "btn-desktop"};
            for (int i = 0; i < 7; i++) {
                if (id == kBtnIds[i]) {
                    s->menu_col = 0;
                    s->menu_action = i;
                    return;
                }
            }
            if (id.rfind("ch-", 0) == 0) {
                s->menu_col = 1;
                s->menu_chapter = std::atoi(id.c_str() + 3);
            }
            return;
        }
        if (id == "btn-prompt-resume") {
            s->pending_btn = "btn-resume";
        } else if (id.rfind("btn-", 0) == 0) {
            s->pending_btn = id;
        } else if (id.rfind("ch-", 0) == 0) {
            s->pending_chapter = std::atoi(id.c_str() + 3);
        }
    }
};

std::string format_size_short(uint64_t bytes) {
    char buf[32] = {};
    if (bytes >= 1024ull * 1024ull)
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    else if (bytes >= 1024ull)
        std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / 1024.0);
    else
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    return buf;
}

void apply_menu_scale(Rml::ElementDocument *doc, int width, int height) {
    if (!doc || width <= 0 || height <= 0)
        return;
    const float unit = std::min(static_cast<float>(width) / 100.0f, static_cast<float>(height) * 1.778f / 100.0f);
    doc->SetProperty("font-size", Rml::CreateString("%.3fpx", static_cast<double>(unit)));
    const struct {
        const char *name;
        float rem;
    } kEffects[] = {{"--fx-0-15", 0.15f},  {"--fx-0-2", 0.2f},   {"--fx-0-3", 0.3f},
                    {"--fx-0-6", 0.6f},    {"--fx-0-9", 0.9f},   {"--fx-1-3", 1.3f},
                    {"--ls-title", 0.14f}, {"--ls-head", 0.14f}, {"--ls-row", 0.03f}};
    for (const auto &e : kEffects) {
        const int least = e.rem < 0.05f ? 0 : 1;
        doc->SetProperty(e.name,
                         Rml::CreateString("%dpx", std::max(least, static_cast<int>(std::lround(e.rem * unit)))));
    }
}

void set_text(Rml::ElementDocument *doc, const char *id, const std::string &text) {
    if (!doc)
        return;
    if (Rml::Element *el = doc->GetElementById(id))
        el->SetInnerRML(Rml::StringUtilities::EncodeRml(text));
}

void show_toast(FlashSession *s, const std::string &text) {
    s->toast_text = text;
    s->toast_until_ns = zp_time_ns() + kToastDurationNs;
    if (s->doc)
        set_text(s->doc, "toast", text);
}

void update_audio_pause(FlashSession *s) {
    if (!s->audio_dev)
        return;
    za_dev_pause(s->audio_dev, s->paused || s->menu_open);
    za_dev_set_volume(s->audio_dev, s->muted ? 0.0f : 1.0f);
}

bool window_to_viewport(const FlashSession *s, float wx, float wy, double &vx, double &vy) {
    if (s->dest.w <= 0 || s->dest.h <= 0 || s->tex_w == 0 || s->tex_h == 0)
        return false;
    const double rel_x = (static_cast<double>(wx) - static_cast<double>(s->dest.x)) / static_cast<double>(s->dest.w);
    const double rel_y = (static_cast<double>(wy) - static_cast<double>(s->dest.y)) / static_cast<double>(s->dest.h);
    const double clamped_x = std::clamp(rel_x, 0.0, 1.0);
    const double clamped_y = std::clamp(rel_y, 0.0, 1.0);
    vx = clamped_x * static_cast<double>(s->tex_w);
    vy = clamped_y * static_cast<double>(s->tex_h);
    return rel_x >= 0.0 && rel_x <= 1.0 && rel_y >= 0.0 && rel_y <= 1.0;
}

void release_virtual_input(FlashSession *s) {
    s->stick_x = 0;
    s->stick_y = 0;
    s->menu_stick_x = 0;
    s->menu_stick_y = 0;
    s->menu_stick_dir_x = 0;
    s->menu_stick_dir_y = 0;
    s->menu_stick_next_ns = 0;
    if (s->vcursor_down && s->player && s->vcursor_button != 0) {
        double vx = 0.0, vy = 0.0;
        window_to_viewport(s, s->vcursor_x, s->vcursor_y, vx, vy);
        s->mod->zfl_mouse_button(s->player, s->vcursor_button, 0, vx, vy);
    }
    s->vcursor_down = false;
    s->vcursor_button = 0;
}

void rebuild_menu_ui(FlashSession *s) {
    if (!s->doc)
        return;
    const size_t total = s->library.entries.size();
    const bool fullscreen = s->window && zp_window_get_mode(s->window) != ZP_WINDOWED;

    set_text(s->doc, "menu-title", ui_text("launcher.amy.title"));
    if (s->current_index < total) {
        const FlashEntry &cur = s->library.entries[s->current_index];
        set_text(s->doc, "menu-current", cur.label);
        set_text(s->doc, "badge-chapter", std::to_string(s->current_index + 1) + " / " + std::to_string(total));
        set_text(s->doc, "bar-info", cur.rel_path + "  (" + format_size_short(cur.bytes) + ")");
    } else {
        set_text(s->doc, "menu-current", "");
        set_text(s->doc, "badge-chapter", "0 / 0");
        set_text(s->doc, "bar-info", "");
    }

    set_text(s->doc, "badge-playback", ui_text(s->paused ? "flash.menu.state_paused" : "flash.menu.state_playing"));
    if (Rml::Element *el = s->doc->GetElementById("badge-playback"))
        el->SetClass("is-paused", s->paused);
    set_text(s->doc, "badge-audio", ui_text(s->muted ? "flash.menu.state_muted" : "flash.menu.state_on"));
    if (Rml::Element *el = s->doc->GetElementById("badge-audio"))
        el->SetClass("is-muted", s->muted);
    {
        char tech[64] = {};
        std::snprintf(tech, sizeof(tech), "%.0fx%.0f  |  %.0f fps", static_cast<double>(s->stage_w),
                      static_cast<double>(s->stage_h), static_cast<double>(s->stage_fps));
        set_text(s->doc, "badge-tech", tech);
    }

    set_text(s->doc, "lbl-actions", ui_text("flash.menu.actions"));
    set_text(s->doc, "lbl-resume", ui_text("flash.menu.resume"));
    set_text(s->doc, "val-resume", s->using_gamepad ? "Start" : "Esc");

    set_text(s->doc, "lbl-pause", ui_text("flash.menu.playback"));
    set_text(s->doc, "val-pause", ui_text(s->paused ? "flash.menu.state_paused" : "flash.menu.state_playing"));
    if (Rml::Element *el = s->doc->GetElementById("val-pause")) {
        el->SetClass("is-on", !s->paused);
        el->SetClass("is-warn", s->paused);
    }

    set_text(s->doc, "lbl-mute", ui_text("flash.menu.audio"));
    set_text(s->doc, "val-mute", ui_text(s->muted ? "flash.menu.state_muted" : "flash.menu.state_on"));
    if (Rml::Element *el = s->doc->GetElementById("val-mute")) {
        el->SetClass("is-on", !s->muted);
        el->SetClass("is-off", s->muted);
    }

    set_text(s->doc, "lbl-restart", ui_text("flash.menu.restart"));
    set_text(s->doc, "val-restart", "");

    set_text(s->doc, "lbl-fullscreen", ui_text("flash.menu.display"));
    set_text(s->doc, "val-fullscreen", ui_text(fullscreen ? "flash.menu.mode_fullscreen" : "flash.menu.mode_windowed"));
    if (Rml::Element *el = s->doc->GetElementById("val-fullscreen"))
        el->SetClass("is-on", fullscreen);

    set_text(s->doc, "lbl-launcher", ui_text("flash.menu.to_launcher"));
    set_text(s->doc, "val-launcher", "");
    set_text(s->doc, "lbl-desktop", ui_text("flash.menu.to_desktop"));
    set_text(s->doc, "val-desktop", "");

    set_text(s->doc, "lbl-chapters", ui_format("flash.menu.chapters_count", {std::to_string(total)}));
    set_text(s->doc, "lbl-controls", ui_text("flash.menu.controls"));
    set_text(s->doc, "ctrl-k1", ui_text("flash.menu.ctrl_interact_key"));
    set_text(s->doc, "ctrl-d1", ui_text("flash.menu.ctrl_interact_desc"));
    set_text(s->doc, "ctrl-k2", ui_text("flash.menu.ctrl_cursor_key"));
    set_text(s->doc, "ctrl-d2", ui_text("flash.menu.ctrl_cursor_desc"));
    set_text(s->doc, "ctrl-k3", ui_text("flash.menu.ctrl_chapters_key"));
    set_text(s->doc, "ctrl-d3", ui_text("flash.menu.ctrl_chapters_desc"));
    set_text(s->doc, "ctrl-k4", ui_text("flash.menu.ctrl_fullscreen_key"));
    set_text(s->doc, "ctrl-d4", ui_text("flash.menu.ctrl_fullscreen_desc"));

    set_text(s->doc, "prompt-nav", ui_text("flash.menu.prompt_nav"));
    set_text(s->doc, "prompt-switch", ui_text("flash.menu.prompt_switch"));
    set_text(s->doc, "key-select", s->using_gamepad ? "A" : "Enter");
    set_text(s->doc, "prompt-select", ui_text("flash.menu.prompt_select"));
    set_text(s->doc, "key-resume", s->using_gamepad ? "B" : "Esc");
    set_text(s->doc, "prompt-resume", ui_text("flash.menu.prompt_resume"));

    if (Rml::Element *warn = s->doc->GetElementById("cjk-warn")) {
        const bool missing = s->player && s->mod->zfl_missing_cjk_font(s->player) != 0;
        warn->SetClass("is-shown", missing);
        if (missing)
            warn->SetInnerRML(Rml::StringUtilities::EncodeRml(ui_text("flash.warn.missing_cjk")));
    }

    if (Rml::Element *overlay = s->doc->GetElementById("menu-overlay"))
        overlay->SetClass("is-open", s->menu_open);

    static const char *const kBtnIds[7] = {"btn-resume",     "btn-pause",    "btn-mute",   "btn-restart",
                                           "btn-fullscreen", "btn-launcher", "btn-desktop"};
    for (int i = 0; i < 7; i++) {
        if (Rml::Element *btn = s->doc->GetElementById(kBtnIds[i]))
            btn->SetClass("is-focused", s->menu_open && s->menu_col == 0 && s->menu_action == i);
    }

    if (Rml::Element *list = s->doc->GetElementById("chapters")) {
        for (size_t i = 0; i < total; i++) {
            const std::string cid = "ch-" + std::to_string(i);
            if (Rml::Element *item = list->GetElementById(cid)) {
                const bool focused = s->menu_open && s->menu_col == 1 && static_cast<int>(i) == s->menu_chapter;
                item->SetClass("is-active", i == s->current_index);
                item->SetClass("is-focused", focused);
                if (focused)
                    item->ScrollIntoView(false);
            }
        }
    }
}

void set_menu_open(FlashSession *s, bool open) {
    if (s->menu_open == open)
        return;
    s->menu_open = open;
    release_virtual_input(s);
    if (open) {
        s->last_cursor = -1;
        zp_set_cursor(ZP_CURSOR_DEFAULT);
        if (!s->cursor_visible) {
            s->cursor_visible = true;
            zp_set_cursor_visible(true);
        }
        if (s->player) {
            s->mod->zfl_mouse_leave(s->player);
            s->mod->zfl_focus(s->player, 0);
        }
    } else if (s->player && !s->unfocused) {
        s->mod->zfl_focus(s->player, 1);
    }
    if (s->window)
        zp_window_text_input(s->window, !open);
    update_audio_pause(s);
    rebuild_menu_ui(s);
}

void populate_chapter_list(FlashSession *s) {
    if (!s->doc)
        return;
    Rml::Element *list = s->doc->GetElementById("chapters");
    if (!list)
        return;
    list->SetInnerRML("");
    const std::string badge_rml = Rml::StringUtilities::EncodeRml(ui_text("flash.menu.current_badge"));
    for (size_t i = 0; i < s->library.entries.size(); i++) {
        const FlashEntry &entry = s->library.entries[i];
        char num[16] = {};
        std::snprintf(num, sizeof(num), "%02zu", i + 1);
        Rml::ElementPtr el = s->doc->CreateElement("div");
        el->SetId("ch-" + std::to_string(i));
        el->SetClass("row", true);
        el->SetClass("chapter-row", true);
        el->SetInnerRML("<div class=\"rim\"/><div class=\"plate\"/><span class=\"ch-num\">" + std::string(num) +
                        "</span><span class=\"ch-name\">" + Rml::StringUtilities::EncodeRml(entry.label) +
                        "</span><span class=\"ch-meta\">" + format_size_short(entry.bytes) +
                        "</span><span class=\"ch-badge\">" + badge_rml + "</span>");
        el->AddEventListener(Rml::EventId::Click, s->click_listener);
        el->AddEventListener(Rml::EventId::Mouseover, s->click_listener);
        list->AppendChild(std::move(el));
    }
}

void detach_and_destroy_player(FlashSession *s) {
    if (s->audio_bank)
        za_pcm_stream_set_pull(s->audio_bank, 0, nullptr, nullptr);
    s->audio_ctx.player = nullptr;
    if (s->player) {
        s->mod->zfl_destroy(s->player);
        s->player = nullptr;
    }
}

bool load_chapter(FlashSession *s, size_t index) {
    if (index >= s->library.entries.size())
        return false;
    detach_and_destroy_player(s);

    const FlashEntry &entry = s->library.entries[index];
    uint32_t vw = 800, vh = 600;
    DestRect d = {};
    if (s->win_w > 0 && s->win_h > 0) {
        d = compute_dest_rect(s->win_w, s->win_h, s->stage_w, s->stage_h);
        compute_offscreen_size(d, s->stage_w, s->stage_h, vw, vh);
    }
    const float eff_scale = compute_offscreen_scale(s->content_scale, d, vw);

    ZflConfig cfg = {};
    cfg.root_dir = s->library.root_dir.c_str();
    cfg.entry_swf = entry.rel_path.c_str();
    cfg.save_dir = s->save_dir.empty() ? nullptr : s->save_dir.c_str();
    cfg.cjk_font_path = s->cjk_font.empty() ? nullptr : s->cjk_font.c_str();
    cfg.latin_condensed_font_path = s->condensed_font.empty() ? nullptr : s->condensed_font.c_str();
    cfg.latin_sans_font_path = s->sans_font.empty() ? nullptr : s->sans_font.c_str();
    cfg.viewport_width = vw;
    cfg.viewport_height = vh;
    cfg.scale_factor = eff_scale;
    cfg.sample_rate = ZA_OUTPUT_RATE;
    cfg.max_exec_ms = 15000;
    cfg.prefer_software_gpu = s->prefer_software_gpu ? 1 : 0;

    char err[512] = {};
    s->player = s->mod->zfl_create(&cfg, err, sizeof(err));
    if (!s->player) {
        zlog_write(s->log, ZLOG_ERROR, "cannot load SWF '%s': %s", entry.rel_path.c_str(), err);
        return false;
    }

    s->current_index = index;
    s->menu_chapter = static_cast<int>(index);
    s->mod->zfl_stage_size(s->player, &s->stage_w, &s->stage_h);
    s->stage_fps = s->mod->zfl_frame_rate(s->player);
    if (s->stage_fps < 1.0f || s->stage_fps > 120.0f)
        s->stage_fps = 30.0f;

    s->audio_ctx.mod = s->mod;
    s->audio_ctx.player = s->player;
    if (s->audio_bank)
        za_pcm_stream_set_pull(s->audio_bank, 0, flash_audio_pull, &s->audio_ctx);

    if (s->persist_state && !s->save_dir.empty())
        flash_save_last_entry(s->save_dir, entry.rel_path);
    s->paused = false;
    s->last_cursor = -1;
    update_audio_pause(s);

    const std::string title = std::string(ui_text("launcher.amy.title")) + " — " + entry.label;
    if (s->window)
        zp_window_set_title(s->window, title.c_str());
    show_toast(s, std::to_string(index + 1) + "/" + std::to_string(s->library.entries.size()) + "  " + entry.label);
    rebuild_menu_ui(s);
    zlog_write(s->log, ZLOG_INFO, "loaded Flash entry '%s' (%.0fx%.0f @ %.2f fps)", entry.rel_path.c_str(), s->stage_w,
               s->stage_h, s->stage_fps);
    return true;
}

void open_chapter_or_recover(FlashSession *s, size_t index) {
    if (load_chapter(s, index)) {
        set_menu_open(s, false);
    } else {
        show_toast(s, ui_text("flash.error.load_chapter"));
        set_menu_open(s, true);
        rebuild_menu_ui(s);
    }
}

bool ensure_stage_texture(FlashSession *s, uint32_t w, uint32_t h, float eff_scale) {
    const bool size_changed = !s->stage_tex || s->tex_w != w || s->tex_h != h;
    const bool scale_changed = std::fabs(s->tex_scale - eff_scale) > 0.001f;
    if (!size_changed && !scale_changed)
        return false;
    if (size_changed) {
        if (s->stage_tex) {
            zr_gpu_texture_destroy(s->gpu, s->stage_tex);
            s->stage_tex = nullptr;
        }
        s->stage_tex = zr_gpu_texture_create(s->gpu, static_cast<int>(w), static_cast<int>(h), ZR_GPU_FORMAT_RGBA8,
                                             ZR_GPU_USAGE_SAMPLED | ZR_GPU_USAGE_COPY_DEST);
        s->tex_w = w;
        s->tex_h = h;
        s->rgba_buf.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    }
    s->tex_scale = eff_scale;
    if (s->player)
        s->mod->zfl_set_viewport(s->player, w, h, eff_scale);
    return size_changed;
}

void toggle_fullscreen(FlashSession *s) {
    if (!s->window)
        return;
    const int cur = zp_window_get_mode(s->window);
    const int next = cur == ZP_WINDOWED ? ZP_BORDERLESS : ZP_WINDOWED;
    zp_window_set_mode(s->window, next, -1, 0, 0, 0);
    if (s->menu_open)
        rebuild_menu_ui(s);
}

void execute_menu_action(FlashSession *s, int action) {
    switch (action) {
    case 0: /* Resume */ set_menu_open(s, false); break;
    case 1: /* Pause / Unpause */
        s->paused = !s->paused;
        update_audio_pause(s);
        rebuild_menu_ui(s);
        break;
    case 2: /* Mute / Unmute */
        s->muted = !s->muted;
        update_audio_pause(s);
        rebuild_menu_ui(s);
        break;
    case 3: /* Restart */ open_chapter_or_recover(s, s->current_index); break;
    case 4: /* Fullscreen */ toggle_fullscreen(s); break;
    case 5: /* Return to launcher */
        s->exit_code = Z_EXIT_TO_LAUNCHER;
        s->quit = true;
        break;
    case 6: /* Quit to desktop */
        s->exit_code = zp_parent_running() ? Z_EXIT_TO_DESKTOP : Z_EXIT_QUIT;
        s->quit = true;
        break;
    default: break;
    }
}

void switch_relative_chapter(FlashSession *s, int delta) {
    if (s->library.entries.size() <= 1)
        return;
    const int64_t n = static_cast<int64_t>(s->library.entries.size());
    const int64_t cur = static_cast<int64_t>(s->current_index);
    const int64_t next = ((cur + static_cast<int64_t>(delta)) % n + n) % n;
    open_chapter_or_recover(s, static_cast<size_t>(next));
}

void handle_menu_nav(FlashSession *s, int dx, int dy, bool confirm, bool back) {
    if (back) {
        set_menu_open(s, false);
        return;
    }
    if (dx < 0)
        s->menu_col = 0;
    else if (dx > 0 && !s->library.entries.empty())
        s->menu_col = 1;
    if (dy != 0) {
        if (s->menu_col == 0) {
            s->menu_action = (s->menu_action + 7 + dy) % 7;
        } else if (!s->library.entries.empty()) {
            const int n = static_cast<int>(s->library.entries.size());
            s->menu_chapter = (s->menu_chapter + n + dy) % n;
        }
    }
    if (confirm) {
        if (s->menu_col == 0) {
            execute_menu_action(s, s->menu_action);
        } else if (s->menu_chapter >= 0 && static_cast<size_t>(s->menu_chapter) < s->library.entries.size()) {
            open_chapter_or_recover(s, static_cast<size_t>(s->menu_chapter));
        }
    }
    rebuild_menu_ui(s);
}

bool sync_overlay_elements(FlashSession *s, uint64_t now_ns) {
    if (!s->doc)
        return false;
    const bool toast_shown = !s->menu_open && !s->toast_text.empty() && now_ns < s->toast_until_ns;
    if (Rml::Element *toast = s->doc->GetElementById("toast"))
        toast->SetClass("is-shown", toast_shown);

    const bool vcursor_shown = s->vcursor_active && !s->menu_open;
    if (Rml::Element *vc = s->doc->GetElementById("vcursor")) {
        vc->SetClass("is-shown", vcursor_shown);
        if (vcursor_shown) {
            const int cur = s->player ? s->mod->zfl_cursor(s->player) : ZFL_CURSOR_DEFAULT;
            vc->SetClass("is-pointer", cur == ZFL_CURSOR_POINTER);
            vc->SetProperty("left", std::to_string(static_cast<int>(std::lround(s->vcursor_x))) + "px");
            vc->SetProperty("top", std::to_string(static_cast<int>(std::lround(s->vcursor_y))) + "px");
        }
    }
    return s->menu_open || toast_shown || vcursor_shown;
}

bool save_capture_png(const std::string &path, int w, int h, const uint8_t *rgba) {
    if (path.empty() || w <= 0 || h <= 0 || !rgba)
        return false;
    return stbi_write_png(path.c_str(), w, h, 4, rgba, w * 4) != 0;
}

void window_held(void * /*user*/, bool held) {
    za_dev_pause_outputs(held);
}

} // namespace

int app_run_flash_session(const AppArgs &args) {
    if (zp_init("zohar") != Z_OK)
        return Z_EXIT_ERROR;

    int log = zlog_channel("flash");
    log_file_start("flash", log);

    if (args.from_launcher)
        zp_parent_watch();

    ui_strings_register();

    /* Read settings read-only (never call zcfg_save here so game-specific options stay untouched). */
    ZcfgRegistry *cfg = zcfg_registry_create();
    DisplayOptions display_opts;
    AudioOptions audio_opts;
    UiOptions ui_opts;
    display_register_options(cfg, &display_opts);
    audio_register_options(cfg, &audio_opts);
    ui_register_options(cfg, &ui_opts);
    char cfg_dir[1024] = {};
    zp_path(ZP_PATH_CONFIG, cfg_dir, sizeof(cfg_dir));
    zcfg_load(cfg, (std::string(cfg_dir) + "settings.toml").c_str());
    DisplayOverrides overrides;
    display_apply_overrides(cfg, args.settings, &overrides, log);
    ui_apply_language(zcfg_get_string(ui_opts.language), log);

    FlashSession s;
    s.log = log;
    s.codes = read_codes();
    s.prefer_software_gpu = args.hidden;

    s.mod = flash_module(log);
    if (!s.mod) {
        zlog_write(log, ZLOG_ERROR, "Flash player module (zohar-flash) is not available");
        show_fatal_error(args, ui_text("launcher.amy.no_module"));
        zcfg_registry_destroy(cfg);
        zp_shutdown();
        return Z_EXIT_ERROR;
    }

    /* Resolve target root folder and optional specific SWF file. */
    std::string target = args.flash_path.empty() ? flash_default_data_dir() : args.flash_path;
    std::string forced_rel = args.flash_file;
    bool explicit_single_file = false;
    std::error_code ec;
    const std::filesystem::path target_p = utf8_path(target);
    if (std::filesystem::is_regular_file(target_p, ec)) {
        explicit_single_file = true;
        if (!flash_is_valid_swf_file(target)) {
            zlog_write(log, ZLOG_ERROR, "'%s' is not a valid .swf file", target.c_str());
            show_fatal_error(args, ui_text("flash.error.no_files"));
            zcfg_registry_destroy(cfg);
            zp_shutdown();
            return Z_EXIT_ERROR;
        }
        const std::u8string parent_u8 = target_p.parent_path().u8string();
        const std::u8string name_u8 = target_p.filename().u8string();
        target.assign(reinterpret_cast<const char *>(parent_u8.data()), parent_u8.size());
        if (target.empty())
            target = ".";
        forced_rel.assign(reinterpret_cast<const char *>(name_u8.data()), name_u8.size());
    }
    for (char &c : forced_rel)
        if (c == '\\')
            c = '/';

    /* Persist state.toml and .sol saves under saves/amy only for the default library. */
    bool is_default_library = args.flash_path.empty();
    if (!is_default_library) {
        std::error_code def_ec;
        const std::filesystem::path def_p = utf8_path(flash_default_data_dir());
        const std::filesystem::path tgt_p = utf8_path(target);
        if (std::filesystem::equivalent(tgt_p, def_p, def_ec) && !def_ec) {
            is_default_library = true;
        } else {
            def_ec.clear();
            const std::filesystem::path default_canon = std::filesystem::weakly_canonical(def_p, def_ec);
            const std::filesystem::path target_canon = std::filesystem::weakly_canonical(tgt_p, def_ec);
            if (!def_ec && !default_canon.empty() && target_canon == default_canon)
                is_default_library = true;
        }
    }
    s.persist_state = is_default_library;
    s.save_dir = is_default_library ? flash_save_dir() : std::string();

    s.library = flash_scan_library(target);
    if (s.library.entries.empty()) {
        zlog_write(log, ZLOG_ERROR, "no valid .swf files found in '%s'", target.c_str());
        show_fatal_error(args, ui_text("flash.error.no_files"));
        zcfg_registry_destroy(cfg);
        zp_shutdown();
        return Z_EXIT_ERROR;
    }

    /* Choose starting chapter: --flash-file, else saved state.toml (default library only), else index 0. */
    size_t start_index = 0;
    const std::string wanted = !forced_rel.empty() ? forced_rel
                               : s.persist_state   ? flash_load_last_entry(s.save_dir)
                                                   : std::string();
    if (!wanted.empty()) {
        bool found = false;
        for (size_t i = 0; i < s.library.entries.size(); i++) {
            if (s.library.entries[i].rel_path == wanted) {
                start_index = i;
                found = true;
                break;
            }
        }
        if (!found && explicit_single_file) {
            zlog_write(log, ZLOG_ERROR, "file '%s' is not a valid .swf in '%s'", forced_rel.c_str(), target.c_str());
            show_fatal_error(args, ui_text("flash.error.no_files"));
            zcfg_registry_destroy(cfg);
            zp_shutdown();
            return Z_EXIT_ERROR;
        }
        if (!found && !forced_rel.empty()) {
            zlog_write(log, ZLOG_WARN, "requested --flash-file '%s' was not found in '%s'", forced_rel.c_str(),
                       target.c_str());
        }
    }

    /* Locate bundled fallback fonts. */
    s.cjk_font = existing_font("ui/fonts/MPLUS1p-Regular.ttf");
    s.condensed_font = existing_font("ui/fonts/SairaSemiCondensed-Medium.ttf");
    s.sans_font = existing_font("ui/fonts/Questrial-Regular.ttf");

    /* Create window and menu-capable GPU device BEFORE zfl_create. */
    if (args.data_dir.empty())
        display_own_shader_cache();
    ZpWindowDesc wdesc = {};
    display_window_desc(display_opts, &wdesc);
    wdesc.title = ui_text("launcher.amy.title");
    wdesc.hidden = args.hidden;
    if (wdesc.width <= 0 || wdesc.height <= 0) {
        wdesc.width = 1280;
        wdesc.height = 720;
    }
    s.window = zp_window_create(&wdesc);
    if (!s.window) {
        zlog_write(log, ZLOG_ERROR, "cannot create window for Flash session");
        show_fatal_error(args, ui_text("flash.error.create_window"));
        zcfg_registry_destroy(cfg);
        zp_shutdown();
        return Z_EXIT_ERROR;
    }
    zp_window_text_input(s.window, true);
    zp_window_get_drawable(s.window, &s.win_w, &s.win_h, &s.content_scale);
    if (s.win_w <= 0 || s.win_h <= 0) {
        s.win_w = 1280;
        s.win_h = 720;
        s.content_scale = 1.0f;
    }
    if (s.content_scale <= 0.0f)
        s.content_scale = 1.0f;
    s.vcursor_x = static_cast<float>(s.win_w) * 0.5f;
    s.vcursor_y = static_cast<float>(s.win_h) * 0.5f;

    ZpNativeHandle native = {};
    zp_window_native_handle(s.window, &native);
    const std::string backend_name =
        args.backend.empty() ? std::string(zcfg_get_string(display_opts.backend)) : args.backend;
    s.gpu = zr_gpu_create_for_menus(&native, s.win_w, s.win_h, parse_backend(backend_name));
    if (!s.gpu) {
        zlog_write(log, ZLOG_ERROR, "cannot create graphics device for Flash session");
        zp_window_destroy(s.window);
        show_fatal_error(args, ui_text("flash.error.no_gpu"));
        zcfg_registry_destroy(cfg);
        zp_shutdown();
        return Z_EXIT_ERROR;
    }
    const int vsync_mode = zcfg_get_int(display_opts.vsync);
    zr_gpu_set_vsync_mode(s.gpu, vsync_mode);

    /* RmlUi overlay context (reuses Project Zohar's Episode II glow & plate decorators). */
    s.ui = zui_create(s.gpu, s.win_w, s.win_h);
    if (s.ui) {
        ui_glow_register();
        ui_plate_register();
        struct FontLoad {
            const char *rel;
            const char *family;
            int weight;
            bool fallback;
        };
        const FontLoad fonts[] = {
            {"ui/fonts/Orbitron-Black.ttf", "Orbitron", 900, false},
            {"ui/fonts/Orbitron-Bold.ttf", "Orbitron", 700, false},
            {"ui/fonts/SairaSemiCondensed-Medium.ttf", "Saira", 500, false},
            {"ui/fonts/SairaSemiCondensed-SemiBold.ttf", "Saira", 600, false},
            {"ui/fonts/SairaSemiCondensed-Bold.ttf", "Saira", 700, false},
            {"ui/fonts/Questrial-Regular.ttf", "Questrial", 400, true},
            {"ui/fonts/MPLUS1p-Regular.ttf", "MPLUS1p", 400, true},
        };
        for (const FontLoad &f : fonts) {
            const std::string p = existing_font(f.rel);
            if (!p.empty())
                zui_load_font(p.c_str(), f.family, f.weight, f.fallback);
        }
        char fallback_font[1024];
        if (zp_system_fallback_font(fallback_font, sizeof(fallback_font)) == Z_OK)
            zui_load_font(fallback_font, nullptr, 400, true);

        auto *rml = static_cast<Rml::Context *>(zui_rml_context(s.ui));
        if (rml) {
            const std::string doc_path = executable_path("ui/flash_menu.rml");
            s.doc = rml->LoadDocument(doc_path);
            if (s.doc) {
                apply_menu_scale(s.doc, s.win_w, s.win_h);
                s.click_listener = new FlashMenuClick;
                s.click_listener->s = &s;
                static const char *const kBtnIds[7] = {"btn-resume",     "btn-pause",    "btn-mute",   "btn-restart",
                                                       "btn-fullscreen", "btn-launcher", "btn-desktop"};
                for (const char *id : kBtnIds) {
                    if (Rml::Element *el = s.doc->GetElementById(id)) {
                        el->AddEventListener(Rml::EventId::Click, s.click_listener);
                        el->AddEventListener(Rml::EventId::Mouseover, s.click_listener);
                    }
                }
                if (Rml::Element *el = s.doc->GetElementById("btn-prompt-resume"))
                    el->AddEventListener(Rml::EventId::Click, s.click_listener);
                populate_chapter_list(&s);
                s.doc->Show();
            }
        }
    }

    /* Audio: configure volumes/device BEFORE opening ZaBank/ZaDevice to avoid startup bleed. */
    if (args.hidden)
        za_dev_set_silent(true);
    s.audio_rt = audio_start(audio_opts, log);
    s.audio_bank = za_bank_create(16, 1);
    if (s.audio_bank)
        s.audio_dev = za_dev_open(s.audio_bank);
    if (!args.hidden)
        zp_set_window_hold_callback(window_held, &s);

    if (!load_chapter(&s, start_index)) {
        show_fatal_error(args, ui_text("flash.error.load_chapter"));
        s.exit_code = Z_EXIT_ERROR;
        s.quit = true;
    } else if (args.settings_page) {
        set_menu_open(&s, true);
    }

    uint64_t last_ns = zp_time_ns();
    int frames_run = 0;
    int render_errors = 0;
    bool force_render = true;
    bool ever_rendered = false;

    while (!s.quit) {
        if (args.from_launcher && !zp_parent_running()) {
            s.exit_code = Z_EXIT_QUIT;
            break;
        }

        ZpEvent ev = {};
        while (zp_poll_event(&ev)) {
            if (ev.type == ZP_EVENT_QUIT) {
                s.exit_code = Z_EXIT_QUIT;
                s.quit = true;
                break;
            }
            if (ev.type == ZP_EVENT_FOCUS_LOST) {
                s.unfocused = true;
                release_virtual_input(&s);
                if (s.player)
                    s.mod->zfl_focus(s.player, 0);
                continue;
            }
            if (ev.type == ZP_EVENT_FOCUS_GAINED) {
                s.unfocused = false;
                if (s.player)
                    s.mod->zfl_focus(s.player, 1);
                continue;
            }
            if (ev.type == ZP_EVENT_GAMEPAD_REMOVED) {
                release_virtual_input(&s);
                continue;
            }
            if (ev.type == ZP_EVENT_RESIZED) {
                int nw = 0, nh = 0;
                float nscale = s.content_scale;
                zp_window_get_drawable(s.window, &nw, &nh, &nscale);
                if (nw > 0 && nh > 0) {
                    s.win_w = nw;
                    s.win_h = nh;
                    s.content_scale = nscale > 0.0f ? nscale : 1.0f;
                    zr_gpu_resize(s.gpu, s.win_w, s.win_h);
                    if (s.ui) {
                        zui_resize(s.ui, s.win_w, s.win_h);
                        apply_menu_scale(s.doc, s.win_w, s.win_h);
                    }
                    force_render = true;
                }
                continue;
            }
            if (ev.type == ZP_EVENT_DISPLAY_CHANGED) {
                int nw = 0, nh = 0;
                float nscale = s.content_scale;
                zp_window_get_drawable(s.window, &nw, &nh, &nscale);
                if (nw > 0 && nh > 0) {
                    const bool size_changed = nw != s.win_w || nh != s.win_h;
                    s.win_w = nw;
                    s.win_h = nh;
                    s.content_scale = nscale > 0.0f ? nscale : 1.0f;
                    if (size_changed) {
                        zr_gpu_resize(s.gpu, s.win_w, s.win_h);
                        if (s.ui)
                            zui_resize(s.ui, s.win_w, s.win_h);
                    }
                    apply_menu_scale(s.doc, s.win_w, s.win_h);
                    force_render = true;
                }
                continue;
            }

            if (ev.type == ZP_EVENT_KEY_DOWN || ev.type == ZP_EVENT_MOUSE_MOVE || ev.type == ZP_EVENT_MOUSE_BUTTON) {
                if (s.using_gamepad) {
                    s.using_gamepad = false;
                    if (s.menu_open)
                        rebuild_menu_ui(&s);
                }
            } else if (ev.type == ZP_EVENT_GAMEPAD_BUTTON ||
                       (ev.type == ZP_EVENT_GAMEPAD_AXIS && std::abs(ev.c) >= kStickDeadzone)) {
                if (!s.using_gamepad) {
                    s.using_gamepad = true;
                    if (s.menu_open)
                        rebuild_menu_ui(&s);
                }
            }

            /* Global toggle keys: consume key-down (including repeats) and key-up so hotkeys never leak to Ruffle. */
            if (ev.type == ZP_EVENT_KEY_DOWN || ev.type == ZP_EVENT_KEY_UP) {
                if (ev.a == s.codes.key_escape) {
                    if (ev.type == ZP_EVENT_KEY_DOWN && !ev.b)
                        set_menu_open(&s, !s.menu_open);
                    continue;
                }
                if (ev.a == s.codes.key_f11) {
                    if (ev.type == ZP_EVENT_KEY_DOWN && !ev.b)
                        toggle_fullscreen(&s);
                    continue;
                }
                if (ev.a == s.codes.key_enter && (ev.c & ZP_KEY_MOD_ALT)) {
                    if (ev.type == ZP_EVENT_KEY_DOWN && !ev.b)
                        toggle_fullscreen(&s);
                    continue;
                }
            }
            if (ev.type == ZP_EVENT_GAMEPAD_BUTTON && ev.c) {
                if (ev.b == s.codes.pad_start || ev.b == s.codes.pad_guide) {
                    set_menu_open(&s, !s.menu_open);
                    continue;
                }
                if (!s.menu_open && ev.b == s.codes.pad_lb) {
                    switch_relative_chapter(&s, -1);
                    force_render = true;
                    continue;
                }
                if (!s.menu_open && ev.b == s.codes.pad_rb) {
                    switch_relative_chapter(&s, 1);
                    force_render = true;
                    continue;
                }
            }

            if (s.menu_open) {
                const int prev_col = s.menu_col;
                const int prev_act = s.menu_action;
                const int prev_ch = s.menu_chapter;
                if (s.ui)
                    zui_event(s.ui, &ev);
                if (s.menu_col != prev_col || s.menu_action != prev_act || s.menu_chapter != prev_ch)
                    rebuild_menu_ui(&s);
                if (ev.type == ZP_EVENT_KEY_DOWN) {
                    const int dx = (ev.a == s.codes.key_right ? 1 : 0) - (ev.a == s.codes.key_left ? 1 : 0);
                    const int dy = (ev.a == s.codes.key_down ? 1 : 0) - (ev.a == s.codes.key_up ? 1 : 0);
                    const bool confirm = !ev.b && (ev.a == s.codes.key_enter || ev.a == s.codes.key_kp_enter);
                    if (dx || dy || confirm)
                        handle_menu_nav(&s, dx, dy, confirm, false);
                } else if (ev.type == ZP_EVENT_GAMEPAD_BUTTON && ev.c) {
                    const int dx = (ev.b == s.codes.pad_right ? 1 : 0) - (ev.b == s.codes.pad_left ? 1 : 0);
                    const int dy = (ev.b == s.codes.pad_down ? 1 : 0) - (ev.b == s.codes.pad_up ? 1 : 0);
                    handle_menu_nav(&s, dx, dy, ev.b == s.codes.pad_south, ev.b == s.codes.pad_east);
                } else if (ev.type == ZP_EVENT_GAMEPAD_AXIS) {
                    if (ev.b == s.codes.axis_lx)
                        s.menu_stick_x = ev.c;
                    else if (ev.b == s.codes.axis_ly)
                        s.menu_stick_y = ev.c;
                }
                continue;
            }

            /* Gameplay / reading input routed to Ruffle. */
            if (!s.player)
                continue;
            if (ev.type == ZP_EVENT_MOUSE_MOVE) {
                s.vcursor_active = false;
                s.vcursor_x = ev.x;
                s.vcursor_y = ev.y;
                double vx = 0.0, vy = 0.0;
                if (window_to_viewport(&s, ev.x, ev.y, vx, vy))
                    s.mod->zfl_mouse_move(s.player, vx, vy);
                else
                    s.mod->zfl_mouse_leave(s.player);
            } else if (ev.type == ZP_EVENT_MOUSE_BUTTON) {
                s.vcursor_active = false;
                s.vcursor_x = ev.x;
                s.vcursor_y = ev.y;
                double vx = 0.0, vy = 0.0;
                const bool inside = window_to_viewport(&s, ev.x, ev.y, vx, vy);
                if (inside || ev.b == 0)
                    s.mod->zfl_mouse_button(s.player, ev.a, ev.b, vx, vy);
            } else if (ev.type == ZP_EVENT_MOUSE_WHEEL) {
                s.mod->zfl_mouse_wheel(s.player, static_cast<double>(ev.x), static_cast<double>(ev.y));
            } else if (ev.type == ZP_EVENT_KEY_DOWN || ev.type == ZP_EVENT_KEY_UP) {
                s.mod->zfl_key_event(s.player, ev.a, ev.type == ZP_EVENT_KEY_DOWN ? 1 : 0);
            } else if (ev.type == ZP_EVENT_TEXT) {
                s.mod->zfl_text_input(s.player, ev.text);
            } else if (ev.type == ZP_EVENT_GAMEPAD_AXIS) {
                if (ev.b == s.codes.axis_lx)
                    s.stick_x = std::abs(ev.c) >= kStickDeadzone ? ev.c : 0;
                else if (ev.b == s.codes.axis_ly)
                    s.stick_y = std::abs(ev.c) >= kStickDeadzone ? ev.c : 0;
            } else if (ev.type == ZP_EVENT_GAMEPAD_BUTTON) {
                if (ev.b == s.codes.pad_south || ev.b == s.codes.pad_east) {
                    const int btn = ev.b == s.codes.pad_south ? 1 : 3;
                    const bool was_down = s.vcursor_down && s.vcursor_button == btn;
                    double vx = 0.0, vy = 0.0;
                    const bool inside = window_to_viewport(&s, s.vcursor_x, s.vcursor_y, vx, vy);
                    if (ev.c) {
                        s.vcursor_active = true;
                        if (inside) {
                            s.vcursor_down = true;
                            s.vcursor_button = btn;
                            s.mod->zfl_mouse_button(s.player, btn, 1, vx, vy);
                        }
                    } else if (was_down) {
                        s.vcursor_down = false;
                        s.vcursor_button = 0;
                        s.mod->zfl_mouse_button(s.player, btn, 0, vx, vy);
                    }
                }
            }
        }

        if (!s.pending_btn.empty()) {
            const std::string btn = s.pending_btn;
            s.pending_btn.clear();
            if (btn == "btn-resume")
                execute_menu_action(&s, 0);
            else if (btn == "btn-pause")
                execute_menu_action(&s, 1);
            else if (btn == "btn-mute")
                execute_menu_action(&s, 2);
            else if (btn == "btn-restart")
                execute_menu_action(&s, 3);
            else if (btn == "btn-fullscreen")
                execute_menu_action(&s, 4);
            else if (btn == "btn-launcher")
                execute_menu_action(&s, 5);
            else if (btn == "btn-desktop")
                execute_menu_action(&s, 6);
        }
        if (s.pending_chapter >= 0) {
            const int ch = s.pending_chapter;
            s.pending_chapter = -1;
            open_chapter_or_recover(&s, static_cast<size_t>(ch));
            force_render = true;
        }
        if (s.quit)
            break;

        const uint64_t now_ns = zp_time_ns();
        double dt_ms = static_cast<double>(now_ns - last_ns) / 1e6;
        last_ns = now_ns;
        if (args.hidden && args.frame_limit > 0)
            dt_ms = 1000.0 / static_cast<double>(s.stage_fps);
        else
            dt_ms = std::clamp(dt_ms, 0.0, 100.0);

        if (s.audio_rt)
            audio_turn(s.audio_rt, s.unfocused);

        /* Left analog stick navigation while menu is open. */
        if (s.menu_open) {
            const int dx =
                (s.menu_stick_x >= kMenuStickThreshold ? 1 : 0) - (s.menu_stick_x <= -kMenuStickThreshold ? 1 : 0);
            const int dy =
                (s.menu_stick_y >= kMenuStickThreshold ? 1 : 0) - (s.menu_stick_y <= -kMenuStickThreshold ? 1 : 0);
            if (dx != s.menu_stick_dir_x || dy != s.menu_stick_dir_y) {
                s.menu_stick_dir_x = dx;
                s.menu_stick_dir_y = dy;
                if (dx != 0 || dy != 0) {
                    handle_menu_nav(&s, dx, dy, false, false);
                    s.menu_stick_next_ns = now_ns + kMenuStickInitialDelayNs;
                }
            } else if ((dx != 0 || dy != 0) && now_ns >= s.menu_stick_next_ns) {
                handle_menu_nav(&s, dx, dy, false, false);
                s.menu_stick_next_ns = now_ns + kMenuStickRepeatNs;
            }
        }

        /* Advance virtual gamepad cursor. */
        if (!s.menu_open && (s.stick_x != 0 || s.stick_y != 0)) {
            s.vcursor_active = true;
            const float dt_s = static_cast<float>(dt_ms / 1000.0);
            const float nx = static_cast<float>(s.stick_x) / 32767.0f;
            const float ny = static_cast<float>(s.stick_y) / 32767.0f;
            const float speed = kVirtualCursorSpeedPxPerSec * std::max(1.0f, s.content_scale);
            s.vcursor_x = std::clamp(s.vcursor_x + nx * speed * dt_s, 0.0f, static_cast<float>(std::max(1, s.win_w)));
            s.vcursor_y = std::clamp(s.vcursor_y + ny * speed * dt_s, 0.0f, static_cast<float>(std::max(1, s.win_h)));
            if (s.player) {
                double vx = 0.0, vy = 0.0;
                if (window_to_viewport(&s, s.vcursor_x, s.vcursor_y, vx, vy))
                    s.mod->zfl_mouse_move(s.player, vx, vy);
                else
                    s.mod->zfl_mouse_leave(s.player);
            }
        }

        /* Tick Ruffle unless paused or menu is open. */
        if (s.player && !s.paused && !s.menu_open) {
            const int flags = s.mod->zfl_tick(s.player, dt_ms);
            if (flags & ZFL_TICK_QUIT) {
                s.exit_code = zp_parent_running() ? Z_EXIT_TO_LAUNCHER : Z_EXIT_QUIT;
                s.quit = true;
                break;
            }
            if (flags & ZFL_TICK_DIRTY)
                force_render = true;
        }

        /* Update OS cursor visibility & shape during gameplay (RmlUi owns hover cursors while menu is open). */
        if (!s.menu_open && s.player) {
            const bool visible = s.mod->zfl_mouse_visible(s.player) != 0;
            if (visible != s.cursor_visible) {
                s.cursor_visible = visible;
                zp_set_cursor_visible(visible);
            }
            const int cur = s.mod->zfl_cursor(s.player);
            const int zp_cur = cur == ZFL_CURSOR_POINTER ? ZP_CURSOR_POINTER
                               : cur == ZFL_CURSOR_TEXT  ? ZP_CURSOR_TEXT
                                                         : ZP_CURSOR_DEFAULT;
            if (zp_cur != s.last_cursor) {
                s.last_cursor = zp_cur;
                zp_set_cursor(zp_cur);
            }
        }

        /* Compute destination rect and render offscreen only when dirty or resized. */
        s.dest = compute_dest_rect(s.win_w, s.win_h, s.stage_w, s.stage_h);
        uint32_t target_w = 1, target_h = 1;
        compute_offscreen_size(s.dest, s.stage_w, s.stage_h, target_w, target_h);
        const float eff_scale = compute_offscreen_scale(s.content_scale, s.dest, target_w);
        if (ensure_stage_texture(&s, target_w, target_h, eff_scale)) {
            ever_rendered = false;
            force_render = true;
        }

        if (s.player && s.stage_tex) {
            const int rendered = s.mod->zfl_render_rgba(s.player, s.rgba_buf.data(), s.tex_w * 4, s.tex_w, s.tex_h,
                                                        force_render ? 1 : 0);
            if (rendered > 0) {
                zr_gpu_texture_write(s.gpu, s.stage_tex, 0, 0, static_cast<int>(s.tex_w), static_cast<int>(s.tex_h),
                                     s.rgba_buf.data());
                ever_rendered = true;
                force_render = false;
            } else if (rendered < 0) {
                render_errors++;
                zlog_write(log, ZLOG_ERROR, "Flash offscreen render failed (%ux%u)", s.tex_w, s.tex_h);
            }
        }

        const bool overlay_visible = sync_overlay_elements(&s, now_ns);
        const ZrGpuStyledList *styled = (s.ui && overlay_visible) ? zui_build(s.ui) : nullptr;

        ZrGpuPresentDesc present = {};
        present.filter = ZR_PRESENT_LINEAR;
        present.dest_x = s.dest.x;
        present.dest_y = s.dest.y;
        present.dest_w = s.dest.w;
        present.dest_h = s.dest.h;
        present.styled = styled;

        const bool shown = zp_window_shown(s.window);
        if (!args.no_present && !args.hidden && shown)
            zr_gpu_present(s.gpu, s.stage_tex, &present);

        frames_run++;
        if (args.frame_limit > 0 && frames_run >= args.frame_limit) {
            if (!args.capture_path.empty()) {
                bool wrote = false;
                if (args.capture_window) {
                    int cw = 0, ch = 0;
                    if (zr_gpu_present_read(s.gpu, s.stage_tex, &present, &cw, &ch, nullptr) == Z_OK && cw > 0 &&
                        ch > 0) {
                        std::vector<uint8_t> win_rgba(static_cast<size_t>(cw) * static_cast<size_t>(ch) * 4);
                        if (zr_gpu_present_read(s.gpu, s.stage_tex, &present, &cw, &ch, win_rgba.data()) == Z_OK)
                            wrote = save_capture_png(args.capture_path, cw, ch, win_rgba.data());
                    }
                } else if (ever_rendered && !s.rgba_buf.empty()) {
                    wrote = save_capture_png(args.capture_path, static_cast<int>(s.tex_w), static_cast<int>(s.tex_h),
                                             s.rgba_buf.data());
                }
                if (!wrote) {
                    zlog_write(log, ZLOG_ERROR, "failed to write capture PNG '%s'", args.capture_path.c_str());
                    s.exit_code = Z_EXIT_ERROR;
                } else {
                    s.exit_code = Z_EXIT_QUIT;
                }
            } else {
                s.exit_code = Z_EXIT_QUIT;
            }
            break;
        }

        if (!args.hidden) {
            if (!shown)
                zp_sleep_until_ns(zp_time_ns() + 25000000ull);
            else if (args.no_present || vsync_mode == ZR_VSYNC_OFF)
                zp_sleep_until_ns(zp_time_ns() + 1000000ull);
        }
    }

    if (args.frame_limit > 0) {
        if (zr_gpu_error_count(s.gpu) != 0 || render_errors > 0 || !ever_rendered || frames_run < args.frame_limit)
            s.exit_code = Z_EXIT_ERROR;
    }

    zp_set_cursor_visible(true);
    if (s.window)
        zp_window_text_input(s.window, false);
    zp_set_window_hold_callback(nullptr, nullptr);

    /* Safe teardown order: stop audio device BEFORE destroying ZflPlayer! */
    if (s.audio_dev) {
        za_dev_close(s.audio_dev);
        s.audio_dev = nullptr;
    }
    if (s.audio_rt) {
        audio_stop(s.audio_rt);
        s.audio_rt = nullptr;
    }
    detach_and_destroy_player(&s);
    if (s.audio_bank) {
        za_bank_destroy(s.audio_bank);
        s.audio_bank = nullptr;
    }
    if (s.doc) {
        s.doc->Close();
        s.doc = nullptr;
    }
    if (s.ui) {
        zui_destroy(s.ui);
        s.ui = nullptr;
    }
    delete s.click_listener;
    s.click_listener = nullptr;
    if (s.stage_tex) {
        zr_gpu_texture_destroy(s.gpu, s.stage_tex);
        s.stage_tex = nullptr;
    }
    if (s.gpu) {
        zr_gpu_destroy(s.gpu);
        s.gpu = nullptr;
    }
    if (s.window) {
        zp_window_destroy(s.window);
        s.window = nullptr;
    }
    zcfg_registry_destroy(cfg);

    if (s.exit_code == Z_EXIT_TO_LAUNCHER && !args.hidden && args.frame_limit == 0 && !zp_parent_running()) {
        std::vector<const char *> launcher;
        if (!args.data_dir.empty())
            launcher = {"--data-dir", args.data_dir.c_str()};
        launcher.push_back(nullptr);
        if (ZpProcess *process = zp_spawn_self_start(launcher.data()))
            zp_process_free(process);
        s.exit_code = Z_EXIT_QUIT;
    }

    zp_shutdown();
    return s.exit_code;
}
