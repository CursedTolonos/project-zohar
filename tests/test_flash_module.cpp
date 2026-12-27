/* Tests for the isolated zohar-flash module (app/flash/flash_module.h + zfl.h):
 * dynamically loads zohar-flash, opens a synthetic solid-color SWF, ticks, renders RGBA offscreen,
 * tests viewport resizing, input forwarding, NaN/Inf resilience, and concurrent audio mixing. */
#include "flash_module.h"
#include "zohar/zlog.h"
#include "ztest.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::vector<uint8_t> make_solid_swf(uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> out = {'F', 'W', 'S', 6, 0, 0, 0, 0};
    /* 14-bit RECT: (0, 4000, 0, 3000) twips = 200x150 px */
    uint64_t bits = 0;
    int pos = 64;
    auto put = [&](uint32_t v, int n) {
        pos -= n;
        bits |= (static_cast<uint64_t>(v) & ((1ull << n) - 1)) << pos;
    };
    put(14, 5);
    put(0, 14);
    put(4000, 14);
    put(0, 14);
    put(3000, 14);
    for (int i = 7; i >= 0; i--)
        out.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFF));
    /* FrameRate = 30.0 (8.8 LE), FrameCount = 1 */
    out.push_back(0x00);
    out.push_back(0x1E);
    out.push_back(0x01);
    out.push_back(0x00);
    /* SetBackgroundColor (tag 9, len 3) */
    out.push_back(0x43);
    out.push_back(0x02);
    out.push_back(r);
    out.push_back(g);
    out.push_back(b);
    /* ShowFrame (tag 1, len 0) + End (tag 0, len 0) */
    out.push_back(0x40);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x00);
    const uint32_t len = static_cast<uint32_t>(out.size());
    out[4] = static_cast<uint8_t>(len & 0xFF);
    out[5] = static_cast<uint8_t>((len >> 8) & 0xFF);
    out[6] = static_cast<uint8_t>((len >> 16) & 0xFF);
    out[7] = static_cast<uint8_t>((len >> 24) & 0xFF);
    return out;
}

} // namespace

