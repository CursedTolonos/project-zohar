/* The internal resolution (zr_context_set_resolution): the size choice with its limits, the window
 * followed, the fallback to the original size, and small known pictures drawn at the original size
 * and at raised and lowered sizes, read back without a window. Checked at those sizes: the
 * original picture stays as it is, an edge between two picture pixels lands on the target pixel
 * its position gives (not on an enlarged picture pixel), a picture of adjacent sprite pieces drawn
 * one texel per pixel has no seam and shows no texel of its atlas neighbours, a copy of the
 * picture drawn one picture pixel aside lands that many target pixels aside, a line keeps one
 * picture pixel of width, the game's read-back keeps picture units and the debug views and pick
 * follow the size. A capture of a 21:9 picture drawn back over the original's rectangle with
 * ZR_ANCHOR_COVER covers it column for column. The backend comes from the second argument:
 * default or vulkan. */
#include "zohar/zlog.h"
#include "zohar/zr.h"
#include "zohar/zr_views.h"
#include "ztest.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static ZrContext *ctx;

static uint32_t rgba(int r, int g, int b, int a) {
    return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(a) << 24);
}

/* A picture read back whole at its own size. */
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    const uint8_t *at(int x, int y) const { return &rgba[(static_cast<size_t>(y) * width + x) * 4]; }
    bool lit(int x, int y) const {
        const uint8_t *p = at(x, y);
        return p[0] || p[1] || p[2];
    }
};

static Picture read_frame(int source = ZR_SOURCE_FRAME) {
    Picture p;
    ZTEST_CHECK_EQ(zr_target_size(ctx, source, 0, &p.width, &p.height), Z_OK);
    p.rgba.resize(static_cast<size_t>(p.width) * p.height * 4);
    ZTEST_CHECK_EQ(zr_target_read_from(ctx, source, 0, 0, 0, p.width, p.height, p.rgba.data()), Z_OK);
    return p;
}

static Zr2dVertex vertex(int x16, int y16, uint32_t color, float s = 0, float t = 0) {
    return Zr2dVertex{x16, y16, 0, color, s, t, 1.0f, 255};
}

static void sprite(ZrFrame *f, int x0, int y0, int x1, int y1, uint32_t color, float s0 = 0, float t0 = 0, float s1 = 1,
                   float t1 = 1) {
    Zr2dVertex corners[2] = {vertex(x0, y0, color, s0, t0), vertex(x1, y1, color, s1, t1)};
    zr_2d_sprite(f, corners);
}

static ZrFrame *begin_black() {
    ZrFrame *f = zr_frame_begin(ctx);
    zr_clear(f, 1, 1, rgba(0, 0, 0, 0));
    ZrState state;
    zr_state_default(&state);
    zr_2d_set_state(f, &state);
    return f;
}

/* The first target pixel that samples the drawing space at or after the edge e (in sixteenths). */
static int border(int e16, int target, int space) {
    return static_cast<int>(std::ceil(static_cast<double>(e16) * target / (16.0 * space) - 1e-9));
}

/* The pieces of a soft copy: each piece keeps the same share of the result, the shares sum to the
 * copy's alpha, and the pieces lie over the last pixel of the step. */
static void soft_copy_functions() {
    ZTEST_CHECK_EQ(zr_soft_copy_alpha(0x40, 1, 1), 0x40);
    for (int copies = 2; copies <= ZR_SOFT_COPIES_MAX; copies++) {
        for (int lit = 0; lit <= copies; lit++) {
            /* Piece lit alone is white over black (every piece for lit 0). */
            double picture = 0.0;
            for (int piece = 1; piece <= copies; piece++) {
                const double a = zr_soft_copy_alpha(0x40, copies, piece) / 128.0;
                picture = picture + ((lit == 0 || lit == piece ? 1.0 : 0.0) - picture) * a;
            }
            const double want = lit == 0 ? 0.5 : 0.5 / copies;
            ZTEST_CHECK(std::abs(picture - want) < 0.012);
        }
    }
    for (int piece = 1; piece <= 4; piece++) {
        ZTEST_CHECK_EQ(zr_soft_copy_step(16, 16, 4, piece), 4 * piece);
        ZTEST_CHECK_EQ(zr_soft_copy_step(-16, 16, 4, piece), -4 * piece);
        ZTEST_CHECK_EQ(zr_soft_copy_step(48, 16, 4, piece), 32 + 4 * piece);
        ZTEST_CHECK_EQ(zr_soft_copy_step(0, 16, 4, piece), 0);
    }
    ZTEST_CHECK_EQ(zr_soft_copy_step(-32, 16, 2, 1), -24);
    ZTEST_CHECK_EQ(zr_soft_copy_step(16, 16, 1, 1), 16);
    ZTEST_CHECK_EQ(zr_frame_soft_copies(nullptr), 1);
}

