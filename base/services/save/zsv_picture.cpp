#include "zohar/zsv_picture.h"

#include "zohar/zlog.h"

#include <xxhash.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

/* The coder of the pictures: stb's, kept to this file (the program and the tools have their own copies). */
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace {

/* The section's head: width, height and the companion's hash. */
const size_t kHeadSize = 24;
const int kMaxDecodedSide = 4096;

void put_u32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++)
        p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t get_u32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void companion_hash(const void *companion, uint32_t size, uint8_t out[16]) {
    XXH128_canonical_t hash;
    XXH128_canonicalFromHash(&hash, XXH3_128bits(companion, companion ? size : 0));
    std::memcpy(out, hash.digest, 16);
}

/* The sRGB curve as area.wgsl has it: 8-bit levels to linear light, and linear light (in 4096 steps)
 * back to levels. */
struct Curve {
    float to_linear[256];
    uint8_t to_level[4097];
    Curve() {
        for (int i = 0; i < 256; i++) {
            const double c = i / 255.0;
            to_linear[i] = static_cast<float>(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
        }
        for (int i = 0; i <= 4096; i++) {
            const double x = i / 4096.0;
            const double c = x <= 0.0031308 ? x * 12.92 : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
            to_level[i] = static_cast<uint8_t>(std::clamp(c * 255.0 + 0.5, 0.0, 255.0));
        }
    }
};

const Curve &curve() {
    static const Curve c;
    return c;
}

/* The weights of the source pixels under each of count pixels that cover source pixels along a side:
 * pixel i covers [i * ratio, (i + 1) * ratio). */
struct Span {
    int first = 0;
    std::vector<float> weights;
};

std::vector<Span> spans(int source, int count) {
    std::vector<Span> out(static_cast<size_t>(count));
    const double ratio = static_cast<double>(source) / count;
    for (int i = 0; i < count; i++) {
        const double lo = i * ratio, hi = (i + 1) * ratio;
        Span &span = out[static_cast<size_t>(i)];
        span.first = static_cast<int>(std::floor(lo));
        const int last = std::min(source - 1, static_cast<int>(std::ceil(hi)) - 1);
        for (int p = span.first; p <= last; p++)
            span.weights.push_back(
                static_cast<float>((std::min(hi, p + 1.0) - std::max(lo, static_cast<double>(p))) / ratio));
    }
    return out;
}

/* The area filter of area.wgsl on the processor: a picture brought down to width x height, colours
 * averaged in linear light. */
std::vector<uint8_t> area_fit(const uint8_t *rgba, int w, int h, int width, int height) {
    const Curve &k = curve();
    const std::vector<Span> xs = spans(w, width), ys = spans(h, height);
    std::vector<float> rows(static_cast<size_t>(width) * h * 3);
    for (int y = 0; y < h; y++) {
        const uint8_t *in = rgba + static_cast<size_t>(y) * w * 4;
        float *out = &rows[static_cast<size_t>(y) * width * 3];
        for (int x = 0; x < width; x++) {
            const Span &span = xs[static_cast<size_t>(x)];
            float r = 0, g = 0, b = 0;
            for (size_t i = 0; i < span.weights.size(); i++) {
                const uint8_t *p = in + static_cast<size_t>(span.first + static_cast<int>(i)) * 4;
                r += k.to_linear[p[0]] * span.weights[i];
                g += k.to_linear[p[1]] * span.weights[i];
                b += k.to_linear[p[2]] * span.weights[i];
            }
            out[x * 3] = r;
            out[x * 3 + 1] = g;
            out[x * 3 + 2] = b;
        }
    }
    std::vector<uint8_t> result(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; y++) {
        const Span &span = ys[static_cast<size_t>(y)];
        for (int x = 0; x < width; x++) {
            float c[3] = {0, 0, 0};
            for (size_t i = 0; i < span.weights.size(); i++) {
                const float *p = &rows[(static_cast<size_t>(span.first + static_cast<int>(i)) * width + x) * 3];
                for (int ch = 0; ch < 3; ch++)
                    c[ch] += p[ch] * span.weights[i];
            }
            uint8_t *out = &result[(static_cast<size_t>(y) * width + x) * 4];
            for (int ch = 0; ch < 3; ch++)
                out[ch] = k.to_level[static_cast<int>(std::clamp(c[ch], 0.0f, 1.0f) * 4096.0f + 0.5f)];
            out[3] = 255;
        }
    }
    return result;
}

void append(void *context, void *data, int size) {
    auto *out = static_cast<std::vector<uint8_t> *>(context);
    const uint8_t *bytes = static_cast<const uint8_t *>(data);
    out->insert(out->end(), bytes, bytes + size);
}

} // namespace