int main(int argc, char **argv) {
    if (!flash_module_available()) {
        std::printf("skipped: zohar-flash module not built\n");
        return 77;
    }

    const int log = zlog_channel("test.flash");
    const FlashModule *mod = flash_module(log);
    ZTEST_CHECK(mod != nullptr);
    if (!mod)
        return 1;

    ZTEST_CHECK_EQ(mod->zfl_interface_version(), ZFL_INTERFACE_VERSION);

    const std::string base = argc > 1 ? std::string(argv[1]) + "/flash_mod_test" : "/tmp/zohar_flash_mod_test";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base + "/saves", ec);

    const std::string swf_path = base + "/solid.swf";
    const std::vector<uint8_t> swf = make_solid_swf(0xCC, 0x33, 0x22);
    {
        std::ofstream f(swf_path, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char *>(swf.data()), static_cast<std::streamsize>(swf.size()));
    }

    ZflConfig cfg = {};
    cfg.root_dir = base.c_str();
    cfg.entry_swf = swf_path.c_str();
    const std::string save_dir = base + "/saves";
    cfg.save_dir = save_dir.c_str();
    cfg.viewport_width = 200;
    cfg.viewport_height = 150;
    cfg.scale_factor = 1.0f;
    cfg.sample_rate = 48000;
    cfg.prefer_software_gpu = 1;

    char err[512] = {};
    ZflPlayer *player = mod->zfl_create(&cfg, err, sizeof(err));
    if (!player) {
        std::fprintf(stderr, "zfl_create failed: %s\n", err);
    }
    ZTEST_CHECK(player != nullptr);
    if (!player) {
        fs::remove_all(base, ec);
        return 1;
    }

    float stage_w = 0.0f, stage_h = 0.0f;
    mod->zfl_stage_size(player, &stage_w, &stage_h);
    ZTEST_CHECK(std::fabs(stage_w - 200.0f) < 0.5f);
    ZTEST_CHECK(std::fabs(stage_h - 150.0f) < 0.5f);
    ZTEST_CHECK(std::fabs(mod->zfl_frame_rate(player) - 30.0f) < 0.5f);

    for (int i = 0; i < 3; i++)
        mod->zfl_tick(player, 33.333);

    std::vector<uint8_t> rgba(200 * 150 * 4, 0);
    const int rendered = mod->zfl_render_rgba(player, rgba.data(), 200 * 4, 200, 150, 1);
    ZTEST_CHECK(rendered > 0);
    const size_t mid = (75 * 200 + 100) * 4;
    ZTEST_CHECK(std::abs(static_cast<int>(rgba[mid + 0]) - 0xCC) <= 3);
    ZTEST_CHECK(std::abs(static_cast<int>(rgba[mid + 1]) - 0x33) <= 3);
    ZTEST_CHECK(std::abs(static_cast<int>(rgba[mid + 2]) - 0x22) <= 3);
    ZTEST_CHECK(rgba[mid + 3] >= 250);

    /* Viewport resize + HiDPI scale factor. */
    mod->zfl_set_viewport(player, 320, 240, 2.0f);
    std::vector<uint8_t> rgba_resized(320 * 240 * 4, 0);
    const int rendered_resized = mod->zfl_render_rgba(player, rgba_resized.data(), 320 * 4, 320, 240, 1);
    ZTEST_CHECK(rendered_resized > 0);
    const size_t mid2 = (120 * 320 + 160) * 4;
    ZTEST_CHECK(std::abs(static_cast<int>(rgba_resized[mid2 + 0]) - 0xCC) <= 3);
    ZTEST_CHECK(std::abs(static_cast<int>(rgba_resized[mid2 + 1]) - 0x33) <= 3);
    ZTEST_CHECK(std::abs(static_cast<int>(rgba_resized[mid2 + 2]) - 0x22) <= 3);
    ZTEST_CHECK(rgba_resized[mid2 + 3] >= 250);

    /* Input forwarding & cursor queries. */
    mod->zfl_focus(player, 1);
    mod->zfl_mouse_move(player, 160.0, 120.0);
    mod->zfl_mouse_button(player, 1, 1, 160.0, 120.0);
    mod->zfl_mouse_button(player, 1, 0, 160.0, 120.0);
    mod->zfl_mouse_button(player, 3, 1, 160.0, 120.0);
    mod->zfl_mouse_button(player, 3, 0, 160.0, 120.0);
    mod->zfl_mouse_wheel(player, 0.0, 1.0);
    mod->zfl_mouse_leave(player);
    mod->zfl_key_event(player, 4, 1); /* SDL_SCANCODE_A */
    mod->zfl_text_input(player, "a");
    mod->zfl_key_event(player, 4, 0);
    mod->zfl_focus(player, 0);
    mod->zfl_focus(player, 1);
    ZTEST_CHECK(mod->zfl_cursor(player) >= 0);
    ZTEST_CHECK(mod->zfl_mouse_visible(player) != 0);

    /* NaN / Inf / negative parameter resilience. */
    const double dnan = std::numeric_limits<double>::quiet_NaN();
    const double dinf = std::numeric_limits<double>::infinity();
    const float fnan = std::numeric_limits<float>::quiet_NaN();
    const float finf = std::numeric_limits<float>::infinity();
    mod->zfl_tick(player, dnan);
    mod->zfl_tick(player, dinf);
    mod->zfl_tick(player, -dinf);
    mod->zfl_tick(player, -50.0);
    mod->zfl_set_viewport(player, 320, 240, fnan);
    mod->zfl_set_viewport(player, 320, 240, finf);
    mod->zfl_set_viewport(player, 320, 240, -1.0f);
    mod->zfl_set_viewport(player, 320, 240, 0.0f);
    mod->zfl_mouse_move(player, dnan, dinf);
    mod->zfl_mouse_button(player, 1, 1, dnan, -dinf);
    mod->zfl_mouse_button(player, 1, 0, dinf, dnan);
    mod->zfl_mouse_wheel(player, dnan, dinf);
    mod->zfl_set_viewport(player, 200, 150, 1.0f);
    ZTEST_CHECK(mod->zfl_render_rgba(player, rgba.data(), 200 * 4, 200, 150, 1) > 0);

    /* Silent SWF audio mix check. */
    std::vector<int16_t> pcm(256 * 2, 1234);
    mod->zfl_audio_mix(player, pcm.data(), 256);
    ZTEST_CHECK_EQ(pcm[0], 0);
    ZTEST_CHECK_EQ(pcm[511], 0);

    /* Concurrent zfl_audio_mix on audio thread + zfl_tick/zfl_render_rgba on main thread. */
    std::atomic<bool> stop_audio{false};
    std::atomic<int> mix_calls{0};
    std::thread audio_thread([&]() {
        std::vector<int16_t> buf(256 * 2, 0);
        while (!stop_audio.load(std::memory_order_relaxed)) {
            mod->zfl_audio_mix(player, buf.data(), 256);
            mix_calls.fetch_add(1, std::memory_order_relaxed);
        }
    });
    while (mix_calls.load(std::memory_order_relaxed) == 0)
        std::this_thread::yield();
    for (int i = 0; i < 40; i++) {
        mod->zfl_tick(player, 16.667);
        mod->zfl_render_rgba(player, rgba.data(), 200 * 4, 200, 150, 0);
        std::this_thread::yield();
    }
    stop_audio.store(true, std::memory_order_relaxed);
    audio_thread.join();
    ZTEST_CHECK(mix_calls.load() > 0);

    mod->zfl_destroy(player);
    fs::remove_all(base, ec);
    ZTEST_END();
}