static void pure_functions() {
    soft_copy_functions();
    int w = 0, h = 0;
    const int lines[6] = {240, 480, 720, 1080, 1440, 2160}, widths[6] = {320, 640, 960, 1440, 1920, 2880};
    for (int i = 0; i < 6; i++) {
        zr_resolution_for_lines(lines[i], &w, &h);
        ZTEST_CHECK_EQ(w, widths[i]);
        ZTEST_CHECK_EQ(h, lines[i]);
    }
    /* Wider pictures: the width in drawing units for a shape, the same lines with more columns,
     * and a place in the window of the shape's proportions. The original shape gives the
     * original's values. */
    ZTEST_CHECK_EQ(zr_picture_width_for(4, 3), ZR_GAME_WIDTH);
    ZTEST_CHECK_EQ(zr_picture_width_for(16, 9), 682);
    ZTEST_CHECK_EQ(zr_picture_width_for(16, 10), 614);
    ZTEST_CHECK_EQ(zr_picture_width_for(64, 27), 910);
    ZTEST_CHECK_EQ(zr_picture_width_for(32, 9), 1366);
    ZTEST_CHECK_EQ(zr_picture_width_for(1, 1), ZR_GAME_WIDTH);
    zr_resolution_for_picture(1080, ZR_GAME_WIDTH, &w, &h);
    ZTEST_CHECK(w == 1440 && h == 1080);
    zr_resolution_for_picture(1080, 682, &w, &h);
    ZTEST_CHECK(w == 1918 && h == 1080);
    {
        int rect[4], wide[4];
        zr_present_rect(1920, 1080, ZR_SCALE_FIT, ZR_ASPECT_4_3, rect);
        zr_present_rect_wide(1920, 1080, ZR_SCALE_FIT, ZR_ASPECT_4_3, ZR_GAME_WIDTH, wide);
        ZTEST_CHECK(rect[0] == wide[0] && rect[1] == wide[1] && rect[2] == wide[2] && rect[3] == wide[3]);
        ZTEST_CHECK(rect[2] == 1440 && rect[3] == 1080);
        /* A 16:9 picture fills a 16:9 window but for the rounding of its width in units. */
        zr_present_rect_wide(1920, 1080, ZR_SCALE_FIT, ZR_ASPECT_4_3, 682, wide);
        ZTEST_CHECK(wide[3] == 1080 && wide[2] >= 1916 && wide[2] <= 1920);
        /* In a 4:3 window it gets bars above and below. */
        zr_present_rect_wide(1440, 1080, ZR_SCALE_FIT, ZR_ASPECT_4_3, 682, wide);
        ZTEST_CHECK(wide[2] == 1440 && wide[3] < 1080 && wide[1] > 0);
        /* Whole factors of square pixels use the picture's own width. */
        zr_present_rect_wide(1920, 1080, ZR_SCALE_SQUARE_PIXELS, ZR_ASPECT_SQUARE, 682, wide);
        ZTEST_CHECK(wide[2] == 682 * 2 && wide[3] == ZR_GAME_HEIGHT * 2);
    }
    int out[2];
    ZTEST_CHECK_EQ(zr_resolution_choose(0, 0, 1440, 1080, 8192, out), 0);
    ZTEST_CHECK(out[0] == ZR_GAME_WIDTH && out[1] == ZR_GAME_HEIGHT);
    ZTEST_CHECK_EQ(zr_resolution_choose(ZR_RESOLUTION_WINDOW, ZR_RESOLUTION_WINDOW, 1195, 896, 8192, out), 0);
    ZTEST_CHECK(out[0] == 1195 && out[1] == 896);
    ZTEST_CHECK_EQ(zr_resolution_choose(2880, 2160, 0, 0, 8192, out), 0);
    ZTEST_CHECK(out[0] == 2880 && out[1] == 2160);
    /* The largest side and the pixel count, reduced in proportion. */
    ZTEST_CHECK_EQ(zr_resolution_choose(2880, 2160, 0, 0, 2048, out), 1);
    ZTEST_CHECK(out[0] == 2048 && out[1] == 1536);
    ZTEST_CHECK_EQ(zr_resolution_choose(ZR_RESOLUTION_WINDOW, 0, 5760, 4320, 8192, out), 1);
    ZTEST_CHECK(static_cast<long long>(out[0]) * out[1] <= ZR_RESOLUTION_MAX_PIXELS);
    ZTEST_CHECK(std::abs(out[0] * 3 - out[1] * 4) <= 4);
    ZTEST_CHECK_EQ(zr_resolution_choose(ZR_RESOLUTION_WINDOW, 0, 0, 0, 8192, out), 0);
    ZTEST_CHECK(out[0] == 1 && out[1] == 1);
    /* The target pixel of a picture point and the sampling bias. */
    ZTEST_CHECK_EQ(zr_target_pixel(101, 512, 512), 101);
    ZTEST_CHECK_EQ(zr_target_pixel(101, 512, 1440), 284);
    ZTEST_CHECK_EQ(zr_target_pixel(600, 512, 1440), 1439);
    ZTEST_CHECK_EQ(zr_target_pixel(-3, 512, 1440), 0);
    ZTEST_CHECK(zr_gpu_tie_bias(512, 512) == 1.0f / 32.0f);
    ZTEST_CHECK(std::fabs(zr_gpu_tie_bias(1440, 512) - 32.0f / 1440.0f / 4.0f) < 1e-9f);
    ZTEST_CHECK(std::fabs(zr_gpu_tie_bias(1080, 448) - 8.0f / 1080.0f / 4.0f) < 1e-9f);
}

