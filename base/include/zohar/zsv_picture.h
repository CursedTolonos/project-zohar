/* The picture of a save: a sharper copy of what the game's own small thumbnail shows.
 *
 * The games keep a small picture of the moment of saving inside their save block (Episode I 128 x 112,
 * Episode II 88 x 77, as the console stored them), which looks soft at a raised internal resolution.
 * The block and its thumbnail stay as they are, so that saves still go to and from the console's
 * formats. The sharper picture is kept beside the block, in the slot file's section
 * ZSV_SECTION_PICTURE (zsv.h), and a save screen draws it in place of the small one while the internal
 * resolution is above the original's.
 *
 * A picture is taken from the frame the game takes its own thumbnail from, at the internal
 * resolution (anti-aliasing and supersampling included), brought down by the area filter to the size
 * the save screens draw it at, at most ZSV_PICTURE_MAX_SIDE pixels on its long side, and coded as JPEG.
 * It is tied to the game's own thumbnail it was taken with (its "companion": the thumbnail's bytes in
 * the block), so that it is written only with that block and drawn only beside that thumbnail.
 *
 * The section holds: the width and the height (32 bits each, little-endian), the XXH3-128 hash of the
 * companion in canonical byte order, then the picture as a JPEG file.
 *
 * Calls are for one thread at a time per picture; a picture taken codes itself on a thread of its
 * own, which zsv_picture_section and zsv_picture_free wait for. */
#ifndef ZOHAR_ZSV_PICTURE_H
#define ZOHAR_ZSV_PICTURE_H

#include "zohar/zbase.h"
#include "zohar/zr.h"
#include "zohar/zsv.h"

ZOHAR_EXTERN_C_BEGIN

enum { ZSV_PICTURE_MAX_SIDE = 640, ZSV_PICTURE_QUALITY = 90 };

/* What a game's save screens show of the frame. The drawing space is the frame in the game's own units
 * (512 x 448 for the original picture, wider for a wide one, whatever the internal resolution); the
 * part is the rectangle of it the game's thumbnail shows, and the shown size the size in the same
 * units that the save screens draw that part at. */
typedef struct ZsvPictureShot {
    int space_width, space_height;
    float x0, y0, x1, y1;
    float shown_width, shown_height;
} ZsvPictureShot;

typedef struct ZsvPicture ZsvPicture;

/* The size in pixels that the save screens draw the shot's part at the context's internal resolution,
 * at most ZSV_PICTURE_MAX_SIDE on its long side. False when the internal resolution is not above the
 * drawing space's: there the game's own thumbnail is drawn, as on the console. */
bool zsv_picture_size(ZrContext *c, const ZsvPictureShot *shot, int *width, int *height);
/* Takes the picture of the shot from the last frame drawn (ZR_SOURCE_FRAME), tied to the companion's
 * bytes. Null when zsv_picture_size is false or the frame cannot be read. */
ZsvPicture *zsv_picture_take(ZrContext *c, const ZsvPictureShot *shot, const void *companion, uint32_t companion_size);
/* A picture made from pixels (RGBA rows from the top), coded as one taken is: for tests and tools. */
ZsvPicture *zsv_picture_from_pixels(const uint8_t *rgba, int width, int height, const void *companion,
                                    uint32_t companion_size);
/* The section to write beside a block whose thumbnail bytes are companion: true and *out set when the
 * picture was taken with those bytes; out points into the picture, valid while it lives. */
bool zsv_picture_section(ZsvPicture *p, const void *companion, uint32_t companion_size, ZsvSection *out);
/* Reads the picture of a slot (zsv_slot_section) and decodes it. Null when the slot has none, it is
 * damaged, or it was not taken with the companion's bytes. A picture larger than fit_width x fit_height
 * is brought down to that size by the area filter; 0 for either leaves it as it is. */
ZsvPicture *zsv_picture_load(ZsvStore *s, int slot, const void *companion, uint32_t companion_size, int fit_width,
                             int fit_height);
/* The same from a section's bytes. */
ZsvPicture *zsv_picture_from_section(const void *data, uint32_t size, const void *companion, uint32_t companion_size,
                                     int fit_width, int fit_height);
/* The picture's pixels: RGBA rows from the top, alpha 255. */
const uint8_t *zsv_picture_pixels(const ZsvPicture *p, int *width, int *height);
void zsv_picture_free(ZsvPicture *p);

/* Probes a JPEG image in memory for its pixel dimensions (at most 4096 on each side).
 * Returns true when valid and stores *width and *height. */
bool zsv_jpeg_info(const void *data, size_t size, int *width, int *height);
/* Decodes a JPEG image (baseline, progressive, grayscale or YCbCr) into a newly allocated
 * RGBA buffer (4 bytes per pixel, alpha 255). When fit_width > 0 and fit_height > 0 and either
 * dimension exceeds them, the picture is scaled down to fit within fit_width x fit_height.
 * Release with zsv_jpeg_free(). Returns null on invalid or unsupported input. */
uint8_t *zsv_jpeg_decode_rgba(const void *data, size_t size, int fit_width, int fit_height, int *width, int *height);
void zsv_jpeg_free(uint8_t *rgba);

ZOHAR_EXTERN_C_END

#endif