struct ZsvPicture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    uint8_t companion[16] = {};
    /* The section's bytes, made by the coder's thread for a picture taken. */
    std::vector<uint8_t> section;
    std::thread coder;
    bool coded = false;

    void code() {
        section.assign(kHeadSize, 0);
        put_u32(section.data(), static_cast<uint32_t>(width));
        put_u32(section.data() + 4, static_cast<uint32_t>(height));
        std::memcpy(section.data() + 8, companion, 16);
        if (!stbi_write_jpg_to_func(append, &section, width, height, 4, rgba.data(), ZSV_PICTURE_QUALITY))
            section.clear();
    }
    void wait() {
        if (coder.joinable())
            coder.join();
    }
};

static ZsvPicture *picture_start(std::vector<uint8_t> rgba, int width, int height, const void *companion,
                                 uint32_t companion_size, bool thread) {
    ZsvPicture *p = new ZsvPicture();
    p->width = width;
    p->height = height;
    p->rgba = std::move(rgba);
    companion_hash(companion, companion_size, p->companion);
    p->coded = true;
    if (thread) {
        try {
            p->coder = std::thread([p] { p->code(); });
            return p;
        } catch (...) {
        }
    }
    p->code();
    return p;
}

bool zsv_picture_size(ZrContext *c, const ZsvPictureShot *shot, int *width, int *height) {
    int w = 0, h = 0;
    if (!c || !shot || shot->space_width <= 0 || shot->space_height <= 0 ||
        zr_target_size(c, ZR_SOURCE_FRAME, 0, &w, &h) != Z_OK || h <= shot->space_height)
        return false;
    const double sx = static_cast<double>(w) / shot->space_width, sy = static_cast<double>(h) / shot->space_height;
    double pw = shot->shown_width * sx, ph = shot->shown_height * sy;
    const double longest = std::max(pw, ph), cap = static_cast<double>(ZSV_PICTURE_MAX_SIDE);
    if (longest > cap) {
        pw *= cap / longest;
        ph *= cap / longest;
    }
    const int rw = static_cast<int>(std::lround(pw)), rh = static_cast<int>(std::lround(ph));
    if (rw <= 0 || rh <= 0)
        return false;
    if (width)
        *width = rw;
    if (height)
        *height = rh;
    return true;
}

ZsvPicture *zsv_picture_take(ZrContext *c, const ZsvPictureShot *shot, const void *companion, uint32_t companion_size) {
    int width = 0, height = 0, w = 0, h = 0;
    if (!zsv_picture_size(c, shot, &width, &height) || zr_target_size(c, ZR_SOURCE_FRAME, 0, &w, &h) != Z_OK)
        return nullptr;
    const double sx = static_cast<double>(w) / shot->space_width, sy = static_cast<double>(h) / shot->space_height;
    const float rect[4] = {static_cast<float>(std::clamp(shot->x0 * sx, 0.0, static_cast<double>(w))),
                           static_cast<float>(std::clamp(shot->y0 * sy, 0.0, static_cast<double>(h))),
                           static_cast<float>(std::clamp(shot->x1 * sx, 0.0, static_cast<double>(w))),
                           static_cast<float>(std::clamp(shot->y1 * sy, 0.0, static_cast<double>(h)))};
    std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
    int result = zr_target_read_area(c, ZR_SOURCE_FRAME, rect, width, height, rgba.data());
    if (result != Z_OK) {
        zlog_write(zlog_channel("save"), ZLOG_WARN, "the picture of the save cannot be read (%d)", result);
        return nullptr;
    }
    for (size_t i = 3; i < rgba.size(); i += 4)
        rgba[i] = 255;
    return picture_start(std::move(rgba), width, height, companion, companion_size, true);
}

ZsvPicture *zsv_picture_from_pixels(const uint8_t *rgba, int width, int height, const void *companion,
                                    uint32_t companion_size) {
    if (!rgba || width <= 0 || height <= 0 || width > kMaxDecodedSide || height > kMaxDecodedSide)
        return nullptr;
    std::vector<uint8_t> pixels(rgba, rgba + static_cast<size_t>(width) * height * 4);
    for (size_t i = 3; i < pixels.size(); i += 4)
        pixels[i] = 255;
    return picture_start(std::move(pixels), width, height, companion, companion_size, false);
}

bool zsv_picture_section(ZsvPicture *p, const void *companion, uint32_t companion_size, ZsvSection *out) {
    if (!p || !out || !p->coded)
        return false;
    p->wait();
    uint8_t hash[16];
    companion_hash(companion, companion_size, hash);
    if (p->section.size() <= kHeadSize || std::memcmp(hash, p->companion, 16) != 0)
        return false;
    out->tag = ZSV_SECTION_PICTURE;
    out->data = p->section.data();
    out->size = static_cast<uint32_t>(p->section.size());
    return true;
}