/* A picture with an untextured sprite and a triangle pair whose left edges lie half a picture
 * pixel past a whole one, and a horizontal line. */
static void draw_edges() {
    ZrFrame *f = begin_black();
    const uint32_t white = rgba(255, 255, 255, 128);
    sprite(f, 1608, 1600, 3200, 2400, white); /* x from 100.5 to 200, y from 100 to 150 */
    const Zr2dVertex tri[6] = {vertex(1608, 3200, white), vertex(3200, 3200, white), vertex(1608, 4000, white),
                               vertex(1608, 4000, white), vertex(3200, 3200, white), vertex(3200, 4000, white)};
    zr_2d_triangles(f, tri, 6); /* x from 100.5 to 200, y from 200 to 250 */
    const Zr2dVertex line[2] = {vertex(300 * 16, 300 * 16, white), vertex(400 * 16, 300 * 16, white)};
    zr_2d_lines(f, line, 2);
    zr_frame_submit(f);
}

/* The atlas: 32 x 8 texels, each of its own color (red from the column, green from the row). */
static ZrImage *atlas() {
    ZrImage *image = zr_image_create(ctx, 32, 8);
    std::vector<uint8_t> texels(32 * 8 * 4);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 32; x++) {
            uint8_t *p = &texels[(y * 32 + x) * 4];
            p[0] = static_cast<uint8_t>(8 + x * 7);
            p[1] = static_cast<uint8_t>(16 + y * 29);
            p[2] = 200;
            p[3] = 128;
        }
    zr_image_update(image, texels.data());
    return image;
}

/* Two pieces of the atlas side by side, one texel per picture pixel: texels 4 to 11 at x 100 to
 * 108 and texels 12 to 19 at x 108 to 116, rows 1 to 6 at y 50 to 56. The second piece is given
 * with the span of one texel more, as the game's menus give theirs: at the original size the
 * rasteriser never reaches that texel. A third piece is the first one mirrored at x 130 to 138. */
static void draw_atlas(ZrImage *image) {
    ZrFrame *f = begin_black();
    ZrState state;
    zr_state_default(&state);
    state.texture.kind = ZR_TEXTURE_IMAGE;
    state.texture.image = image;
    state.texture_alpha = 0;
    state.texture_function = ZR_TFX_DECAL;
    zr_2d_set_state(f, &state);
    const uint32_t c = rgba(128, 128, 128, 128);
    sprite(f, 100 * 16, 50 * 16, 108 * 16, 56 * 16, c, 4 / 32.0f, 1 / 8.0f, 12 / 32.0f, 7 / 8.0f);
    sprite(f, 108 * 16, 50 * 16, 116 * 16, 56 * 16, c, 12 / 32.0f, 1 / 8.0f, 21 / 32.0f, 8 / 8.0f);
    sprite(f, 130 * 16, 50 * 16, 138 * 16, 56 * 16, c, 12 / 32.0f, 1 / 8.0f, 4 / 32.0f, 7 / 8.0f);
    /* A fourth piece half a picture pixel off the pixels, as the game's text is: x 150.5 to
     * 158.5 with texels 4 to 12, which the original shows on pixels 151 to 158. */
    sprite(f, 150 * 16 + 8, 50 * 16, 158 * 16 + 8, 56 * 16, c, 4 / 32.0f, 1 / 8.0f, 12 / 32.0f, 7 / 8.0f);
    zr_frame_submit(f);
}

