#ifndef INCLUDE_MAIN_XGL_JPEG_H
#define INCLUDE_MAIN_XGL_JPEG_H

#include <stddef.h>

#include "shared.h"

/* The game's baseline JPEG decoder and encoder (src/main/xgl_jpeg.c). */

/* Chroma sampling of an encoded picture: 4:4:4, 4:2:2 or 4:2:0. */
typedef enum JpegSamplingMode { JPEG_SAMPLING_444, JPEG_SAMPLING_422, JPEG_SAMPLING_420 } JpegSamplingMode;

/* JpegDecodeControl.scaleMode: which color scale percentages apply. */
#define JPEG_SCALE_NONE 0
#define JPEG_SCALE_YUV 1
#define JPEG_SCALE_RGB 2
/* JpegDecodeControl.pixelFormat bit 0: 16-bit destination (5 bits per channel, red in the
 * low bits) instead of the 32-bit one. */
#define JPEG_PIXEL_FORMAT_RGB555 1

typedef struct JpegImageDimensions {
    short width;
    short height;
} JpegImageDimensions;

/*
 * The request of the decoder.
 *
 * decodedBuffer is the caller's pixel buffer. The picture is stored in rows of the picture's
 * own width, without padding between rows:
 *   32-bit form: 4 bytes per pixel in the order red, green, blue, alpha. Alpha is always 0.
 *   16-bit form: one 16-bit word per pixel in the host's byte order,
 *                red >> 3 | (green >> 3) << 5 | (blue >> 3) << 10.
 * The decoder stores whole coded units of 8 or 16 rows. A picture whose height is not a
 * multiple of its unit height gets up to 15 more rows past the last one, so the buffer must
 * have room for the height rounded up to 16. The caller shows the pixels.
 *
 * A null decodedBuffer draws the picture into the frame being built instead, at originX and
 * originY. frameBufferBase and frameBufferWidth named the picture buffer of that transfer
 * and are not needed for it any more.
 *
 * imageLimits is the crop size on entry (both 0 for none): coded units that start beyond
 * it are skipped. On return it holds the size of the picture.
 */
typedef struct JpegDecodeControl {
    unsigned char *jpegBytes;
    unsigned char *decodedBuffer;
    /* On return: the bytes of jpegBytes that were read, up to the marker that ended the picture.
     * A file that holds more after the picture is read on from there. */
    int consumedSize;
    short frameBufferBase;
    short frameBufferWidth;
    unsigned short originX;
    unsigned short originY;
    JpegImageDimensions imageLimits;
    unsigned char luminancePercent;
    unsigned char chrominancePercent;
    unsigned char scaleMode;
    unsigned char pixelFormat;
    unsigned char redPercent;
    unsigned char greenPercent;
    unsigned char bluePercent;
    unsigned char unmodeled_1f;
} JpegDecodeControl;

/*
 * The request of the encoder: a rectangle of picture memory, where to put the file and how
 * to code it. frameBufferBase and frameBufferWidth are the base and the width of the picture memory
 * area in the original's units. The base selects what is read (see x3_picture_read): an
 * area registered with x3_picture_area_set, or else the finished frame. originX, originY, width and
 * height give the rectangle in pixels. outputBuffer receives the file and outputSize its
 * length in bytes.
 */
typedef struct JpegEncodeRequest {
    unsigned char unmodeled_00[4];
    unsigned char *outputBuffer;
    int outputSize;
    short frameBufferBase;
    short frameBufferWidth;
    short originX;
    short originY;
    short width;
    short height;
    unsigned char luminanceQuality;   /* 1 to 100 */
    unsigned char chrominanceQuality; /* 1 to 100 */
    unsigned char samplingMode;       /* JpegSamplingMode */
    unsigned char unmodeled_1b;
    unsigned char unmodeled_1c[4];
} JpegEncodeRequest;

/* Decodes the picture of a JpegDecodeControl. Callers pass several compatible views of the
 * request, hence the untyped parameter. Returns 0, or -1 on invalid or truncated input. */
int x3_xglJpegDecode(void *request_address);
/* Bounded form of x3_xglJpegDecode: source_bytes limits reads from jpegBytes (0 uses the
 * remaining room in game memory when applicable) and dest_bytes limits writes to decodedBuffer
 * (0 uses the remaining room in game memory when applicable). Non-baseline JPEGs (such as
 * progressive SOF2 or grayscale) fall back to the general decoder when source_bytes is known.
 * Returns 0 on success, -1 on invalid, truncated or oversized input. */
int x3_xglJpegDecodeBounded(void *request_address, size_t source_bytes, size_t dest_bytes);
/* Encodes the rectangle of the request. Returns 0, or -1 when the pixels could not be read,
 * in which case outputSize is 0. */
int x3_xglJpegEncode(JpegEncodeRequest *request);

#endif /* INCLUDE_MAIN_XGL_JPEG_H */