ZsvPicture *zsv_picture_from_section(const void *data, uint32_t size, const void *companion, uint32_t companion_size,
                                     int fit_width, int fit_height) {
    const uint8_t *bytes = static_cast<const uint8_t *>(data);
    if (!bytes || size <= kHeadSize || size > (16u << 20))
        return nullptr;
    const uint32_t width = get_u32(bytes), height = get_u32(bytes + 4);
    uint8_t hash[16];
    companion_hash(companion, companion_size, hash);
    if (width == 0 || height == 0 || width > static_cast<uint32_t>(kMaxDecodedSide) ||
        height > static_cast<uint32_t>(kMaxDecodedSide) || std::memcmp(hash, bytes + 8, 16) != 0)
        return nullptr;
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(bytes + kHeadSize, static_cast<int>(size - kHeadSize), &w, &h, &channels) ||
        w != static_cast<int>(width) || h != static_cast<int>(height))
        return nullptr;
    stbi_uc *decoded =
        stbi_load_from_memory(bytes + kHeadSize, static_cast<int>(size - kHeadSize), &w, &h, &channels, 4);
    if (!decoded)
        return nullptr;
    ZsvPicture *p = new ZsvPicture();
    std::memcpy(p->companion, hash, 16);
    if (fit_width > 0 && fit_height > 0 && (w > fit_width || h > fit_height)) {
        p->rgba = area_fit(decoded, w, h, std::min(w, fit_width), std::min(h, fit_height));
        p->width = std::min(w, fit_width);
        p->height = std::min(h, fit_height);
    } else {
        p->rgba.assign(decoded, decoded + static_cast<size_t>(w) * h * 4);
        p->width = w;
        p->height = h;
    }
    stbi_image_free(decoded);
    return p;
}

ZsvPicture *zsv_picture_load(ZsvStore *s, int slot, const void *companion, uint32_t companion_size, int fit_width,
                             int fit_height) {
    if (!s)
        return nullptr;
    /* One read for a picture of the usual size, a second for a larger one. */
    uint32_t size = 0;
    std::vector<uint8_t> data(1u << 20);
    int result = zsv_slot_section(s, slot, ZSV_SECTION_PICTURE, data.data(), static_cast<uint32_t>(data.size()), &size);
    if (result == Z_ERROR_RANGE && size > 0) {
        data.resize(size);
        result = zsv_slot_section(s, slot, ZSV_SECTION_PICTURE, data.data(), size, &size);
    }
    if (result != Z_OK)
        return nullptr;
    return zsv_picture_from_section(data.data(), size, companion, companion_size, fit_width, fit_height);
}

const uint8_t *zsv_picture_pixels(const ZsvPicture *p, int *width, int *height) {
    if (!p)
        return nullptr;
    if (width)
        *width = p->width;
    if (height)
        *height = p->height;
    return p->rgba.data();
}

void zsv_picture_free(ZsvPicture *p) {
    if (!p)
        return;
    p->wait();
    delete p;
}

bool zsv_jpeg_info(const void *data, size_t size, int *width, int *height) {
    if (!data || size < 2 || size > static_cast<size_t>(std::numeric_limits<int>::max()))
        return false;
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(static_cast<const stbi_uc *>(data), static_cast<int>(size), &w, &h, &channels))
        return false;
    if (w <= 0 || h <= 0 || w > kMaxDecodedSide || h > kMaxDecodedSide)
        return false;
    if (width)
        *width = w;
    if (height)
        *height = h;
    return true;
}

uint8_t *zsv_jpeg_decode_rgba(const void *data, size_t size, int fit_width, int fit_height, int *width, int *height) {
    if (!data || size < 2 || size > static_cast<size_t>(std::numeric_limits<int>::max()))
        return nullptr;
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(static_cast<const stbi_uc *>(data), static_cast<int>(size), &w, &h, &channels))
        return nullptr;
    if (w <= 0 || h <= 0 || w > kMaxDecodedSide || h > kMaxDecodedSide)
        return nullptr;
    stbi_uc *decoded =
        stbi_load_from_memory(static_cast<const stbi_uc *>(data), static_cast<int>(size), &w, &h, &channels, 4);
    if (!decoded)
        return nullptr;
    int out_w = w, out_h = h;
    uint8_t *out = nullptr;
    if (fit_width > 0 && fit_height > 0 && (w > fit_width || h > fit_height)) {
        out_w = std::min(w, fit_width);
        out_h = std::min(h, fit_height);
        std::vector<uint8_t> fitted = area_fit(decoded, w, h, out_w, out_h);
        stbi_image_free(decoded);
        out = static_cast<uint8_t *>(std::malloc(fitted.size()));
        if (!out)
            return nullptr;
        std::memcpy(out, fitted.data(), fitted.size());
    } else {
        const size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
        out = static_cast<uint8_t *>(std::malloc(bytes));
        if (!out) {
            stbi_image_free(decoded);
            return nullptr;
        }
        std::memcpy(out, decoded, bytes);
        stbi_image_free(decoded);
    }
    if (width)
        *width = out_w;
    if (height)
        *height = out_h;
    return out;
}

void zsv_jpeg_free(uint8_t *rgba) {
    std::free(rgba);
}