/* The texel column and row a pixel shows, or false when it shows none of the atlas. */
static bool texel_of(const uint8_t *p, int *x, int *y) {
    if (p[2] != 200 || (p[0] - 8) % 7 != 0 || (p[1] - 16) % 29 != 0)
        return false;
    *x = (p[0] - 8) / 7;
    *y = (p[1] - 16) / 29;
    return true;
}

/* A sheet of 64 by 64 texels whose texel (x, y) is red x, green y and blue 200. */
static ZrImage *sheet() {
    ZrImage *image = zr_image_create(ctx, 64, 64);
    std::vector<uint8_t> texels(64 * 64 * 4);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            uint8_t *p = &texels[(y * 64 + x) * 4];
            p[0] = static_cast<uint8_t>(x);
            p[1] = static_cast<uint8_t>(y);
            p[2] = 200;
            p[3] = 128;
        }
    zr_image_update(image, texels.data());
    return image;
}

/* A frame of a sprite sheet as the battle arrows draw theirs: 36 by 50 pixels at (200, 100) with
 * the span of one texel more each way, texels 0 to 37 and 0 to 51. The original's last pixels
 * reach texel 35.97 and 49.98 and show texels 35 and 49, never the column and the row of the
 * next frames. */
static void draw_sheet_frame(ZrImage *image) {
    ZrFrame *f = begin_black();
    ZrState state;
    zr_state_default(&state);
    state.texture.kind = ZR_TEXTURE_IMAGE;
    state.texture.image = image;
    state.texture_alpha = 0;
    state.texture_function = ZR_TFX_DECAL;
    zr_2d_set_state(f, &state);
    sprite(f, 200 * 16, 100 * 16, 236 * 16, 150 * 16, rgba(128, 128, 128, 128), 0, 0, 37 / 64.0f, 51 / 64.0f);
    zr_frame_submit(f);
}

/* A picture whose left half is black and right half white from x 200, captured, then the capture
 * drawn over black one picture pixel to the right. */
static void draw_offset_copy() {
    ZrFrame *f = begin_black();
    sprite(f, 200 * 16, 0, ZR_GAME_WIDTH * 16, ZR_GAME_HEIGHT * 16, rgba(255, 255, 255, 128));
    zr_target_capture(f, 1);
    zr_clear(f, 1, 1, rgba(0, 0, 0, 0));
    ZrState state;
    zr_state_default(&state);
    state.texture_function = ZR_TFX_DECAL;
    state.texture_alpha = 0;
    ZrFxRect rect = {16, 0, (ZR_GAME_WIDTH + 1) * 16, ZR_GAME_HEIGHT * 16, 0, 0, 1, 1, rgba(128, 128, 128, 128), 0};
    zr_fx_draw_capture_rects(f, 1, &state, &rect, 1);
    zr_frame_submit(f);
}

/* The game's own reads of its picture (zr_target_read): the whole picture and a part of it hold, for
 * each picture pixel, the target pixel that zr_target_pixel names, byte for byte. The picture is
 * tiled with the sheet at one texel per picture pixel, so that a pixel taken one column or row
 * aside shows another color wherever a texel begins. space is the picture's width in its units. */
static void check_game_read(ZrImage *image, int space) {
    ZrFrame *f = begin_black();
    ZrState state;
    zr_state_default(&state);
    state.texture.kind = ZR_TEXTURE_IMAGE;
    state.texture.image = image;
    state.texture_alpha = 0;
    state.texture_function = ZR_TFX_DECAL;
    zr_2d_set_state(f, &state);
    const int left = (space - ZR_GAME_WIDTH) / 2;
    for (int y = 0; y < ZR_GAME_HEIGHT; y += 64)
        for (int x = -((left + 63) / 64) * 64; x < ZR_GAME_WIDTH + left; x += 64)
            sprite(f, x * 16, y * 16, (x + 64) * 16, (y + 64) * 16, rgba(128, 128, 128, 128));
    zr_frame_submit(f);
    const Picture p = read_frame();
    const int parts[][4] = {{0, 0, space, ZR_GAME_HEIGHT}, {37, 21, 200, 101}, {space - 1, ZR_GAME_HEIGHT - 1, 1, 1}};
    for (const int *r : parts) {
        std::vector<uint8_t> read(static_cast<size_t>(r[2]) * r[3] * 4);
        ZTEST_CHECK_EQ(zr_target_read(ctx, r[0], r[1], r[2], r[3], read.data()), Z_OK);
        int wrong = 0;
        for (int y = 0; y < r[3]; y++)
            for (int x = 0; x < r[2]; x++) {
                const int tx = zr_target_pixel(r[0] + x, space, p.width);
                const int ty = zr_target_pixel(r[1] + y, ZR_GAME_HEIGHT, p.height);
                if (std::memcmp(&read[(static_cast<size_t>(y) * r[2] + x) * 4], p.at(tx, ty), 4) != 0 && wrong++ < 4)
                    std::fprintf(stderr, "  read: point (%d,%d) is not target pixel (%d,%d)\n", r[0] + x, r[1] + y, tx,
                                 ty);
            }
        ZTEST_CHECK_EQ(wrong, 0);
    }
}

/* The first and the last lit column of a row between x0 and x1, or -1 for none. */
static void lit_run(const Picture &p, int y, int x0, int x1, int *first, int *last) {
    *first = *last = -1;
    for (int x = x0; x < x1; x++) {
        if (p.lit(x, y)) {
            if (*first < 0)
                *first = x;
            *last = x;
        }
    }
}

/* A capture of a 21:9 picture drawn back over the original's rectangle from -0.5 to 511.5 with
 * ZR_ANCHOR_COVER, as the scan line interpolation of Episode I draws it: the rectangle covers the
 * whole wide picture, so a stripe beyond the original's picture on each side lands on its own
 * columns again (with the frame's anchor in the middle it landed narrowed into the middle 512
 * units). lines is 0 for the original size. */
static void check_wide_copy(int lines, ZrImage *frame_sheet) {
    ZrPresentOptions present = {
        ZR_SCALE_FIT, ZR_PRESENT_LINEAR, ZR_VSYNC_OFF, ZR_ASPECT_4_3, ZR_LINE_BLEND_GAME, 0, 0, 0, 0};
    present.picture_width = zr_picture_width_for(64, 27);
    zr_context_set_present(ctx, &present);
    int w = 0, h = 0;
    if (lines > 0)
        zr_resolution_for_lines(lines, &w, &h);
    zr_context_set_resolution(ctx, w, h);
    const uint32_t white = rgba(255, 255, 255, 128);
    /* Stripes from -150 to -50 and from 600 to 680 of the original picture's units. */
    ZrFrame *f = begin_black();
    sprite(f, -150 * 16, 0, -50 * 16, ZR_GAME_HEIGHT * 16, white);
    sprite(f, 600 * 16, 0, 680 * 16, ZR_GAME_HEIGHT * 16, white);
    zr_frame_submit(f);
    const Picture before = read_frame();
    f = begin_black();
    sprite(f, -150 * 16, 0, -50 * 16, ZR_GAME_HEIGHT * 16, white);
    sprite(f, 600 * 16, 0, 680 * 16, ZR_GAME_HEIGHT * 16, white);
    zr_target_capture(f, 1);
    zr_clear(f, 1, 1, rgba(0, 0, 0, 0));
    ZrState state;
    zr_state_default(&state);
    state.texture_function = ZR_TFX_DECAL;
    state.texture_alpha = 0;
    state.anchor = ZR_ANCHOR_COVER;
    ZrFxRect rect = {-8, 0, ZR_GAME_WIDTH * 16 - 8, ZR_GAME_HEIGHT * 16, 0, 0, 1, 1, rgba(128, 128, 128, 128), 0};
    zr_fx_draw_capture_rects(f, 1, &state, &rect, 1);
    zr_frame_submit(f);
    const Picture after = read_frame();
    ZTEST_CHECK(after.width == before.width && after.height == before.height);
    ZTEST_CHECK(before.width > before.height * ZR_GAME_WIDTH / ZR_GAME_HEIGHT);
    std::printf("21:9 copy at %d x %d\n", after.width, after.height);
    /* Half a unit of the rectangle's place and one pixel of rounding. */
    const int slack = after.width / present.picture_width + 1;
    const int row = after.height / 2;
    for (int side = 0; side < 2; side++) {
        const int x0 = side == 0 ? 0 : after.width / 2, x1 = side == 0 ? after.width / 2 : after.width;
        int first_before, last_before, first_after, last_after;
        lit_run(before, row, x0, x1, &first_before, &last_before);
        lit_run(after, row, x0, x1, &first_after, &last_after);
        if (std::abs(first_after - first_before) > slack || std::abs(last_after - last_before) > slack)
            std::fprintf(stderr, "  stripe %d: columns %d to %d, copied to %d to %d\n", side, first_before, last_before,
                         first_after, last_after);
        ZTEST_CHECK(first_before >= 0 && first_after >= 0);
        ZTEST_CHECK(std::abs(first_after - first_before) <= slack);
        ZTEST_CHECK(std::abs(last_after - last_before) <= slack);
    }
    check_game_read(frame_sheet, present.picture_width);
    present.picture_width = 0;
    zr_context_set_present(ctx, &present);
    zr_context_set_resolution(ctx, ZR_RESOLUTION_ORIGINAL, ZR_RESOLUTION_ORIGINAL);
}

/* The checks of one size: lines is 0 for the original. */
static void check_size(int lines, ZrImage *image, ZrImage *frame_sheet) {
    int want_w = ZR_GAME_WIDTH, want_h = ZR_GAME_HEIGHT;
    if (lines > 0)
        zr_resolution_for_lines(lines, &want_w, &want_h);
    zr_context_set_resolution(ctx, lines > 0 ? want_w : 0, lines > 0 ? want_h : 0);
    std::printf("size %d x %d\n", want_w, want_h);

    draw_edges();
    Picture p = read_frame();
    ZTEST_CHECK_EQ(p.width, want_w);
    ZTEST_CHECK_EQ(p.height, want_h);
    int w = 0, h = 0;
    zr_context_resolution(ctx, &w, &h);
    ZTEST_CHECK(w == want_w && h == want_h);
    /* The edge at 100.5 lands on the first target pixel whose sample lies past it. */
    const int edge = border(1608, p.width, ZR_GAME_WIDTH);
    const int sprite_row = (border(1600, p.height, ZR_GAME_HEIGHT) + border(2400, p.height, ZR_GAME_HEIGHT)) / 2;
    const int tri_row = (border(3200, p.height, ZR_GAME_HEIGHT) + border(4000, p.height, ZR_GAME_HEIGHT)) / 2;
    ZTEST_CHECK(!p.lit(edge - 1, sprite_row) && p.lit(edge, sprite_row));
    ZTEST_CHECK(!p.lit(edge - 1, tri_row) && p.lit(edge, tri_row));
    if (lines > 0) {
        /* An enlarged picture would start at the block of picture pixel 101. */
        const int enlarged = border(101 * 16, p.width, ZR_GAME_WIDTH);
        if (enlarged != edge)
            ZTEST_CHECK(p.lit(enlarged - 1, sprite_row));
    }
    /* The line: one picture pixel wide, so about height / 448 rows, and at least one. */
    int line_rows = 0;
    const int line_x = border(350 * 16, p.width, ZR_GAME_WIDTH);
    for (int y = 0; y < p.height; y++)
        line_rows += p.lit(line_x, y) ? 1 : 0;
    const double expected_rows = std::max(1.0, static_cast<double>(p.height) / ZR_GAME_HEIGHT);
    ZTEST_CHECK(std::fabs(line_rows - expected_rows) <= 1.0 && line_rows >= 1);
    /* The game's read-back stays in picture units: pixel 99 is outside, 102 inside. */
    uint8_t four[16];
    ZTEST_CHECK_EQ(zr_target_read(ctx, 99, 120, 4, 1, four), Z_OK);
    ZTEST_CHECK(four[0] == 0 && four[12] == 255);

    /* The atlas pieces: every target pixel of the pieces shows the texel of its picture pixel. */
    draw_atlas(image);
    p = read_frame();
    int wrong = 0, gaps = 0;
    for (int piece = 0; piece < 3; piece++) {
        const int x0 = piece == 0 ? 100 : piece == 1 ? 130 : 151, x1 = piece == 0 ? 116 : piece == 1 ? 138 : 159;
        for (int ty = border(50 * 16, p.height, ZR_GAME_HEIGHT); ty < border(56 * 16, p.height, ZR_GAME_HEIGHT); ty++) {
            for (int tx = border(x0 * 16, p.width, ZR_GAME_WIDTH); tx < border(x1 * 16, p.width, ZR_GAME_WIDTH); tx++) {
                const int px = static_cast<int>(std::floor(tx * static_cast<double>(ZR_GAME_WIDTH) / p.width + 1e-9));
                const int py = static_cast<int>(std::floor(ty * static_cast<double>(ZR_GAME_HEIGHT) / p.height + 1e-9));
                const int want_x = piece == 0 ? 4 + (px - 100) : piece == 1 ? 12 - (px - 130) : px - 147;
                const int want_y = 1 + (py - 50);
                int tx_, ty_;
                if (!texel_of(p.at(tx, ty), &tx_, &ty_)) {
                    if (gaps++ < 4)
                        std::fprintf(stderr, "  no texel at target (%d,%d)\n", tx, ty);
                } else if (tx_ != want_x || ty_ != want_y) {
                    if (wrong++ < 4)
                        std::fprintf(stderr, "  target (%d,%d) shows texel (%d,%d), expected (%d,%d)\n", tx, ty, tx_,
                                     ty_, want_x, want_y);
                }
            }
        }
    }
    ZTEST_CHECK_EQ(gaps, 0);
    ZTEST_CHECK_EQ(wrong, 0);
    /* Nothing of the half-pixel piece outside the picture pixels the original covered. */
    int outside = 0;
    const int mid = (border(50 * 16, p.height, ZR_GAME_HEIGHT) + border(56 * 16, p.height, ZR_GAME_HEIGHT)) / 2;
    for (int tx = border(148 * 16, p.width, ZR_GAME_WIDTH); tx < border(151 * 16, p.width, ZR_GAME_WIDTH); tx++)
        outside += p.lit(tx, mid) ? 1 : 0;
    for (int tx = border(159 * 16, p.width, ZR_GAME_WIDTH); tx < border(162 * 16, p.width, ZR_GAME_WIDTH); tx++)
        outside += p.lit(tx, mid) ? 1 : 0;
    ZTEST_CHECK_EQ(outside, 0);

    /* The sheet frame: every target pixel shows the texel of its picture pixel. */
    draw_sheet_frame(frame_sheet);
    p = read_frame();
    wrong = 0;
    for (int ty = border(100 * 16, p.height, ZR_GAME_HEIGHT); ty < border(150 * 16, p.height, ZR_GAME_HEIGHT); ty++)
        for (int tx = border(200 * 16, p.width, ZR_GAME_WIDTH); tx < border(236 * 16, p.width, ZR_GAME_WIDTH); tx++) {
            const int px = static_cast<int>(std::floor(tx * static_cast<double>(ZR_GAME_WIDTH) / p.width + 1e-9));
            const int py = static_cast<int>(std::floor(ty * static_cast<double>(ZR_GAME_HEIGHT) / p.height + 1e-9));
            const uint8_t *q = p.at(tx, ty);
            if (q[2] != 200 || q[0] != px - 200 || q[1] != py - 100) {
                if (wrong++ < 4)
                    std::fprintf(stderr, "  sheet: target (%d,%d) shows (%d,%d,%d), expected texel (%d,%d)\n", tx, ty,
                                 q[0], q[1], q[2], px - 200, py - 100);
            }
        }
    ZTEST_CHECK_EQ(wrong, 0);

    check_game_read(frame_sheet, ZR_GAME_WIDTH);

    /* The copy one picture pixel aside: its edge moves from x 200 to 201, which is about
     * width / 512 target pixels. */
    draw_offset_copy();
    p = read_frame();
    const int row = p.height / 2;
    int first_lit = -1;
    for (int x = 0; x < p.width && first_lit < 0; x++)
        if (p.lit(x, row))
            first_lit = x;
    const int expected = border(201 * 16, p.width, ZR_GAME_WIDTH);
    if (std::abs(first_lit - expected) > 1)
        std::fprintf(stderr, "  the copied edge is at %d, expected %d\n", first_lit, expected);
    ZTEST_CHECK(std::abs(first_lit - expected) <= 1);

    /* The debug views and the pick at this size. */
    zr_views_keep_frames(ctx, 2);
    draw_edges();
    ZrViewPick pick;
    ZTEST_CHECK_EQ(zr_views_pick(ctx, 150, 120, &pick), Z_OK);
    ZTEST_CHECK_EQ(pick.draw, 0);
    ZTEST_CHECK_EQ(zr_views_pick(ctx, 50, 120, &pick), Z_OK);
    ZTEST_CHECK_EQ(pick.draw, -1);
    ZrViewSettings st;
    zr_views_get(ctx, &st);
    st.mode = ZR_VIEW_WIREFRAME;
    zr_views_set(ctx, &st);
    Picture v = read_frame(ZR_SOURCE_VIEW);
    ZTEST_CHECK(v.width == p.width && v.height == p.height);
    st.mode = ZR_VIEW_NORMAL;
    zr_views_set(ctx, &st);
}

static bool run_backend(const std::string &backend) {
    ZrContextDesc desc = {};
    desc.backend = backend == "vulkan" ? ZR_GPU_BACKEND_VULKAN : ZR_GPU_BACKEND_DEFAULT;
    desc.window_width = 1920;
    desc.window_height = 1080;
    ctx = zr_context_create(&desc);
    if (!ctx)
        return false;
    ZrGpuInfo info;
    zr_gpu_get_info(zr_context_gpu(ctx), &info);
    std::printf("device: %s (%s)\n", info.adapter, info.backend);
    ZrImage *image = atlas();
    ZrImage *frame_sheet = sheet();

    /* The original picture before any other size, and again after one. */
    draw_edges();
    Picture before = read_frame();
    ZTEST_CHECK(before.width == ZR_GAME_WIDTH && before.height == ZR_GAME_HEIGHT);
    ZTEST_CHECK(!before.lit(100, 120) && before.lit(101, 120));

    const int sizes[] = {0, 240, 480, 720, 1080, 1440, 2160};
    for (int lines : sizes)
        check_size(lines, image, frame_sheet);
    check_wide_copy(0, frame_sheet);
    check_wide_copy(1080, frame_sheet);
    /* Sizes that are not of the list: a window of odd proportions with the picture stretched. */
    ZrPresentOptions present = {ZR_SCALE_STRETCH, ZR_PRESENT_LINEAR, ZR_VSYNC_OFF, ZR_ASPECT_4_3, ZR_LINE_BLEND_GAME, 0, 0, 0, 0};
    zr_context_set_present(ctx, &present);
    zr_context_resize(ctx, 1001, 777);
    zr_context_set_resolution(ctx, ZR_RESOLUTION_WINDOW, ZR_RESOLUTION_WINDOW);
    draw_edges();
    int w = 0, h = 0;
    zr_context_resolution(ctx, &w, &h);
    ZTEST_CHECK(w == 1001 && h == 777);
    Picture odd = read_frame();
    const int edge = border(1608, odd.width, ZR_GAME_WIDTH);
    const int row = (border(1600, odd.height, ZR_GAME_HEIGHT) + border(2400, odd.height, ZR_GAME_HEIGHT)) / 2;
    ZTEST_CHECK(!odd.lit(edge - 1, row) && odd.lit(edge, row));
    /* The window followed: a resize gives the next frame the new size. */
    present.scale_mode = ZR_SCALE_FIT;
    zr_context_set_present(ctx, &present);
    zr_context_resize(ctx, 1280, 720);
    draw_edges();
    zr_context_resolution(ctx, &w, &h);
    ZTEST_CHECK(w == 960 && h == 720);

    /* The fallback: a size the card refuses gives the original and is not tried again. */
    ztest_setenv("ZOHAR_GPU_TARGET_LIMIT", "1000000");
    zr_context_set_resolution(ctx, 1440, 1080);
    draw_edges();
    zr_context_resolution(ctx, &w, &h);
    ZTEST_CHECK(w == ZR_GAME_WIDTH && h == ZR_GAME_HEIGHT);
    Picture fallback = read_frame();
    ZTEST_CHECK(!fallback.lit(100, 120) && fallback.lit(101, 120));
    draw_edges();
    zr_context_resolution(ctx, &w, &h);
    ZTEST_CHECK(w == ZR_GAME_WIDTH && h == ZR_GAME_HEIGHT);
    zr_context_set_resolution(ctx, 960, 720); /* below the limit */
    draw_edges();
    zr_context_resolution(ctx, &w, &h);
    ZTEST_CHECK(w == 960 && h == 720);
    ztest_unsetenv("ZOHAR_GPU_TARGET_LIMIT");

    /* Back at the original size the picture is the one from before. */
    zr_context_set_resolution(ctx, ZR_RESOLUTION_ORIGINAL, ZR_RESOLUTION_ORIGINAL);
    draw_edges();
    Picture after = read_frame();
    ZTEST_CHECK(after.width == ZR_GAME_WIDTH && after.height == ZR_GAME_HEIGHT);
    ZTEST_CHECK(after.rgba == before.rgba);

    zr_image_destroy(image);
    zr_image_destroy(frame_sheet);
    zr_context_destroy(ctx);
    return true;
}

int main(int argc, char **argv) {
    zlog_add_console_sink();
    pure_functions();
    std::string backend = argc > 2 ? argv[2] : "default";
    if (!run_backend(backend)) {
        std::printf("no device for backend '%s', skipped\n", backend.c_str());
        return 77;
    }
    ZTEST_END();
}
