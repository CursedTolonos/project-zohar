#include "common.h"
#include "shared.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include "main/sef.h"
#include "main/sv_get_image_item.h"
#include "main/vu0_vector.h"
#include "main/sc_get.h"
#include "main/sdv.h"
#include "main/srs.h"
#include "main/pxy_packet_state.h"
#include "main/sv_scene_flags.h"
#include "main/m_math.h"
#include "quadword.h"
#include "vu0_macro.h"
#include "main/xgl_cd.h"
#include "main/game_data.h"
#include "main/ytachi_test.h"
#include "main/sm_initilize.h"
#include "main/TiDynamicsColl.h"
#include "main/TiPartsAnim.h"
#include "main/uwamono_record.h"
#include "main/xgl_studio.h"
#include "main/xgl_camera.h"
#include "main/m_se_obj.h"
#include "main/xenoActor.h"
#include "main/sef_print.h"
#include "main/m_math_geom.h"
#include "main/vu0_matrix.h"
#include "main/vu0_rotate.h"
#include "main/xgl_2.h"
#include "main/gr_screen.h"
#include "ov01/unit_tbl.h"
#include "main/xgl_thread.h"
#include "x2_step_audit.h"
#include <string.h>
#define SEF_EFFECT_LINE_COUNT 32

/* Particles per line-data record. */
#define SEF_LINE_PARTICLE_COUNT 0x100
#define SEF_QUARTER_PI 0.7853982f
#define SEF_IMAGE_PACKET_SCALE 0.005f
#define SEF_IMAGE_PACKET_COUNT 30
#define SEF_ALT_PACKET_COUNT 8
/* Entries of sefEntryCounts: 57 effect entries and their sum. */
#define SEF_ENTRY_COUNTS_COUNT 58
/* Records of the built-in line-data pool and of the built-in point pool. */
#define SEF_LINE_DATA_POOL_COUNT 192
#define SEF_PT_POOL_COUNT 1100

void x2_sefFreeLineData(int line_index);
void x2_sefFreeEffectData(SefEffectEntry *effect, unsigned int index);

/* One 8-byte key of a keyframe track: frame and next are the key index
 * the cursor steps to; value is the sample the cursor takes from it. */
typedef struct SefKeyframe {
    short frame;          /* +0x00 */
    short next;           /* +0x02 */
    unsigned short value; /* +0x04 */
    unsigned char unmodeled_006[2];
} SefKeyframe;

/* A track's cursor: the current key index, the sampled value and the
 * playback frame (float). */
typedef struct SefKeyCursor {
    short index;          /* +0x00 */
    unsigned short value; /* +0x02 */
    float frame;          /* +0x04 */
} SefKeyCursor;

/* One 8-byte record of a keyed track: the key is compared with the integer
 * time, 0x400 ends the track, link is the index of the next key (-1 when the
 * track stops there), value is the sample the key holds. */
typedef struct SefTrackKey {
    short key;
    unsigned short link;
    float value;
} SefTrackKey;

/* A track cursor: the key index it is on, the running time and the
 * interpolated samples the track readers store. */
typedef struct SefTrackCursor {
    short index;
    short sampled_s16;
    float time;
    float sampled;
} SefTrackCursor;

typedef struct SefTrackKey16 {
    float value[3]; /* +0x00 */
    short key;
    signed char link;
    unsigned char unmodeled_00f[1];
} SefTrackKey16;

/* A vector track's cursor: the track cursor, a word the track does not use (the records that hold a cursor keep a
 * value of their own there), then the sampled vector the track writes at +0x10. */
typedef struct SefVectorTrackCursor {
    SefTrackCursor track; /* +0x00 */
    unsigned char unmodeled_00c[0x10 - 0x0c];
    Vector4 value; /* +0x10 */
} SefVectorTrackCursor;

/* A colour track's cursor: the track cursor, then the four integer colour
 * lanes sefSampleColorTrack writes at +0x10. */
typedef struct SefColorTrackCursor {
    SefTrackCursor track; /* +0x00 */
    unsigned char unmodeled_00c[0x10 - 0x0c];
    int color[4]; /* +0x10 */
} SefColorTrackCursor;

/* One image packet of a line (sefAnalyzeAnim fills it): the scaled size, the image and palette data, the texture of
 * the pair, the key time, the flags and the resource kind. sefStepCurveTrack walks the packets as the segments of the
 * line's curve (time is the segment's end), and a point's motion state is the packet its cursor is on (resourceKind 4
 * keeps the rotation fixed). */
typedef struct SefImagePacket {
    float scaledWidth;           /* +0x00 */
    float scaledHeight;          /* +0x04 */
    const void *image;           /* +0x08 */
    const void *palette;         /* +0x0c */
    unsigned long long tex0;     /* +0x10: the texture word of the pair; see sefSetImageTexture */
    float time;                  /* +0x18 */
    unsigned short flags;        /* +0x1c */
    unsigned short resourceKind; /* +0x1e */
} SefImagePacket;

/* One 12-byte key of a curve: key is its time (0x400 ends the curve), link
 * the index the cursor jumps to (negative values mean the cursor steps to the
 * next key, or holds). */
typedef struct SefCurveKey {
    short key;        /* +0x00 */
    signed char link; /* +0x02 */
    unsigned char unmodeled_003[9];
} SefCurveKey;

/* One 12-byte entry of an object's animation list (SefAnalyzeRecord): time is the
 * key, 1024 ends the list; the flags byte is read from the list head only. */
typedef struct SefAnalyzeRecord {
    short time; /* +0x00 */
    unsigned char unmodeled_002[1];
    unsigned char flags; /* +0x03 */
    short imageId;       /* +0x04 */
    short altImageId;    /* +0x06 */
    short imageId2;      /* +0x08 */
    short altImageId2;   /* +0x0a */
} SefAnalyzeRecord;

/* One 16-byte key record of a line: read as a vector, or as three floats and two shorts. A key pointer points one
 * record past its header record (the header is read at index -1). */
typedef union SefKeyRecord {
    Vector4 vector;
    struct {
        float x;
        float y;
        float z;
        short kind;
        short mode;
    } header;
} SefKeyRecord;

/*
 * One line-data record (0x8B0 bytes in the original; the offsets in the comments are the original's). The key tables
 * point into the loaded effect data; the cursors of the line's own tracks sit in the record.
 */
typedef struct SefLocalData {
    Matrix4 matrix;       /* +0x000 */
    Vector4 emitPosition; /* +0x040: where the next point starts; sefGetStartPos adds it */
    unsigned char unmodeled_050[0x10];
    Vector4 emitVelocity; /* +0x060: sefGetTargetPos adds it */
    unsigned char unmodeled_070[0x10];
    Vector4 direction; /* +0x080: the constant direction; a point copies it when the line's flags have bit 0x2 */
    unsigned char unmodeled_090[0x10];
    Vector4 noise;    /* +0x0a0: noise offset scaled by the position keys' header */
    Vector4 position; /* +0x0b0 */
    union {
        Vector4 drift;      /* +0x0c0: added to the attached points' positions */
        Vector4 velocity;   /* +0x0c0: the motion of a line placed on a point */
        Vector4 emitOffset; /* +0x0c0 */
    };
    union {
        SefVectorTrackCursor positionCursor; /* +0x0d0: the cursor of keys[0] */
        struct {
            unsigned char unmodeled_0d0[8];
            float scaleTime; /* +0x0d8: the header value of the size keys; also the spin range of the points */
            unsigned char unmodeled_0dc[4];
            Vector4 positionValue; /* +0x0e0: constant value of the position keys */
        };
    };
    union {
        SefVectorTrackCursor velocityCursor; /* +0x0f0: the cursor of keys[2] */
        struct {
            unsigned char unmodeled_0f0[8];
            short directionMode; /* +0x0f8 */
            unsigned char unmodeled_0fa[6];
            Vector4 velocityValue; /* +0x100: constant value of keys[2] */
        };
    };
    unsigned char unmodeled_110[0x118 - 0x110];
    int constantKeys; /* +0x118: one bit per constant local key table; the line's flags for its points */
    unsigned char unmodeled_11c[0x130 - 0x11c];
    union {
        SefVectorTrackCursor rotationCursor; /* +0x130: the cursor of keys[1] */
        struct {
            unsigned char unmodeled_130[0x10];
            Vector4 rotationValue; /* +0x140: constant value of keys[1]; the size of the start shape */
        };
    };
    union {
        SefVectorTrackCursor scaleCursor; /* +0x150: the cursor of keys[3] */
        struct {
            unsigned char unmodeled_150[0x10];
            Vector4 scaleValue; /* +0x160: constant value of keys[3]; the size of the target shape */
        };
    };
    union {
        SefKeyCursor emitCountCursor; /* +0x170: the cursor of keys[5] */
        struct {
            unsigned char unmodeled_170[2];
            short pointsPerEmit; /* +0x172 */
        };
    };
    union {
        SefKeyCursor emitIntervalCursor; /* +0x178: the cursor of keys[6] */
        struct {
            unsigned char unmodeled_178[2];
            short emitInterval; /* +0x17a */
        };
    };
    SefTrackKey16 *keys[7]; /* +0x180: position, rotation, velocity, scale, direction, emit count, emit interval */
    union {
        SefTrackKey16 *images;        /* +0x19c: image list, its header vector precedes it */
        SefCurveKey *curveKeys;       /* the same list as the keys of the line's curve */
        SefAnalyzeRecord *animRecords; /* the same list as sefAnalyzeAnim reads it */
    };
    DoublewordVector4 imageOffset;                    /* +0x1a0 */
    SefImagePacket packets[SEF_IMAGE_PACKET_COUNT];  /* +0x1b0: packets[0].flags and resourceKind are the line's image
                                                        flags and image kind */
    SefImagePacket altPackets[SEF_ALT_PACKET_COUNT]; /* +0x570 */
    SefTrackKey16 *scaleKeys;                         /* +0x670 */
    SefTrackKey16 *angleKeys;                         /* +0x674: its header shorts sit before the first key */
    SefTrackKey16 *colorKeys;                         /* +0x678 */
    SefTrackKey *alphaKeys;                           /* +0x67c */
    SefTrackKey *spinKeys;                            /* +0x680 */
    SefTrackKey16 *partKeys;                          /* +0x684 */
    SefTrackKey *sizeKeys;                            /* +0x688 */
    short pointLife;                                  /* +0x68c: point life in frames */
    short speedVariation;                             /* +0x68e: speed variation of the points */
    float gravity;                                    /* +0x690 */
    float height;                                     /* +0x694 */
    float startFrame;                                 /* +0x698 */
    float frame;                                      /* +0x69c */
    short pointHandles[SEF_LINE_PARTICLE_COUNT];      /* +0x6a0 */
    short emitFrame;                                  /* +0x8a0: frame of the last emission */
    short cursor;                                     /* +0x8a2 */
    short in_use;                                     /* +0x8a4 */
    short pointCount;                                 /* +0x8a6: live point count, returned by sefExecLineLocalData */
    short collision;                                  /* +0x8a8 */
    short count;                                      /* +0x8aa */
    unsigned char link;                               /* +0x8ac */
    unsigned char mode;                               /* +0x8ad */
    unsigned char unmodeled_8ae[2];
} SefLocalData;

/* The image flags and the image kind of a line: the flags and the resource kind of its first image packet. */
#define SEF_LINE_IMAGE_FLAGS(line) ((line)->packets[0].flags)
#define SEF_LINE_IMAGE_KIND(line) ((short)(line)->packets[0].resourceKind)

/* Frees particle handle `index` of the record when it is in range and returns -1; out of range, returns the byte
 * offset the handle would have in the record. */
int x2_sefFreeLocalData(SefLocalData *data, unsigned int index);
void x2_sefDestroyLocalData(SefLocalData *data);

/* File-level prototypes of functions defined later in this file or in another TU. */
void x2_sefFlagSet(int mask);
void x2_sefSetupEffect(void);
void x2_sefDeleteEffectWait(int key);

/* The atan table srsAtan2 reads: atan(i / 1024) for i = 0..1024, rounded to six decimals. The original keeps it as
 * data; it is built on first use from that rule, which gives the original's 1025 values. */
#define SEF_ATAN_COUNT 1025
static float sefAtanTbl[SEF_ATAN_COUNT];
static int sefAtanTblReady;
float *x2_atanTbl_0 = sefAtanTbl;

static void sefBuildAtanTable(void) {
    int index;

    for (index = 0; index < SEF_ATAN_COUNT; index++) {
        double angle = ZGS_DOUBLE(atan(index / 1024.0));

        sefAtanTbl[index] = ZGS_DOUBLE_TO_FLOAT(floor(angle * 1000000.0 + 0.5) / 1000000.0);
    }
    sefAtanTblReady = 1;
}

/* The 2D draw flag: the grand total word of the sum entry (entry 57) of sefEntryCounts (sefSumEntryCounts), read by
 * sefDrawEffect2D before its camera call. */
int x2_sefGetEntry57Total(void) {
    return sefEntryCounts[57].total;
}

/* The 3D draw flag: the screen sprite count word of the sum entry (entry 57); sefDrawEffect3D draws only while it is
 * non-zero. */
int x2_sefGetEntry57ScreenSprites(void) {
    return sefEntryCounts[57].screenSprites;
}

/* Sums the counts of the 57 entries: each entry's total, and the four sums into entry 57. */
void x2_sefSumEntryCounts(void) {
    SefEntryCounts *sum;
    SefEntryCounts *counts;
    int entry;

    sum = &sefEntryCounts[57];
    sum->worldSprites = 0;
    sum->screenSprites = 0;
    sum->modelPoints = 0;
    sum->total = 0;
    entry = 0;
    do {
        counts = &sefEntryCounts[entry];
        counts->total = counts->worldSprites + counts->screenSprites + counts->modelPoints;
        sum->worldSprites += counts->worldSprites;
        sum->screenSprites += counts->screenSprites;
        sum->modelPoints += counts->modelPoints;
        sum->total += counts->total;
        entry++;
    } while (entry < 57);
}

float x2_srsAtan2(float x, float y) {
    int y_is_positive = y >= 0.0f;
    int x_is_positive = x >= 0.0f;
    float result = 0.0f;
    float angle;

    if (!sefAtanTblReady) {
        sefBuildAtanTable();
    }
    if (y == 0.0f) {
        if (x != 0.0f) {
            if (x_is_positive) {
                result = 1.5707964f;
            } else {
                result = -1.5707964f;
            }
        }
    } else if (x == 0.0f) {
        if (!y_is_positive) {
            result = 3.1415927f;
        }
    } else {
        if (!y_is_positive) {
            y = -y;
        }
        if (!x_is_positive) {
            x = -x;
        }

        if (x <= y) {
            angle = x2_atanTbl_0[(int)zgs_console_div(x * 1024.0f, y)];
            if (y_is_positive) {
                if (!x_is_positive) {
                    angle = -angle;
                }
            } else if (x_is_positive) {
                angle = 3.1415927f - angle;
            } else {
                angle += 3.1415927f;
            }
        } else {
            angle = x2_atanTbl_0[(int)zgs_console_div(y * 1024.0f, x)];
            if (y_is_positive) {
                if (x_is_positive) {
                    angle = 1.5707964f - angle;
                } else {
                    angle = -(1.5707964f - angle);
                }
            } else if (x_is_positive) {
                angle += 1.5707964f;
            } else {
                angle = 4.712389f - angle;
            }
        }
        result = angle;
    }
    return result;
}

/* vector takes the fraction of vector + addend, all four lanes:
 * sum - (float) (int) sum, the conversions truncating toward zero. */
void x2_sefAddVectorFraction(Vector4 *vector, const Vector4 *addend) {
    float lanes[4];
    float sums[4];
    int lane;

    sums[0] = vector->x + addend->x;
    sums[1] = vector->y + addend->y;
    sums[2] = vector->z + addend->z;
    sums[3] = vector->w + addend->w;
    for (lane = 0; lane < 4; lane++) {
        lanes[lane] = sums[lane] - (float)zgs_vec_to_fixed(sums[lane], 0);
    }
    vector->x = lanes[0];
    vector->y = lanes[1];
    vector->z = lanes[2];
    vector->w = lanes[3];
}

/* A word the original reads either as a float or as an int. */
typedef union SefWord {
    float f;
    int i;
} SefWord;

/* A point's integer colour, copied whole from its colour cursor. */
typedef union SefPointColor {
    int lane[4];
} SefPointColor;

/* The segment cursor of a point's curve track: the key index and the image packets it points at in each table of the
 * line. segment_a is also the point's motion state. */
typedef struct SefCurveCursor {
    int index; /* +0x00 */
    unsigned char unmodeled_004[4];
    SefImagePacket *segment_a; /* +0x08 */
    SefImagePacket *segment_b; /* +0x0c */
} SefCurveCursor;

/*
 * One point (particle) of a line, a record of the point pool. 0x2C0 bytes in the original; the offsets in the
 * comments are the original's. The cursors of the point's tracks sit in the record, each followed by the value the
 * track samples; the words a track does not use hold other values of the point.
 */
typedef struct SefPoint {
    Matrix4 matrix; /* +0x000: the point's transform; its rows are the axes the part placement uses */
    union {
        Matrix4 local_matrix; /* +0x040: MMathRotateMatrixYXZ fills all four rows */
        struct {
            Vector4 local_rows[3]; /* +0x040 */
            Vector4 velocity;      /* +0x070: row 3 of local_matrix */
        };
    };
    Vector4 rotated_rows[3];  /* +0x080 */
    Vector4 origin;           /* +0x0b0: the start position at creation */
    Matrix4 cached_matrix;    /* +0x0c0 */
    Matrix4 part_matrix;      /* +0x100 */
    Vector4 position;         /* +0x140 */
    Vector4 targetPosition;   /* +0x150 */
    Vector4 scale;            /* +0x160 */
    Vector4 pointVelocity;    /* +0x170 */
    Vector4 lastDisplacement; /* +0x180 */
    Vector4 offset;           /* +0x190: position relative to the line point */
    union {
        Vector4 sizeScale; /* +0x1a0 */
        Vector4 baseScale;
    };
    Vector4 colorScale;   /* +0x1b0 */
    Vector4 colorBase;    /* +0x1c0 */
    SefPointColor color;  /* +0x1d0 */
    SefCurveCursor curve; /* +0x1e0 */
    Vector4 drift;        /* +0x1f0 */
    union {
        SefVectorTrackCursor scaleCursor; /* +0x200 */
        struct {
            unsigned char unmodeled_200[8];
            float spin; /* +0x208: the random spin added to the spin speed */
        };
        struct {
            SefTrackCursor scaleTrack;
            float speed; /* +0x20c */
            union {
                Vector4 scaleValue; /* +0x210 */
                Vector4 scaleKeyValue;
            };
        };
    };
    union {
        SefVectorTrackCursor angleCursor; /* +0x220 */
        struct {
            unsigned char unmodeled_220[8];
            float angle_base; /* +0x228 */
            unsigned char unmodeled_22c[4];
            Vector4 angles; /* +0x230 */
        };
    };
    union {
        SefVectorTrackCursor directionCursor; /* +0x240 */
        struct {
            short directionIndex; /* +0x240 */
            short unmodeled_242;
            float directionTime; /* +0x244 */
            float age;           /* +0x248: also the time of the point's curve track */
            union {
                float life;  /* +0x24c */
                SefWord frame;
            };
            Vector4 direction; /* +0x250: the direction vector */
        };
    };
    union {
        SefColorTrackCursor colorCursor; /* +0x260 */
        struct {
            short colorIndex; /* +0x260 */
            short unmodeled_262;
            float colorTime; /* +0x264 */
            short keyFrame;  /* +0x268 */
            union {
                short kind; /* +0x26a: the linked point's handle */
                short link;
            };
            float time; /* +0x26c */
            union {
                SefPointColor colorValue; /* +0x270 */
                int colorLanes[4];
            };
        };
    };
    union {
        SefVectorTrackCursor partCursor; /* +0x280 */
        struct {
            unsigned char unmodeled_280[8];
            int flags;              /* +0x288 */
            SefWord textureIndex;   /* +0x28c */
            Vector4 point;          /* +0x290 */
        };
    };
    SefTrackCursor spinTrack; /* +0x2a0 */
    union {
        SefTrackCursor sizeTrack; /* +0x2ac */
        struct {
            unsigned char unmodeled_2ac[8];
            float spinSpeed; /* +0x2b4 */
        };
    };
    union {
        SefTrackCursor alphaTrack; /* +0x2b8 */
        struct {
            unsigned char unmodeled_2b8[2];
            short textureFrame; /* +0x2ba */
        };
    };
} SefPoint;

/* The transform functions take the point as their state. */
typedef SefPoint SefTransformState;

/* The point pool: the free-slot ring indices of sefPtFreeSlots, then the points. */
typedef struct SefPtPool {
    int head;
    int tail;
    unsigned char unmodeled_08[0x10 - 0x08];
    SefPoint points[SEF_PT_POOL_COUNT];
} SefPtPool;

static SefPtPool _ptAlloc;
SefPtPool *x2_sefPtAllocatorState = &_ptAlloc;
extern int x2_sefPtAllocCount;
static short sefPtFreeSlots[1104];
/* The request buffer (sef.h SefRequestBuffer): the request of the running record, its matrices and the kind tables. */
static SefRequestBuffer sefRequestBuffer;

/* PORT: the records of what the pictures between two logic frames show (see sefShowBegin). */
static void sefShowForgetPoint(int handle);
static void sefShowForgetRecord(int index);

void x2_sevInitPtAllocator(void) {
    short *slot;
    int i;

    x2_sefMemZero(x2_sefPtAllocatorState, sizeof(SefPtPool));
    x2_sefMemZero(&sefRequestBuffer, sizeof(sefRequestBuffer));
    for (i = 0; i < SEF_PT_POOL_COUNT; i++) {
        sefShowForgetPoint(i);
    }
    slot = sefPtFreeSlots;
    i = 1099;
    slot += i;
    for (; i >= 0; i--) {
        *slot = i;
        slot--;
    }
}

/* Takes the next free slot index from the sefPtFreeSlots ring (head side); returns -1 when the ring is empty. */
int x2_sevAllocPtAllocator(void) {
    SefPtPool *ring = x2_sefPtAllocatorState;
    int head = ring->head;
    int next = head + 1;
    int handle;

    if (!(next < x2_sefPtAllocCount)) {
        next = 0;
    }
    if (next == ring->tail) {
        return -1;
    }
    handle = sefPtFreeSlots[head];
    ring->head = next;
    /* PORT: a point taken anew is shown at once in its place. */
    sefShowForgetPoint(handle);
    return handle;
}

void x2_sevFreePtAllocator(int handle) {
    SefPtPool *ring = x2_sefPtAllocatorState;
    int tail = ring->tail;
    int next;

    if (handle < 0) {
        return;
    }
    if (!(handle < x2_sefPtAllocCount)) {
        return;
    }
    if (ring->head == tail) {
        return;
    }
    next = tail + 1;
    sefPtFreeSlots[tail] = handle;
    ring->tail = next;
    if (!(next < x2_sefPtAllocCount)) {
        ring->tail = 0;
    }
}

extern f32 x2_sefTrackTimeStep;
extern f32 x2_sefTrackTimeStep;

/* Advances a track cursor by one time step, and returns the key it now sits on. */
SefTrackKey *x2_sefAdvanceTrackCursor(SefTrackKey *keys, SefTrackCursor *cursor) {
    f32 time;
    int frame;
    SefTrackKey *key;
    short next_index;

    time = cursor->time + x2_sefTrackTimeStep;
    key = &keys[cursor->index];
    frame = (int)time;
    cursor->time = time;
    if (frame < SEF_TRACK_END_KEY && key->key != SEF_TRACK_END_KEY && frame >= (key + 1)->key) {
        key++;
        next_index = (short)key->link;
        if (next_index >= 0) {
            cursor->index = key->link;
            key = &keys[next_index];
            cursor->time = (f32)key->key;
        } else {
            cursor->index = (s16)((u16)cursor->index + 1);
        }
    }
    return key;
}

/* The wide-track form of sefAdvanceTrackCursor: advances a cursor over 16-byte records
 * and returns the record it sits on. */
SefTrackKey16 *x2_sefAdvanceVectorTrackCursor(SefTrackKey16 *keys, SefTrackCursor *cursor) {
    f32 time;
    int frame;
    SefTrackKey16 *key;
    signed char next_index;

    time = cursor->time + x2_sefTrackTimeStep;
    key = &keys[cursor->index];
    frame = (int)time;
    cursor->time = time;
    if (frame < SEF_TRACK_END_KEY && key->key != SEF_TRACK_END_KEY && frame >= (key + 1)->key) {
        key++;
        next_index = key->link;
        if (next_index >= 0) {
            cursor->index = next_index;
            key = &keys[next_index];
            cursor->time = (f32)key->key;
        } else {
            cursor->index = (s16)((u16)cursor->index + 1);
        }
    }
    return key;
}

/* position.xyz moves toward target by fraction: (target - position) * fraction + position; w becomes 1. The original
 * reads the fraction from $f6, a register that carries no argument: the caller leaves it there. The port takes it as
 * a parameter. */
void x2_sefLerpPositionXyz(void *unused, Vector4 *position, const Vector4 *target, float fraction) {
    Vector4 result;

    result.x = (target->x - position->x) * fraction + position->x;
    result.y = (target->y - position->y) * fraction + position->y;
    result.z = (target->z - position->z) * fraction + position->z;
    result.w = 1.0f;
    *position = result;
}

/* Samples a vector track at the cursor's time into cursor->value. Returns 0 when
 * the cursor sits on the last key, 1 otherwise. */
int x2_sefLerpVector(SefTrackKey16 *keys, SefVectorTrackCursor *cursor) {
    Vector4 *value;
    SefTrackKey16 *key;
    int start;
    int span;
    float fraction;

    key = &keys[cursor->track.index];
    if ((key + 1)->key == SEF_TRACK_END_KEY) {
        return 0;
    }
    value = &cursor->value;
    key = x2_sefAdvanceVectorTrackCursor(keys, &cursor->track);
    start = key->key;
    span = (key + 1)->key - start;
    if (span != 0) {
        Vector4 result;

        fraction = (cursor->track.time - (float)start) / (float)span;
        result.x = (key[1].value[0] - key[0].value[0]) * fraction + key[0].value[0];
        result.y = (key[1].value[1] - key[0].value[1]) * fraction + key[0].value[1];
        result.z = (key[1].value[2] - key[0].value[2]) * fraction + key[0].value[2];
        result.w = 1.0f;
        *value = result;
    }
    return 1;
}

/* Samples a colour track at the cursor's time: the two keys the cursor spans
 * are interpolated per lane, scaled by the track's colour, clamped to 255 and
 * stored as integers in the cursor's colour lanes (the fourth lane is 0). */
void x2_sefSampleColorTrack(SefTrackKey16 *keys, SefColorTrackCursor *cursor, const Vector4 *scale) {
    SefTrackKey16 *key;
    int *lanes;
    short start;
    short end;
    float fraction;

    key = &keys[cursor->track.index];
    if ((key + 1)->key != SEF_TRACK_END_KEY) {
        lanes = cursor->color;
        key = x2_sefAdvanceVectorTrackCursor(keys, &cursor->track);
        start = key->key;
        end = (key + 1)->key;
        if (start != end) {
            float lerp[3];
            float scaled[3];
            int lane;

            fraction = zgs_console_div(cursor->track.time - (float)start, (float)(end - start));
            for (lane = 0; lane < 3; lane++) {
                lerp[lane] = (key[1].value[lane] - key[0].value[lane]) * fraction + key[0].value[lane];
            }
            scaled[0] = scale->x * lerp[0];
            scaled[1] = scale->y * lerp[1];
            scaled[2] = scale->z * lerp[2];
            for (lane = 0; lane < 3; lane++) {
                lanes[lane] = zgs_vec_to_fixed(zgs_vec_min(scaled[lane], 255.0f), 0);
            }
            lanes[3] = 0;
        }
    }
}

/* Samples a track at the cursor's time into cursor->sampled. Past the last
 * key the sample holds that key's value; otherwise the cursor advances and
 * the sample is interpolated between the two keys it now spans. */
void x2_sefSampleTrack(SefTrackKey *keys, SefTrackCursor *cursor) {
    SefTrackKey *key;
    f32 sample;

    key = &keys[cursor->index];
    if ((key + 1)->key == SEF_TRACK_END_KEY) {
        sample = key->value;
    } else {
        key = x2_sefAdvanceTrackCursor(keys, cursor);
        if (key->key == (key + 1)->key) {
            return;
        }
        sample = ((key + 1)->value - key->value) *
                     zgs_console_div(cursor->time - (f32)key->key, (f32)((key + 1)->key - key->key)) +
                 key->value;
    }
    cursor->sampled = sample;
}

/* The truncated-sample reader: like sefSampleTrack but the interpolated value
 * goes to cursor->sampled_s16, and nothing is written while either key of the
 * current span is the 0x400 end marker. */
void x2_sefSampleTrackTruncated(SefTrackKey *keys, SefTrackCursor *cursor) {
    SefTrackKey *key;
    f32 sample;

    key = &keys[cursor->index];
    if (key->key == SEF_TRACK_END_KEY || (key + 1)->key == SEF_TRACK_END_KEY) {
        return;
    }
    key = x2_sefAdvanceTrackCursor(keys, cursor);
    if (key->key == (key + 1)->key) {
        return;
    }
    sample = ((key + 1)->value - key->value) *
                 zgs_console_div(cursor->time - (f32)key->key, (f32)((key + 1)->key - key->key)) +
             key->value;
    cursor->sampled_s16 = (short)(int)(sample);
}

void x2_sefProgressInt(SefKeyframe *keys, SefKeyCursor *cursor) {
    cursor->value = ((SefKeyframe *)x2_sefAdvanceTrackCursor((SefTrackKey *)keys, (SefTrackCursor *)cursor))->value;
}

/* Builds in destination the rotation that turns axis onto the normalized direction (MMathMatrixBetweenVectors);
 * returns 0 without touching destination for a zero direction. */
int x2_sefGetDirMatrix(Matrix4 *destination, const Vector4 *direction, const Vector4 *axis) {
    Vector4 normalized;
    int is_zero;

    is_zero = ((*(int *)&direction->z | *(u64 *)direction) == 0);
    if (is_zero) {
        return 0;
    }
    x2_MMathNormalizeVector2(&normalized, direction);
    x2_MMathMatrixBetweenVectors(destination, axis, &normalized);
    return 1;
}

void x2_sefGetVecMatrix(void *state, Vector4 *minuend, Vector4 *subtrahend, const Vector4 *axis) {
    Vector4 delta;

    Vu0SefSubVectorXYZ(&delta, minuend, subtrahend);
    x2_sefGetDirMatrix(state, &delta, axis);
}

/* result = the normalized (first - second) when flags has 0x400, else the
 * normalized (second - first); xyz only, w becomes 1 (vu0NormalizeInPlace). */
void x2_sefNormalizeDifference(Vector4 *result, const Vector4 *first, const Vector4 *second, int flags) {
    Vector4 difference = *first;

    if ((flags & 0x400) != 0) {
        difference.x = first->x - second->x;
        difference.y = first->y - second->y;
        difference.z = first->z - second->z;
    } else {
        difference.x = second->x - first->x;
        difference.y = second->y - first->y;
        difference.z = second->z - first->z;
    }
    x2_vu0NormalizeInPlace(&difference);
    *result = difference;
}

extern SefTransformState *x2_sefLinkedPoint;
const Vector4 x2_sefDefaultOffset = {.x = 0.0f, .y = 0.0f, .z = 0.0f, .w = 1.0f};
void x2_sefGetKindMatrix(Matrix4 *dest, const void *unused, int matrixIndex, int kind);

typedef struct SefPointMotion {
    int fixedGravity;            /* +0x00 */
    float gravity;               /* +0x04 */
    float bounce;                /* +0x08 */
    float floor;                 /* +0x0c */
    float floorBase;             /* +0x10 */
    short sameDirection;         /* +0x14 */
    unsigned short keyParameter; /* +0x16: the header word of the direction keys; non-zero selects the Hermite path */
    struct SefTrackKey16 *keys;  /* +0x18: the direction keys, read as Hermite keys by the curve path */
    unsigned char unmodeled_1C[0xA0 - 0x1C];
} SefPointMotion;

SefPointMotion x2_sefPointMotion = {0};
const Vector4 x2_sefDirectionAxes[2] = {{.x = 0.0f, .y = 0.0f, .z = 1.0f, .w = 1.0f},
                                     {.x = 0.0f, .y = 0.0f, .z = -1.0f, .w = 1.0f}};

/* The work block the line step fills once per line (the original keeps it in the scratchpad, 0x70000000..0x7000013f):
 * the work matrix and vectors, the line's key tables, the time step and the motion parameters sefMoveParticle reads,
 * and the line's switches. */
typedef struct SefLineScratch {
    Matrix4 matrix;            /* +0x000: the curve matrix of sefGetSpeed; the default matrix of sefCalcRotTransSMatrix */
    Vector4 curvePoint;        /* +0x040: the Hermite point of sefGetSpeed */
    Vector4 displacement;      /* +0x050: the step of sefMoveParticle; the direction work of sefCalcLocalMatrix */
    Vector4 position;          /* +0x060: the point's base position */
    Vector4 target;            /* +0x070: the part-transformed target */
    Vector4 placement;         /* +0x080 */
    Vector4 direction;         /* +0x090: the direction work of sefGetSpeed */
    Vector4 placementPoint;    /* +0x0a0 */
    Vector4 anglePoint;        /* +0x0b0 */
    SefTrackKey16 *scaleKeys;  /* +0x0c0 */
    SefTrackKey16 *angleKeys;  /* +0x0c4 */
    SefTrackKey *sizeKeys;     /* +0x0c8 */
    SefTrackKey *alphaKeys;    /* +0x0cc */
    SefTrackKey16 *colorKeys;  /* +0x0d0 */
    SefTrackKey16 *directionKeys;   /* +0x0d4 */
    DoublewordVector4 *imageOffset; /* +0x0d8 */
    Vector4 *drift;                 /* +0x0dc */
    float timeScale;                /* +0x0e0 */
    float step;                     /* +0x0e4 */
    float gravity;                  /* +0x0e8 */
    float bounce;                   /* +0x0ec */
    float floor;                    /* +0x0f0 */
    int fixedGravity;               /* +0x0f4 */
    int entryId;                    /* +0x0f8 */
    int angleKind;                  /* +0x0fc */
    int placementKind;              /* +0x100 */
    int angleParameter;             /* +0x104 */
    int directionMode;              /* +0x108 */
    int sameKind;                   /* +0x10c */
    int attachedKind;               /* +0x110 */
    short attached;                 /* +0x114 */
    short partPlaced;               /* +0x116 */
    short rotate;                   /* +0x118 */
    short offsetImage;              /* +0x11a */
    int constAngle;                 /* +0x11c */
    int constDirection;             /* +0x120 */
    int constScale;                 /* +0x124 */
    int constColor;                 /* +0x128 */
    int constSize;                  /* +0x12c */
    short placed;                   /* +0x130 */
    int partMode;                   /* +0x134 */
    int billboard;                  /* +0x138 */
    int moving;                     /* +0x13c */
} SefLineScratch;

static SefLineScratch sefScratch;

/* The origin vector (0, 0, 0, 1). */
static inline Vector4 sefOrigin(void) {
    return zgs_vec_origin();
}

/* destination.xyz = minuend.xyz - subtrahend.xyz, destination.w = minuend.w. */
static inline void sefSubXYZ(Vector4 *destination, const Vector4 *minuend, const Vector4 *subtrahend) {
    *destination = zgs_vec_sub_xyz(*minuend, *subtrahend);
}

/* destination.xyz = first.xyz + second.xyz, destination.w = first.w. */
static inline void sefAddXYZ(Vector4 *destination, const Vector4 *first, const Vector4 *second) {
    *destination = zgs_vec_add_xyz(*first, *second);
}

/* Computes this frame's displacement of a slot into displacement and
 * state->lastDisplacement. With a motion curve the Hermite keys give the point and
 * the step, and the result is relative to position (returns 0); otherwise
 * the position, blended toward the unit z axis, is moved through the matrix the
 * mode selects and scaled by the step (returns 1). */
int x2_sefGetSpeed(Vector4 *displacement, SefTransformState *state, int mode, float blend) {
    Matrix4 *matrix = 0;
    int refreshed = 0;
    SefLineScratch *scratch = &sefScratch;
    SefRequestBuffer *request = &sefRequestBuffer;
    Vector4 *position = &state->direction;
    Vector4 work;
    float step;

    step = (state->spinSpeed + state->spin) * scratch->step;
    if ((short)x2_sefPointMotion.keyParameter != 0) {
        Vector4 point;
        float length;
        int lane;

        if (!(state->flags & 2)) {
            state->flags |= 2;
            x2_vu0SetRotationFromDirection(state->cached_matrix, &state->targetPosition, &state->origin);
        }
        length = x2_vu0CopyMatrixWithTranslationDist((Vector4 *)scratch->matrix, state->cached_matrix, &state->origin,
                                                  &state->targetPosition);
        x2_MMathEvalHermiteKeys(&scratch->curvePoint, (MMathHermiteKey *)x2_sefPointMotion.keys, state->time);
        /* The curve matrix becomes the current matrix, turned by the velocity angles; its row 2 is scaled by the
         * length, then the Hermite point goes through it. */
        memcpy(x2_vu0CurrentMatrix, scratch->matrix, sizeof(Matrix4));
        x2_vu0RotateCurrentYXZ(&state->velocity);
        for (lane = 0; lane < 4; lane++) {
            x2_vu0CurrentMatrix[2][lane] = x2_vu0CurrentMatrix[2][lane] * length;
        }
        point = zgs_vec_apply(x2_vu0CurrentMatrix, scratch->curvePoint);
        scratch->curvePoint = point;
        sefSubXYZ(displacement, &scratch->curvePoint, &state->position);
        state->lastDisplacement = *displacement;
        QuadwordCopyT0(&state->position, &scratch->curvePoint);
        return 0;
    }
    if (step == 0.0f) {
        *displacement = sefOrigin();
        return 1;
    }
    if (blend != 0.0f && mode != 0) {
        /* The position blended toward (0, 0, 1): (unit - position) * blend + position, w kept. */
        Vector4 blended = *position;

        blended.x = (0.0f - position->x) * blend + position->x * 1.0f;
        blended.y = (0.0f - position->y) * blend + position->y * 1.0f;
        blended.z = (1.0f - position->z) * blend + position->z * 1.0f;
        scratch->direction = blended;
    } else {
        QuadwordCopyT0(&scratch->direction, position);
    }
    if (blend != 0.0f || !(state->flags & 2)) {
        state->flags |= 2;
        refreshed = 1;
        if (mode >= 0x20) {
            int flags = scratch->billboard;

            if (flags != 0) {
                x2_sefNormalizeDifference(&scratch->direction, &state->targetPosition, &state->position, flags);
            } else {
                matrix = &state->cached_matrix;
                if (x2_vu0SetRotationFromDirection(*matrix, &state->targetPosition, &state->position) == 0) {
                    matrix = 0;
                    scratch->direction = sefOrigin();
                }
            }
        } else if (mode == 0x10) {
            SefTransformState *linkedPoint = x2_sefLinkedPoint;

            if (linkedPoint != 0) {
                int flags = scratch->billboard;

                if (flags != 0) {
                    x2_sefNormalizeDifference(&scratch->direction, &linkedPoint->lastDisplacement, &x2_sefDefaultOffset,
                                           flags);
                } else {
                    matrix = &state->cached_matrix;
                    if ((short)x2_sefGetDirMatrix(matrix, &linkedPoint->lastDisplacement, x2_sefDirectionAxes) != 0) {
                        matrix = 0;
                        scratch->direction = sefOrigin();
                    }
                }
            }
        } else if (mode == 0xC) {
            if (request->kind1Key != 0) {
                matrix = &request->kind64Matrix;
            }
        }
    } else {
        if (scratch->billboard != 0) {
            x2_MMathNormalizeVector2(&scratch->direction, &state->lastDisplacement);
        } else if (mode >= 9) {
            matrix = &state->cached_matrix;
        }
    }
    work = scratch->direction;
    if (matrix != 0) {
        /* rows 0..2 times x, y, z, and row 3 times 1 */
        work = zgs_vec_apply(*matrix, zgs_vec_make(work.x, work.y, work.z, 1.0f));
    }
    if (step < 0.0f && !refreshed) {
        work = zgs_vec_scale_xyz(work, -step);
    } else {
        work = zgs_vec_scale_xyz(work, step);
    }
    state->lastDisplacement = work;
    *displacement = work;
    return 1;
}

/* Advances a slot's motion by one frame: the step from sefGetSpeed is added
 * to position (the position), gravity is taken off pointVelocity.y (the
 * velocity) once per whole time unit, and on reaching the floor the velocity
 * is scaled by the bounce factor and made to point up. */
void x2_sefMoveParticle(SefTransformState *state, int mode, int life, float blend) {
    SefLineScratch *scratch = &sefScratch;
    Vector4 *displacement;

    state->time += scratch->step;
    if (!(state->flags & 1)) {
        displacement = &scratch->displacement;
        if (x2_sefGetSpeed(displacement, state, mode, blend) == 0) {
            return;
        }
        sefAddXYZ(&state->position, &state->position, displacement);
    } else {
        Vu0SetOrigin(&scratch->displacement);
    }
    if (scratch->fixedGravity != 0) {
        state->position.y -= scratch->gravity;
    } else {
        int frame = (int)state->time;

        if (frame != state->keyFrame) {
            state->pointVelocity.y -= scratch->gravity;
        }
        state->keyFrame = frame;
    }
    sefAddXYZ(&state->position, &state->position, &state->pointVelocity);
    if (scratch->bounce != 0.0f && state->position.y <= scratch->floor) {
        if (!(state->flags & 1)) {
            Vu0SefAddVectorXYZ(&state->pointVelocity, &scratch->displacement, &state->pointVelocity);
        }
        state->flags |= 1;
        state->position.y = scratch->floor;
        Vu0SefScaleVectorXYZNI(&state->pointVelocity, &state->pointVelocity, scratch->bounce);
        if (state->pointVelocity.y < 0.0f) {
            state->pointVelocity.y = -state->pointVelocity.y;
        }
    }
}

/* Copies rows 0..2 of src into dest and sets row 3 of dest to the unit w row. */
static inline void sefCopyRowsUnitW(Matrix4 *dest, const Matrix4 *src) {
    memmove(*dest, *src, sizeof(Vector4) * 3);
    zgs_vec_set_row(*dest, 3, sefOrigin());
}

/* Copies rows 0..2 of src into dest; row 3 of dest is left alone. */
static inline void sefCopyRows3(Matrix4 *dest, const Vector4 *src) {
    memmove(*dest, src, sizeof(Vector4) * 3);
}

/* Stores the rotated rows (state->rotated_rows) and the unit w row as state->matrix. */
static inline void sefStoreTransform(SefTransformState *state) {
    memmove(state->matrix, state->rotated_rows, sizeof(Vector4) * 3);
    zgs_vec_set_row(state->matrix, 3, sefOrigin());
}

/* The rotated rows with the unit w row as the current matrix, multiplied by the part matrix (vu0CurMatrixMulRight);
 * rows 0..2 of the product and the unit w row become state->matrix. */
static inline void sefMultiplyTransform(SefTransformState *state) {
    memcpy(x2_vu0CurrentMatrix, state->rotated_rows, sizeof(Vector4) * 3);
    zgs_vec_set_row(x2_vu0CurrentMatrix, 3, sefOrigin());
    x2_vu0CurMatrixMulRight((Vector4 *)&state->part_matrix);
    memcpy(state->matrix, x2_vu0CurrentMatrix, sizeof(Vector4) * 3);
    zgs_vec_set_row(state->matrix, 3, sefOrigin());
}

void x2_sefCalcLocalMatrix(SefTransformState *state, int kind, int mode, int flags) {
    int special;

    special = (mode == 0x4000 || mode == 0x2000);
    if (special || (flags & 2) || (state->flags & 4) == 0) {
        SefRequestBuffer *request = &sefRequestBuffer;

        state->flags |= 4;
        sefCopyRows3(&state->part_matrix, x2_vu0IdentityMatrix);
        if (mode == 0x2000) {
            Vector4 *scratch = &sefScratch.displacement;

            QuadwordCopyT0(scratch, &state->pointVelocity);
            if (!(state->flags & 1)) {
                sefAddXYZ(scratch, scratch, &state->lastDisplacement);
            }
            x2_sefGetDirMatrix(&state->part_matrix, scratch, x2_sefDirectionAxes);
        } else if (mode == 0x3000) {
            state->flags |= 0x8000;
            x2_sefGetKindMatrix(&state->part_matrix, request->kind1Key, kind & 31, 1);
            zgs_vec_set_row(state->part_matrix, 3, sefOrigin());
        } else if (kind == 0x10) {
            if (x2_sefLinkedPoint != 0) {
                if (flags & 1) {
                    QuadwordCopyMatrixT0(&state->part_matrix, &state->cached_matrix);
                } else {
                    x2_sefGetDirMatrix(&state->part_matrix, &x2_sefLinkedPoint->lastDisplacement, x2_sefDirectionAxes);
                }
            }
        } else if (kind == 0x40 && mode == kind) {
            sefCopyRowsUnitW(&state->part_matrix, &request->kind64Matrix);
        } else if (kind == 256 && mode == kind) {
            sefCopyRowsUnitW(&state->part_matrix, &request->kind256Matrix);
        } else if (kind == 128 && mode == kind) {
            sefCopyRowsUnitW(&state->part_matrix, &request->kind128Matrix);
        } else if (kind == 161 && mode == kind) {
            sefCopyRowsUnitW(&state->part_matrix, &request->kind128AltMatrix);
        } else if (kind > 31) {
            Vector4 *aux = &state->position;

            if (special == 0) {
                aux = &sefScratch.placementPoint;
            }
            if (mode == 0x10) {
                SefTransformState *linkedPoint = x2_sefLinkedPoint;
                if (linkedPoint != 0) {
                    aux = &linkedPoint->position;
                }
            }
            if (kind == 0x21) {
                x2_vu0SetRotationFromDirection(state->part_matrix, &state->targetPosition, aux);
            } else {
                x2_vu0SetRotationFromDirection(state->part_matrix, &sefScratch.anglePoint, aux);
            }
        } else {
            sefStoreTransform(state);
            return;
        }
    } else if (kind <= 12) {
        sefStoreTransform(state);
        return;
    }

    sefMultiplyTransform(state);
}

/* Sets the transform's current rotation and stores it into the state. Mode 0
 * rotates about Z by the base angle plus the angles' z and stores the whole
 * current matrix into state->matrix. Otherwise the flag word's 0x8 bit selects
 * the source: the local rows (multiplied by the parent matrix when it is set),
 * or the parent matrix's four rows; the rotation about the angles follows, or
 * the set-rotation routine when no parent matrix is set. The three rows
 * result is stored into state->rotated_rows. */
void x2_sefSetTransformRotation(SefTransformState *state, int mode) {
    Vector4 *angles = &state->angles;
    SefLocalData *parentLine = sefRequestBuffer.parentLine;

    if (mode != 0) {
        if ((state->flags & 0x8) != 0) {
            memcpy(x2_vu0CurrentMatrix, state->local_rows, sizeof(Vector4) * 3);
            zgs_vec_set_row(x2_vu0CurrentMatrix, 3, sefOrigin());
            if (parentLine != 0) {
                x2_vu0CurMatrixMul(parentLine->matrix);
            }
            x2_vu0RotateCurrentYXZ(angles);
        } else if (parentLine != 0) {
            memcpy(x2_vu0CurrentMatrix, parentLine->matrix, sizeof(Matrix4));
            x2_vu0RotateCurrentYXZ(angles);
        } else {
            x2_vu0SetCurrentRotationYXZ(angles);
        }
        memcpy(state->rotated_rows, x2_vu0CurrentMatrix, sizeof(Vector4) * 3);
    } else {
        x2_vu0SetCurrentRotationZ(state->angle_base + angles->z);
        memcpy(state->matrix, x2_vu0CurrentMatrix, sizeof(Matrix4));
    }
}

/* Steps a curve track by one tick: with advance < 0 the cursor is reset to the first segments and the time to 0.
 * Otherwise, when the scan flag 8 is set, the cursor moves to the first key with a negative link from the current one;
 * else, once the whole time reaches the current segment's value, the key's link decides: a link >= 0 jumps there
 * (rebasing the time, result 0x1000), -1 steps to the next key (result 1), -2 holds, any other link holds unless the
 * curve ends (result 0). The time then advances by delta. Returns the result. */
int x2_sefStepCurveTrack(SefLocalData *state, SefPoint *track, int advance, float delta) {
    SefCurveCursor *cursor = &track->curve;
    float time = track->age;
    int frame = (int)time;
    unsigned int curveFlags = sefRequestBuffer.flags;
    SefCurveKey *keys = state->curveKeys;
    int key = cursor->index;
    SefCurveKey *current = keys + key;
    int result = 0;
    SefImagePacket *segmentsA = state->packets;
    SefImagePacket *segmentsB = state->altPackets;
    unsigned short scanKeyTime;
    short currentKeyTime;
    int link;
    int next_key;

    if (advance < 0) {
        cursor->segment_a = segmentsA;
        cursor->segment_b = segmentsB;
        cursor->index = 0;
        track->age = 0.0f;
        return 0;
    }
    currentKeyTime = current->key;
    scanKeyTime = current->key;
    if (currentKeyTime == SEF_TRACK_END_KEY) {
        return 0;
    }
    if ((curveFlags & 8) != 0) {
        for (;; key++, current = keys + key, scanKeyTime = current->key) {
            int scan_link = current->link;

            if ((short)scanKeyTime == SEF_TRACK_END_KEY) {
                return 0;
            }
            if (scan_link >= 0) {
                if (current[1].key == SEF_TRACK_END_KEY) {
                    continue;
                }
                return 0;
            }
            next_key = key + 1;
            break;
        }
        result = 1;
        cursor->index = next_key;
        cursor->segment_a = &segmentsA[next_key];
        cursor->segment_b = &segmentsB[next_key];
    } else if (cursor->segment_a->time <= (float)frame) {
        link = current->link;
        if (link >= 0) {
            cursor->index = link;
            result = 0x1000;
            track->age = segmentsA[link].time - segmentsA[0].time;
            key = cursor->index;
        } else if (link == -1) {
            if (current[1].key != SEF_TRACK_END_KEY) {
                cursor->index = key + 1;
                result = 1;
                key = cursor->index;
            }
        } else if (link != -2) {
            if (current[1].key == SEF_TRACK_END_KEY) {
                return 0;
            }
        }
        cursor->segment_a = &segmentsA[key];
        cursor->segment_b = &segmentsB[key];
    }
    track->age = track->age + delta;
    return result;
}

/* Segment-sphere test: segment is end - start, offset is start - anchor, and
 * the discriminant of the quadratic in the segment parameter decides whether
 * the segment reaches the sphere of the given radius. */
int x2_sefSegmentHitsSphere(void *anchor, void *start, void *end, f32 radius) {
    Vector4 offset;
    Vector4 segment;
    Vector4 *segment_ptr;
    f32 segment_sq;
    f32 segment_dot_offset;

    segment_ptr = &segment;
    Vu0SefSubVectorXYZ(segment_ptr, end, start);
    Vu0SefSubVectorXYZ(&offset, start, anchor);
    segment_sq = x2_MMathVectorDotProduct(segment_ptr, segment_ptr);
    segment_dot_offset = x2_MMathVectorDotProduct(segment_ptr, &offset);
    if (((segment_dot_offset * segment_dot_offset) -
         (segment_sq * 4.0f * (x2_MMathVectorDotProduct(&offset, &offset) - (radius * radius)))) >= 0.0f) {
        return 1;
    }
    return 0;
}

int x2_sefLineFlag4000Count = 0;
int x2_sefVectorMode = 0;
SefEffectRecord *x2_sefCameraOwnerRecord = 0;
int x2_sefEffectRecordCount = 64;
int x2_sefLineDataCount = 192;
int x2_sefPtAllocCount = 1100;
int x2_sefEffectListSavedFlag = 0;
int x2_sefParentLine = -1;
s16 x2_sefInitialized = 0;
int x2_sefGateOwnerZeroFlag = 0;
s16 x2__hitFlag = 0;
s16 x2__hitSignal = 0;
s16 x2__seSignal = 0;
s16 x2__sefBattleMode = 0;
float x2_sefTimeScale = 1.0f;
float x2_sefPointTimeScale = 1.0f;
f32 x2_sefTrackTimeStep = 1.0f;
float x2_sefStepScale = 1.0f;
int x2_sefEffectRecordHead = 0;
extern int x2_sefParentLine;
extern int x2_sefLinkedPointHandle;

float x2_sefIdleStartFrame = -0.100000001f;
extern SefEffectRecord *x2_sefCurrentRecord;
void x2_sefTransformPartPoint(SefTransformState *part, Vector4 *out, int mode, const Vector4 *in);
float x2_sefPlacePart(SefPoint *placement, Vector4 *out, int mode);
void x2_sefAccumulateEntryInfluence(Vector4 *position, int *offset, float radius);

/* Returns the point of handle, or 0 for a free (negative) handle. */
static inline SefPoint *sefPointState(int handle) {
    if (handle < 0) {
        return 0;
    }
    return &x2_sefPtAllocatorState->points[handle];
}

/* Steps the 256 points of the line one frame: fills the line's work block, then for every live point advances
 * its life, samples its tracks, moves it and frees it once its life runs out. Adds the stepped points to the entry's
 * counters and returns their number. */
int x2_sefExecLineLocalData(SefLocalData *data, int frame) {
    SefLineScratch *scratch;
    SefTrackKey16 *angleKeys;
    SefPoint *point;
    SefPoint *linked;
    float spin;
    int pointFlags;
    int count;
    int i;
    int link;
    int handle;
    DoublewordVector4 *imageOffset;
    int useLower;
    int countWeight;
    int directionBits;

    scratch = &sefScratch;
    count = 0;
    imageOffset = &data->imageOffset;
    scratch->scaleKeys = data->scaleKeys;
    scratch->entryId = x2_sefCurrentRecord->entryId;
    angleKeys = data->angleKeys;
    scratch->drift = &data->drift;
    scratch->angleKeys = angleKeys;
    scratch->timeScale = x2_sefPointTimeScale;
    scratch->imageOffset = imageOffset;
    scratch->sizeKeys = data->sizeKeys;
    scratch->alphaKeys = data->alphaKeys;
    scratch->colorKeys = data->colorKeys;
    scratch->directionKeys = data->keys[4];
    scratch->angleKind = angleKeys != 0 ? ((short *)angleKeys)[-2] : 0;
    scratch->placementKind = scratch->angleKeys != 0 ? ((short *)scratch->angleKeys)[-9] : 0;
    scratch->angleParameter = scratch->angleKeys != 0 ? ((short *)scratch->angleKeys)[-1] : 0;
    directionBits = (unsigned short)data->directionMode;
    scratch->attachedKind = (unsigned short)((short *)data->keys[0])[-2] - 16U < 2;
    scratch->sameKind = directionBits == scratch->angleKind;
    scratch->directionMode = directionBits;
    scratch->attached = data->in_use & 1;
    scratch->partPlaced = (data->in_use & 0x1000) && data->partKeys != 0;
    scratch->rotate = SEF_LINE_IMAGE_KIND(data) != 4 || scratch->angleParameter != 0;
    scratch->offsetImage = (imageOffset->words[1] | imageOffset->words[0]) != 0;
    scratch->constAngle = data->constantKeys & 1;
    scratch->constDirection = data->constantKeys & 2;
    scratch->constScale = data->constantKeys & 0x10;
    scratch->constColor = data->constantKeys & 8;
    scratch->constSize = data->constantKeys & 0x20;
    scratch->gravity = x2_sefPointMotion.gravity;
    scratch->fixedGravity = x2_sefPointMotion.fixedGravity;
    scratch->bounce = x2_sefPointMotion.bounce;
    scratch->floor = x2_sefPointMotion.floor;
    scratch->moving = data->in_use & 8;
    scratch->placed = SEF_LINE_IMAGE_FLAGS(data) & 0x10;
    scratch->partMode = -1;
    if (data->partKeys != 0) {
        scratch->partMode = ((signed char *)data->partKeys)[15];
    }
    scratch->billboard = data->in_use & 0xC00;
    /* Placement kinds from 0x2000 up are the special modes of sefCalcLocalMatrix and take no point. The original still
     * asked for one: kind 0x3000 reached the slot arm of kind 4 with slot 0x1FFF, which read and flagged memory far
     * behind the table of the kind (only when the request had one) and produced a vector nothing reads. */
    if (scratch->placementKind >= 32 && scratch->placementKind < 0x2000) {
        x2_sefGetPoint(&scratch->placementPoint, 0, scratch->placementKind);
    }
    if (scratch->angleKind >= 32) {
        x2_sefGetPoint(&scratch->anglePoint, 0, scratch->angleKind);
    }
    for (i = 0; i < SEF_LINE_PARTICLE_COUNT; i++) {
        handle = data->pointHandles[i];
        if (handle < 0) {
            continue;
        }
        point = &x2_sefPtAllocatorState->points[handle];
        x2_sefTrackTimeStep = scratch->step = scratch->timeScale * point->speed;
        if (point->life < 2048.0f) {
            point->life -= scratch->step;
        }
        if (point->life >= 0.0f) {
            spin = 0.0f;
            pointFlags = scratch->sameKind;
            if (scratch->partPlaced) {
                x2_sefTransformPartPoint(point, &scratch->position, scratch->partMode, 0);
            } else {
                QuadwordCopyT0(&scratch->position, &point->position);
            }
            if (!scratch->constColor) {
                x2_sefSampleColorTrack(scratch->colorKeys, &point->colorCursor, &point->colorScale);
            }
            if (scratch->alphaKeys != 0) {
                x2_sefSampleTrackTruncated(scratch->alphaKeys, &point->alphaTrack);
            }
            if (!scratch->constSize) {
                x2_sefSampleTrack(scratch->sizeKeys, &point->sizeTrack);
            }
            if (data->partKeys != 0) {
                x2_sefLerpVector(data->partKeys, &point->partCursor);
            }
            if (!scratch->constAngle && x2_sefLerpVector(scratch->angleKeys, &point->angleCursor)) {
                x2_sefSetTransformRotation(point, scratch->rotate);
            }
            if (!scratch->constDirection && x2_sefLerpVector(scratch->directionKeys, &point->directionCursor)) {
                x2_MMathNormalizeVector2(&point->direction, &point->direction);
            }
            link = point->link;
            x2_sefLinkedPointHandle = link;
            if (x2_sefParentLine >= 0 && link >= 0) {
                linked = &x2_sefPtAllocatorState->points[link];
            } else {
                linked = 0;
            }
            x2_sefLinkedPoint = linked;
            if (linked != 0 && linked->life == 0.0f) {
                x2_sefLinkedPointHandle = -1;
                point->link = -1;
                x2_sefLinkedPoint = 0;
            }
            if (!scratch->constScale && x2_sefLerpVector(scratch->scaleKeys, &point->scaleCursor)) {
                Vu0SefMulVectorXYZ(&point->scale, &point->scaleValue, &point->baseScale);
            }
            point->color = point->colorValue;
            point->color.lane[3] = point->alphaTrack.sampled_s16;
            if (scratch->offsetImage) {
                x2_sefAddVectorFraction(&point->drift, &scratch->imageOffset->vector);
            }
            if (scratch->placed) {
                x2_sefAccumulateEntryInfluence(&scratch->placement, point->color.lane,
                                            point->scaleValue.x *
                                                x2_sefPlacePart(point, &scratch->placement, scratch->partMode));
            }
            if (scratch->moving) {
                x2_sefStepCurveTrack(data, point, 0, scratch->step);
            } else {
                point->age += scratch->step;
            }
            if (data->spinKeys != 0) {
                x2_sefSampleTrack(data->spinKeys, &point->spinTrack);
                spin = point->spinTrack.sampled;
                if (spin != 0.0f) {
                    pointFlags |= 2;
                }
            }
            if (scratch->attached) {
                if (scratch->attachedKind && x2_sefLinkedPoint != 0) {
                    if (point->flags & 0x10) {
                        Vu0SefAddVectorXYZ(&point->position, &point->position, &x2_sefLinkedPoint->offset);
                    } else {
                        point->flags |= 0x10;
                    }
                } else if (point->flags & 0x10) {
                    Vu0SefAddVectorXYZ(&point->position, &point->position, scratch->drift);
                } else {
                    point->flags |= 0x10;
                }
            }
            x2_sefMoveParticle(point, scratch->directionMode, (int)point->life, spin);
            if (scratch->rotate) {
                if (scratch->attached) {
                    point->flags &= ~4;
                }
                x2_sefCalcLocalMatrix(point, scratch->angleKind, scratch->placementKind, pointFlags);
            }
            if (scratch->partPlaced) {
                x2_sefTransformPartPoint(point, &scratch->target, scratch->partMode, 0);
                sefSubXYZ(&point->offset, &scratch->target, &scratch->position);
            } else {
                sefSubXYZ(&point->offset, &point->position, &scratch->position);
            }
            count++;
        } else {
            point->life = 0.0f;
            x2_sefFreeLocalData(data, i);
        }
    }
    if (SEF_LINE_IMAGE_KIND(data) == 4) {
        useLower = ((short *)data->keys[0])[-2] == 8 || scratch->directionMode == 8;
        countWeight = scratch->angleParameter != 0 ? 17 : 14;
        if (SEF_LINE_IMAGE_FLAGS(data) & 0x4000) {
            countWeight *= 2;
        }
        countWeight *= count;
        if (useLower) {
            sefEntryCounts[scratch->entryId].screenSprites += countWeight;
        } else {
            sefEntryCounts[scratch->entryId].worldSprites += countWeight;
        }
    } else {
        sefEntryCounts[scratch->entryId].modelPoints += count;
    }
    if ((sefRequestBuffer.flags & 0x880) == 0x80) {
        return 1;
    }
    if ((sefRequestBuffer.flags & 0x800) && count <= 0) {
        data->startFrame = x2_sefIdleStartFrame;
    }
    return count;
}

/* Frees particle handle `index` of the record when it is in range and
 * returns -1; out of range, returns the handle's byte offset in the record. */
int x2_sefFreeLocalData(SefLocalData *data, unsigned int index) {
    int in_range = index < SEF_LINE_PARTICLE_COUNT;
    int offset = (int)(index * sizeof(short) + offsetof(SefLocalData, pointHandles));

    if (in_range != 0) {
        short *handle = &data->pointHandles[index];

        x2_sevFreePtAllocator(*handle);
        offset = -1;
        *handle = -1;
    }
    return offset;
}

/* Claims the next free particle handle of the record from its cursor: the scan
 * stops at the first free handle before the cursor wraps to its start, and the
 * cursor moves past the claimed index. Returns the index, or -1 when none is free. */
int x2_sefAllocLocalData(SefLocalData *data) {
    int index;
    int end;
    int handle;

    index = data->cursor;
    end = (index - 1) & (SEF_LINE_PARTICLE_COUNT - 1);
    for (; index != end; index = (index + 1) & (SEF_LINE_PARTICLE_COUNT - 1)) {
        if (data->pointHandles[index] < 0) {
            break;
        }
    }
    if (index == end) {
        return -1;
    }
    handle = x2_sevAllocPtAllocator();
    if (handle < 0) {
        return -1;
    }
    data->pointHandles[index] = handle;
    data->cursor = (index + 1) & (SEF_LINE_PARTICLE_COUNT - 1);
    return index;
}

void x2_sefDestroyLocalData(SefLocalData *data) {
    int i;

    for (i = 0; i < SEF_LINE_PARTICLE_COUNT; i++) {
        if (data->pointHandles[i] >= 0) {
            x2_sefFreeLocalData(data, i);
        }
    }
}

/* The line script header: the two table indices scGetImmAdrImmIdx2 reads, then the scalars. */
typedef struct SefLineScript {
    unsigned short tables[2]; /* +0x00 */
    float gravity;            /* +0x04 */
    float height;             /* +0x08 */
    short collision;          /* +0x0c */
    short noAttach;           /* +0x0e */
} SefLineScript;

/* The script record the offsets of the running record's tables start from (SefEffectRecord.loadTag). */
static void *sefCurrentLoadTag;
float x2_sefStartFrameEpsilon = 9.99999975e-06f;
/* The z rotations for the two axis-aligned directions sefDiagonalPositiveDirection and sefDiagonalNegativeDirection. */
extern int x2_sefVectorMode;
Vector4 x2_sefDiagonalPositiveDirection = {.x = 1.0f, .y = 1.0f, .z = 0.0f, .w = 0.0f};
Vector4 x2_sefDiagonalNegativeDirection = {.x = 1.0f, .y = -1.0f, .z = 0.0f, .w = 0.0f};
int x2_sefAnalyzeAnim(SefLocalData *object);

/* Copies the xyz of a constant key and sets w to 1. */
static inline void sefCopyKeyVector(Vector4 *destination, const SefTrackKey16 *key) {
    destination->x = key->value[0];
    destination->y = key->value[1];
    destination->z = key->value[2];
    destination->w = 1.0f;
}

/* Nonzero test of all four lanes, as two doublewords. */
static inline int sefIsVectorNonZero(DoublewordVector4 *vector) {
    return (vector->words[1] | vector->words[0]) != 0;
}

/* Copies the unit matrix: rows 0..2 from MMathUnitMatrix, row 3 the origin (0, 0, 0, 1). */
static inline void sefCopyUnitMatrix(Matrix4 *dst) {
    memmove(*dst, x2_MMathUnitMatrix, sizeof(Vector4) * 3);
    zgs_vec_set_row(*dst, 3, sefOrigin());
}

void x2_sefInitLineData(SefLocalData *line, int startTime, int frame, SefLineScript *script, int link, int count,
                     int flags) {
    SefTrackKey16 *keys;
    unsigned short *lineTable;
    unsigned short *keyTable;
    Vector4 *origin;
    Vector4 direction;
    float gravity;
    float height;
    short noAttach;
    short collision;
    int hasDirection;
    unsigned short imageFlags;
    int positionMode;

    keyTable = (unsigned short *)x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, script->tables, 0);
    lineTable = (unsigned short *)x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, script->tables, 1);
    gravity = script->gravity;
    height = script->height;
    collision = script->collision;
    noAttach = script->noAttach;
    x2_sefMemZero(line, sizeof(SefLocalData));
    x2_sefMemFillWords(line->pointHandles, -1, sizeof(line->pointHandles));
    line->cursor = 0;
    line->link = link;
    line->pointCount = 0;
    line->frame = 0;
    line->mode = count == 0;
    if (frame == 0) {
        line->mode |= 2;
    }
    line->gravity = gravity;
    line->collision = collision;
    line->height = height;
    line->emitFrame = -0x800;
    line->in_use = line->in_use | flags | 0x20;
    line->count = 0;
    if (frame != 0) {
        line->startFrame = (float)(frame - startTime) - x2_sefStartFrameEpsilon;
    }
    if (noAttach != 0) {
        line->in_use |= 0x100;
    }
    line->keys[0] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 0);
    line->keys[1] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 1);
    line->keys[2] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 2);
    line->keys[3] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 3);
    line->keys[4] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 4);
    line->keys[5] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 5);
    line->keys[6] = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, keyTable, 6);
    x2_sefNoiseNextVector(&line->noise);
    Vu0SefMulVectorXYZ(&line->noise, &line->noise, &line->keys[0][-1]);
    if (line->keys[1] != 0 && line->keys[1][1].key == SEF_TRACK_END_KEY) {
        sefCopyKeyVector(&line->rotationValue, line->keys[1]);
    }
    if (line->keys[3] != 0 && line->keys[3][1].key == SEF_TRACK_END_KEY) {
        sefCopyKeyVector(&line->scaleValue, line->keys[3]);
    }
    if (line->keys[0] != 0 && line->keys[0][1].key == SEF_TRACK_END_KEY) {
        sefCopyKeyVector(&line->positionValue, line->keys[0]);
    }
    if (line->keys[2] != 0 && line->keys[2][1].key == SEF_TRACK_END_KEY) {
        sefCopyKeyVector(&line->velocityValue, line->keys[2]);
    }
    if ((short)lineTable[0] == 0x800) {
        x2_sefCurrentRecord->flags |= 0x4000000;
    }
    line->pointLife = lineTable[0];
    line->speedVariation = lineTable[2];
    line->scaleKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 4);
    line->angleKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 5);
    line->colorKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 6);
    line->alphaKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 7);
    line->partKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 8);
    line->spinKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 9);
    line->sizeKeys = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 11);
    line->images = x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, lineTable, 10);
    sefCopyUnitMatrix(&line->matrix);
    if (line->angleKeys != 0) {
        origin = (Vector4 *)&line->angleKeys[-2];
        hasDirection = (*(int *)&origin->z | *(u64 *)origin) != 0;
        if (hasDirection) {
            if (x2_MMathIsVectorEqual(origin, &x2_sefDiagonalPositiveDirection)) {
                line->in_use |= 0x40;
                x2_MMathRotateMatrixZ(&line->matrix, 0, SEF_QUARTER_PI);
            } else if (x2_MMathIsVectorEqual(origin, &x2_sefDiagonalNegativeDirection)) {
                line->in_use |= 0x40;
                x2_MMathRotateMatrixZ(&line->matrix, 0, -SEF_QUARTER_PI);
            } else if ((short)x2_sefGetDirMatrix(&line->matrix, (Vector4 *)&line->angleKeys[-2], x2_sefDirectionAxes) != 0) {
                line->in_use |= 0x40;
            }
        }
        if (line->angleKeys[1].key == SEF_TRACK_END_KEY) {
            line->constantKeys |= 1;
        }
    }
    if (line->sizeKeys != 0) {
        if (line->sizeKeys[1].key == SEF_TRACK_END_KEY) {
            line->constantKeys |= 0x20;
        }
        line->scaleTime = line->sizeKeys[-1].value;
    }
    if (line->alphaKeys != 0 && line->alphaKeys[1].key == SEF_TRACK_END_KEY) {
        line->constantKeys |= 0x40;
    }
    if (line->scaleKeys != 0 && line->scaleKeys[1].key == SEF_TRACK_END_KEY) {
        line->constantKeys |= 0x10;
    }
    if (line->colorKeys != 0 && line->colorKeys[1].key == SEF_TRACK_END_KEY) {
        line->constantKeys |= 8;
    }
    keys = line->keys[4];
    if (keys != 0) {
        line->directionMode = (unsigned short)keys[-1].key;
        if (keys[1].key == SEF_TRACK_END_KEY) {
            sefCopyKeyVector(&direction, keys);
            if (*(u64 *)&direction == 0) {
                if (direction.z == 1.0f) {
                    line->in_use |= 0x400;
                } else if (direction.z == -1.0f) {
                    line->in_use |= 0x800;
                }
            }
            x2_MMathNormalizeVector2(&line->direction, &direction);
            line->constantKeys |= 2;
        }
    }
    if (line->images != 0) {
        line->imageOffset.vector.x = ((Vector4 *)line->images)[-1].x;
        line->imageOffset.vector.y = ((Vector4 *)line->images)[-1].y;
        line->imageOffset.vector.z = ((Vector4 *)line->images)[-1].z;
        line->imageOffset.vector.w = ((Vector4 *)line->images)[-1].w;
        if (sefIsVectorNonZero(&line->imageOffset)) {
            line->in_use |= 0x200;
        }
    }
    if (x2_sefAnalyzeAnim(line) >= 2) {
        line->in_use |= 8;
    }
    imageFlags = SEF_LINE_IMAGE_FLAGS(line);
    if (imageFlags & 0x20) {
        line->in_use |= 0x4000;
    }
    if (imageFlags & 0x80) {
        line->in_use |= 0x80;
    }
    positionMode = (unsigned short)line->keys[0][-1].key;
    if (positionMode != 16 && positionMode != 17) {
        x2_sefVectorMode = 0;
        x2_sefGetPosition(&line->position, 0, (short)positionMode);
    }
}

/* The built-in line-data pool: SEF_LINE_DATA_POOL_COUNT records (sefStartWithMemory can move the records into a block
 * of the caller). */
static SefLocalData sefLineDataPool[SEF_LINE_DATA_POOL_COUNT];
SefLocalData *x2_sefLineDataRecords = sefLineDataPool;
extern int x2_sefLineDataCount;

int x2_sefAllocLineData(void) {
    SefLocalData *line;
    int index;

    index = 0;
    if (index < x2_sefLineDataCount) {
        line = x2_sefLineDataRecords;
        do {
            if ((unsigned short)line->in_use == 0) {
                line->in_use = 32;
                return index;
            }
            line++;
        } while (++index < x2_sefLineDataCount);
    }
    return -1;
}

void x2_sefFreeLineData(int line_index) {
    if (line_index >= 0) {
        if (line_index < x2_sefLineDataCount) {
            SefLocalData *line = 0;

            if (line_index >= 0) {
                line = x2_sefLineDataRecords + line_index;
            }
            x2_sefDestroyLocalData(line);
            line->in_use = 0;
        }
    }
}

/* Pixel formats of an indexed texture: 8-bit and 4-bit indices. */
#define SEF_TEXTURE_FORMAT_INDEX8 0x13
#define SEF_TEXTURE_FORMAT_INDEX4 0x14

/* Records the texture of an image packet: the texture word the effect program reads from each record (packet->tex0),
 * as the original built it. It names the image by its base block (image->basePointer) and its palette by its block
 * (palette->basePointer), both at the places the image mapper gave the chunks, with the buffer width in units of 64
 * pixels (image->bufferWidthPixels >> 6), the pixel format (format: 8-bit or 4-bit indices), the width and height
 * exponents, the texture's alpha used, the texture modulated by the colour, a palette of 32-bit colours in its first
 * storage mode at entry 0 and loaded with the draw. x2_effect_texture finds the picture of the pair by the two blocks
 * in the file's twin. */
static void sefSetImageTexture(SefImagePacket *packet, const SvTypeListEntry *image, const SvTypeListEntry *palette,
                               int format) {
    packet->tex0 = ((u64)image->basePointer & 0x3FFF) | ((u64)((image->bufferWidthPixels >> 6) & 0x3F) << 14) |
                   ((u64)(format & 0x3F) << 20) | ((u64)(image->textureWidthExponent & 0xF) << 26) |
                   ((u64)(image->textureHeightExponent & 0xF) << 30) | (1ULL << 34) /* the texture's alpha */
                   | ((u64)palette->basePointer & 0x3FFF) << 37 | (1ULL << 61);    /* load the palette */
}

int x2_sefAnalyzeAnim(SefLocalData *object) {
    int packetCount;
    SefAnalyzeRecord *records;
    SefImagePacket *packet;
    SefImagePacket *altPacket;
    short *altPaletteId;
    int psm;

    records = object->animRecords;
    packetCount = 0;
    if (records->time != SEF_LIST_END) {
        altPacket = object->altPackets;
        packet = object->packets;
        do {
            int flags;
            short mapperIndex;
            float animScale;
            SvTypeListEntry *image;
            SvTypeListEntry *palette;

            flags = records->flags;
            mapperIndex = x2_sefCurrentRecord->entryId;
            if ((flags & 0x10) != 0) {
                if (records[packetCount].imageId == 0 || records[packetCount].altImageId == 0) {
                    x2_sefMemClear(packet, sizeof(*packet));
                    packet->resourceKind = 4;
                    flags |= 0x2000;
                    packet->flags = flags;
                    break;
                }
            }
            if ((records[packetCount].imageId & 0x100) != 0) {
                flags |= 0x2000;
                image = x2_svGetImageListItem(0, records[packetCount].imageId);
                palette = x2_svGetImageListItem(0, records[packetCount].altImageId);
            } else {
                image = x2_svGetImageListItem(mapperIndex, records[packetCount].imageId);
                palette = x2_svGetImageListItem(mapperIndex, records[packetCount].altImageId);
            }
            if (image != 0 && palette != 0) {
                if (packetCount < SEF_IMAGE_PACKET_COUNT) {
                    packet->flags = flags;
                    animScale = SEF_IMAGE_PACKET_SCALE;
                    packet->time = (float)records[packetCount].time;
                    packet->scaledWidth = (float)image->width * animScale;
                    packet->scaledHeight = (float)image->height * animScale;
                    packet->resourceKind = image->resourceKind;
                    psm = image->bitsPerPixel == 8 ? SEF_TEXTURE_FORMAT_INDEX8 : SEF_TEXTURE_FORMAT_INDEX4;
                    packet->image = image->data;
                    packet->palette = palette->data;
                    sefSetImageTexture(packet, image, palette, psm);
                    if (records[packetCount].imageId2 != 0 &&
                        *(altPaletteId = &records[packetCount].altImageId2) != 0) {
                        image = x2_svGetImageListItem(mapperIndex, records[packetCount].imageId2);
                        palette = x2_svGetImageListItem(mapperIndex, *altPaletteId);
                        if (image != 0 && palette != 0) {
                            if (packetCount < SEF_ALT_PACKET_COUNT) {
                                packet->flags |= 0x4000;
                                altPacket->image = image->data;
                                altPacket->scaledWidth = (float)image->width * animScale;
                                altPacket->scaledHeight = (float)image->height * animScale;
                                altPacket->resourceKind = image->resourceKind;
                                altPacket->palette = palette->data;
                                psm = image->bitsPerPixel == 8 ? SEF_TEXTURE_FORMAT_INDEX8 : SEF_TEXTURE_FORMAT_INDEX4;
                                sefSetImageTexture(altPacket, image, palette, psm);
                            }
                        } else {
                            memset(altPacket, 0, sizeof(*altPacket));
                        }
                    }
                }
            } else {
                memset(packet, 0, sizeof(*packet));
            }
            altPacket++;
            packet++;
            packetCount++;
        } while (records[packetCount].time != SEF_LIST_END);
    }
    return packetCount;
}

static Vector4 sefLinkedPositionVector;
f32 x2_sefFrameJitterScale = 0.00999999978f;
f32 x2_sefParticleDegToRad = 0.0174532924f;
void x2_sefGetStartPos(Vector4 *pos, SefLocalData *object);
void x2_sefGetTargetPos(Vector4 *pos, SefLocalData *object);

/* Copies a key vector with w = 1. */
static inline void sefCopyKeyPoint(Vector4 *destination, const SefKeyRecord *source) {
    destination->x = source->vector.x;
    destination->y = source->vector.y;
    destination->z = source->vector.z;
    destination->w = 1.0f;
}

/* Sets all four lanes to 1. */
static inline void sefSetOnes(Vector4 *destination) {
    *destination = zgs_vec_make(1.0f, 1.0f, 1.0f, 1.0f);
}

/* Non-zero when any of x, y, z of the vector is set (the w word is not read). */
static inline int sefVectorIsSet(Vector4 *vector) {
    return (((int *)vector)[2] | *(long long *)vector) != 0;
}

/* Creates one particle of the line: claims a particle handle, clears the particle, sets its start and target
 * positions and runs the first animation step, then applies the line's random rotation, spin, velocity, tint,
 * point, angle, texture, size and color keys. Returns the particle index, or -1 when none is free. */
int x2_sefCreateParticle(SefLocalData *data, int kind) {
    Vector4 rotation;
    Vector4 sizeNoise;
    Vector4 colorNoise;
    SefKeyRecord *keys[6];
    SefTransformState *particle;
    SefKeyRecord *key;
    Vector4 *scaleTarget;
    Vector4 *noise;
    Vector4 *origin;
    int index;
    int result;
    int updateMatrix;
    short rotationKeyMode;
    f32 colorValue;

    /* The six key tables of the points: scale, rotation, color, texture, spin and point, read as key records. */
    keys[0] = (SefKeyRecord *)data->scaleKeys;
    keys[1] = (SefKeyRecord *)data->angleKeys;
    keys[2] = (SefKeyRecord *)data->colorKeys;
    keys[3] = (SefKeyRecord *)data->alphaKeys;
    keys[4] = (SefKeyRecord *)data->spinKeys;
    keys[5] = (SefKeyRecord *)data->partKeys;
    index = x2_sefAllocLocalData(data);
    result = -1;
    if (index >= 0) {
        particle = &x2_sefPtAllocatorState->points[data->pointHandles[index]];
        if (particle != 0) {
            x2_sefMemZero(particle, sizeof(SefPoint));
            particle->kind = kind;
            x2_sefGetStartPos(&particle->position, data);
            rotationKeyMode = 0;
            x2_sefGetTargetPos(&particle->targetPosition, data);
            QuadwordCopyT0(&particle->colorBase, &sefLinkedPositionVector);
            origin = &particle->origin;
            *origin = particle->position;
            particle->speed = 1.0f;
            particle->frame.f = data->pointLife;
            if (data->speedVariation != 0) {
                particle->speed += x2_sefNoiseNext() * (data->speedVariation * x2_sefFrameJitterScale);
            }
            x2_sefStepCurveTrack(data, particle, -1, 1.0f);
            if (keys[1] != 0) {
                rotationKeyMode = keys[1][-1].header.mode;
            }
            updateMatrix = 0;
            /* The motion state is the image packet the curve cursor is on: resource kind 4 keeps the rotation. */
            if ((short)particle->curve.segment_a->resourceKind != 4 || rotationKeyMode != 0) {
                updateMatrix = 1;
            }
            if (keys[1] != 0) {
                x2_sefNoiseNextVector(&rotation);
                Vu0SefMulVectorXYZ(&rotation, &rotation, &keys[1][-1].vector);
                particle->angle_base = rotation.z;
                if (updateMatrix != 0 && sefVectorIsSet(&rotation)) {
                    x2_MMathRotateMatrixYXZ(&particle->local_matrix, 0, &rotation);
                    particle->flags |= 8;
                }
            }
            if (data->sizeKeys != 0) {
                particle->spinSpeed = data->sizeKeys->value;
                if (data->scaleTime != 0.0f) {
                    particle->spin = x2_sefRandf() * data->scaleTime;
                }
            }
            particle->part_matrix[3][3] = 1.0f;
            particle->cached_matrix[3][3] = 1.0f;
            if (data->keys[4] != 0) {
                SefKeyRecord *velocityKey = (SefKeyRecord *)data->keys[4];

                if (velocityKey[-1].header.mode != 0) {
                    /* The header vector of the velocity keys times the random vector, times the degree factor; the
                     * header's fourth word is kept as it is. */
                    Vector4 velocity;

                    x2_sefNoiseNextVector(&particle->velocity);
                    velocity = velocityKey[-1].vector;
                    velocity.x = velocity.x * particle->velocity.x;
                    velocity.y = velocity.y * particle->velocity.y;
                    velocity.z = velocity.z * particle->velocity.z;
                    velocity.x = velocity.x * x2_sefParticleDegToRad;
                    velocity.y = velocity.y * x2_sefParticleDegToRad;
                    velocity.z = velocity.z * x2_sefParticleDegToRad;
                    particle->velocity = velocity;
                }
                if (data->constantKeys & 2) {
                    QuadwordCopyT0(&particle->direction, &data->direction);
                }
            } else {
                particle->direction.w = 1.0f;
            }
            if (keys[5] != 0 && keys[5][1].header.kind == SEF_TRACK_END_KEY) {
                sefCopyKeyPoint(&particle->point, keys[5]);
            }
            if (keys[1] != 0 && (data->constantKeys & 1)) {
                sefCopyKeyPoint(&particle->angles, keys[1]);
                x2_sefSetTransformRotation(particle, updateMatrix);
                if (updateMatrix != 0) {
                    sefStoreTransform(particle);
                }
            }
            if (keys[3] != 0) {
                particle->textureIndex.i = keys[3][-1].header.kind;
                if (data->constantKeys & 0x40) {
                    particle->textureFrame = (int)(keys[3]->vector.y);
                }
            }
            particle->scale.w = 1.0f;
            scaleTarget = &particle->sizeScale;
            sefSetOnes(scaleTarget);
            key = keys[0];
            if (key != 0) {
                if (key[-1].header.y < 0.0f) {
                    if (key[-1].header.x != 0.0f) {
                        scaleTarget->x = particle->sizeScale.y = particle->sizeScale.z =
                            1.0f - x2_sefNoiseNext() * key[-1].header.x;
                    }
                } else {
                    noise = &sizeNoise;
                    x2_sefNoiseNextVector(noise);
                    Vu0SefMulVectorXYZ(noise, noise, &key[-1].vector);
                    Vu0SefSubVectorXYZ(scaleTarget, scaleTarget, noise);
                }
                Vu0SefScaleVectorXYZNI(scaleTarget, scaleTarget, key[-1].vector.w);
                if (data->constantKeys & 0x10) {
                    SefKeyRecord *source = keys[0];
                    Vector4 *scale;

                    sefCopyKeyPoint(&particle->scaleKeyValue, source);
                    scale = &particle->scale;
                    Vu0SefMulVectorXYZ(scale, &particle->scaleKeyValue, scaleTarget);
                }
            } else {
                particle->scaleKeyValue.w = 1.0f;
            }
            scaleTarget = &particle->colorScale;
            sefSetOnes(scaleTarget);
            key = keys[2];
            if (key == 0) {
                return index;
            }
            if (key[-1].header.y < 0.0f) {
                if (key[-1].header.x != 0.0f) {
                    colorValue = 1.0f - x2_sefNoiseNext() * key[-1].header.x;
                    particle->colorScale.z = colorValue;
                    particle->colorScale.y = colorValue;
                    scaleTarget->x = colorValue;
                }
            } else {
                noise = &colorNoise;
                x2_sefNoiseNextVector(noise);
                Vu0SefMulVectorXYZ(noise, noise, &key[-1].vector);
                Vu0SefSubVectorXYZ(scaleTarget, scaleTarget, noise);
            }
            if (data->constantKeys & 8) {
                /* colour = the colour scale times (key.xyz, 1), x, y and z clamped to 255, as integers */
                float lanes[4];
                int lane;

                lanes[0] = scaleTarget->x * keys[2]->vector.x;
                lanes[1] = scaleTarget->y * keys[2]->vector.y;
                lanes[2] = scaleTarget->z * keys[2]->vector.z;
                lanes[3] = 1.0f;
                for (lane = 0; lane < 3; lane++) {
                    lanes[lane] = zgs_vec_min(lanes[lane], 255.0f);
                }
                for (lane = 0; lane < 4; lane++) {
                    particle->colorLanes[lane] = zgs_vec_to_fixed(lanes[lane], 0);
                }
            }
        }
        result = index;
    }
    return result;
}

extern short x2_sefLinkedPartIndex;
/* The camera pair the effect update keeps: the active camera's transform of this frame and of the previous one, the
 * motion of its translation row between them and the camera's inverse transform. */
typedef struct SefCameraState {
    Matrix4 current;  /* +0x00 */
    Matrix4 previous; /* +0x40 */
    Vector4 motion;   /* +0x80: current[3] - previous[3] (xyz) */
    Matrix4 *inverse; /* +0x90 */
    int valid;        /* +0x94: previous holds a transform */
    unsigned char unmodeled_98[0xA0 - 0x98];
} SefCameraState;

extern SefCameraState x2_sefCameraState;
unsigned short x2_sefLinkedIdTable61[32] = {68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83,
                                         84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 0,  0,  0,  0};
unsigned short x2_sefLinkedIdTable62[24] = {70, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82,
                                         83, 84, 85, 86, 0,  0,  0,  0,  0,  0,  0,  0};

int x2_sefExecLineGlobalData(SefLocalData *data, int frame) {
    SefTrackKey16 **keys;
    int tableIndex;
    unsigned short *idTable;
    SefTrackKey16 *positionKey;
    int fromPoint;
    int fromTarget;
    int emitInterval;
    int pointsPerEmit;
    int framesSinceEmit;
    short pointHandle;
    int linkedId;
    int pointIndex;
    int remaining;
    unsigned short positionKind;
    unsigned short pointKind;
    unsigned short tableSource;
    int result;

    keys = data->keys;
    positionKind = keys[0][-1].key;
    fromPoint = (unsigned int)(positionKind - 16) < 2;
    fromTarget = (unsigned int)((unsigned short)keys[2][-1].key - 16) < 2;
    emitInterval = data->emitInterval;
    result = 1;
    if (positionKind & 0x40) {
        x2_sefCurrentRecord->flags |= 0x10;
    }
    x2_sefLinkedPoint = 0;
    x2_sefLinkedPartIndex = -1;
    data->emitOffset = sefOrigin();
    if (!fromPoint) {
        x2_sefGetPosition(&sefLinkedPositionVector, 0, keys[0][-1].key);
        x2_sefGetPosition(&data->emitPosition, &data->positionValue, keys[0][-1].key);
        sefAddXYZ(&data->emitPosition, &data->emitPosition, &data->noise);
    }
    if (!fromTarget) {
        x2_sefGetPosition(&data->emitVelocity, &data->velocityValue, keys[2][-1].key);
    }
    positionKey = keys[0];
    if (positionKey[-1].key == 1) {
        data->emitOffset = x2_sefCameraState.motion;
    } else if (positionKey[-1].key == 2 || positionKey[-1].key == 7) {
        data->emitOffset = sefOrigin();
    }
    if (emitInterval <= 0 || (sefRequestBuffer.flags & 0x80)) {
        return result;
    }
    framesSinceEmit = frame - data->emitFrame;
    if (framesSinceEmit == 0) {
        return result;
    }
    if (framesSinceEmit >= emitInterval) {
        data->emitFrame = frame;
        pointsPerEmit = data->pointsPerEmit;
        if (x2_sefParentLine >= 0) {
            SefLocalData *line = &x2_sefLineDataRecords[x2_sefParentLine];

            if (line == 0) {
                return result;
            }
            for (pointIndex = 0; pointIndex < SEF_LINE_PARTICLE_COUNT; pointIndex++) {
                pointHandle = line->pointHandles[pointIndex];
                if (pointHandle >= 0) {
                    x2_sefLinkedPointHandle = pointHandle;
                    x2_sefLinkedPoint = x2_sefParentLine >= 0 ? &x2_sefPtAllocatorState->points[pointHandle] : 0;
                    if (keys[0][-1].key == 0x11) {
                        x2_sefLinkedPartIndex = -1;
                        if (line->partKeys != 0) {
                            x2_sefLinkedPartIndex = (signed char)line->partKeys->unmodeled_00f[0];
                        }
                    }
                    if (fromPoint) {
                        pointKind = keys[0][-1].key;
                        if ((unsigned int)(pointKind - 16) < 2) {
                            if (x2_sefLinkedPoint != 0) {
                                sefLinkedPositionVector = x2_sefLinkedPoint->colorBase;
                            } else {
                                x2_sefGetPosition(&sefLinkedPositionVector, 0, line->keys[0][-1].key);
                            }
                        } else {
                            x2_sefGetPosition(&sefLinkedPositionVector, 0, (short)pointKind);
                        }
                        x2_sefGetPosition(&data->emitPosition, &data->positionValue, keys[0][-1].key);
                        sefAddXYZ(&data->emitPosition, &data->emitPosition, &data->noise);
                    }
                    if (fromTarget) {
                        x2_sefGetPosition(&data->emitVelocity, &data->velocityValue, keys[2][-1].key);
                    }
                    if (pointsPerEmit > 0) {
                        remaining = pointsPerEmit;
                        do {
                            x2_sefCreateParticle(data, pointHandle);
                        } while (--remaining != 0);
                    }
                }
            }
        } else {
            tableSource = positionKey[-1].key;
            if ((unsigned int)(tableSource - 0x61) < 2) {
                idTable = (short)tableSource == 0x61 ? x2_sefLinkedIdTable61 : x2_sefLinkedIdTable62;
                for (tableIndex = 0; idTable[tableIndex] != 0; tableIndex++) {
                    linkedId = idTable[tableIndex];
                    if (x2_sefGetLinkedFlag(linkedId - 0x41)) {
                        x2_sefGetPosition(&sefLinkedPositionVector, 0, linkedId);
                        x2_sefGetPosition(&data->emitPosition, &data->positionValue, linkedId);
                        sefAddXYZ(&data->emitPosition, &data->emitPosition, &data->noise);
                        if (pointsPerEmit > 0) {
                            pointIndex = pointsPerEmit;
                            do {
                                x2_sefCreateParticle(data, -1);
                            } while (--pointIndex != 0);
                        }
                    }
                }
            } else if (pointsPerEmit > 0) {
                pointIndex = pointsPerEmit;
                do {
                    x2_sefCreateParticle(data, -1);
                } while (--pointIndex != 0);
            }
        }
    }
    return result;
}

extern int x2_sefLineFlag4000Count;
float x2_sefPointMotionScale = 0.00999999978f;

/* Steps the line one frame: counts its start delay down (returns 0 while a waiting line has nothing to do), fills
 * the motion block sefPointMotion for its points, samples its six key tracks, spawns or resets through
 * sefExecLineGlobalData, keeps the velocity of a line placed on a point, applies the item transform to the floor, steps
 * the points with sefExecLineLocalData and advances the frame clock, wrapping it at 1016. Returns 1. */
int x2_sefExecLineData(SefLocalData *data, int slotFrame) {
    int started;
    int frame;
    int positionKind;
    int value; /* the direction kind, later the transform's scaled flag: one variable in the original */
    unsigned char mode;
    int velocityMode;
    short *angleKey;
    int frameMillis;
    int loopOffset;
    AlignedVector4 savedPosition;

    started = 0;
    mode = data->mode;
    frame = (int)data->frame;
    x2_sefVectorMode = 0;
    x2_sefTrackTimeStep = x2_sefPointTimeScale;
    if (!(mode & 2) || (sefRequestBuffer.flags & 0x800)) {
        float previousStart = data->startFrame;
        float nextStart = previousStart - x2_sefPointTimeScale;

        if (previousStart > 0.0f && nextStart <= 0.0f) {
            started = 1;
        }
        data->startFrame = nextStart;
        if (nextStart < 0.0f && frame != 0) {
            if ((unsigned char)(mode & 1) || (unsigned short)data->pointCount == 0) {
                data->startFrame = 0.0f;
                return 0;
            }
        }
    }
    if (data->startFrame < 0.0f) {
        data->startFrame = -1.0f;
    }
    x2_sefPointMotion.fixedGravity = (unsigned short)data->in_use & 0x100;
    x2_sefPointMotion.gravity = data->gravity * x2_sefPointTimeScale * x2_sefPointMotionScale;
    x2_sefPointMotion.bounce = data->collision * x2_sefPointMotionScale;
    x2_sefPointMotion.keys = data->keys[4];
    x2_sefPointMotion.floor = data->height + x2_sefPointMotion.floorBase;
    x2_sefPointMotion.keyParameter = x2_sefPointMotion.keys != 0 ? ((unsigned short *)x2_sefPointMotion.keys)[-1] : 0;
    sefRequestBuffer.parentLine = (data->in_use & 0x40) ? data : 0;
    if (data->in_use & 0x4000) {
        x2_sefLineFlag4000Count++;
    }
    x2_sefLerpVector(data->keys[0], &data->positionCursor);
    x2_sefLerpVector(data->keys[2], &data->velocityCursor);
    x2_sefLerpVector(data->keys[1], &data->rotationCursor);
    x2_sefLerpVector(data->keys[3], &data->scaleCursor);
    x2_sefProgressInt((SefKeyframe *)data->keys[5], &data->emitCountCursor);
    x2_sefProgressInt((SefKeyframe *)data->keys[6], &data->emitIntervalCursor);
    angleKey = (short *)data->angleKeys;
    x2_sefPointMotion.sameDirection = 0;
    if (angleKey != 0) {
        value = angleKey[-2];
        if (value == 161 && angleKey[-9] == 161) {
            x2_sefPointMotion.sameDirection = 1;
        }
    }
    if (data->startFrame >= 0.0f || started) {
        x2_sefExecLineGlobalData(data, frame);
    } else {
        velocityMode = ((short **)data->keys)[0][-2];
        if (velocityMode == 1) {
            data->velocity = x2_sefCameraState.motion;
        } else if (velocityMode == 2 || velocityMode == 7) {
            Vu0SetOrigin(&data->velocity);
        }
    }
    positionKind = ((short *)data->keys[0])[-2];
    if (positionKind >= 32) {
        QuadwordCopyT0(&savedPosition, &data->position);
        x2_sefGetPosition(&data->position, 0, positionKind);
        Vu0SefSubVectorXYZ(&data->velocity, &data->position, &savedPosition);
    }
    x2_sefGlobalTransform.scaled = 0;
    if (data->in_use & 0x2000) {
        x2_svInitItemDrawKind(&x2_sefGlobalTransform, (struct SvDrawItem *)data, x2_sefCurrentRecord->owner,
                           x2_sefCurrentRecord->object, x2_sefCurrentRecord->ownerHigh);
        value = x2_sefGlobalTransform.scaled;
        if (value != 0) {
            x2_sefPointMotion.floor += x2_sefGlobalTransform.position.y -
                                       zgs_console_div(x2_sefGlobalTransform.position.y, x2_sefGlobalTransform.scale);
        }
    }
    data->pointCount = x2_sefExecLineLocalData(data, frame);
    data->frame += x2_sefPointTimeScale;
    frameMillis = (int)(data->frame * 1000.0f);
    if (frameMillis % 10 == 9) {
        frameMillis++;
    }
    data->frame = ZGS_DOUBLE_TO_FLOAT(frameMillis * 0.001);
    if ((int)data->frame >= 1016) {
        if (data->mode & 2) {
            /* the value of the keyframe cursor sampled from keys[6] above */
            data->frame = (int)data->frame - data->emitInterval * 2;
            loopOffset = frame - data->emitFrame;
            if (data->frame <= 0.0f) {
                data->frame = 1.0f;
            }
            data->emitFrame = (int)data->frame - loopOffset - 1;
        } else {
            data->frame = 1008.0f;
        }
    }
    return 1;
}

/* Re-initializes a slot: the line handles go to 0xff (free), the id (the slot's state: a script table address or a
 * small number) and kind are set from the arguments, bit 31 of flags is cleared and lineCount is zeroed. */
void x2_sefInitEffectData(SefEffectEntry *slot, intptr_t id, int kind) {
    int flags;

    memset(slot->lineIndex, -1, sizeof(slot->lineIndex));
    slot->state = id;
    flags = slot->flags & 0x7FFFFFFF;
    slot->key = (short)kind;
    slot->flags = flags;
    slot->lineCount = 0;
}

void x2_sefDestroyEffectData(SefEffectEntry *effect) {
    int lineIndex;

    if (effect->state != 0) {
        for (lineIndex = 0; lineIndex < 32; lineIndex++) {
            x2_sefFreeEffectData(effect, lineIndex);
        }
    }
    effect->state = 0;
}

SefLocalData *x2_sefAllocEffectData(SefEffectEntry *slot, int tag) {
    int lineSlot;
    int lineHandle;

    lineSlot = (signed char)slot->lineCount;
    if ((unsigned int)lineSlot >= 32) {
        return 0;
    }
    if ((signed char)slot->lineIndex[lineSlot] >= 0) {
        return 0;
    }
    lineHandle = x2_sefAllocLineData();
    if (lineHandle < 0) {
        return 0;
    }
    slot->lineIndex[lineSlot] = lineHandle;
    slot->sortKey[lineSlot] = tag;
    slot->lineCount++;
    return &x2_sefLineDataRecords[lineHandle];
}

void x2_sefFreeEffectData(SefEffectEntry *effect, unsigned int index) {
    if (index < SEF_EFFECT_LINE_COUNT) {
        signed char *handle = &effect->lineIndex[index];

        if (*handle >= 0) {
            x2_sefFreeLineData(*handle);
            *handle = -1;
        }
    }
}

void x2_sefOrEntryFlags(const void *key, int flags);
void x2_sefClearEntryFlags(const void *key, int flags);

/* Hands flagBits to the entries of the request words p0, p1 and p2 that wordMask selects (p0 alone for no mask). */
void x2_sefApplySlotFlags(int wordMask, int flagBits, int setBits) {
    void (*applyBits)(const void *, int);
    void **requestWords;

    requestWords = sefRequestBuffer.argument;
    applyBits = setBits ? x2_sefOrEntryFlags : x2_sefClearEntryFlags;
    if (wordMask == 0) {
        applyBits(requestWords[0], flagBits);
        return;
    }
    if (wordMask & 1) {
        applyBits(requestWords[0], flagBits);
    }
    if (wordMask & 2) {
        applyBits(requestWords[1], flagBits);
    }
    if (wordMask & 4) {
        applyBits(requestWords[2], flagBits);
    }
}

/* One 16-byte entry of a slot's line script (the table at the slot's id): the script index scGetImmAdrImmIdx2 reads,
 * the start time and the sefInitLineData arguments, the tag sefAllocEffectData records and whether the new line
 * inherits its count from the linked line. */
typedef struct SefSlotEntry {
    unsigned short script;
    short startTime;
    short frame;
    short link;
    short count;
    short tag;
    short flags;
    short inherit;
} SefSlotEntry;

extern s16 x2__hitSignal;

/* Hands a pending request flag of the slot to its target entries: clears it in the slot and sets it in the entries. */
static inline void sefPassSlotFlag(SefEffectEntry *slot, int target, int flag) {
    if (slot->flags & flag) {
        slot->flags &= ~flag;
        x2_sefApplySlotFlags(target, flag, 1);
    }
}

/* Returns the line record of handle, or 0 for a free (negative) or out-of-range handle. */
static inline SefLocalData *sefLineRecord(int handle) {
    if (handle < 0 || handle >= x2_sefLineDataCount) {
        return 0;
    }
    return &x2_sefLineDataRecords[handle];
}

/* Steps the slot to frame: passes its pending flags on, starts the lines of the script entries whose time has come,
 * then updates every line and frees the finished ones (with the lines linked to a line in mode 1). Returns 1 while
 * the slot is waiting or alive, 0 once it is destroyed or empty. */
int x2_sefExecEffectData(SefEffectEntry *slot, int frame, short *hit) {
    SefSlotEntry *scriptEntry;
    SefLocalData *line;
    SefLocalData *linked;
    SefLineScript *script;
    int targetIndex;
    int linkedRequest;
    int keepSlot;
    int startTime;
    int lineFrame;
    int linkIndex;
    int entryCount;
    int tag;
    int lineFlags;
    int inherit;
    int lineIndex;
    int lineHandle;
    int lineSlot;
    int otherSlot;
    int linkHandle;
    int targetHandle;
    int otherHandle;
    SefLocalData *otherLine;
    int localFrame;
    int aliveLines;
    void **requestWords;
    SefLocalData *linkSource;
    SefSlotEntry *slotEntries;

    slot->flags &= 0x7FFFFFFF;
    if (slot->state == 0) {
        return 0;
    }
    if (frame < slot->key) {
        goto pending;
    }
    keepSlot = sefRequestBuffer.waitHit;
    linkedRequest = sefRequestBuffer.flags & 0x2000000;
    targetIndex = (slot->flags >> 20) & 7;
    sefPassSlotFlag(slot, targetIndex, 0x100);
    sefPassSlotFlag(slot, targetIndex, 0x200);
    sefPassSlotFlag(slot, targetIndex, 0x400);
    sefPassSlotFlag(slot, targetIndex, 0x800);
    sefPassSlotFlag(slot, targetIndex, 0x1000);
    sefPassSlotFlag(slot, targetIndex, 0x2000);
    sefPassSlotFlag(slot, targetIndex, 0x4000);
    sefPassSlotFlag(slot, targetIndex, 0x10000);
    sefPassSlotFlag(slot, targetIndex, 0x20000);
    sefPassSlotFlag(slot, targetIndex, 0x10);
    sefPassSlotFlag(slot, targetIndex, 0x20);
    sefPassSlotFlag(slot, targetIndex, 0x40);
    sefPassSlotFlag(slot, targetIndex, 0x80);
    sefPassSlotFlag(slot, targetIndex, 0x40000);
    sefPassSlotFlag(slot, targetIndex, 0x80000);
    sefPassSlotFlag(slot, targetIndex, 0x800000);
    sefPassSlotFlag(slot, targetIndex, 0x10000000);
    sefPassSlotFlag(slot, targetIndex, 0x20000000);
    sefPassSlotFlag(slot, targetIndex, 0x2);
    sefPassSlotFlag(slot, targetIndex, 0x40000000);
    if (slot->flags & 0x0F000000) {
        x2_sefApplySlotFlags(targetIndex, slot->flags & 0x0F000000, 0);
        x2_sefApplySlotFlags(targetIndex, slot->flags & 0x0F000000, 1);
        slot->flags &= ~0x0F000000;
    }
    if (slot->flags & 0x8000) {
        slot->flags &= ~0x8000;
        requestWords = sefRequestBuffer.argument;
        x2_sefOrEntryFlags(requestWords[2], 8);
        if (linkedRequest != 0) {
            x2_sefCurrentRecord->flags |= 0x40;
            slot->flags &= ~0x8000;
            x2_sefOrEntryFlags(requestWords[0], 8);
            x2_sefOrEntryFlags(requestWords[1], 8);
        }
    }
    if (slot->flags & 0x1) {
        slot->flags &= ~0x1;
        x2_sefOrEntryFlags(sefRequestBuffer.argument[0], 1);
        x2__hitSignal = 1;
    }
    if (slot->flags & 0x8) {
        slot->flags &= ~0x8;
        if (keepSlot == 0) {
            goto destroy;
        }
    }
    if (slot->flags & 0x4) {
        void **request = sefRequestBuffer.argument;

        slot->flags &= ~0x4;
        x2_sefOrEntryFlags(request[2], 4);
    }
    if (frame < slot->key) {
        goto pending;
    }
    localFrame = frame - slot->key;
    if ((uintptr_t)slot->state < 3) {
        goto destroy;
    }
    aliveLines = 0;
    goto first;
again:
    linkSource = 0;
first:
    for (;;) {
        slotEntries = (SefSlotEntry *)slot->state;
        scriptEntry = &slotEntries[(signed char)slot->lineCount];
        startTime = scriptEntry->startTime;
        lineFrame = scriptEntry->frame;
        entryCount = scriptEntry->count;
        tag = scriptEntry->tag;
        lineFlags = scriptEntry->flags;
        inherit = scriptEntry->inherit;
        linkIndex = scriptEntry->link;
        if (lineFrame == 0) {
            x2_sefCurrentRecord->flags |= 0x4000000;
        }
        if (startTime >= SEF_TRACK_END_KEY) {
            goto update;
        }
        if (localFrame < startTime) {
            goto wait;
        }
        lineIndex = (signed char)slot->lineCount;
        if (lineIndex >= 32) {
            goto update;
        }
        script = (SefLineScript *)x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, (unsigned short *)slotEntries, lineIndex * 8);
        if (script == 0) {
            goto update;
        }
        line = x2_sefAllocEffectData(slot, tag);
        if (line == 0) {
            goto update;
        }
        x2_sefInitLineData(line, startTime, lineFrame, script, linkIndex, entryCount, lineFlags);
        if (inherit != 0) {
            linked = 0;
            /* Only link indices within slot->lineIndex[32] name a parent line; negative values mean no parent. */
            linkHandle = (linkIndex >= 0 && linkIndex < 32) ? (signed char)slot->lineIndex[linkIndex] : -1;
            if (linkHandle >= 0 && linkHandle < x2_sefLineDataCount) {
                linked = &x2_sefLineDataRecords[linkHandle];
            }
            line->in_use |= 0x2000;
            if (linked != 0 && linked->keys[0] != 0) {
                line->count = linked->keys[0][-1].key;
            }
        }
        if (line->keys[0] == 0 || line->keys[0][-1].key != 17) {
            goto again;
        }
        if (linkIndex < 0 || linkIndex >= 32) {
            goto again;
        }
        linkSource = sefLineRecord((signed char)slot->lineIndex[linkIndex]);
        if (linkSource != 0) {
            linkSource->in_use |= 0x1000;
        }
    }
wait:
    aliveLines = startTime != SEF_TRACK_END_KEY;
update:
    slot->flags |= 0x80000000;
    for (lineSlot = 0; lineSlot < 32; lineSlot++) {
        lineHandle = (signed char)slot->lineIndex[lineSlot];
        if (lineHandle < 0 || lineHandle >= x2_sefLineDataCount) {
            continue;
        }
        line = &x2_sefLineDataRecords[lineHandle];
        linkIndex = (signed char)line->link;
        if (linkIndex >= 0 && linkIndex < 32) {
            linkIndex = (signed char)slot->lineIndex[linkIndex];
        } else {
            linkIndex = -1;
        }
        x2_sefParentLine = linkIndex;
        if (x2_sefExecLineData(line, localFrame) != 0) {
            aliveLines++;
            continue;
        }
        x2_sefFreeEffectData(slot, lineSlot);
        if (line->mode & 1) {
            for (otherSlot = 0; otherSlot < 32; otherSlot++) {
                if (otherSlot == lineSlot) {
                    continue;
                }
                otherHandle = (signed char)slot->lineIndex[otherSlot];
                if (otherHandle < 0) {
                    continue;
                }
                otherLine = &x2_sefLineDataRecords[otherHandle];
                if ((signed char)otherLine->link == lineSlot) {
                    x2_sefFreeEffectData(slot, otherSlot);
                }
            }
        }
    }
    if (aliveLines == 0) {
    destroy:
        x2_sefDestroyEffectData(slot);
        slot->flags |= 0x80000000;
        return 0;
    pending:
        return 1;
    }
    return slot->state != 0;
}

/* Clears the built-in line-data pool sefLineDataPool (192 records); both start chains run it right after
   sefInitScheduler. */
void x2_sefClearLineDataRecords(void) {
    x2_sefMemClear(sefLineDataPool, sizeof(sefLineDataPool));
}

extern SefEffectRecord *x2_sefEffectRecords;
extern SefEffectRecord *x2_sefCameraOwnerRecord;

void x2_sefInitScheduler(void) {
    int recordIndex;
    int slotIndex;

    x2_sefMemZero(x2_sefEffectRecords, 4);
    x2_sefCameraOwnerRecord = 0;
    for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex++) {
        x2_sefEffectRecords[recordIndex].linkValue = -1;
        for (slotIndex = 0; slotIndex < 32; slotIndex++) {
            x2_sefInitEffectData(&x2_sefEffectRecords[recordIndex].entries[slotIndex], 0, 0);
        }
    }
}

int x2_uwamonoOwnsRecord(void *owner) {
    UwamonoRecord *record;
    int recordIndex;

    if (owner == 0) {
        return 0;
    }
    record = x2_uwamonoRecords;
    for (recordIndex = 0; recordIndex < 0x100; recordIndex++) {
        if (record->kind == 6 && owner == record->handles[0]) {
            return 1;
        }
        record++;
    }
    return 0;
}

/* Detaches every kind-6 entry registered under the effect record owner (one whose key word is set) and releases it
 * by index. */
void x2_uwamonoReleaseOwnedRecords(SefEffectRecord *owner) {
    UwamonoRecord *record;
    int index;

    if (owner != 0 && owner->ownerKey != 0) {
        record = x2_uwamonoRecords;
        for (index = 0; index < 0x100; index++) {
            if (record->kind == 6 && record->handles[0] == owner) {
                record->handles[0] = 0;
                x2_uwamonoReleaseRecord(index);
            }
            record++;
        }
    }
}

extern int x2_sefEffectRecordHead;

/* Claims a free record for the load table owner (the table becomes the record's in-use word); returns its index or
 * -1. */
int x2_sefAllocScheduler(struct SefEffectLoadEntry *owner) {
    int recordCount;
    int lastIndex;
    int index;
    SefEffectRecord *record;

    recordCount = x2_sefEffectRecordCount;
    lastIndex = (x2_sefEffectRecordHead + recordCount - 1) % recordCount;
    for (index = x2_sefEffectRecordHead; index != lastIndex; index++) {
        index = index % x2_sefEffectRecordCount;
        record = &x2_sefEffectRecords[index];
        if (record->inUse == 0) {
            record->linkValue = -1;
            record->inUse = owner;
            {
                int total = x2_sefEffectRecordCount;

                record->coord_a = 0;
                x2_sefEffectRecordHead = (index + 1) % total;
            }
            sefShowForgetRecord(index);
            return index;
        }
    }
    return -1;
}

int x2_sefAllocUnownedScheduler(struct SefEffectLoadEntry *owner) {
    int recordCount;
    int lastIndex;
    int index;
    SefEffectRecord *record;

    recordCount = x2_sefEffectRecordCount;
    lastIndex = (x2_sefEffectRecordHead + recordCount - 1) % recordCount;
    for (index = x2_sefEffectRecordHead; index != lastIndex; index++) {
        index = index % x2_sefEffectRecordCount;
        if (x2_sefEffectRecords[index].inUse == 0 && !x2_uwamonoOwnsRecord(&x2_sefEffectRecords[index])) {
            record = &x2_sefEffectRecords[index];
            record->linkValue = -1;
            record->inUse = owner;
            {
                int total = x2_sefEffectRecordCount;

                record->coord_a = 0;
                x2_sefEffectRecordHead = (index + 1) % total;
            }
            sefShowForgetRecord(index);
            return index;
        }
    }
    return -1;
}

/* Whether an address is in sefResourceTable or at its end (the slot type, and so the size of the table, is sdv.c's). */
int x2_sefInResourceTable(const void *record);

/* A cell record (cellSlot set) is the head of a ResourceSlot of sefResourceTable, and the sdv.c cell functions
 * take it as one. */
static inline struct ResourceSlot *sefCellOf(SefEffectRecord *record) {
    return (struct ResourceSlot *)record;
}

/* The reverse view: the record that sefCreateKindResourceSlot's slot is the head of. */
static inline SefEffectRecord *sefRecordOfCell(struct ResourceSlot *slot) {
    return (SefEffectRecord *)slot;
}

void x2_sefFreeSchedulerCf(SefEffectRecord *record) {
    int effectIndex;

    if (record == 0) {
        return;
    }
    if (record->cellSlot != 0) {
        x2_sefReleaseCellSlot(sefCellOf(record));
        return;
    }
    if ((record < x2_sefEffectRecords) || (x2_sefEffectRecords + x2_sefEffectRecordCount < record)) {
        if (!x2_sefInResourceTable(record)) {
            x2_sefReleaseCellSlot(sefCellOf(record));
        }
        return;
    }
    if (record->inUse == 0) {
        return;
    }
    x2_sdvFreeSpecialSlots(&record->special);
    for (effectIndex = 0; effectIndex < 0x20; effectIndex++) {
        x2_sefDestroyEffectData(&record->entries[effectIndex]);
    }
    x2_sdvDestroyOwnerAlters(record - x2_sefEffectRecords);
    record->inUse = 0;
    record->coord_a = 0;
    record->ownerKey = 0;
}

/* Releases the record at index when it is in use: a record with flag bits 0x102 goes to sefFreeSchedulerCf; otherwise
   its special slots and its 32 effect entries are destroyed, the record is cleared and sdvDestroyOwnerAlters runs. */
void x2_sefFreeScheduler(int index) {
    int effectIndex;

    if (index < 0) {
        return;
    }
    if (index >= x2_sefEffectRecordCount) {
        return;
    }
    if (x2_sefEffectRecords[index].inUse == 0) {
        return;
    }
    if ((x2_sefEffectRecords[index].flags & 0x102) != 0) {
        x2_sefFreeSchedulerCf(x2_sefEffectRecords + index);
        return;
    }
    x2_sdvFreeSpecialSlots(&x2_sefEffectRecords[index].special);
    for (effectIndex = 0x1f; effectIndex >= 0; effectIndex--) {
        x2_sefDestroyEffectData(&x2_sefEffectRecords[index].entries[31 - effectIndex]);
    }
    x2_sdvDestroyOwnerAlters(index);
    x2_sefEffectRecords[index].inUse = 0;
    x2_sefEffectRecords[index].coord_a = 0;
    x2_sefEffectRecords[index].flags = 0;
    x2_sefEffectRecords[index].ownerKey = 0;
}

void x2_sefDummy_0025DEC0(void) {}

void x2_sefDummy_0025DEC8(void) {}

/* One 10-byte entry of the table sefInitEffectTbl reads (stride 10, no padding). key < 0 ends the table; address is
 * the table[1] that scGetImmAdrImmIdx2 reads; flags is copied unaligned into the slot; link < 0 means no link. */
typedef struct SefEffectLoadEntry {
    short key;              /* +0x00 */
    unsigned short address; /* +0x02 */
    unsigned char flags[4]; /* +0x04 */
    signed char link;       /* +0x08 */
    unsigned char signal;   /* +0x09 */
} SefEffectLoadEntry;

/* Loads the effect slots of record slotIndex from table: each entry with key >= 0 fills one slot, up to 32; the
 * slots after the last loaded entry get state 0. Returns the number of loaded entries. */
int x2_sefInitEffectTbl(SefEffectLoadEntry *table, int slotIndex, unsigned short loadFlags) {
    SefEffectEntry *entries;
    SefEffectLoadEntry *entry;
    SefEffectLoadEntry *tableStart;
    SefEffectEntry *slot;
    SefEffectEntry *nextSlot;
    SefEffectLoadEntry *nextEntry;
    int entryCount;
    intptr_t slotId;
    int loadedCount;
    int defaultId;

    entries = x2_sefEffectRecords[slotIndex].entries;
    entryCount = 0;
    tableStart = table;
    entry = table;
    if (entry->key >= 0) {
        slot = entries;
        defaultId = 1;
        nextSlot = entries;
        nextEntry = table;
        do {
            slotId = (intptr_t)x2_scGetImmAdrImmIdx2(sefCurrentLoadTag, (unsigned short *)entry, 1);
            if (slotId == 0) {
                slotId = defaultId;
            }
            x2_sefInitEffectData(slot, slotId, entry->key);
            __builtin_memcpy(&slot->flags, entry->flags, 4);
            slot->speedPercent = entry->signal;
            if (entry->link >= 0) {
                x2_sefEffectRecords[slotIndex].linkValue = tableStart[entry->link].link;
            }
            nextEntry++;
            nextSlot++;
            entryCount++;
            if (entry->key < 0) {
                break;
            }
            slot = nextSlot;
            entry = nextEntry;
            if (entryCount >= 32) {
                break;
            }
        } while (nextEntry->key >= 0);
    }
    loadedCount = entryCount;
    if (loadedCount < 32) {
        for (; entryCount < 32; entryCount++) {
            entries[entryCount].state = 0;
        }
    }
    return loadedCount;
}

extern unsigned short x2_sefGroupKey;

/* Binds one script handle: its kind byte, then its script address. */
static inline void sefBindHandle(SdvSequence *handle, void *address, int kind) {
    handle->stride = kind;
    handle->keys = address;
}

/* Sets the vector to the unit (1, 1, 1, 1). */
static inline void sefSetUnitVector(Vector4 *vector) {
    *vector = zgs_vec_make(1.0f, 1.0f, 1.0f, 1.0f);
}

/* Copies the effect key, the time scale and the spawn block of a request into a record (the original copies the 16
 * bytes from the key on as one block). */
static inline void sefCopyRequestBlockToRecord(SefEffectRecord *record, const SefRecordRequest *request) {
    record->ownerKey = request->kind;
    record->coord_b = request->scale;
    record->spawnEnabled = request->spawnEnabled;
    record->unmodeled_07d = request->unmodeled_25;
    record->spawnBits = request->spawnBits;
    memcpy(record->unmodeled_080, request->unmodeled_28, sizeof(record->unmodeled_080));
    record->loadFlags = request->loadFlags;
}

/* The same block from a record into a request. */
static inline void sefCopyRecordBlockToRequest(SefRecordRequest *request, const SefEffectRecord *record) {
    request->kind = record->ownerKey;
    request->scale = record->coord_b;
    request->spawnEnabled = record->spawnEnabled;
    request->unmodeled_25 = record->unmodeled_07d;
    request->spawnBits = record->spawnBits;
    memcpy(request->unmodeled_28, record->unmodeled_080, sizeof(request->unmodeled_28));
    request->loadFlags = record->loadFlags;
}

/* Creates the effect record of the script `script` for the request: the record `index` when it is not negative,
 * otherwise a fresh (unowned for owner kind 1) one. Copies the request into it, resets its blocks, binds the six
 * script handles, loads its 32 effect slots and looks up its sub kind and entry id. Returns the record index or -1. */
int x2_sefCreateScheduler2(unsigned short *table, SefRecordRequest *request, const Vector4 *offset, void *loadTag,
                        int delayFrames, int reuseIndex, int flag) {
    SefEffectRecord *record;
    int charNo;
    int effectType;
    void *savedLoadTag;
    void *windHandle;
    unsigned short *cameraValue;
    void *specialHandle;
    void *alterHandle;
    void *effectSeqHandle;
    void *shadowSeqHandle;
    int index;
    int selected;
    const Vector4 *source;
    unsigned char requestMode;
    SefEffectRecord *target;
    SefEffectRecord *created;

    windHandle = x2_scGetImmAdrImmIdx2(loadTag, table, 0);
    cameraValue = x2_scGetImmAdrImmIdx2(loadTag, table, 1);
    specialHandle = x2_scGetImmAdrImmIdx2(loadTag, table, 2);
    alterHandle = x2_scGetImmAdrImmIdx2(loadTag, table, 3);
    effectSeqHandle = x2_scGetImmAdrImmIdx2(loadTag, table, 4);
    shadowSeqHandle = x2_scGetImmAdrImmIdx2(loadTag, table, -1);
    table += 5;
    if (reuseIndex >= 0) {
        SefEffectRecord *reused;

        index = reuseIndex;
        reused = &x2_sefEffectRecords[index];
        reused->linkValue = -1;
        reused->inUse = (SefEffectLoadEntry *)table;
        reused->coord_a = 0.0f;
    } else if (((request->kind >> 28) & 3) == 1) {
        index = x2_sefAllocUnownedScheduler((SefEffectLoadEntry *)table);
    } else {
        index = x2_sefAllocScheduler((SefEffectLoadEntry *)table);
    }
    if (index < 0) {
        return -1;
    }
    savedLoadTag = sefCurrentLoadTag;
    sefCurrentLoadTag = loadTag;
    sefCopyRequestBlockToRecord(&x2_sefEffectRecords[index], request);
    target = &x2_sefEffectRecords[index];
    requestMode = request->mode;
    target->owner = request->owner;
    target->object = request->object;
    target->values[0] = request->values[0];
    target->values[1] = request->values[1];
    target->values[2] = request->values[2];
    target->requestTail = request->tail;
    target->ownerHigh = request->ownerHigh;
    target->requestMode = requestMode;
    record = &x2_sefEffectRecords[index];
    if (record->coord_b == 0.0f) {
        record->coord_b = 1.0f;
    }
    source = offset;
    if (source == 0) {
        source = &x2_sefDefaultOffset;
    }
    QuadwordCopyT0(&record->position, source);
    QuadwordZero(&record->rotation);
    record->remaining = delayFrames;
    record->flags = flag ? SEF_RECORD_SLOTS_LOADED : 0;
    record->fieldA5C = 0.0f;
    record->value = x2_sefGroupKey;
    record->loadTag = loadTag;
    record->cellSlot = 0;
    record->slotIndex = index;
    sefSetUnitVector(&record->vertexScale);
    memset(&record->camera, 0, sizeof(record->camera));
    memset(&x2_sefEffectRecords[index].special, 0, sizeof(x2_sefEffectRecords[index].special));
    memset(&x2_sefEffectRecords[index].alter, 0, sizeof(x2_sefEffectRecords[index].alter));
    memset(&x2_sefEffectRecords[index].effectSeq, 0, sizeof(x2_sefEffectRecords[index].effectSeq));
    memset(&x2_sefEffectRecords[index].shadowSeq, 0, sizeof(x2_sefEffectRecords[index].shadowSeq));
    memset(&x2_sefEffectRecords[index].wind, 0, sizeof(x2_sefEffectRecords[index].wind));
    sefBindHandle(&x2_sefEffectRecords[index].effectSeq, effectSeqHandle, 7);
    sefBindHandle(&x2_sefEffectRecords[index].shadowSeq, shadowSeqHandle, 7);
    sefBindHandle(&x2_sefEffectRecords[index].alter, alterHandle, 28);
    sefBindHandle(&x2_sefEffectRecords[index].special.sequence, specialHandle, 2);
    sefBindHandle(&x2_sefEffectRecords[index].wind, windHandle, 11);
    selected = x2_sdvSelectCamera(&x2_sefEffectRecords[index].camera, loadTag, cameraValue);
    if (loadTag != 0 && cameraValue != 0 && selected == 0) {
        x2_sefEffectRecords[index].flags |= SEF_RECORD_PENDING;
    }
    created = &x2_sefEffectRecords[index];
    sefSetUnitVector(&created->scale);
    created->gate = 1;
    created->cullRadius = 8.0f;
    if (x2_sefInitEffectTbl((SefEffectLoadEntry *)table, index, request->loadFlags) == 0) {
        x2_sefEffectRecords[index].flags &= ~SEF_RECORD_SLOTS_LOADED;
    }
    sefCurrentLoadTag = savedLoadTag;
    x2_srsAnalyzeEftNo(request->kind, &charNo, &effectType);
    x2_sefEffectRecords[index].effectType = effectType;
    x2_sefEffectRecords[index].entryId = x2_sefSearchMapperIndex(request->kind);
    return index;
}

int x2_sefCreateScheduler(unsigned short *table, SefRecordRequest *request, const Vector4 *offset, void *loadTag,
                       int reuseIndex) {
    return x2_sefCreateScheduler2(table, request, offset, loadTag, 0, reuseIndex, 1);
}

SefEffectRecord *x2_sefCreateEffect2(SefRecordRequest *request);

void x2_sefSpawnRecordChildren(SefEffectRecord *record) {
    SefRecordRequest spawnRequest;
    unsigned int spawnBits;
    unsigned int bit;
    int spawnKind;
    int i;

    if (record->spawnEnabled == 0) {
        return;
    }
    spawnBits = record->spawnBits & 0xFFF;
    spawnKind = record->spawnBits >> 12;
    memset(&spawnRequest, 0, sizeof(spawnRequest));
    spawnRequest.object = record->object;
    spawnRequest.values[0] = record->values[0];
    spawnRequest.owner = record->owner;
    spawnRequest.ownerHigh = record->ownerHigh;
    spawnRequest.values[1] = record->values[1];
    spawnRequest.values[2] = record->values[2];
    spawnRequest.tail = record->requestTail;
    sefCopyRecordBlockToRequest(&spawnRequest, record);
    spawnRequest.spawnEnabled = 0;
    spawnRequest.unmodeled_25 = 0;
    spawnRequest.spawnBits = 0;
    if (spawnRequest.object == 0) {
        spawnRequest.object = spawnRequest.owner;
    }
    if (spawnBits != 0) {
        bit = 1;
        for (i = 0; i < 8; i++) {
            if (spawnBits & bit) {
                spawnRequest.kind = 0x136000 | (8 - i);
                x2_sefCreateEffect2(&spawnRequest);
            }
            bit <<= 1;
        }
    }
    if (spawnKind < 3) {
        spawnRequest.kind = 0x136009 + spawnKind;
        x2_sefCreateEffect2(&spawnRequest);
    }
}

/* Copies the local matrix of the actor src into dst (the unit matrix without an actor). */
void x2_sefCopyRecordMatrix(Matrix4 *dst, XenoActor *src) {
    if (src != 0) {
        QuadwordCopyMatrixT0(dst, &src->localMatrix);
    } else {
        sefCopyUnitMatrix(dst);
    }
}

float x2_sefGetMatrixScale(const Vector4 *vector) {
    return x2_MMathCalcLength(vector);
}

/*
 * One effect entry of sefEntryTable (0x1670 bytes in the original; offsets in the comments are the original's): the
 * matrices and slot vectors of an actor, the offsets the entry influence gathers, and the actor. The kind functions
 * read an entry as the kind table of a request word (matrices, vectors and vectorFlags).
 */
typedef struct SefEntry {
    union {
        Matrix4 matrices[64]; /* +0x0000: the kind tables' matrix table */
        struct {
            Matrix4 worldMatrices[32]; /* +0x0000: sefActorMulLocalMatrix output, apply set */
            Matrix4 localMatrices[32]; /* +0x0800: sefActorMulLocalMatrix output, apply clear */
        };
    };
    union {
        struct {
            Vector4 slotVectors[64];               /* +0x1000: copied out by sefCopyRecordSlotVector */
            Vector4 slotOffsets[16];               /* +0x1400: position minus slot vector, one per reset index */
            DoublewordVector4 weightedOffsets[16]; /* +0x1500: offset components times the weight, per reset index */
        };
        struct {
            unsigned char unmodeled_1000[0x200];
            Vector4 vectors[64]; /* +0x1200: the kind tables' vector table (slotVectors[32..63], then the offsets) */
        };
    };
    signed char slotCounts[16];  /* +0x1600: counted per reset index */
    Vector4 resetVectors[2];     /* +0x1610, +0x1620: the origin written by sefRebuildEntryTable */
    struct XenoActor *id;        /* +0x1630: the actor of the entry */
    int flags;                   /* +0x1634: cleared by sefResetEntryFlags */
    float scale;
    union {
        struct {
            signed char slotFlags[0x20]; /* +0x163C: one flag byte per slot, bit 0 = slot set */
            short mode;      /* +0x165C: value 2 skips the entry; cleared as one halfword by sefRebuildEntryTable */
            short resetHalf; /* +0x165E: cleared by sefResetEntryFlags */
            short resetTail; /* +0x1660: cleared by sefRebuildEntryTable */
            short slotFlag;  /* +0x1662: set to 1 while the slots are in use */
            unsigned char unmodeled_1664[0x0C];
        };
        signed char vectorFlags[0x34]; /* +0x163C: the kind tables' flag bytes, from slotFlags on */
    };
} SefEntry;

/* The source of the request matrix when p7 is set: the map record p0 (sefSetRecordOwnerMarked) with its kind byte,
 * its table row pointer and its saved matrix. */
typedef UwamonoRecord SefSpawnSource;

struct SefEntry *x2_sefFindEntryById(const void *id);
int x2_sefGetKindSlotVector(Vector4 *destination, const void *unused, int slot, int kind);
float x2_sefHiddenOriginHeight = -20000.0f;
float x2_sefEntryScaleFactor = 0.100000001f;
extern Vector4 x2_sefEntryScaleOffsetVector;

void x2_sefLoadRequestBuffer(void *p0, void *p1, void *p2, void *p3, void *p4, void *p5, void *p6, int p7) {
    SefSpawnSource *source;
    Matrix4 *slots;
    Vector4 localB;
    Vector4 localA;
    SefRequestBuffer *request = &sefRequestBuffer;

    request->argument[0] = p0;
    request->argument[1] = p1;
    request->argument[2] = p2;
    request->argument[3] = p3;
    request->argument[4] = p4;
    request->argument[5] = p5;
    request->argument[6] = p6;
    request->found[0] = p7 == 0 ? x2_sefFindEntryById(p0) : 0;
    request->found[1] = x2_sefFindEntryById(p1);
    request->found[2] = x2_sefFindEntryById(p2);
    request->found[3] = x2_sefFindEntryById(p3);
    request->found[4] = x2_sefFindEntryById(p4);
    request->found[5] = x2_sefFindEntryById(p5);
    request->found[6] = x2_sefFindEntryById(p6);

    if (p0 != 0) {
        if (p7 != 0) {
            source = (SefSpawnSource *)p0;
            if (source->kind == 0) {
                sefCopyUnitMatrix(request->matrix);
                request->matrix[0][3][1] = x2_sefHiddenOriginHeight;
            } else if (source->transform != 0) {
                QuadwordCopyMatrixT0(request->matrix, source->transform);
            } else {
                QuadwordCopyMatrixT0(request->matrix, &source->savedMatrix);
            }
        } else {
            x2_sefCopyRecordMatrix(request->matrix, (XenoActor *)p0);
            if (request->flagWord != 0 && request->found[0] != 0) {
                if ((request->found[0]->slotFlags[0] & 1) != 0 && request->matrix[0][0][0] == 1.0f &&
                    request->matrix[0][1][1] == 1.0f && request->matrix[0][2][2] == 1.0f &&
                    request->matrix[0][3][0] == 0.0f && request->matrix[0][3][1] == 0.0f &&
                    request->matrix[0][3][2] == 0.0f) {
                    x2_sefGetKindMatrix(request->matrix, p0, 0, 1);
                }
            }
        }
    } else {
        sefCopyUnitMatrix(request->matrix);
    }

    slots = &request->matrix[2];
    x2_sefCopyRecordMatrix(slots, (XenoActor *)p2);
    x2_sefCopyRecordMatrix(slots - 1, (XenoActor *)p1);
    x2_sefCopyRecordMatrix(slots + 1, (XenoActor *)p3);
    x2_sefCopyRecordMatrix(slots + 2, (XenoActor *)p4);
    x2_sefCopyRecordMatrix(slots + 3, (XenoActor *)p5);
    x2_sefCopyRecordMatrix(slots + 4, (XenoActor *)p6);

    if (p0 != 0) {
        localA = sefOrigin();
        localB = sefOrigin();
        x2_sefGetKindSlotVector(&localA, p0, 1, 1);
        x2_sefGetKindSlotVector(&localB, p2, 1, 0);
        localB.y = 0.0f;
        localA.y = 0.0f;
        x2_sefGetVecMatrix(slots + 5, &localA, &localB, x2_sefDirectionAxes);
        QuadwordCopyT0(&(slots + 5)[0][3], &slots[0][3]);
    } else {
        QuadwordCopyMatrixT0(slots + 5, slots);
    }
    x2_sefEntryScaleOffsetVector.z = x2_sefGetEntryScale(p2) * x2_sefEntryScaleFactor;
}

/* The signal scale lives in the unnamed +0x5F4 float of studio camera 0 (XglCamera.unknown_5f4). */
#define SEF_SIGNAL_SCALE (x2_xglStudioGetCamera2(0)->unknown_5f4)

float x2_sefSignalScale = 0.00999999978f;
extern float x2_sefTimeScale;

void x2_sefMatchEffectEntries(SefEffectRecord *records) {
    int i;
    int j;
    int key;
    int matched;
    float scale;

    for (i = 0; i < x2_sefEffectRecordCount; i++) {
        SefEffectRecord *record = &records[i];

        matched = 0;
        if (record->inUse != 0 && record->gate != 0 &&
            !(record->flags & (SEF_RECORD_SKIP_STEP | 0x500 | SEF_RECORD_RUNNING)) && record->remaining <= 0) {
            scale = x2_sefSignalScale;
            key = (int)((record->coord_a + record->coord_b * x2_sefTimeScale) * 1000.0f);
            if (key % 10 == 9) {
                key = key + 1;
            }
            key = key / 1000;
            if (key >= 0x3FF) {
                key = 0x3FC;
            }
            for (j = 0; j < 32; j++) {
                SefEffectEntry *entry = &record->entries[j];

                if (entry->state != 0 && key == entry->key) {
                    matched += entry->flags & 1;
                    if (entry->speedPercent >= 0) {
                        SEF_SIGNAL_SCALE = (float)entry->speedPercent * scale;
                    }
                }
            }
            if (matched != 0) {
                x2_sefSpawnRecordChildren(record);
            }
        }
    }
}

#include "main/sef_light_set.h"
#include "main/srs_file.h"
#include "x2_battle_report.h"

typedef struct SefEntryTable {
    SefEntry entries[24];
    AlignedVector4 origin; /* +0x21A80: the origin vector stored by sefRebuildEntryTable and sefResetEntryFlags */
    int entryCount;
    unsigned char unmodeled_21A94[0x0C];
} SefEntryTable;

extern SefEntryTable x2_sefEntryTable;
extern short x2__hitFlag;
extern float x2_sefStepScale;
extern int x2_sefActiveOwnerKey;
void x2_sefRebuildEntryTable(void);
void x2_sefUpdateEntryTransforms(void);
void x2_sefTickGroupTimers(void);
void x2_sefResetEntryFlags(void);
void x2_sefExecLoadQue(void);
void x2_sefUpdateEffectSlots(void);
void x2_sefRefreshEntryRows(void);
void x2_sefGetGroupCenter(float *center, int owner, unsigned short key);

/* destination.xyz = minuend.xyz - subtrahend.xyz and destination.w = minuend.w. */
static inline void sefStoreVectorDifferenceXYZ(Vector4 *destination, const float *minuend, const float *subtrahend) {
    *destination = zgs_vec_sub_xyz(zgs_vec_load(minuend), zgs_vec_load(subtrahend));
}

/* One effect frame for every record (or only for `only` when it is given): updates the camera pair, then steps each
 * live record's time, request and matrix, runs its 32 effect slots, its camera, sound, wind, special and alter blocks,
 * and restarts or releases the record when no slot is alive. Returns whether a record is still active. */
int x2_sefExecScheduler(SefEffectRecord *only) {
    short hit;
    XglCamera *camera;
    SefEffectRecord *record;
    int active;
    int i;
    int offset;
    int running;
    int alive;
    int frame;
    int time;
    SefRequestBuffer *request;
    int ownerKey;
    void *loadTag;
    int k;

    x2_sefLineFlag4000Count = 0;
    x2_sefVectorMode = 0;
    x2_sefRebuildEntryTable();
    x2_sefUpdateEntryTransforms();
    x2_sefTickGroupTimers();
    x2_sdvExecAmbient();
    x2_sefResetEntryFlags();
    x2_sdvClearSpecialWork();
    x2_sefExecLoadQue();
    x2_sefUpdateEffectSlots();
    camera = x2_xglStudioGetActiveCamera();
    active = 0;
    if (x2_sefCameraState.valid != 0) {
        QuadwordCopyMatrixT0(&x2_sefCameraState.previous, &x2_sefCameraState.current);
    } else {
        QuadwordCopyMatrixT0(&x2_sefCameraState.previous, &camera->travel.transform);
        x2_sefCameraState.valid = 1;
    }
    QuadwordCopyMatrixT0(&x2_sefCameraState.current, &camera->travel.transform);
    x2_sefCameraState.current[3][1] = 0.0f;
    x2_sefCameraState.inverse = &camera->travel.inverseTransform;
    x2_sefCameraState.previous[3][1] = 0.0f;
    sefStoreVectorDifferenceXYZ(&x2_sefCameraState.motion, x2_sefCameraState.current[3], x2_sefCameraState.previous[3]);
    x2_sefTimeScale = SEF_SIGNAL_SCALE * x2_sefStepScale;
    if (only == 0) {
        x2_sefMatchEffectEntries(x2_sefEffectRecords);
    }
    for (i = 0; i < x2_sefEffectRecordCount; i++) {
        record = &x2_sefEffectRecords[i];
        alive = 0;
        hit = x2__hitFlag;
        running = (unsigned short)record->flags & SEF_RECORD_RUNNING;
        if (only != 0 && record != only) {
            continue;
        }
        if (record->inUse != 0 && !(record->flags & SEF_RECORD_SKIP_STEP)) {
            if (record->remaining > 0) {
                active++;
                record->remaining--;
                continue;
            }
            ownerKey = record->ownerKey;
            loadTag = record->loadTag;
            x2_sefPointTimeScale = record->coord_b * x2_sefTimeScale;
            x2_sefActiveOwnerKey = ownerKey;
            sefCurrentLoadTag = loadTag;
            x2_sefCurrentRecord = record;
            record->coord_a += x2_sefPointTimeScale;
            if ((int)record->coord_a >= 0x3FF) {
                record->coord_a = 1020.0f;
            }
            time = (int)(record->coord_a * 1000.0f);
            if (time % 10 == 9) {
                time++;
            }
            record->coord_a = ZGS_DOUBLE_TO_FLOAT(time * 0.001);
            frame = time / 1000;
            request = &sefRequestBuffer;
            /* the key, the time scale and the spawn block of the record */
            request->kind = record->ownerKey;
            request->scale = record->coord_b;
            request->spawnEnabled = record->spawnEnabled;
            request->unmodeled_025 = record->unmodeled_07d;
            request->spawnBits = record->spawnBits;
            memcpy(request->unmodeled_028, record->unmodeled_080, sizeof(request->unmodeled_028));
            request->loadFlags = record->loadFlags;
            request->flags = record->flags;
            request->kind = record->ownerKey;
            request->flagWord = running;
            request->mode = (signed char)record->requestMode;
            request->fieldA5C = record->fieldA5C;
            x2_sefLoadRequestBuffer(record->owner, record->ownerHigh, record->object, record->values[0],
                                 record->values[1], record->values[2], record->requestTail,
                                 record->flags & SEF_RECORD_SKIP_REGISTER);
            x2_sefPointMotion.floorBase = 0.0f;
            if (((x2_sefActiveOwnerKey >> 28) & 3) == 1 && record->owner != 0) {
                /* the height of the owner (an actor or a map record: both keep their position at the start) */
                x2_sefPointMotion.floorBase = ((XenoActor *)record->owner)->position.y;
            }
            x2_sefGetGroupCenter((float *)&x2_sefEntryTable.origin, x2_sefActiveOwnerKey, record->value);
            record->position.w = 1.0f;
            if (x2_sefCalcRotTransSMatrix(&record->rotation, &record->position, &record->scale, 0)) {
                record->flags |= 0x1000000;
            } else {
                record->flags &= ~0x1000000;
            }
            if (!running && (record->flags & SEF_RECORD_PENDING) && frame >= 3) {
                record->flags &= ~SEF_RECORD_PENDING;
                x2_sefOrEntryFlags(sefRequestBuffer.argument[0], 0x1000);
            }
            for (k = 0; k < 32; k++) {
                if (x2_sefExecEffectData(&x2_sefEffectRecords[i].entries[k], frame, &hit) != 0) {
                    alive++;
                }
            }
            if (!(x2_sefEffectRecords[i].flags & 0x40) &&
                (!(x2_sefEffectRecords[i].flags & 0x200) || x2_sefCameraOwnerRecord == &x2_sefEffectRecords[i])) {
                if (x2_sdvScheduleCamera(&x2_sefEffectRecords[i].camera, frame) != 0) {
                    if (!(x2_sefEffectRecords[i].flags & 0x200)) {
                        x2_sefCameraOwnerRecord = &x2_sefEffectRecords[i];
                        x2_sefEffectRecords[i].flags |= 0x200;
                    }
                }
            }
            if (!running) {
                x2_sdvExecEffectSeq(&x2_sefEffectRecords[i].effectSeq, x2_sefEffectRecords[i].entryId);
                x2_sdvExecShadowSeq(&x2_sefEffectRecords[i].shadowSeq);
                x2_tiWindUpdateKeyframes(&x2_sefEffectRecords[i].wind, record->ownerKey, record->value);
            }
            x2_sdvExecSpecial(&x2_sefEffectRecords[i].special, x2_sefEffectRecords[i].loadTag);
            x2_sdvScheduleAlter(&x2_sefEffectRecords[i].alter, (SdvSefRequest *)&x2_sefEffectRecords[i].owner,
                             x2_sefEffectRecords[i].entryId, i);
            if (!(x2_gameWork.control & SEF_DRAW_FLAG_PENDING) || x2_sefEffectRecordCount == 128) {
                x2_sdvDrawSpecial(&x2_sefEffectRecords[i].special);
            }
            if (alive == 0) {
                if (!running) {
                    x2_tiWindReleaseSlots(record->ownerKey, record->value);
                }
                if (x2_sefEffectRecords[i].linkValue >= 0 || (x2_sefEffectRecords[i].flags & 0x20)) {
                    for (k = 0; k < 32; k++) {
                        x2_sefDestroyEffectData(&x2_sefEffectRecords[i].entries[k]);
                    }
                    x2_sefEffectRecords[i].coord_a = x2_sefEffectRecords[i].linkValue;
                    x2_sefInitEffectTbl(x2_sefEffectRecords[i].inUse, i, x2_sefEffectRecords[i].loadFlags);
                    i--;
                } else {
                    if (running) {
                        x2_uwamonoReleaseOwnedRecords(record);
                    }
                    x2_sefFreeScheduler(i);
                }
                continue;
            }
            if (!(x2_sefEffectRecords[i].flags & 0x40)) {
                active++;
            }
        }
        x2_sefEffectRecords[i].flags &= ~0x9;
    }
    x2_sefRefreshEntryRows();
    x2_sefVectorMode = 0;
    return active > 0;
}

/* Returns 1 when the index is outside the table or its record is free, else 0. */
int x2_sefIsDeadSchduler(int index) {
    if ((index < 0) || (index >= x2_sefEffectRecordCount)) {
        return 1;
    }
    return x2_sefEffectRecords[index].inUse == 0;
}

static int sefHandleTable[34];

void x2_sefClearHandleTable(void) {
    memset(sefHandleTable, 0, 32 * sizeof(sefHandleTable[0]));
}

void x2_sefAddHandle(int handle) {
    int *slot;
    int free;
    int i;
    int value;

    free = -1;
    i = 0;
    slot = sefHandleTable;
    do {
        value = *slot;
        slot++;
        if (value == handle) {
            return;
        }
        if (value == 0) {
            if (free < 0) {
                free = i;
            }
        }
        i++;
    } while (i < 32);
    sefHandleTable[free] = handle;
}

/* Clears every entry of the 32-entry table sefHandleTable that holds handle. */
void x2_sefRemoveHandle(int handle) {
    int i;
    int *entry = sefHandleTable;

    for (i = 0; i < 32; i++) {
        if (*entry == handle) {
            *entry = 0;
        }
        entry++;
    }
}

SefEntryTable x2_sefEntryTable = {0};
/* Registers an actor handle in the first free entry: clears the entry's mode and tail, stores the flag and
 * takes the entry scale from half the actor's local height, clamped to [0.25, 4.0]. */
void x2_sefRegisterEntry(void *handle, int mode) {
    int index;
    Vector4 output;

    for (index = 0; index < x2_sefEntryTable.entryCount; index++) {
        if (x2_sefEntryTable.entries[index].id == handle) {
            break;
        }
    }
    if (index != x2_sefEntryTable.entryCount) {
        return;
    }
    if (index >= 24) {
        return;
    }
    x2_sefEntryTable.entries[index].resetTail = 0;
    x2_sefEntryTable.entryCount = index + 1;
    x2_sefEntryTable.entries[index].id = handle;
    x2_sefEntryTable.entries[index].mode = mode;
    if (x2_sefActorMulLocalVector(handle, 0, &output, 0) != 0) {
        x2_sefEntryTable.entries[index].scale = output.y * 0.5f;
    }
    if (4.0f < x2_sefEntryTable.entries[index].scale) {
        x2_sefEntryTable.entries[index].scale = 4.0f;
    } else if (x2_sefEntryTable.entries[index].scale < 0.25f) {
        x2_sefEntryTable.entries[index].scale = 0.25f;
    }
}

extern s16 x2__sefBattleMode;

/* Hands the handle of every listed entry to sefRegisterEntry when the gate is set. */
void x2_sefRegisterListEntries(void) {
    BattleUnit **entries;
    BattleUnit *entry;
    int count;
    int index;
    XenoActor *handle;

    if (x2__sefBattleMode != 0) {
        count = x2_unitTblGet(UNIT_SIDE_ALL, &entries);
        index = 0;
        if (count > 0) {
            do {
                entry = entries[index];
                index++;
                if (entry != 0) {
                    handle = entry->unit;
                    if (handle != 0) {
                        x2_sefRegisterEntry(handle, 1);
                    }
                }
            } while (index < count);
        }
    }
}

/* Stores the origin (0, 0, 0, 1) into one vector. */
static inline void sefSetOrigin(Vector4 *vector) {
    *vector = sefOrigin();
}

/* Resets the 24 entries of sefEntryTable (their two reset vectors take the origin), clears the table's count,
 * then hands the owner, object, high owner word and values of every live effect record to sefRegisterEntry and
 * registers the list. */
void x2_sefRebuildEntryTable(void) {
    SefEffectRecord *record;
    int index;

    x2_sefEntryTable.entryCount = 0;
    sefSetOrigin(&x2_sefEntryTable.origin);
    for (index = 0; index < 24; index++) {
        x2_sefEntryTable.entries[index].id = 0;
        x2_sefEntryTable.entries[index].resetTail = 0;
        x2_sefEntryTable.entries[index].mode = 0;
        x2_sefEntryTable.entries[index].resetHalf = 0;
        x2_sefEntryTable.entries[index].flags = 0;
        sefSetOrigin(&x2_sefEntryTable.entries[index].resetVectors[0]);
        sefSetOrigin(&x2_sefEntryTable.entries[index].resetVectors[1]);
    }
    for (index = 0; index < x2_sefEffectRecordCount; index++) {
        record = &x2_sefEffectRecords[index];
        if (record->inUse != 0 && (record->flags & SEF_RECORD_SKIP_REGISTER) == 0) {
            if (record->owner != 0) {
                x2_sefRegisterEntry(record->owner, 1);
            }
            if (record->object != 0) {
                x2_sefRegisterEntry(record->object, 0);
            }
            if (record->ownerHigh != 0) {
                x2_sefRegisterEntry(record->ownerHigh, 1);
            }
            if (record->values[0] != 0) {
                x2_sefRegisterEntry(record->values[0], 2);
            }
            if (record->values[1] != 0) {
                x2_sefRegisterEntry(record->values[1], 2);
            }
            if (record->values[2] != 0) {
                x2_sefRegisterEntry(record->values[2], 2);
            }
            if (record->requestTail != 0) {
                x2_sefRegisterEntry(record->requestTail, 2);
            }
        }
    }
    x2_sefRegisterListEntries();
}

void x2_sefOrEntryFlags(const void *key, int flags) {
    SefEntry *entry;
    int i;

    if (key == 0) {
        return;
    }
    i = 0;
    if (x2_sefEntryTable.entryCount <= 0) {
        return;
    }
    if (x2_sefEntryTable.entries[0].id == key) {
        x2_sefEntryTable.entries[0].flags |= flags;
        return;
    }
next:
    i++;
check:
    if (i >= x2_sefEntryTable.entryCount) {
        return;
    }
    entry = &x2_sefEntryTable.entries[i];
    if (entry->id != key) {
        goto next;
    }
    entry->flags |= flags;
}

void x2_sefClearEntryFlags(const void *key, int flags) {
    SefEntry *entry;
    int i;

    if (key == 0) {
        return;
    }
    entry = &x2_sefEntryTable.entries[0];
    i = 0;
    if (x2_sefEntryTable.entryCount <= 0) {
        return;
    }
    if (entry->id != key) {
        goto loop; /* enters the loop mid-body */
        do {
            entry = 0;
        loop:
            i++;
            if (i >= x2_sefEntryTable.entryCount) {
                return;
            }
            entry = &x2_sefEntryTable.entries[i];
        } while (entry->id != key);
    }
    entry->flags &= ~flags;
}

/* Returns the flags of the first entry of the actor, or 8 when none matches (and for no actor). */
int x2_sefGetEntryFlags(struct XenoActor *actor) {
    SefEntryTable *table;
    SefEntry *entry;
    int i;

    if (actor != 0) {
        table = &x2_sefEntryTable;
        i = 0;
        if (table->entryCount > 0) {
            do {
                entry = &table->entries[i];
                if (entry->id == actor) {
                    return entry->flags;
                }
                i++;
            } while (i < table->entryCount);
        }
    }
    return 8;
}

int x2_sefIsHitActor(struct XenoActor *actor) {
    return x2_sefGetEntryFlags(actor) & 1;
}

int x2_sefEntryHasFlag2(struct XenoActor *actor) {
    return x2_sefGetEntryFlags(actor) & 2;
}

/* Fetches the actor's output for input through its handle channel (tiMRPackageGetNodeMatrix); on success, when apply is
   set, multiplies the output by the actor's local matrix. Same shape as XenoActorMulMatrix without its override matrix.
 */
int x2_sefActorMulLocalMatrix(XenoActor *actor, int input, void *output, int apply) {
    int ok;

    if (actor == 0) {
        return 0;
    }
    ok = x2_tiMRPackageGetNodeMatrix(XenoActorMotionPack(actor), input, output, 1);
    if (ok != 0) {
        if (apply != 0) {
            x2_MMathMulMatrix(output, &actor->localMatrix.m, output);
        }
        return 1;
    }
    return 0;
}

/* Same as sefActorMulLocalMatrix with the second callee (tiMRPackageGetNodePoint) and MMathApplyMatrix: the vector
   form, as XenoActorMulVector in xenoActor.c, here without its override matrix. */
int x2_sefActorMulLocalVector(XenoActor *actor, int input, void *output, int apply) {
    int ok;

    if (actor == 0) {
        return 0;
    }
    ok = x2_tiMRPackageGetNodePoint(XenoActorMotionPack(actor), input, output, 1);
    if (ok != 0) {
        if (apply != 0) {
            x2_MMathApplyMatrix(output, &actor->localMatrix.m, output);
        }
        return 1;
    }
    return 0;
}

extern int x2_sefFallbackVectorFlag;
const Vector4 x2_sefFallbackVectorsEven[16] = {
    {.x = 0.0f, .y = 2.0f, .z = 2.0f, .w = 1.0f},
    {.x = 0.40000000596046448f, .y = 0.80000001192092896f, .z = 2.0f, .w = 1.0f},
    {.x = -0.20000000298023224f, .y = 1.1000000238418579f, .z = 2.0f, .w = 1.0f},
    {.x = 0.40000000596046448f, .y = 0.80000001192092896f, .z = 2.0f, .w = 1.0f},
    {.x = 0.20000000298023224f, .y = 1.1000000238418579f, .z = 2.0f, .w = 1.0f},
    {.x = -0.10000000149011612f, .y = 0.0f, .z = 2.0f, .w = 1.0f},
    {.x = -0.10000000149011612f, .y = 0.60000002384185791f, .z = 2.0f, .w = 1.0f},
    {.x = 0.10000000149011612f, .y = 0.0f, .z = 2.0f, .w = 1.0f},
    {.x = 0.10000000149011612f, .y = 0.60000002384185791f, .z = 2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = 2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = 2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = 2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = 2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 1.7000000476837158f, .z = 2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 1.5499999523162842f, .z = 2.1500000953674316f, .w = 1.0f},
    {.x = 0.0f, .y = 1.2999999523162842f, .z = 2.1500000953674316f, .w = 1.0f}};

const Vector4 x2_sefFallbackVectorsOdd[16] = {
    {.x = 0.0f, .y = 2.0f, .z = -2.0f, .w = 1.0f},
    {.x = 0.40000000596046448f, .y = 0.80000001192092896f, .z = -2.0f, .w = 1.0f},
    {.x = -0.20000000298023224f, .y = 1.1000000238418579f, .z = -2.0f, .w = 1.0f},
    {.x = 0.40000000596046448f, .y = 0.80000001192092896f, .z = -2.0f, .w = 1.0f},
    {.x = 0.20000000298023224f, .y = 1.1000000238418579f, .z = -2.0f, .w = 1.0f},
    {.x = -0.10000000149011612f, .y = 0.0f, .z = -2.0f, .w = 1.0f},
    {.x = -0.10000000149011612f, .y = 0.60000002384185791f, .z = -2.0f, .w = 1.0f},
    {.x = 0.10000000149011612f, .y = 0.0f, .z = -2.0f, .w = 1.0f},
    {.x = 0.10000000149011612f, .y = 0.60000002384185791f, .z = -2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = -2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = -2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = -2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 0.0f, .z = -2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 1.7000000476837158f, .z = -2.0f, .w = 1.0f},
    {.x = 0.0f, .y = 1.5499999523162842f, .z = -1.8500000238418579f, .w = 1.0f},
    {.x = 0.0f, .y = 1.2999999523162842f, .z = -1.8500000238418579f, .w = 1.0f}};

/* Bit test of a vector's xyz as the integer words: z as an int, x and y as one 64-bit word. */
static inline int sefVectorXyzIsZero(const Vector4 *vector) {
    return (*(int *)&vector->z | *(u64 *)vector) == 0;
}

/* Copies one vector. */
static inline void sefCopyEntryVector(Vector4 *destination, const Vector4 *source) {
    *destination = *source;
}

/* Refreshes every entry of sefEntryTable from its actor: 32 matrices and 32 vectors through the actor's
 * channel callees, and a fallback copy of a 16-entry table when the actor or its status block is missing. */
void x2_sefUpdateEntryTransforms(void) {
    int j;
    int i;
    SefEntry *entry;
    TiMRPackage *channel;
    const Vector4 *fallbackTable;
    Vector4 unit; /* never read: only w is set, as the original keeps it in the frame */

    unit.w = 1.0f;
    for (i = 0; i < x2_sefEntryTable.entryCount; i++) {
        entry = &x2_sefEntryTable.entries[i];
        if (entry->id != 0) {
            channel = XenoActorMotionPack(entry->id);
            memset(entry->slotFlags, 0, sizeof(entry->slotFlags));
            if (channel->nodeTable != 0 && channel->nodeTable->count != 0) {
                for (j = 0; j < 32; j++) {
                    x2_sefActorMulLocalMatrix(entry->id, j, entry->worldMatrices[j], 1);
                    x2_sefActorMulLocalMatrix(entry->id, j, entry->localMatrices[j], 0);
                    if (x2_sefActorMulLocalVector(entry->id, j, &entry->slotVectors[j], 1)) {
                        entry->slotFlags[j] = 1;
                        if (sefVectorXyzIsZero(&entry->slotVectors[j]) != 0) {
                            entry->slotVectors[j].y = -10000.0f;
                        }
                    }
                    x2_sefActorMulLocalVector(entry->id, j, &entry->slotVectors[32 + j], 0);
                }
            } else {
                if (x2_sefFallbackVectorFlag != 0) {
                    fallbackTable = (i & 1) ? x2_sefFallbackVectorsOdd : x2_sefFallbackVectorsEven;
                    for (j = 0; j < 16; j++) {
                        sefCopyEntryVector((Vector4 *)entry->worldMatrices[j][3], &fallbackTable[j]);
                        sefCopyEntryVector(&entry->slotVectors[j], &fallbackTable[j]);
                    }
                }
            }
        }
    }
}

SefEntry *x2_sefFindEntryById(const void *id) {
    SefEntryTable *table;
    SefEntry *entry;
    int i;

    if (id != 0) {
        table = &x2_sefEntryTable;
        for (i = 0; i < table->entryCount; i++) {
            entry = &table->entries[i];
            if (entry->id == id) {
                return entry;
            }
        }
    }
    return 0;
}

/* Kind of the request that scales the entry (sefGetEntryScale answers 4.0 for mode 3, else 1.0). */
#define SEF_REQUEST_KIND_SCALE 0x140008

float x2_sefGetEntryScale(const void *id) {
    SefEntry *entry = x2_sefFindEntryById(id);
    SefRequestBuffer *request = &sefRequestBuffer;

    if (request->kind == SEF_REQUEST_KIND_SCALE) {
        return request->mode == 3 ? 4.0f : 1.0f;
    }
    return entry != 0 ? entry->scale : 1.0f;
}

#define SEF_GROUP_ENTRY_COUNT 8

/*
 * One group timer, 0x20 bytes, eight of them in sefGroupTable. sefRegisterGroupCenter fills it for a tracked group
 * (the centre of the group's objects, the owner id and the key that name the group) with 600 frames on the timer;
 * sefTickGroupTimers counts `remaining` down; sefGetGroupCenter reads the centre back by owner and key.
 */
typedef struct SefGroupEntry {
    float center[4];               /* +0x00: x, y, z, w of the group centre */
    int owner;                     /* +0x10: owner id compared by sefGetGroupCenter and sefRegisterGroupCenter */
    short remaining;               /* +0x14: frames left; zero or less means the entry is free */
    unsigned short key;            /* +0x16: second id of the group, compared as an unsigned short */
    unsigned char unmodeled_18[8]; /* +0x18..0x1F: not read by the code in this unit */
} SefGroupEntry;

SefGroupEntry x2_sefGroupTable[SEF_GROUP_ENTRY_COUNT] = {0};
static SefSlotTable sefSlotTable;

/* Starts the pool allocator, the CD reader, the scheduler and the line records, clears the four work tables
 * (sefSlotTable, sefRequestBuffer, sefGroupTable, sefEntryCounts), then runs the init chain of the ambient, resource,
 * handle and effect slot subsystems. */
void x2_sefInitWorkTables(void) {
    x2_sevInitPtAllocator();
    x2_srsInitCdRead();
    x2_sefInitScheduler();
    x2_sefClearLineDataRecords();
    memset(&sefSlotTable, 0, sizeof(sefSlotTable));
    memset(&sefRequestBuffer, 0, sizeof(sefRequestBuffer));
    memset(x2_sefGroupTable, 0, sizeof(x2_sefGroupTable));
    memset(sefEntryCounts, 0, SEF_ENTRY_COUNTS_COUNT * sizeof(SefEntryCounts));
    x2_sdvInitAmbient();
    x2_sefResetResourceTable();
    x2_sefClearHandleTable();
    x2_sefResetEffectSlots();
}

/* Common start: the init chain (sefInitWorkTables among it), then sets the initialized flag sefInitialized = 1 (the
 * gate of the draw passes below) and the time scale sefTimeScale = 1.0f. */
extern s16 x2_sefInitialized;
extern int x2_sefGateOwnerZeroFlag;

void x2_sefResetBuffers(void);
void x2_svInitImageMapper(void);

void x2_sefStartSystem(void) {
    x2_sefResetBuffers();
    x2_sresFreeReloaderMemory();
    x2_sresInitMemoryRes();
    x2_svInitImageMapper();
    x2_sdvResetSpecialWork();
    x2_sefInitWorkTables();
    x2_svSceneFlagsClear(1);
    x2_sefFlagSet(0);
    x2_sefSetLoadQue(0, 0);
    x2_sefTimeScale = 1.0f;
    x2_sefGateOwnerZeroFlag = 0;
    x2_sefInitialized = 1;
}

_Alignas(16) unsigned char x2_sefDefaultMemoryBlock[0x152800] = {0};

/* Start with the built-in block sefDefaultMemoryBlock (0x152800 bytes): record limits 0x40 (sefEffectRecordCount), 0xC0
 * and 0x44C, step sefStepScale = 1.0f, then the common start. */
void x2_sefInitEffect(void) {
    x2_smInitilize(x2_sefDefaultMemoryBlock, 0x152800);
    x2_sresInitMemoryRes();
    x2_sefEffectRecordCount = 0x40;
    x2_sefLineDataCount = 0xC0;
    x2_sefPtAllocCount = 0x44C;
    x2_sefStepScale = 1.0f;
    x2_sefStartSystem();
    x2_sefNoiseInit();
}

#define SEF_START_POOL_BYTES ((sizeof(SefPtPool) + 0x1F) & ~(size_t)0x1F)
#define SEF_START_LINE_BYTES (SEF_LINE_DATA_POOL_COUNT * sizeof(SefLocalData))
#define SEF_START_RECORD_BYTES (64 * sizeof(SefEffectRecord))

int x2_sefStartWithMemory(unsigned char *block) {
    unsigned char *pool;

    x2_sefEffectRecordCount = 0x40;
    x2_sefLineDataCount = 0xC0;
    x2_sefPtAllocCount = 0x44C;
    x2__sefBattleMode = 0;
    x2_smInitilize(x2_sefDefaultMemoryBlock, 0x152800);
    x2_sresInitMemoryRes();
    x2_sefStartSystem();
    /* The block holds the point pool (its size rounded up to 32 bytes), the 192 line records and the 64 effect records;
     * the size returned is 0x80 bytes more than the three, as in the original. */
    x2_sefPtAllocatorState = (SefPtPool *)block;
    x2_sefMemClear(block, SEF_START_POOL_BYTES);
    pool = block + SEF_START_POOL_BYTES;
    x2_sefLineDataRecords = (SefLocalData *)pool;
    x2_sefMemClear(pool, SEF_START_LINE_BYTES);
    pool = block + SEF_START_POOL_BYTES + SEF_START_LINE_BYTES;
    x2_sefEffectRecords = (SefEffectRecord *)pool;
    x2_sefMemClear(pool, SEF_START_RECORD_BYTES);
    return SEF_START_POOL_BYTES + SEF_START_LINE_BYTES + SEF_START_RECORD_BYTES + 0x80;
}

/* Second start variant: sets the mode flag _sefBattleMode = 1, then the reset of sefDestroyEffect and the subsystem
 * starts. The mirror is sefInitEffectCf, which sets _sefBattleMode = 0 and uses sefDestroyEffectCf. */
void x2_sefInitEffectBattle(void) {
    do {
        x2__sefBattleMode = 1;
        x2_sefTimeScale = 1.0f;
    } while (0);
    x2_sefEffectRecordHead = 0;
    x2_sdvInitAlters();
    x2_sefDestroyEffect();
    x2_sefInitScheduler();
    x2_sefClearLineDataRecords();
    x2_tiWindClearFirstSlot();
    x2_svSceneFlagsClear(1);
    x2_srsLoadEspFile(1, 0);
    x2_sefSetFogOverride(0, 0);
}

void x2_sefInitEffectCf(void) {
    x2_sefTimeScale = 1.0f;
    x2_sefEffectRecordHead = 0;
    x2__sefBattleMode = 0;
    x2_sefDestroyEffectCf();
    x2_sefInitWorkTables();
    x2_svSceneFlagsSet(1);
    x2_srsLoadEspFile(0, 1);
    x2_xglCdWaitUntilIdle();
    x2_sefSetFogOverride(0, 0);
}

/* Slot table sefSlotTable: the effect number of each of eight wait slots, with its loadPending flag.
 * This claims a slot for the effect number among the first three entries when it is absent, sets its flag, then calls
 * sefSetupEffect. sefSetupEnemy claims among entries 3..7 the same way, for a positive effect number only. */
void x2_sefSetupPlayer(int effectNo) {
    int i;

    for (i = 0; i < 3; i++) {
        if (sefSlotTable.effectNo[i] == effectNo) {
            return;
        }
    }
    for (i = 0; i < 3; i++) {
        if (sefSlotTable.effectNo[i] == 0) {
            sefSlotTable.effectNo[i] = effectNo;
            sefSlotTable.loadPending[i] = 1;
            x2_sefSetupEffect();
            return;
        }
    }
}

void x2_sefSetupEnemy(int key) {
    int i;

    if (key > 0) {
        for (i = 3; i < 8; i++) {
            if (sefSlotTable.effectNo[i] == key) {
                return;
            }
        }
        for (i = 3; i < 8; i++) {
            if (sefSlotTable.effectNo[i] == 0) {
                sefSlotTable.effectNo[i] = key;
                sefSlotTable.loadPending[i] = 1;
                x2_sefSetupEffect();
                return;
            }
        }
    }
}

/* Releases the slot of the key: for the matching entry calls sefDeleteEffectWait (delete the wait effect) and
 * srsReleaseSlotsByIndex, then clears the id and its flag. */
void x2_sefReleaseID(int key) {
    int i;

    for (i = 0; i < 8; i++) {
        if (sefSlotTable.effectNo[i] == key) {
            x2_sefDeleteEffectWait(key);
            x2_srsReleaseSlotsByIndex(key);
            sefSlotTable.effectNo[i] = 0;
            sefSlotTable.loadPending[i] = 0;
            return;
        }
    }
}

void x2_sefSetupEffect(void) {
    x2_srsLoadPendingEffects(&sefSlotTable);
}

/* Reset: sefSetLoadQue(0, 0), then sefKillEffect(-1) frees every record. The memsets clear sefSlotTable,
 * sefRequestBuffer, sefEntryTable and sefEntryCounts; then the unit matrix (rows 0..2 of MMathUnitMatrix, row 3 the
 * origin) is copied into sefCameraState.previous and sefCameraState.current, and sefCameraState.valid is cleared. */
void x2_sefDestroyEffect(void) {
    Matrix4 *matrixDst;

    x2_sefSetLoadQue(0, 0);
    x2_sefKillEffect(-1);
    x2_sdvInitAmbient();
    x2_sdvClearSpecialWork();
    x2_sresFreeReloaderMemory();
    memset(&sefSlotTable, 0, sizeof(sefSlotTable));
    memset(&sefRequestBuffer, 0, sizeof(sefRequestBuffer));
    memset(&x2_sefEntryTable, 0, sizeof(x2_sefEntryTable));
    memset(sefEntryCounts, 0, SEF_ENTRY_COUNTS_COUNT * sizeof(SefEntryCounts));
    x2_sdvDestroyAlters();
    x2_sdvResetSpecialWork();
    x2_tiWindResetSlots();
    matrixDst = &x2_sefCameraState.previous;
    sefCopyUnitMatrix(matrixDst);
    sefCopyUnitMatrix(&x2_sefCameraState.current);
    x2_sefCameraState.valid = 0;
}

/* The same reset as sefDestroyEffect, with sefResetAll where sresFreeReloaderMemory and tiWindResetSlots would run: the
 * copy of MMathUnitMatrix into sefCameraState.previous and .current is the same. */
void x2_sefDestroyEffectCf(void) {
    Matrix4 *matrixDst;

    x2_sefSetLoadQue(0, 0);
    x2_sefKillEffect(-1);
    x2_sdvInitAmbient();
    x2_sefResetAll();
    x2_sdvClearSpecialWork();
    memset(&sefSlotTable, 0, sizeof(sefSlotTable));
    memset(&sefRequestBuffer, 0, sizeof(sefRequestBuffer));
    memset(&x2_sefEntryTable, 0, sizeof(x2_sefEntryTable));
    memset(sefEntryCounts, 0, SEF_ENTRY_COUNTS_COUNT * sizeof(SefEntryCounts));
    x2_sdvDestroyAlters();
    x2_sdvResetSpecialWork();
    matrixDst = &x2_sefCameraState.previous;
    sefCopyUnitMatrix(matrixDst);
    sefCopyUnitMatrix(&x2_sefCameraState.current);
    x2_sefCameraState.valid = 0;
}

void x2_sefLogKeyNoOp(int value, const unsigned char *name) {}

/* Loads the effect key: when it is positive tail-calls srsLoadEffectSlot with no buffer. The callers pass the effect
 * group (the key's bits 12 and up) as a second argument, which the function never reads. The dossier lists the
 * string "load" for this function; the bytes of this function do not show it. */
extern unsigned char x2_sefLoadLogLabel[];

void x2_sefLoadEffect(int key, int group) {
    x2_sefLogKeyNoOp(key, x2_sefLoadLogLabel);
    if (key > 0) {
        x2_srsLoadEffectSlot(0, key, 0);
    }
}

unsigned char x2_sefLoadLogLabel[8] = "load";
SefEffectRecord *x2_sefCurrentRecord = 0;
int x2_sefActiveOwnerKey = 0;
int x2_sefLinkedPointHandle = 0;
SefTransformState *x2_sefLinkedPoint = 0;

extern s16 x2__seSignal;

/* One step of the effect update. sefExecEffect calls it when sefFlagTest(1) returns 0, and sefExecEffectSteps calls
 * it per step for id 0. Clears sefEntryCounts first and _hitFlag, _hitSignal and _seSignal last. */
void x2_sefExecStep(void) {
    memset(sefEntryCounts, 0, SEF_ENTRY_COUNTS_COUNT * sizeof(SefEntryCounts));
    x2_sefAdvanceGroupKey();
    x2_sdvExecAlters();
    x2_sefRunEmitters(0);
    x2_sefSumEntryCounts();
    x2__hitFlag = 0;
    x2__hitSignal = 0;
    x2__seSignal = 0;
}

/* The render callback slots of sRender that the effect draw passes take: final packet slot 3 (sefDrawEffect2D) and slot
 * 7 (sefDrawEffect3DCallback), installed by sefSetRenderHooks. The slots are called with the frame packet, which the
 * draw passes do not read. */
#define SEF_RENDER_SLOT_2D 3
#define SEF_RENDER_SLOT_3D 7

void x2_sefDrawEffect2D(void);
void x2_sefDrawEffect3DCallback(void);

static void sefDrawEffect2DSlot(XglPacket *packet) {
    x2_sefDrawEffect2D();
}

static void sefDrawEffect3DSlot(XglPacket *packet) {
    x2_sefDrawEffect3DCallback();
}

/* Both arms of the test install the same 2D hook; the original keeps the counter and gate reads that decide between
 * them. */
void x2_sefSetRenderHooks(void) {
    if (x2_sefLineFlag4000Count != 0 || x2__sefBattleMode != 0) {
        x2_sRender.final_packet_callback[SEF_RENDER_SLOT_2D] = sefDrawEffect2DSlot;
    } else {
        x2_sRender.final_packet_callback[SEF_RENDER_SLOT_2D] = sefDrawEffect2DSlot;
    }
    x2_sRender.final_packet_callback[SEF_RENDER_SLOT_3D] = sefDrawEffect3DSlot;
}

void x2_sefExecEffect(void) {
    if (x2__sefBattleMode == 0) {
        if (x2_gameWork.fogDist.x != 0.0f && x2_gameWork.fogDist.y != 0.0f) {
            Vector4 vector;

            vector.x = x2_gameWork.fogDist.x;
            vector.y = x2_gameWork.fogDist.y;
            vector.z = x2_gameWork.fogDist.z;
            vector.w = x2_gameWork.fogDist.w;
            x2_sefSetFogOverride(&vector, &x2_gameWork.fogColor);
        } else {
            x2_sefSetFogOverride(0, 0);
        }
    }
    /* PORT: a draw run (x2_StepDrawRun) sets the fog and the hooks of the draw and runs no step. */
    if (x2_sefFlagTest(1) == 0 && !x2_StepDrawRun) {
        x2_sefExecStep();
    }
    x2_sefSetRenderHooks();
}

/* The sef effect record that sefExecEffectSteps reads: only the word at +0x40 is modeled here. */
/* Runs the frame steps of one effect: stores step in sefStepScale and loops with a float time accumulator from 0 up to
   frames. effectRecord 0 runs sefExecStep per step, then sefRunEmitters(0) per frame; other records clear
   sefEntryCounts and run sefExecScheduler per step when stepKind is 0, or sefRunEmitters per frame otherwise. */
void x2_sefExecEffectSteps(SefEffectRecord *effectRecord, float frames, float step) {
    float elapsed;

    if (step <= 0.0f) {
        return;
    }
    x2_sefStepScale = step;
    if (effectRecord == 0) {
        elapsed = 0.0f;
        while (elapsed < frames) {
            elapsed += step;
            x2_sefExecStep();
        }
        elapsed = 0.0f;
        while (elapsed < frames) {
            elapsed += 1.0f;
            x2_sefRunEmitters(0);
        }
    } else {
        memset(sefEntryCounts, 0, SEF_ENTRY_COUNTS_COUNT * sizeof(SefEntryCounts));
        if (effectRecord->cellSlot == 0) {
            elapsed = 0.0f;
            while (elapsed < frames) {
                elapsed += step;
                x2_sefExecScheduler(effectRecord);
            }
        } else {
            elapsed = 0.0f;
            while (elapsed < frames) {
                elapsed += 1.0f;
                x2_sefRunEmitters(sefCellOf(effectRecord));
            }
        }
    }
    x2_sefStepScale = 1.0f;
}

/* One-frame-step form of sefExecEffectSteps (step 1.0f): runs the given number of frames for id. */
void x2_sefProgressEffect(SefEffectRecord *record, float frames) {
    x2_sefExecEffectSteps(record, frames, 1.0f);
}

void x2_sefFinishDrawPass(int value) {
    x2_xglPacketModeReset();
    x2_nmlPacketClrTextureCache();
    x2_nmlPacketClrModelCache();
    x2_nmlPacketClrMatrixCache();
    x2_xglPacketInitVuStateArg(value);
}

/*
 * PORT: what the pictures between two logic frames show of the effects.
 *
 * The effects keep the original's logic: their scripts, emissions, tracks, ages and deletions run once per logic
 * frame (sefExecStep), and their draw passes run in the render step of every picture. A picture at the part r below
 * 1 of a logic frame (x2_StepShown) shows the places and the sizes on their way from the values of the logic frame
 * before to the logic frame's: the place, the scale and the part offset of every point of the lines with the place
 * of its matrix, the place and the scale of the effect records, and in sdv.c the place and the size of the particles
 * of the resource slots, the place, scale and matrix place of the slots and the ends of the trails. Colours, alpha,
 * turns and images keep the logic frame's values.
 *
 * The first draw pass of each logic frame keeps the values as the logic frame left them, and the values that the
 * same record kept in the logic frame before become its start (x2_sefShowKeep). A picture puts the shown values in
 * before its draw passes and gives the logic frame's back after them, so the game's code only ever sees the logic
 * frame's values, and the picture at 1 is the original's. A record that a logic frame takes anew (a point, a
 * particle, an effect record, a slot) has no start and shows its place at once, and so does a value that something
 * wrote after the keep.
 */
#define SEF_SHOW_RECORD_COUNT 128

static SefShowKept sefShowPoints[SEF_PT_POOL_COUNT];
static SefShowKept sefShowRecords[SEF_SHOW_RECORD_COUNT];
/* The table the records were kept from: records moved to another block are other records. */
static SefEffectRecord *sefShowRecordTable;
static unsigned long long sefShowLogic = SEF_SHOW_NONE;
static int sefShowDepth;
static int sefShowPutDone;

/* Bitwise equality: a value counts as untouched only when it holds the very value written. */
static int sefShowSame(float a, float b) {
    u32 bitsA;
    u32 bitsB;

    memcpy(&bitsA, &a, sizeof(bitsA));
    memcpy(&bitsB, &b, sizeof(bitsB));
    return bitsA == bitsB;
}

void x2_sefShowKeep(SefShowKept *kept, float *const *values, int count, unsigned long long logic) {
    int i;

    kept->paired = kept->logic != SEF_SHOW_NONE && kept->logic + 1 == logic;
    for (i = 0; i < count; i++) {
        kept->start[i] = kept->end[i];
        kept->end[i] = *values[i];
    }
    kept->logic = logic;
    kept->put = 0;
}

void x2_sefShowPut(SefShowKept *kept, float *const *values, int count, float r) {
    int i;

    kept->put = 0;
    if (!kept->paired || !(r < 1.0f)) {
        return;
    }
    for (i = 0; i < count; i++) {
        if (!sefShowSame(*values[i], kept->end[i]) || sefShowSame(kept->start[i], kept->end[i])) {
            continue;
        }
        kept->shown[i] = kept->start[i] + (kept->end[i] - kept->start[i]) * r;
        *values[i] = kept->shown[i];
        kept->put |= (unsigned short)(1u << i);
    }
}

void x2_sefShowTake(SefShowKept *kept, float *const *values, int count) {
    int i;

    for (i = 0; i < count && kept->put != 0; i++) {
        if ((kept->put & (1u << i)) && sefShowSame(*values[i], kept->shown[i])) {
            *values[i] = kept->end[i];
        }
    }
    kept->put = 0;
}

void x2_sefShowForget(SefShowKept *kept) {
    kept->logic = SEF_SHOW_NONE;
    kept->paired = 0;
    kept->put = 0;
}

int x2_sefShowDiffers(const SefShowKept *kept, int count, float r, float *place) {
    float distance = 0.0f;
    int differs = 0;
    int i;

    for (i = 0; i < count; i++) {
        float value = kept->end[i];

        if (kept->paired && r < 1.0f && !sefShowSame(kept->start[i], kept->end[i])) {
            value = kept->start[i] + (kept->end[i] - kept->start[i]) * r;
        }
        if (!sefShowSame(value, kept->end[i])) {
            differs = 1;
            if (i < 3) {
                distance += (value - kept->end[i]) * (value - kept->end[i]);
            }
        }
    }
    *place = zgs_console_library_sqrt(distance);
    return differs;
}

/* The values of a point that move: its place, its scale, the offset of its part and the place of its matrix. */
static void sefShowPointValues(SefPoint *point, float *values[SEF_SHOW_VALUES_MAX]) {
    int component;

    for (component = 0; component < 3; component++) {
        values[component] = &(&point->position.x)[component];
        values[3 + component] = &(&point->scale.x)[component];
        values[6 + component] = &(&point->point.x)[component];
        values[9 + component] = &point->matrix[3][component];
    }
}

#define SEF_SHOW_POINT_VALUES 12

/* The values of an effect record that move: its place and its scale. */
static void sefShowRecordValues(SefEffectRecord *record, float *values[SEF_SHOW_VALUES_MAX]) {
    int component;

    for (component = 0; component < 3; component++) {
        values[component] = &(&record->position.x)[component];
        values[3 + component] = &(&record->scale.x)[component];
    }
}

#define SEF_SHOW_RECORD_VALUES 6

static int sefShowRecordCount(void) {
    return x2_sefEffectRecordCount < SEF_SHOW_RECORD_COUNT ? x2_sefEffectRecordCount : SEF_SHOW_RECORD_COUNT;
}

/* A point that the allocator hands out anew. */
static void sefShowForgetPoint(int handle) {
    if (handle >= 0 && handle < SEF_PT_POOL_COUNT) {
        x2_sefShowForget(&sefShowPoints[handle]);
    }
}

/* An effect record that is taken anew. */
static void sefShowForgetRecord(int index) {
    if (index >= 0 && index < SEF_SHOW_RECORD_COUNT) {
        x2_sefShowForget(&sefShowRecords[index]);
    }
}

/* Keeps the values of the logic frame that the picture belongs to, once per logic frame. */
static void sefShowKeepAll(unsigned long long logic) {
    float *values[SEF_SHOW_VALUES_MAX];
    int count = sefShowRecordCount();
    int i;

    if (sefShowRecordTable != x2_sefEffectRecords) {
        sefShowRecordTable = x2_sefEffectRecords;
        for (i = 0; i < SEF_SHOW_RECORD_COUNT; i++) {
            x2_sefShowForget(&sefShowRecords[i]);
        }
    }
    for (i = 0; i < SEF_PT_POOL_COUNT; i++) {
        sefShowPointValues(&x2_sefPtAllocatorState->points[i], values);
        x2_sefShowKeep(&sefShowPoints[i], values, SEF_SHOW_POINT_VALUES, logic);
    }
    for (i = 0; i < count; i++) {
        if (x2_sefEffectRecords[i].inUse == 0) {
            x2_sefShowForget(&sefShowRecords[i]);
            continue;
        }
        sefShowRecordValues(&x2_sefEffectRecords[i], values);
        x2_sefShowKeep(&sefShowRecords[i], values, SEF_SHOW_RECORD_VALUES, logic);
    }
    x2_sdvShowKeep(logic);
}

/* Before a draw pass of the effects: the values of the picture. Draw passes may nest; the outer one does it. */
static void sefShowBegin(void) {
    float *values[SEF_SHOW_VALUES_MAX];
    unsigned long long logic;
    int count;
    float r;
    int i;

    if (sefShowDepth++ != 0 || !zstep_active()) {
        return;
    }
    logic = x2_xglStepPictureLogicFrame();
    if (logic != sefShowLogic) {
        sefShowLogic = logic;
        sefShowKeepAll(logic);
    }
    r = x2_StepShown;
    if (!(r < 1.0f)) {
        return;
    }
    sefShowPutDone = 1;
    count = sefShowRecordCount();
    for (i = 0; i < SEF_PT_POOL_COUNT; i++) {
        if (sefShowPoints[i].paired && sefShowPoints[i].logic == logic) {
            sefShowPointValues(&x2_sefPtAllocatorState->points[i], values);
            x2_sefShowPut(&sefShowPoints[i], values, SEF_SHOW_POINT_VALUES, r);
        }
    }
    for (i = 0; i < count; i++) {
        if (sefShowRecords[i].paired && sefShowRecords[i].logic == logic) {
            sefShowRecordValues(&x2_sefEffectRecords[i], values);
            x2_sefShowPut(&sefShowRecords[i], values, SEF_SHOW_RECORD_VALUES, r);
        }
    }
    x2_sdvShowPut(r);
}

/* After a draw pass of the effects: the logic frame's values back. */
static void sefShowEnd(void) {
    float *values[SEF_SHOW_VALUES_MAX];
    int count;
    int i;

    if (--sefShowDepth != 0 || !sefShowPutDone) {
        return;
    }
    sefShowPutDone = 0;
    count = sefShowRecordCount();
    for (i = 0; i < SEF_PT_POOL_COUNT; i++) {
        if (sefShowPoints[i].put != 0) {
            sefShowPointValues(&x2_sefPtAllocatorState->points[i], values);
            x2_sefShowTake(&sefShowPoints[i], values, SEF_SHOW_POINT_VALUES);
        }
    }
    for (i = 0; i < count; i++) {
        if (sefShowRecords[i].put != 0) {
            sefShowRecordValues(&x2_sefEffectRecords[i], values);
            x2_sefShowTake(&sefShowRecords[i], values, SEF_SHOW_RECORD_VALUES);
        }
    }
    x2_sdvShowTake();
}

static unsigned int sefStepChecks;

void x2_sefStepAudit(unsigned long long logic, float reached) {
    int count = sefShowRecordCount();
    float place;
    int i;

    for (i = 0; i < SEF_PT_POOL_COUNT; i++) {
        if (sefShowPoints[i].paired && sefShowPoints[i].logic + 1 == logic) {
            if (x2_sefShowDiffers(&sefShowPoints[i], SEF_SHOW_POINT_VALUES, reached, &place)) {
                x2_step_pose_mismatch(X2_STEP_POSE_EFFECT, i, logic, reached, place, 0.0f);
            }
            x2_step_pose_count(X2_STEP_POSE_EFFECT, ++sefStepChecks);
        }
    }
    for (i = 0; i < count; i++) {
        if (sefShowRecords[i].paired && sefShowRecords[i].logic + 1 == logic) {
            if (x2_sefShowDiffers(&sefShowRecords[i], SEF_SHOW_RECORD_VALUES, reached, &place)) {
                x2_step_pose_mismatch(X2_STEP_POSE_EFFECT, SEF_PT_POOL_COUNT + i, logic, reached, place, 0.0f);
            }
            x2_step_pose_count(X2_STEP_POSE_EFFECT, ++sefStepChecks);
        }
    }
    x2_sdvShowAudit(logic, reached);
}

Matrix4 x2_sefCameraMatrix[1] = {0};

/* Draw pass installed at sRender +0x30. Guarded by the initialized flag sefInitialized and by the pending bit
 * 0x04000000 of gameWork.control (the X1 SEF_DRAW_FLAG_PENDING value). Ends the 3D mode with svDrawScene2D (the
 * _draw3D flag of sv_get_image_item_161.c is cleared there). */
void x2_sefDrawEffect2D(void) {
    if (x2_sefInitialized != 0) {
        if (!(x2_gameWork.control & SEF_DRAW_FLAG_PENDING)) {
            /* PORT: the values of the picture for the draw (sefShowBegin). */
            sefShowBegin();
            if (x2_sefGetEntry57Total() != 0 || x2_sefGetActiveCount() != 0) {
                x2_sefCalcInvView(x2_sefCameraMatrix);
                x2_svDrawScene2D();
            }
            if (x2__sefBattleMode != 0) {
                x2_MSeObjPicture2D();
            }
            sefShowEnd();
        }
    }
}

void x2_sefDrawEffect2DAndFinish(int value) {
    x2_sefDrawEffect2D();
    x2_sefFinishDrawPass(value);
}

void x2_sefDrawEffect(void) {
    if (x2_sefInitialized != 0) {
        if (!(x2_gameWork.control & SEF_DRAW_FLAG_PENDING)) {
            /* PORT: the values of the picture for the draw (sefShowBegin). */
            sefShowBegin();
            x2_sefCalcInvView(x2_sefCameraMatrix);
            x2_svDrawEffectRecords3D();
            if (x2__sefBattleMode != 0) {
                x2_MSeObjPicture3D();
            }
            sefShowEnd();
            return;
        }
    } else if (!(x2_gameWork.control & SEF_DRAW_FLAG_PENDING)) {
        return;
    }
    x2_sdvClearSpecialWork();
}

/* Sprite draw pass guarded like sefDrawEffect2D (initialized flag sefInitialized, pending bit 0x04000000). When
 * sefGetEntry57ScreenSprites reports yes, svDrawScene3D draws with _draw3D = 1 (SV_RENDER_2D_SPRITE). */
void x2_sefDrawEffect3D(void) {
    if (x2_sefInitialized != 0) {
        if ((x2_gameWork.control & SEF_DRAW_FLAG_PENDING) == 0) {
            if (x2_sefGetEntry57ScreenSprites() != 0) {
                /* PORT: the values of the picture for the draw (sefShowBegin). */
                sefShowBegin();
                x2_svDrawScene3D();
                sefShowEnd();
            }
        }
    }
}

void x2_sefDrawEffect3DAndFinish(int value) {
    x2_sefDrawEffect3D();
    x2_sefFinishDrawPass(value);
}

void x2_sefDrawEffect3DCallback(void) {
    x2_sefDrawEffect3D();
}

/* Empty hook: nothing is done here. */
void x2_sefLogRequestNoOp(SefRequestBuffer *request) {}

const unsigned char x2_sefDeleteWaitEffectLabel[16] = "delete wait eft";

/* Deletes the wait effect for the id (string "delete wait eft"): finds the wait-slot record of srsRecordTable whose
 * effect number is key and releases the effect records bound to it with sefFreeScheduler. Called by
 * sefReleaseID. */
void x2_sefDeleteEffectWait(int key) {
    int keyIndex;
    int i;

    keyIndex = -1;
    for (i = 0; i < 8; i++) {
        if ((x2_srsRecordTable.waitSlots[i].handle != 0) && (x2_srsRecordTable.waitSlots[i].effectNo == key)) {
            keyIndex = i + 1;
            break;
        }
    }

    for (i = 0; i < x2_sefEffectRecordCount; i++) {
        if ((x2_sefEffectRecords[i].inUse != 0) && (x2_sefEffectRecords[i].entryId == keyIndex)) {
            x2_sefLogKeyNoOp(x2_sefEffectRecords[i].ownerKey, x2_sefDeleteWaitEffectLabel);
            x2_sefFreeScheduler(i);
        }
    }
}

extern int x2_scKeyRecordMode;

/* Copies a request into the request buffer (the original copies its 0x38 bytes as one block). */
static void sefCopyRequestToBuffer(SefRequestBuffer *buffer, const SefRecordRequest *request) {
    buffer->argument[0] = request->owner;
    buffer->argument[1] = request->ownerHigh;
    buffer->argument[2] = request->object;
    buffer->argument[3] = request->values[0];
    buffer->argument[4] = request->values[1];
    buffer->argument[5] = request->values[2];
    buffer->argument[6] = request->tail;
    buffer->kind = request->kind;
    buffer->scale = request->scale;
    buffer->spawnEnabled = request->spawnEnabled;
    buffer->unmodeled_025 = request->unmodeled_25;
    buffer->spawnBits = request->spawnBits;
    memcpy(buffer->unmodeled_028, request->unmodeled_28, sizeof(buffer->unmodeled_028));
    buffer->loadFlags = request->loadFlags;
    buffer->mode = (short)(request->mode | (request->unmodeled_2d[0] << 8));
    memcpy(buffer->unmodeled_02e, &request->unmodeled_2d[1], sizeof(request->unmodeled_2d) - 1);
}

/* The request at the start of the request buffer, as sefCreateScheduler takes it. */
static void sefRequestOfBuffer(SefRecordRequest *request, const SefRequestBuffer *buffer) {
    request->owner = buffer->argument[0];
    request->ownerHigh = buffer->argument[1];
    request->object = buffer->argument[2];
    request->values[0] = buffer->argument[3];
    request->values[1] = buffer->argument[4];
    request->values[2] = buffer->argument[5];
    request->tail = buffer->argument[6];
    request->kind = buffer->kind;
    request->scale = buffer->scale;
    request->spawnEnabled = buffer->spawnEnabled;
    request->unmodeled_25 = buffer->unmodeled_025;
    request->spawnBits = buffer->spawnBits;
    memcpy(request->unmodeled_28, buffer->unmodeled_028, sizeof(request->unmodeled_28));
    request->loadFlags = buffer->loadFlags;
    request->mode = (unsigned char)buffer->mode;
    request->unmodeled_2d[0] = (unsigned char)((unsigned short)buffer->mode >> 8);
    memcpy(&request->unmodeled_2d[1], buffer->unmodeled_02e, sizeof(request->unmodeled_2d) - 1);
}

/* The address of the halfword offset words past a script record: a script table. */
static inline unsigned short *sefScriptTable(SefScriptRecord *record, int offset) {
    return (unsigned short *)((unsigned char *)record + offset * 2);
}

void x2_sefRegisterGroupCenter(int owner, unsigned short key);
extern int x2_scKeyRecordGroupCount;

void x2_sefStartEffect(void *request, const Vector4 *position) {
    SefEffectRecord *record;
    SefRecordRequest bufferRequest;
    int innerOut;
    int resultOut;
    SefScriptRecord *result;
    int index;
    int createdIndex;
    SefScriptRecord *innerResult;
    int kind;
    int ownerCount;

    if (((SefRecordRequest *)request)->kind > 0) {
        x2_sefLogRequestNoOp(&sefRequestBuffer);
        sefCopyRequestToBuffer(&sefRequestBuffer, request);
        kind = sefRequestBuffer.kind;
        /* PORT: the battle report: an effect starts. */
        x2_battle_report_effect(kind);
        result = x2_scGetKeyRecord(kind, &resultOut, 1);
        if (result != 0) {
            if (x2_scKeyRecordMode == SEF_START_MODE_GROUP) {
                ownerCount = x2_sefCountOwnerGroupRecords(kind, x2_sefGroupKey);
                if (ownerCount == 0) {
                    innerResult = x2_scGetKeyRecord(sefRequestBuffer.kind, &innerOut, 0);
                    if (innerResult) {
                        sefRequestOfBuffer(&bufferRequest, &sefRequestBuffer);
                        createdIndex = x2_sefCreateScheduler(sefScriptTable(innerResult, innerOut), &bufferRequest,
                                                          position, innerResult, -1);
                        if (createdIndex >= 0) {
                            if (x2_sefCountMarkedEntries(&x2_sefEffectRecords[createdIndex]) == 0) {
                                x2_sefEffectRecords[createdIndex].flags =
                                    (x2_sefEffectRecords[createdIndex].flags | SEF_RECORD_EXCLUDE_FLAG) & 0xFDFFFFFF;
                            } else {
                                x2_sefEffectRecords[createdIndex].flags = x2_sefEffectRecords[createdIndex].flags | 0xA000000;
                            }
                        }
                    }
                } else {
                    x2_sefClearOwnerGroupFlags(kind, x2_sefGroupKey, SEF_RECORD_SLOTS_LOADED);
                }
                if (resultOut) {
                    sefRequestOfBuffer(&bufferRequest, &sefRequestBuffer);
                    x2_sefCreateScheduler2(sefScriptTable(result, resultOut), &bufferRequest, position, result,
                                        x2_scKeyRecordGroupCount * ownerCount, -1, 1);
                }
                x2_sefRegisterGroupCenter(kind, x2_sefGroupKey);
            } else {
                sefRequestOfBuffer(&bufferRequest, &sefRequestBuffer);
                index = x2_sefCreateScheduler(sefScriptTable(result, resultOut), &bufferRequest, position, result, -1);
                if (index >= 0) {
                    record = &x2_sefEffectRecords[index];
                    if (x2_scKeyRecordMode == SEF_START_MODE_FLAG) {
                        record->flags = record->flags | 0x800000;
                    }
                }
            }
        }
    }
}

/* Starts the effect with value 0. */
void x2_sefCreateEffect(void *object) {
    x2_sefStartEffect(object, 0);
}

/* Starts the effect at the given position. */
void x2_sefStartEffectAtPosition(void *object, const Vector4 *position) {
    x2_sefStartEffect(object, position);
}

/* Variant of sefStartEffect that copies the request the same way and returns
 * a pointer to the record it set up in sefEffectRecords, or NULL. */
SefEffectRecord *x2_sefCreateEffect2(SefRecordRequest *request) {
    SefEffectRecord *record = 0;
    int index = -1;
    SefScriptRecord *result;
    int resultOut;
    SefRecordRequest bufferRequest;

    if (request->kind > 0) {
        sefCopyRequestToBuffer(&sefRequestBuffer, request);
        x2_sefLogRequestNoOp(&sefRequestBuffer);
    }
    if (request->kind <= 0) {
        return 0;
    }
    if ((result = x2_scGetKeyRecordFirst(sefRequestBuffer.kind, &resultOut)) == 0) {
        return 0;
    }
    sefRequestOfBuffer(&bufferRequest, &sefRequestBuffer);
    if (0 <= (index = x2_sefCreateScheduler(sefScriptTable(result, resultOut), &bufferRequest, 0, result, -1))) {
        record = x2_sefEffectRecords + index;
        record->flags = record->flags | 0x140;
        record->flags = record->flags & 0xEFFFFFFF;
        if (SEF_START_MODE_FLAG == x2_scKeyRecordMode) {
            record->flags = record->flags | 0x800000;
        }
    }
    return record;
}

/* Forwards its record to sefFreeSchedulerCf. */
void x2_sefDeleteEffect2(SefEffectRecord *record) {
    x2_sefFreeSchedulerCf(record);
}

/* Maps the four alias ids of the effect table to their canonical keys; any other id passes through. */
int x2_sefResolveEffectAlias(int effectId) {
    if (effectId == 0x100C801D) {
        effectId = 0x100C8399;
    } else if (effectId == 0x100C801E) {
        effectId = 0x100C839A;
    } else if (effectId == 0x100C8023) {
        effectId = 0x100C83A7;
    } else if (effectId == 0x100C8024) {
        effectId = 0x100C83A8;
    }
    return effectId;
}

/* Maps an effect id to its canonical key: the alias table of sefResolveEffectAlias first, then a band of
 * ids folded onto 16-aligned values plus 1. srsLoadEffectSlot and the spawn functions use the key. */
int x2_sefCanonicalEffectId(int effectId) {
    effectId = x2_sefResolveEffectAlias(effectId);
    if ((unsigned int)(effectId + 0xEFF37C7B) < 0x27U) {
        effectId = SEF_SPAWN_ID_BASE;
    } else if ((unsigned int)(effectId + 0xFFED3FFF) <= 0x283E6U) {
        effectId = (effectId & ~0xF) + 1;
    }
    return effectId;
}

/* Starts the effect key: image keys are loaded as a block and pruned, other keys load one slot;
 * a positive or -2 mode registers the handle. */
int x2_sefStartEffectKey(void *first, int key, int mode) {
    x2_svSceneFlagsSet(1);
    if (key <= 0) {
        return 0;
    }
    if (x2_srsIsEffectImageKey(key) != 0) {
        first = 0;
        key &= ~0x3FF;
        mode = x2_srsLoadEffectBlock(key);
        x2_sefPruneHandleSlots();
    } else {
        mode = x2_srsLoadEffectSlot(first, key, mode);
    }
    if (mode > 0 || mode == -2) {
        x2_sefRegisterHandle(key, first);
        if (first == 0) {
            x2_xglCdWaitUntilIdle();
        }
    }
    return mode;
}

int x2_sefStartEffectKeyDefault(void *first, int second) {
    return x2_sefStartEffectKey(first, second, 0);
}

/* Starts the effect named by the text code: decodes it to a key, loads the esp file when the code begins
 * with 'e', then starts the key through sefStartEffectKey in mode 1. */
void x2_sefLoadEffectCfName(void *first, signed char *text) {
    int effectKey;

    effectKey = x2_srsEffectNameToID(text);
    if ((first != 0) && (effectKey != 0) && (text != 0)) {
        if (*text == 'e') {
            x2_srsLoadEspFile(0, 1);
        }
    }
    x2_sefStartEffectKey(first, effectKey, 1);
}

/* The entry read through scKeyRecordEntry: a halfword index into the table of the status word. */
typedef struct SefEntryHeader {
    unsigned char unmodeled_00[0x2];
    unsigned short entryIndex; /* 0x2: 0xffff marks no entry */
} SefEntryHeader;

extern SefEntryHeader *x2_scKeyRecordEntry;

/* Spawns the effect record for an effect id. Inside an entry (scKeyRecordEntry set) it hands the remapped key to
 * sefCreateKindResourceSlot; otherwise it creates a record, copies the two optional vector blocks into it and marks
   it. */
SefEffectRecord *x2_sefCreateEffectCf2(int effectId, const Vector4 *position, Vector4 *rotation, Vector4 *scale,
                                    int slotIndex) {
    SefEffectRecord *record = 0;
    SefRecordRequest request;
    SefEntryHeader *entry;
    char stem[256];
    int slot;
    SefScriptRecord *lookupBase;
    int canonicalId;
    int recordIndex;
    int key;

    if (effectId <= 0) {
        return 0;
    }
    canonicalId = x2_sefCanonicalEffectId(effectId);
    lookupBase = x2_scGetKeyRecordFirst(canonicalId, &slot);
    if (lookupBase == 0) {
        x2_srsFormatEffectStem(effectId, stem, 1);
        return 0;
    }
    entry = x2_scKeyRecordEntry;
    if (entry != 0) {
        if (entry->entryIndex != 0xFFFF) {
            key = x2_sefResolveEffectAlias(effectId);
            if (key == 0x100C838A) {
                key = 0x100C8390;
            } else if (key == 0x100C838B) {
                key = 0x100C8391;
            } else if (key == 0x100C838C) {
                key = 0x100C8392;
            }
            return sefRecordOfCell(x2_sefCreateKindResourceSlot(
                key, (SefImageSource *)sefScriptTable(lookupBase, entry->entryIndex), (key & 0x3FF) - 901, position,
                rotation, scale, slotIndex));
        }
        return 0;
    }
    /* the request: the canonical effect id with time scale 1 */
    memset(&request, 0, sizeof(request));
    request.kind = canonicalId;
    request.scale = 1.0f;
    recordIndex = x2_sefCreateScheduler(sefScriptTable(lookupBase, slot), &request, position, lookupBase, slotIndex);
    if (recordIndex >= 0) {
        record = &x2_sefEffectRecords[recordIndex];
        if (rotation != 0) {
            record->rotation = *rotation;
        }
        if (scale != 0) {
            record->scale = *scale;
        }
        if (x2_scKeyRecordMode == 61) {
            record->flags |= 0x800000;
        }
        if (((effectId >> 28) & 3) == 2) {
            record->flags |= 0x10;
        }
        record->flags |= SEF_RECORD_RUNNING;
    }
    return record;
}

void x2_sefSetRecordOwner(SefEffectRecord *record, void *owner) {
    if (record != 0) {
        record->owner = owner;
    }
}

void x2_sefSetRecordOwnerMarked(SefEffectRecord *record, void *owner) {
    if (record != 0) {
        record->owner = owner;
        record->flags |= 0x400;
    }
}

void x2_sefSetRecordValues(SefEffectRecord *record, struct XenoActor *first, struct XenoActor *second,
                        struct XenoActor *third) {
    if (record != 0) {
        record->values[0] = first;
        record->values[1] = second;
        record->values[2] = third;
    }
}

void x2_sefSetRecordBlock(SefEffectRecord *record, const Vector4 *source) {
    if (record != 0) {
        QuadwordCopyT0(&record->vertexScale, source);
    }
}

/* Creates the record for an effect id at a position, with a rotation block. */
SefEffectRecord *x2_sefCreateEffectCf(int effectId, const Vector4 *position, Vector4 *rotation) {
    return x2_sefCreateEffectCf2(effectId, position, rotation, 0, -1);
}

/* Decodes the effect code in text, then creates the record for it. */
SefEffectRecord *x2_sefSpawnEffectRecordByCode(signed char *text, const Vector4 *position, Vector4 *rotation,
                                            Vector4 *scale) {
    int effectId;

    effectId = x2_srsEffectNameToID(text);
    return x2_sefCreateEffectCf2(effectId, position, rotation, scale, -1);
}

/* Spawns the record for the effect id of the request (its key) and stores the request's owner in it. */
SefEffectRecord *x2_sefSpawnOwnedEffect(SefRecordRequest *request, const Vector4 *position, Vector4 *rotation,
                                     Vector4 *scale) {
    SefEffectRecord *record;

    record = x2_sefCreateEffectCf2(request->kind, position, rotation, scale, -1);
    if (record != 0) {
        record->owner = request->owner;
    }
    return record;
}

/* Releases one effect record. */
void x2_sefDeleteEffectCf(SefEffectRecord *record) {
    x2_sefFreeSchedulerCf(record);
}

/* Releases the in-use records whose entry id is i + 9, for each key-table entry i (entries 9 to 56) whose key is
 * key, then unloads slot i. */
void x2_sefReleaseEntryRecords(void *handle) {
    int slotIndex;
    int recordIndex;

    for (slotIndex = 0; slotIndex < 48; slotIndex++) {
        if (x2_srsRecordTable.slots[slotIndex].handle == handle) {
            for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex++) {
                if (x2_sefEffectRecords[recordIndex].inUse != 0 &&
                    x2_sefEffectRecords[recordIndex].entryId == slotIndex + 9) {
                    x2_sefFreeScheduler(recordIndex);
                }
            }
            x2_srsUnloadEffectSlot(slotIndex);
        }
    }
}

/* Releases the effect records of the owner (an actor): with flag zero only the records whose key is in the 300..399
 * kind range (top bits clear) are candidates; a candidate whose key is in the kept-key list survives. Any surviving
 * record or entry-table slot referencing the departing actor has that pointer cleared so it cannot dangle after
 * XenoActorRelease. */
void x2_sefReleaseUnitRecords(void *owner, int releaseAll) {
    int keptKeys[1];
    int i;
    int j;
    unsigned int keptIndex;
    unsigned char hit;
    unsigned int key;
    unsigned int kind;

    keptKeys[0] = 0x140008;
    if (owner == 0) {
        return;
    }
    for (i = 0; i < x2_sefEffectRecordCount; i++) {
        SefEffectRecord *record = &x2_sefEffectRecords[i];

        if (record->inUse == 0) {
            continue;
        }
        if (record->owner == owner) {
            key = record->ownerKey;
            kind = (key >> 12) & 0x3ff;
            hit = ((key >> 28) & 3) == 0 && kind - 300 < 100;
            if ((releaseAll | hit) != 0) {
                hit = 0;
                for (keptIndex = 0; keptIndex < 1; keptIndex++) {
                    if (key == keptKeys[keptIndex]) {
                        hit = 1;
                        break;
                    }
                }
                if (!hit) {
                    x2_sefFreeScheduler(i);
                    continue;
                }
            }
            record->owner = 0;
        }
        if (record->ownerHigh == owner) {
            record->ownerHigh = 0;
        }
        if (record->object == owner) {
            record->object = 0;
        }
        for (j = 0; j < 3; j++) {
            if (record->values[j] == owner) {
                record->values[j] = 0;
            }
        }
        if (record->requestTail == owner) {
            record->requestTail = 0;
        }
    }
    for (i = 0; i < x2_sefEntryTable.entryCount; i++) {
        if (x2_sefEntryTable.entries[i].id == owner) {
            x2_sefEntryTable.entries[i].id = 0;
        }
    }
}

/* Releases every in-use record whose owner is ownerId. */
void x2_sefReleaseRecordsOfOwner(void *ownerId) {
    int i;

    if (ownerId != 0) {
        for (i = 0; i < x2_sefEffectRecordCount; i++) {
            SefEffectRecord *record = &x2_sefEffectRecords[i];

            if (record->inUse != 0 && record->owner == ownerId) {
                x2_sefDeleteEffectCf(record);
            }
        }
    }
}

/* Releases every in-use record whose query key passes srsIsEffectImageKey. */
void x2_sefReleaseImageRecords(void) {
    int i;

    for (i = 0; i < x2_sefEffectRecordCount; i++) {
        SefEffectRecord *record = &x2_sefEffectRecords[i];

        if (record->inUse != 0 && x2_srsIsEffectImageKey(record->ownerKey) != 0) {
            x2_sefDeleteEffectCf(&x2_sefEffectRecords[i]);
        }
    }
}

/* Destroys the 32 effect entries of record and reloads its slots, or resets a cell record; then sets or clears the
 * SEF_RECORD_SKIP_STEP flag. */
void x2_sefDestroyRecordEffects(SefEffectRecord *record, int setFlag) {
    SefEffectEntry *entry;
    int slotIndex;
    int ownerKey;
    void *loadTag;
    int entryIndex;
    SefEffectLoadEntry *table;

    if (record == 0) {
        return;
    }
    if (record->inUse == 0) {
        return;
    }
    if (record->cellSlot != 0) {
        x2_sefResetSlotRecords(sefCellOf(record), setFlag);
        return;
    }
    slotIndex = record->slotIndex;
    if (slotIndex >= 0) {
        entry = record->entries;
        for (entryIndex = 31; entryIndex >= 0; entryIndex--) {
            x2_sefDestroyEffectData(entry);
            entry++;
        }
        ownerKey = record->ownerKey;
        x2_sefPointTimeScale = record->coord_b;
        table = record->inUse;
        loadTag = record->loadTag;
        record->coord_a = 0;
        x2_sefActiveOwnerKey = ownerKey;
        sefCurrentLoadTag = loadTag;
        x2_sefCurrentRecord = record;
        x2_sefInitEffectTbl(table, slotIndex, record->loadFlags);
    }
    if (setFlag != 0) {
        record->flags |= SEF_RECORD_SKIP_STEP;
    } else {
        record->flags &= ~SEF_RECORD_SKIP_STEP;
    }
}

void x2_sefDestroyRecordEffectsClearFlag(SefEffectRecord *record) {
    x2_sefDestroyRecordEffects(record, 0);
}

/* Resets one record when record is given (its effect data is destroyed and SEF_RECORD_SKIP_STEP is set). Otherwise
 * releases every effect record, clears the shared tables and the line-data pool. */
void x2_sefResetEffects(SefEffectRecord *record) {
    int recordIndex;

    if (record != 0) {
        x2_sefDestroyRecordEffects(record, 1);
        record->flags |= SEF_RECORD_SKIP_STEP;
        return;
    }
    x2_sefEffectRecordHead = 0;
    for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex++) {
        x2_sefFreeScheduler(recordIndex);
    }
    x2_sdvDestroyAlters();
    x2_sdvClearSpecialWork();
    x2_sdvResetSpecialWork();
    x2_sevInitPtAllocator();
    x2_sefMemClear(x2_sefLineDataRecords, x2_sefLineDataCount * sizeof(SefLocalData));
}

void x2_sefHitEffect(void) {
    x2__hitFlag = 1;
}

SefLinkedContext *x2_sefGetBattleData(void) {
    return &sefRequestBuffer;
}

unsigned char *x2_sevGetPtAllocator(int slotIndex) {
    return (unsigned char *)&x2_sefPtAllocatorState->points[slotIndex];
}

/* Returns the point of slot slotIndex. sevGetPtAllocator has the same body and is left unnamed. */
unsigned char *x2_sevGetPtAllocator2(int slotIndex) {
    return (unsigned char *)&x2_sefPtAllocatorState->points[slotIndex];
}

/* Returns line-data record entryIndex, or null for a negative index. */
SefLocalData *x2_sefGetLineAdr(int entryIndex) {
    if (entryIndex < 0) {
        return 0;
    }
    return &x2_sefLineDataRecords[entryIndex];
}

/* Returns the base of the effect record table. */
SefEffectRecord *x2_sefGetScheduler(void) {
    return x2_sefEffectRecords;
}

/* Returns the record most recently stored by sefDestroyRecordEffects (the current record). */
SefEffectRecord *x2_sefGetNowScheduler(void) {
    return x2_sefCurrentRecord;
}

/* The first index is only checked for a valid value; the slot is selected by the second. */
unsigned char *x2_sefGetParentLine(int checkedIndex, int slotIndex) {
    if (checkedIndex >= 0 && slotIndex >= 0) {
        return (unsigned char *)&x2_sefPtAllocatorState->points[slotIndex];
    }
    return 0;
}

/* The do-while keeps each call out of tail position, as the original keeps its frame. */
void x2_sefSetSlotDirectionDefault(Matrix4 *destination, const Vector4 *direction) {
    do {
        x2_sefGetDirMatrix(destination, direction, x2_sefDirectionAxes);
    } while (0);
}

void x2_sefSetSlotDirectionBetweenDefault(void *state, Vector4 *minuend, Vector4 *subtrahend) {
    do {
        x2_sefGetVecMatrix(state, minuend, subtrahend, x2_sefDirectionAxes);
    } while (0);
}

/* Stores value into each of the size / 4 words starting at dest. */
void x2_sefMemFillWords(void *dest, int value, int size) {
    int *word;
    int count;

    word = dest;
    count = size >> 2;
    if (count > 0) {
        do {
            count -= 1;
            *word = value;
            word += 1;
        } while (count != 0);
    }
}

/* Clears size bytes at dest in 16-byte blocks, then the remaining whole words (a trailing 1..3 bytes stay). */
void x2_sefMemZero(void *dest, int size) {
    unsigned char *blocks = dest;
    int block_count = size >> 4;
    int word_count = (size & 0xf) >> 2;
    unsigned char *tailBlock = blocks + block_count * 16;
    int i;

    for (i = 0; i < block_count; i++) {
        memset(blocks + i * 16, 0, 16);
    }
    for (i = 0; i < word_count; i++) {
        memset(tailBlock + i * 4, 0, 4);
    }
}

/* Clears size bytes at dest with memset. */
void x2_sefMemClear(void *dest, unsigned int size) {
    memset(dest, 0, size);
}

/* The LCG of the seed: multiplier 0xF82D and increment 0x303B; the high 15 bits (SEF_RAND_MASK) are the sample. */
#define SEF_RAND_MULTIPLIER 0xF82Du
#define SEF_RAND_INCREMENT 0x303Bu
#define SEF_RAND_MASK 0x7FFF
/* Noise table length (samples wrap at 1024 entries) and the scale that maps the samples to the unit range. */
#define SEF_NOISE_TABLE_LEN 1024u
#define SEF_NOISE_SCALE 32768.0f

/* LCG state of sefRandf, stored at sefRandSeed. */
extern unsigned int x2_sefRandSeed;
/* Set to 1 once sefNoiseInit has filled the noise table. */
extern int x2_sefNoiseReady;

/* 1024 uniform noise samples in [-0.5, 0.5) with a read index. sefNoiseNextVector reads three samples at a time and
 * can read the three floats after the 1024th, which sefNoiseInit also fills (1027 samples in all). */
typedef struct SefNoiseTable {
    f32 samples[1027]; /* the 1024 samples, then the three that sefNoiseInit also fills */
    int nextIndex;
} SefNoiseTable;

static SefNoiseTable sefNoiseTable;

/* Fills the noise table once with uniform samples in [-0.5, 0.5) and resets its read index to zero. */
void x2_sefNoiseInit(void) {
    f32 sample;
    f32 *cursor;
    int i;

    if (x2_sefNoiseReady == 0) {
        x2_sefNoiseReady = 1;
        x2_MMathRandomSeed(0);
        sefNoiseTable.nextIndex = 0;
        cursor = sefNoiseTable.samples;
        for (i = 0; i < 1027; i++) {
            sample = x2_MMathMakeRandom() - 0.5f;
            *cursor = sample;
            cursor++;
        }
    }
}

/* Random float in [0, 1): one LCG step, the high 15 bits scaled by 2^-15. */
f32 x2_sefRandf(void) {
    int bits;

    x2_sefRandSeed = x2_sefRandSeed * SEF_RAND_MULTIPLIER + SEF_RAND_INCREMENT;
    bits = (x2_sefRandSeed >> 16) & SEF_RAND_MASK;
    return (f32)bits * (1.0f / 32768.0f);
}

/* Returns the next noise sample and advances the read index of the noise table. */
f32 x2_sefNoiseNext(void) {
    int index = sefNoiseTable.nextIndex;

    sefNoiseTable.nextIndex = (index + 1) & 0x3FF;
    return sefNoiseTable.samples[index];
}

/* Random float in [0.75, 1): one LCG step of sefRandSeed, the high 15 bits scaled by 2^-15, times 0.25, plus 0.75. */
f32 x2_sefRandfUpperQuarter(void) {
    unsigned int seed;

    seed = x2_sefRandSeed * SEF_RAND_MULTIPLIER + SEF_RAND_INCREMENT;
    x2_sefRandSeed = seed;
    return (f32)(int)((seed >> 16) & SEF_RAND_MASK) * 3.0517578125e-05f * 0.25f + 0.75f;
}

/* Single-precision 2*pi, read from the scaffold literal sefTwoPi of this unit. */
f32 x2_sefTwoPi = 6.28318548f;

/* Random angle in [0, 2*pi): the same LCG step as sefRandf, scaled by 2^-15 and then by 2*pi. */
f32 x2_sefRandAngle(void) {
    int bits;

    x2_sefRandSeed = x2_sefRandSeed * SEF_RAND_MULTIPLIER + SEF_RAND_INCREMENT;
    bits = (x2_sefRandSeed >> 16) & 0x7FFF;
    return (f32)bits * (1.0f / 32768.0f) * x2_sefTwoPi;
}

unsigned int x2_sefRandVectorSeeds[4] = {0x5CFEDu, 0x198DBBu, 0xEC96Fu, 1};
unsigned int x2_sefRandVectorIncrements[4] = {12347, 12347, 12347, 0};

/* Random vector: steps the x, y and z seeds of the vector LCG (times 0xF82D, then all four lanes plus the increments in
 * one paddw), keeps the high 15 bits of each lane and converts them to floats in out. */
void x2_sefRandVector(Vector4 *out) {
    unsigned int *laneSeeds;
    /* the mask of the original: 0x7FFF in x, y and z, but only 1 in w */
    static const unsigned int mask[4] = {0x7FFF, 0x7FFF, 0x7FFF, 1};
    float lanes[4];
    int lane;

    laneSeeds = x2_sefRandVectorSeeds;
    laneSeeds[0] *= 0xF82D;
    laneSeeds[1] *= 0xF82D;
    laneSeeds[2] *= 0xF82D;
    for (lane = 0; lane < 4; lane++) {
        laneSeeds[lane] += x2_sefRandVectorIncrements[lane];
        lanes[lane] = (float)(int)((laneSeeds[lane] >> 16) & mask[lane]);
    }
    out->x = lanes[0];
    out->y = lanes[1];
    out->z = lanes[2];
    out->w = lanes[3];
}

/* Copies the next three noise samples into pos as x, y, z, sets w to 1 and advances the read index by three. */
void x2_sefNoiseNextVector(Vector4 *pos) {
    DoublewordVector4 *destination = (DoublewordVector4 *)pos;
    int index = sefNoiseTable.nextIndex;

    destination->vector = *(Vector4 *)&sefNoiseTable.samples[index];
    destination->vector.w = 1.0f;
    sefNoiseTable.nextIndex = (index + 3) & 0x3FF;
}

/* Writes the position transformed by the matrix into dest (the position's translation merged into the matrix). */
void x2_sefMergeMatrixPos(Matrix4 *dest, Matrix4 *matrix, const Vector4 *position) {
    QuadwordMergeMatrixPosition(dest, matrix, position);
}

/* Builds the effect matrix in out (the work block's matrix when out is null): the identity rows of MMathUnitMatrix are copied
 * first, then a nonzero translation becomes row 3, a nonzero rotation is applied, and a scale that is not all ones.
 * Returns how many of the three steps ran. */
int x2_sefCalcRotTransSMatrix(const Vector4 *rotation, const Vector4 *translation, const Vector4 *scale, Matrix4 *out) {
    Matrix4 *dest;
    const Matrix4 *unitMatrix;
    int stepsRun;
    int hasTranslation;
    int hasRotation;

    dest = out;
    if (dest == 0) {
        dest = &sefScratch.matrix;
    }
    stepsRun = 0;
    unitMatrix = &x2_MMathUnitMatrix;
    sefCopyUnitMatrix(dest);
    hasTranslation = (*(int *)&translation->z | *(u64 *)translation) != 0;
    if (hasTranslation) {
        QuadwordCopyT0((*dest)[3], translation);
        stepsRun = 1;
    }
    hasRotation = (*(int *)&rotation->z | *(u64 *)rotation) != 0;
    if (hasRotation) {
        x2_MMathRotateMatrixZYX(dest, dest, rotation);
        stepsRun++;
    }
    if (scale != 0 && !(scale->x == 1.0f && scale->y == 1.0f && scale->z == 1.0f)) {
        x2_MMathScaleMatrix(dest, dest, scale);
        stepsRun++;
    }
    return stepsRun;
}

void x2_sefCalcInvView(Matrix4 *dest) {
    XglCamera *camera = x2_xglStudioGetActiveCamera();

    if (dest == 0) {
        dest = x2_sefCameraMatrix;
    }
    x2_sefMergeMatrixPos(dest, &camera->travel.transform, &x2_sefDefaultOffset);
}

/* destination = rows 0..2 of matrix times x, y, z of vector, plus (0, 0, 0, 1) times its w (row 3 of the matrix is
 * not read). */
void x2_sefApplyMatrixVector(Vector4 *destination, Matrix4 *matrix, Vector4 *vector) {
    Matrix4 rows;

    memcpy(rows, *matrix, sizeof(Vector4) * 3);
    zgs_vec_set_row(rows, 3, sefOrigin());
    *destination = zgs_vec_apply(rows, *vector);
}

/* Record id that holds an effect id in srsRecordTable. A type 9 effect is looked up by its id in the 48 slot
 * records (ids 9..56), a type 1 effect by bits 12..21 of its id in the eight wait-slot records (ids 1..8). Returns -1
 * when the id is 0 or no record holds it, and 0 for any other effect type. Both loops take their record count
 * from the class being searched (slotClass). */
int x2_sefSearchMapperIndex(int key) {
    int charNo;
    int effectType;
    int slotClass;
    int recordIndex;

    if (key == 0) {
        return -1;
    }
    x2_srsAnalyzeEftNo(key, &charNo, &effectType);
    if (effectType == 9) {
        slotClass = 1;
        for (recordIndex = 0; recordIndex < (slotClass ? 48 : 8); recordIndex++) {
            if (x2_srsRecordTable.slots[recordIndex].handle != 0 && x2_srsRecordTable.slots[recordIndex].key == key) {
                return recordIndex + 9;
            }
        }
        return -1;
    }
    if (effectType == 1) {
        slotClass = 0;
        for (recordIndex = 0; recordIndex < (slotClass ? 48 : 8); recordIndex++) {
            if (x2_srsRecordTable.waitSlots[recordIndex].handle != 0 &&
                ((x2_srsRecordTable.waitSlots[recordIndex].key >> 12) & 0x3FF) == ((key >> 12) & 0x3FF)) {
                return recordIndex + 1;
            }
        }
        return -1;
    }
    return 0;
}

/* Copies one 16-byte vector. */
static inline void sefCopyQuadword(Vector4 *dest, const void *src) {
    memmove(dest, src, sizeof(Vector4));
}

/* Copies the vector of slot `slot` of the record found by key into *destination when that slot's flag byte is set,
 * and returns bit 0 of the flag byte (0 without a record). */
int x2_sefCopyRecordSlotVector(Vector4 *destination, const void *key, int slot) {
    SefEntry *entry = x2_sefFindEntryById(key);

    if (entry == 0) {
        return 0;
    }
    if (entry->slotFlags[slot] != 0) {
        sefCopyQuadword(destination, &entry->slotVectors[slot]);
    }
    return entry->slotFlags[slot] & 1;
}

/* Returns bit 0 of flag byte linkIndex of the entry of request word p0 (kind1Table), or 0 without one. */
int x2_sefGetLinkedFlag(int linkIndex) {
    SefLinkedContext *context = x2_sefGetBattleData();
    SefEntry *entry = context->kind1Table;

    if (entry == 0) {
        return 0;
    }
    return entry->vectorFlags[linkIndex] & 1;
}

/* A kind's table is the effect entry of a request word. */
typedef SefEntry SefKindTable;

/* One vector copy. */
static inline void sefCopySlotVector(Vector4 *dest, Vector4 *src) {
    *dest = *src;
}

/* Copies slot vector `slot` of the kind's record into *destination, first marking a clear slot flag with 0x80; kind 1
 * then overrides y with the context's kind1VectorY when that is nonzero. Returns bit 0 of the slot flag (0 without a
 * record or for an unlisted kind). The second argument is never read. */
int x2_sefGetKindSlotVector(Vector4 *destination, const void *unused, int slot, int kind) {
    SefLinkedContext *context = x2_sefGetBattleData();

    if (kind == 1) {
        if (context->kind1Table != 0) {
            if (context->kind1Table->vectorFlags[slot] == 0) {
                context->kind1Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind1Table->slotVectors[slot]);
            if (context->kind1VectorY != 0.0f) {
                destination->y = context->kind1VectorY;
            }
            return context->kind1Table->vectorFlags[slot] & 1;
        }
    } else if (kind == 0) {
        if (context->kind0Table != 0) {
            if (context->kind0Table->vectorFlags[slot] == 0) {
                context->kind0Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind0Table->slotVectors[slot]);
            return context->kind0Table->vectorFlags[slot] & 1;
        }
    } else if (kind == 5) {
        if (context->kind5Table != 0) {
            if (context->kind5Table->vectorFlags[slot] == 0) {
                context->kind5Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind5Table->slotVectors[slot]);
            return context->kind5Table->vectorFlags[slot] & 1;
        }
    } else if (kind == 2) {
        if (context->kind2Table != 0) {
            if (context->kind2Table->vectorFlags[slot] == 0) {
                context->kind2Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind2Table->slotVectors[slot]);
            return context->kind2Table->vectorFlags[slot] & 1;
        }
    } else if (kind == 3) {
        if (context->kind3Table != 0) {
            if (context->kind3Table->vectorFlags[slot] == 0) {
                context->kind3Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind3Table->slotVectors[slot]);
            return context->kind3Table->vectorFlags[slot] & 1;
        }
    } else if (kind == 4) {
        if (context->kind4Table != 0) {
            if (context->kind4Table->vectorFlags[slot] == 0) {
                context->kind4Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind4Table->slotVectors[slot]);
            return context->kind4Table->vectorFlags[slot] & 1;
        }
    } else if (kind == 6) {
        if (context->kind6Table != 0) {
            if (context->kind6Table->vectorFlags[slot] == 0) {
                context->kind6Table->vectorFlags[slot] = 0x80;
            }
            sefCopySlotVector(destination, &context->kind6Table->slotVectors[slot]);
            return context->kind6Table->vectorFlags[slot] & 1;
        }
    }
    return 0;
}

/* Copies the vector at index of the table selected by kind into *out and returns bit 0 of the table's flag byte for
 * that index. The second argument is passed by the caller and never read. */
int x2_sefGetKindVector(Vector4 *out, const void *unused, int index, int kind) {
    SefLinkedContext *context = x2_sefGetBattleData();
    SefKindTable *kindTable;

    if (kind == 1) {
        kindTable = context->kind1Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    } else if (kind == 0) {
        kindTable = context->kind0Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    } else if (kind == 5) {
        kindTable = context->kind5Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    } else if (kind == 2) {
        kindTable = context->kind2Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    } else if (kind == 3) {
        kindTable = context->kind3Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    } else if (kind == 4) {
        kindTable = context->kind4Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    } else if (kind == 6) {
        kindTable = context->kind6Table;
        if (kindTable != 0) {
            sefCopyQuadword(out, &kindTable->vectors[index]);
            return kindTable->vectorFlags[index] & 1;
        }
    }
    return 0;
}

/* One matrix copy for the arms of sefGetKindMatrix. */
static inline void sefCopyKindMatrix(Matrix4 *dest, Matrix4 *src) {
    QuadwordCopyMatrixT0(dest, src);
}

/* Copies matrix matrixIndex of the kind's table into dest. Kinds 0, 1 and 5 write nothing when their table is empty;
 * the other kinds, and any unlisted kind, copy the unit matrix. */
void x2_sefGetKindMatrix(Matrix4 *dest, const void *unused, int matrixIndex, int kind) {
    SefLinkedContext *context = x2_sefGetBattleData();
    Matrix4 *matrixTable;
    const Matrix4 *unitMatrix;

    if (kind == 1) {
        matrixTable = context->kind1Table != 0 ? context->kind1Table->matrices : 0;
        if (matrixTable == 0) {
            return;
        }
        sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
        return;
    }
    if (kind == 0) {
        matrixTable = context->kind0Table != 0 ? context->kind0Table->matrices : 0;
        if (matrixTable == 0) {
            return;
        }
        sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
        return;
    }
    if (kind == 5) {
        matrixTable = context->kind5Table != 0 ? context->kind5Table->matrices : 0;
        if (matrixTable == 0) {
            return;
        }
        sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
        return;
    }
    if (kind == 2) {
        matrixTable = context->kind2Table != 0 ? context->kind2Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
            return;
        }
    }
    if (kind == 3) {
        matrixTable = context->kind3Table != 0 ? context->kind3Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
            return;
        }
    }
    if (kind == 4) {
        matrixTable = context->kind4Table != 0 ? context->kind4Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
            return;
        }
    }
    if (kind == 6) {
        matrixTable = context->kind6Table != 0 ? context->kind6Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex]);
            return;
        }
    }

    unitMatrix = &x2_MMathUnitMatrix;
    sefCopyUnitMatrix(dest);
}

/* Matrices of a kind table: the second half starts this many matrices after the first. */
#define SEF_KIND_MATRIX_HALF 32

/* The same copy as sefGetKindMatrix, read from the second half of each kind's table (32 matrices further on). */

void x2_sefGetKindMatrixSecondHalf(Matrix4 *dest, const void *unused, int matrixIndex, int kind) {
    SefLinkedContext *context = x2_sefGetBattleData();
    Matrix4 *matrixTable;
    const Matrix4 *unitMatrix;

    if (kind == 1) {
        matrixTable = context->kind1Table != 0 ? context->kind1Table->matrices : 0;
        if (matrixTable == 0) {
            return;
        }
        sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
        return;
    }
    if (kind == 0) {
        matrixTable = context->kind0Table != 0 ? context->kind0Table->matrices : 0;
        if (matrixTable == 0) {
            return;
        }
        sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
        return;
    }
    if (kind == 5) {
        matrixTable = context->kind5Table != 0 ? context->kind5Table->matrices : 0;
        if (matrixTable == 0) {
            return;
        }
        sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
        return;
    }
    if (kind == 2) {
        matrixTable = context->kind2Table != 0 ? context->kind2Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
            return;
        }
    }
    if (kind == 3) {
        matrixTable = context->kind3Table != 0 ? context->kind3Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
            return;
        }
    }
    if (kind == 4) {
        matrixTable = context->kind4Table != 0 ? context->kind4Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
            return;
        }
    }
    if (kind == 6) {
        matrixTable = context->kind6Table != 0 ? context->kind6Table->matrices : 0;
        if (matrixTable != 0) {
            sefCopyKindMatrix(dest, &matrixTable[matrixIndex + SEF_KIND_MATRIX_HALF]);
            return;
        }
    }

    unitMatrix = &x2_MMathUnitMatrix;
    sefCopyUnitMatrix(dest);
}

/* Scales the rows of the current matrix by the lanes of scale: row 0 by x, row 1 by y, row 2 by z, row 3 by w. */
static void sefScaleCurrentRows(const Vector4 *scale) {
    const float lanes[4] = {scale->x, scale->y, scale->z, scale->w};
    int row;
    int lane;

    for (row = 0; row < 4; row++) {
        for (lane = 0; lane < 4; lane++) {
            x2_vu0CurrentMatrix[row][lane] = x2_vu0CurrentMatrix[row][lane] * lanes[row];
        }
    }
}

/* The point of a part: the part's matrix (rows 0..2) and position (row 3) become the current matrix; with a mode the
 * rows are scaled by the part's scale and, for a mode >= 0, the part's point goes through them (row 3 takes the
 * result); mode 0 transforms the point first and scales after. An offset then goes through the current matrix into
 * row 3, which is the result. */
void x2_sefTransformPartPoint(SefTransformState *part, Vector4 *out, int mode, const Vector4 *offset) {
    memcpy(x2_vu0CurrentMatrix, part->matrix, sizeof(Vector4) * 3);
    zgs_vec_set_row(x2_vu0CurrentMatrix, 3, part->position);
    if (mode != 0) {
        sefScaleCurrentRows(&part->scale);
        if (mode >= 0) {
            Vector4 *point = &part->point;
            x2_vu0TransformPoint(point);
        }
    } else {
        x2_vu0TransformPoint(&part->point);
        sefScaleCurrentRows(&part->scale);
    }
    if (offset != 0) {
        zgs_vec_set_row(x2_vu0CurrentMatrix, 3, zgs_vec_apply(x2_vu0CurrentMatrix, *offset));
    }
    *out = zgs_vec_row(x2_vu0CurrentMatrix, 3);
}

static Matrix4 sefScratchMatrix;
Vector4 x2_sefEntryScaleOffsetVector = {.x = 0.0f, .y = 0.0f, .z = 0.5f, .w = 1.0f};

/* Resolves the point kind to a position in dest and applies the offset in source: through the matrix block the kind
 * selects when there is one (kind 64 scales the offset by the current record's second block first), otherwise by
 * plain addition. Kind 1 transforms the offset by sefCameraState keeping its y; kinds below 9 copy it. Returns the
 * block. */
Matrix4 *x2_sefGetPoint(Vector4 *dest, const Vector4 *source, int kind) {
    Vector4 flatOffset;
    Vector4 shiftedOffset;
    SefLinkedContext *context;
    Matrix4 *matrixBlock;
    int vectorMode;
    int useScale;
    int sourceNonzero;
    short hasSource;

    matrixBlock = 0;
    useScale = 0;
    vectorMode = x2_sefVectorMode;
    context = x2_sefGetBattleData();
    if (source != 0) {
        sourceNonzero = (((int *)source)[2] | *(long long *)source) != 0;
        hasSource = sourceNonzero;
    } else {
        hasSource = 0;
    }
    *dest = sefOrigin();
    if (kind == 1) {
        if (source == 0) {
            source = &x2_sefDefaultOffset;
        }
        sefCopyQuadword(&flatOffset, source);
        flatOffset.y = 0.0f;
        x2_sefApplyMatrixVector(dest, &x2_sefCameraState.current, &flatOffset);
        dest->y = source->y;
        Vu0SefAddVectorXYZ(dest, dest, x2_sefCameraState.current[3]);
        return 0;
    }
    if (kind < 9) {
        if (hasSource) {
            sefCopyQuadword(dest, source);
        }
        return 0;
    }
    if (kind == 64) {
        if (context->kind1Key != 0 && vectorMode == 0) {
            matrixBlock = &context->kind64Matrix;
            useScale = 1;
        }
    } else if (kind == 256) {
        if (context->kind5Key != 0) {
            matrixBlock = &context->kind256Matrix;
        }
    } else if (kind == 128) {
        if (context->kind0Key != 0) {
            matrixBlock = x2_sefPointMotion.sameDirection != 0 ? &context->kind128AltMatrix : &context->kind128Matrix;
        }
    } else if (kind & 0x40) {
        if (vectorMode != 0) {
            x2_sefGetKindVector(dest, context->kind1Key, kind - 65, 1);
            /* The original compares kind with zero after this call (here and in the 0x400, 0x1000 and 0x200
             * arms, not in the 0x800 one) and what the test guards is dead on this path: no instruction is
             * left, but kind stays live across the call and the argument order follows from that. The
             * guarded statement itself is not recoverable; clearing the mode is the simplest dead one. */
            if (kind != 0) {
                vectorMode = 0;
            }
        } else {
            x2_sefGetKindSlotVector(dest, context->kind1Key, kind - 65, 1);
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind64Matrix, dest);
            matrixBlock = &sefScratchMatrix;
        }
    } else if (kind & 0x100) {
        x2_sefGetKindSlotVector(dest, context->kind5Key, kind - 257, 5);
        x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind256Matrix, dest);
        matrixBlock = &sefScratchMatrix;
    } else if (kind == 162) {
        if (context->kind0Key != 0) {
            sefCopyKindMatrix(&sefScratchMatrix,
                              x2_sefPointMotion.sameDirection != 0 ? &context->kind128AltMatrix : &context->kind128Matrix);
            sefScratchMatrix[3][1] = 0.0f;
            matrixBlock = &sefScratchMatrix;
        }
    } else if (kind & 0x80) {
        if (kind == 161) {
            if (source != 0) {
                Vu0SefAddVectorXYZ(&shiftedOffset, source, &x2_sefEntryScaleOffsetVector);
            } else {
                QuadwordCopyT0(&shiftedOffset, &x2_sefEntryScaleOffsetVector);
            }
            x2_sefGetKindSlotVector(dest, context->kind0Key, 31, 0);
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind128AltMatrix, dest);
            x2_MMathApplyMatrix(dest, &sefScratchMatrix, &shiftedOffset);
            return &sefScratchMatrix;
        }
        x2_sefGetKindSlotVector(dest, context->kind0Key, kind - 129, 0);
        if (x2_sefPointMotion.sameDirection != 0) {
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind128AltMatrix, dest);
        } else {
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind128Matrix, dest);
        }
        matrixBlock = &sefScratchMatrix;
    } else if (kind & 0x400) {
        if (vectorMode != 0) {
            x2_sefGetKindVector(dest, context->kind2Key, kind - 1025, 2);
            if (kind != 0) {
                vectorMode = 0;
            }
        } else {
            x2_sefGetKindSlotVector(dest, context->kind2Key, kind - 1025, 2);
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind1024Matrix, dest);
            matrixBlock = &sefScratchMatrix;
        }
    } else if (kind & 0x800) {
        if (vectorMode != 0) {
            x2_sefGetKindVector(dest, context->kind3Key, kind - 2049, 3);
        } else {
            if (context->kind3Key == 0 && context->kind2Key != 0) {
                x2_sefGetKindSlotVector(dest, context->kind2Key, kind - 2049, 2);
            } else {
                x2_sefGetKindSlotVector(dest, context->kind3Key, kind - 2049, 3);
            }
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind2048Matrix, dest);
            matrixBlock = &sefScratchMatrix;
        }
    } else if (kind & 0x1000) {
        if (vectorMode != 0) {
            x2_sefGetKindVector(dest, context->kind4Key, kind - 4097, 4);
            if (kind != 0) {
                vectorMode = 0;
            }
        } else {
            x2_sefGetKindSlotVector(dest, context->kind4Key, kind - 4097, 4);
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind4096Matrix, dest);
            matrixBlock = &sefScratchMatrix;
        }
    } else if (kind & 0x200) {
        if (vectorMode != 0) {
            x2_sefGetKindVector(dest, context->kind6Key, kind - 513, 6);
            if (kind != 0) {
                vectorMode = 0;
            }
        } else {
            x2_sefGetKindSlotVector(dest, context->kind6Key, kind - 513, 6);
            x2_sefMergeMatrixPos(&sefScratchMatrix, &context->kind512Matrix, dest);
            matrixBlock = &sefScratchMatrix;
        }
    } else if (kind == 16) {
        if (x2_sefLinkedPoint != 0) {
            sefCopyQuadword(dest, &x2_sefLinkedPoint->position);
        }
    } else if (kind == 17) {
        if (x2_sefLinkedPoint != 0) {
            x2_sefTransformPartPoint(x2_sefLinkedPoint, dest, x2_sefLinkedPartIndex, source);
            return 0;
        }
    } else if (kind >= 0x2000) {
        return 0;
    } else if (kind == 32) {
        sefCopyQuadword(dest, &x2_sefEntryTable.origin);
    }
    if (matrixBlock != 0) {
        if (hasSource) {
            if (useScale) {
                Vu0SefMulVectorXYZ(dest, &x2_sefCurrentRecord->scale, source);
                x2_MMathApplyMatrix(dest, matrixBlock, dest);
            } else {
                x2_MMathApplyMatrix(dest, matrixBlock, source);
            }
        } else {
            sefCopyQuadword(dest, (*matrixBlock)[3]);
        }
    } else if (hasSource) {
        sefAddXYZ(dest, dest, source);
    }
    return matrixBlock;
}

/* Copies the part matrix selected by kind: kind 64, 128, 162 and 256 copy a fixed matrix of the context, kind 162 also
 * clears dest[3][1]; the kind bits 0x40, 0x80, 0x100, 0x200, 0x400, 0x800 and 0x1000 pass a per-kind key and the
 * matching kind to sefGetKindMatrix. */
void x2_sefGetPartMatrix(Matrix4 *dest, int kind) {
    SefLinkedContext *context = x2_sefGetBattleData();

    if (kind == 64) {
        sefCopyKindMatrix(dest, &context->kind64Matrix);
        return;
    }
    if (kind & 0x40) {
        x2_sefGetKindMatrix(dest, context->kind1Key, kind - 65, 1);
        return;
    }
    if (kind == 128) {
        sefCopyKindMatrix(dest, &context->kind128Matrix);
        return;
    }
    if (kind == 162) {
        sefCopyKindMatrix(dest, &context->kind128Matrix);
        (*dest)[3][1] = 0.0f;
        return;
    }
    if (kind & 0x80) {
        x2_sefGetKindMatrix(dest, context->kind0Key, kind - 129, 0);
        return;
    }
    if (kind == 256) {
        sefCopyKindMatrix(dest, &context->kind256Matrix);
        return;
    }
    if (kind & 0x100) {
        x2_sefGetKindMatrix(dest, context->kind5Key, kind - 257, 5);
        return;
    }
    if (kind & 0x400) {
        x2_sefGetKindMatrix(dest, context->kind2Key, kind - 1025, 2);
        return;
    }
    if (kind & 0x800) {
        if (context->kind3Key == 0 && context->kind2Key != 0) {
            x2_sefGetKindMatrix(dest, context->kind2Key, kind - 2049, 2);
            return;
        }
        x2_sefGetKindMatrix(dest, context->kind3Key, kind - 2049, 3);
        return;
    }
    if (kind & 0x1000) {
        x2_sefGetKindMatrix(dest, context->kind4Key, kind - 4097, 4);
        return;
    }
    if (kind & 0x200) {
        x2_sefGetKindMatrix(dest, context->kind6Key, kind - 513, 6);
        return;
    }
}

/* Kinds 97 and 98 are passed on as kind 64; a NULL source reads sefDefaultOffset. The w component is set to 1.0f. */
void x2_sefGetPosition(Vector4 *dest, const Vector4 *source, int kind) {
    if ((unsigned int)(kind - 97) < 2) {
        kind = 64;
    }
    if (source == 0) {
        source = &x2_sefDefaultOffset;
    }
    x2_sefGetPoint(dest, source, kind);
    dest->w = 1.0f;
}

f32 x2_sefCircleAngleScale = 6.28318548f;

/* Random point on the circle of the given radius in the XZ plane, y zero: the seed steps once, the angle is the
 * sampled fraction of a turn. */
void x2_sefGetCirclePos(Vector4 *pos, f32 radius) {
    f32 angle;

    x2_sefRandSeed = x2_sefRandSeed * SEF_RAND_MULTIPLIER + SEF_RAND_INCREMENT;
    angle = (f32)(int)((x2_sefRandSeed >> 16) & SEF_RAND_MASK) / SEF_NOISE_SCALE * x2_sefCircleAngleScale;
    Vu0SetOrigin(pos);
    pos->x = x2_xglCos(angle) * radius;
    pos->z = x2_xglSin(angle) * radius;
}

/* Direction from three consecutive noise samples (the fourth float is overwritten by w = 1), normalized and scaled by
 * radius. */
void x2_sefGetSpherePos(DoublewordVector4 *pos, f32 radius) {
    unsigned int index = sefNoiseTable.nextIndex;

    const Vector4 *source = (const Vector4 *)&sefNoiseTable.samples[index];

    pos->vector = *source;
    pos->vector.w = 1.0f;
    sefNoiseTable.nextIndex = (index + 3u) % SEF_NOISE_TABLE_LEN;
    Vu0SefScaleVectorXYZ(&pos->vector, &pos->vector, SEF_NOISE_SCALE);
    x2_MMathNormalizeVector2(&pos->vector, &pos->vector);
    Vu0SefScaleVectorXYZ(&pos->vector, &pos->vector, radius);
}

/* Unit direction from three consecutive noise samples (the fourth float is overwritten by w = 1), scaled to length one
 * by the normalize call. */
void x2_sefGetUnitDirection(DoublewordVector4 *vector) {
    unsigned int index = sefNoiseTable.nextIndex;
    const Vector4 *source = (const Vector4 *)&sefNoiseTable.samples[index];

    vector->vector = *source;
    vector->vector.w = 1.0f;
    sefNoiseTable.nextIndex = (index + 3u) % SEF_NOISE_TABLE_LEN;
    Vu0SefScaleVectorXYZ(&vector->vector, &vector->vector, SEF_NOISE_SCALE);
    x2_MMathNormalizeVector2(&vector->vector, &vector->vector);
}

/* Random point of the cube [-0.5, 0.5) x [0, 1) x [-0.5, 0.5) scaled by extent: the bottom-aligned cube. */
void x2_sefGetCubePosBtm(Vector4 *pos, const Vector4 *extent) {
    f32 shiftedY;

    x2_sefNoiseNextVector(pos);
    shiftedY = pos->y + 0.5f;
    pos->y = shiftedY;
    Vu0SefMulVectorXYZ(pos, pos, extent);
}

/* The top-aligned cube: sefGetCubePosBtm with y negated. */
void x2_sefGetCubePosTop(Vector4 *pos, const Vector4 *extent) {
    x2_sefGetCubePosBtm(pos, extent);
    pos->y = -pos->y;
}

/* Random point of the centred cube [-0.5, 0.5)^3 scaled by the extent vector. */
void x2_sefGetCubePos(Vector4 *destination, Vector4 *scale) {
    x2_sefNoiseNextVector(destination);
    Vu0SefMulVectorXYZ(destination, destination, scale);
}

/* Transforms source into destination by the first matrix whose bit is set in value and whose context key is non-zero;
 * value 1 and value 17 use fixed matrices, otherwise the source is copied. */
void x2_sefApplyPartTransform(Vector4 *destination, Vector4 *source, int partKind) {
    SefLinkedContext *context = x2_sefGetBattleData();

    if (partKind & 0x80) {
        if (context->kind0Key != 0) {
            if (x2_sefPointMotion.sameDirection != 0) {
                x2_sefApplyMatrixVector(destination, &context->kind128AltMatrix, source);
                return;
            }
            x2_sefApplyMatrixVector(destination, &context->kind128Matrix, source);
            return;
        }
    }
    if (partKind & 0x40) {
        if (context->kind1Key != 0) {
            x2_sefApplyMatrixVector(destination, &context->kind64Matrix, source);
            return;
        }
    }
    if (partKind & 0x100) {
        if (context->kind5Key != 0) {
            x2_sefApplyMatrixVector(destination, &context->kind256Matrix, source);
            return;
        }
    }
    if (partKind & 0x400) {
        if (context->kind2Key != 0) {
            x2_sefApplyMatrixVector(destination, &context->kind1024Matrix, source);
            return;
        }
    }
    if (partKind & 0x800) {
        if (context->kind3Key != 0) {
            x2_sefApplyMatrixVector(destination, &context->kind2048Matrix, source);
            return;
        }
    }
    if (partKind & 0x1000) {
        if (context->kind4Key != 0) {
            x2_sefApplyMatrixVector(destination, &context->kind4096Matrix, source);
            return;
        }
    }
    if (partKind & 0x200) {
        if (context->kind6Key != 0) {
            x2_sefApplyMatrixVector(destination, &context->kind512Matrix, source);
            return;
        }
    }
    if (partKind == 1) {
        x2_sefApplyMatrixVector(destination, &x2_sefCameraState.current, source);
        return;
    }
    if (partKind == 17) {
        if (x2_sefLinkedPoint != 0) {
            x2_sefApplyMatrixVector(destination, &x2_sefLinkedPoint->matrix, source);
            return;
        }
    }
    *destination = *source;
}

f32 x2_sefOffsetRotateXDegToRad = 0.0174532924f;
f32 x2_sefOffsetRotateZDegToRad = 0.0174532924f;

/* A point of the emission shape `kind` with the offsets as its size: sphere (random or fixed radius), the three
 * cubes, a circle turned by the y/z angles, or a random circle with a random height. */
void x2_sefGetOfsRange(Vector4 *pos, Vector4 *offsets, int kind) {
    Vector4 circlePoint;

    *pos = sefOrigin();
    if (kind == SEF_SHAPE_SPHERE_RANDOM) {
        if (offsets->x != 0.0f) {
            x2_sefGetSpherePos((DoublewordVector4 *)pos, x2_sefRandf() * offsets->x);
        }
    } else if (kind == SEF_SHAPE_SPHERE) {
        if (offsets->x != 0.0f) {
            x2_sefGetSpherePos((DoublewordVector4 *)pos, offsets->x);
        }
    } else if (kind == SEF_SHAPE_CUBE_CENTER) {
        x2_sefGetCubePos(pos, offsets);
    } else if (kind == SEF_SHAPE_CUBE_TOP) {
        x2_sefGetCubePosTop(pos, offsets);
    } else if (kind == SEF_SHAPE_CUBE_BOTTOM) {
        x2_sefGetCubePosBtm(pos, offsets);
    } else if (kind == SEF_SHAPE_CIRCLE_TURNED) {
        /* The identity rows with the origin row are the current matrix, turned about x by the y offset and about z by
         * the z offset (degrees); the circle point goes through it. */
        x2_sefGetCirclePos(&circlePoint, offsets->x);
        memcpy(x2_vu0CurrentMatrix, x2_vu0IdentityMatrix, sizeof(Vector4) * 3);
        zgs_vec_set_row(x2_vu0CurrentMatrix, 3, sefOrigin());
        if (offsets->y != 0.0f) {
            x2_vu0RotateCurrentX(offsets->y * x2_sefOffsetRotateXDegToRad);
        }
        if (offsets->z != 0.0f) {
            x2_vu0RotateCurrentZ(offsets->z * x2_sefOffsetRotateZDegToRad);
        }
        *pos = zgs_vec_apply(x2_vu0CurrentMatrix, circlePoint);
    } else if (kind == 6) {
        x2_sefGetCirclePos(pos, x2_sefRandf() * offsets->x);
        pos->y = x2_sefRandf() * offsets->y;
    }
}

/* The start point of a new point of the line: a point of the start shape (the shape kind is the first halfword of the
 * header record of keys[1], its size rotationValue), moved by the part transform of keys[0]'s kind for the cube and
 * circle shapes, plus the emit position (whose w it takes). */
void x2_sefGetStartPos(Vector4 *pos, SefLocalData *object) {
    short index;

    index = *(const short *)&object->keys[1][-1];
    x2_sefGetOfsRange(pos, &object->rotationValue, index);
    if (x2_sefVectorMode == 0 && index >= SEF_SHAPE_CUBE_CENTER && index < SEF_SHAPE_CIRCLE_RANDOM) {
        x2_sefApplyPartTransform(pos, pos, object->keys[0][-1].key);
    }
    sefAddXYZ(pos, &object->emitPosition, pos);
}

/* The same for the target point: the shape of keys[3] with size scaleValue, the part kind of keys[2] and the emit
 * velocity. */
void x2_sefGetTargetPos(Vector4 *pos, SefLocalData *object) {
    short index;

    index = *(const short *)&object->keys[3][-1];
    x2_sefGetOfsRange(pos, &object->scaleValue, index);
    if (x2_sefVectorMode == 0 && index >= SEF_SHAPE_CUBE_CENTER && index < SEF_SHAPE_CIRCLE_RANDOM) {
        x2_sefApplyPartTransform(pos, pos, object->keys[2][-1].key);
    }
    sefAddXYZ(pos, &object->emitVelocity, pos);
}

/* Stores the origin vector at sefEntryTable.origin, then clears the two reset fields of every entry. */
void x2_sefResetEntryFlags(void) {
    SefEntry *entry;
    int index;

    Vu0SetOrigin(&x2_sefEntryTable.origin);
    for (index = 0; index < x2_sefEntryTable.entryCount; index++) {
        entry = &x2_sefEntryTable.entries[index];
        entry->flags = 0;
        entry->resetHalf = 0;
    }
}

/* Places the part (the point's matrix, position and point): the translation merged into the matrix (less the global position, and with the global matrix
 * applied, when the global flag is set). A negative mode copies the merged translation row to out, otherwise out
 * receives the merged matrix applied to the point. Returns the global scale on the flagged path, else 1.0f. */
float x2_sefPlacePart(SefPoint *placement, Vector4 *out, int mode) {
    Matrix4 combined;
    float scale = 1.0f;
    Vector4 localTranslation;

    if (x2_sefGlobalTransform.scaled) {
        sefSubXYZ(&localTranslation, &placement->position, &x2_sefGlobalTransform.position);
        x2_sefMergeMatrixPos(&combined, &placement->matrix, &localTranslation);
        x2_MMathMulMatrix(&combined, &x2_sefGlobalTransform.matrix, &combined);
        scale = x2_sefGlobalTransform.scale;
    } else {
        x2_sefMergeMatrixPos(&combined, &placement->matrix, &placement->position);
    }
    if (mode >= 0) {
        Vector4 *point = &placement->point;

        x2_MMathApplyMatrix(out, &combined, point);
        return scale;
    }
    sefCopyQuadword(out, combined[3]);
    return scale;
}

/* Copies one 16-byte row. */
static inline void sefCopyRow(void *destination, const void *source) {
    memmove(destination, source, 16);
}

/*
 * Refreshes the light rows of every live entry's actor (entries of mode 2 are skipped) from the light set block
 * sefLightSetActiveGet returns; the actor's light set (XenoLight) is read as 16-byte rows. With no slots, a set slot
 * flag is cleared, bit 0x8 of the actor's draw flags is dropped while sefGateOwnerZeroFlag is clear and rows 3..5 and
 * 10..12 are reloaded. With slots, the flag is set, the same six rows are reloaded and rows 3..5 and 10..12 of the
 * remaining slots receive the slot offsets and weighted offsets, active slots first.
 */
/* XenoActor.drawFlags bit: the entry's slots are in use (set while the rows hold the slot copies). */
#define SEF_ENTRY_SLOTS_IN_USE 0x8

/* The light set of an actor as 16-byte rows. */
static inline unsigned char (*sefActorLightRows(XenoActor *actor))[16] {
    return (unsigned char (*)[16])&actor->light;
}

void x2_sefRefreshEntryRows(void) {
    SefEntry *entry;
    unsigned char (*rows)[16];
    unsigned char (*row)[16];
    unsigned char (*source)[16];
    short resetCount;
    int i;
    int k;
    int slot;

    if (x2__sefBattleMode != 0) {
        for (i = 0; i < x2_sefEntryTable.entryCount; i++) {
            entry = &x2_sefEntryTable.entries[i];
            if (entry->id != 0 && entry->mode != 2) {
                rows = sefActorLightRows(entry->id);
                source = x2_sefLightSetActiveGet();
                resetCount = entry->resetHalf;
                if (resetCount == 0) {
                    if (entry->slotFlag != 0) {
                        entry->slotFlag = 0;
                        if (x2_sefGateOwnerZeroFlag == 0) {
                            entry->id->drawFlags &= ~SEF_ENTRY_SLOTS_IN_USE;
                        }
                        row = rows;
                        for (k = 0; k < 3; k++) {
                            unsigned char (*sourceRow)[16] = source + k;
                            sefCopyRow(row[10], sourceRow[10]);
                            sefCopyRow(row[3], sourceRow[3]);
                            row++;
                        }
                    }
                } else {
                    entry->id->drawFlags |= SEF_ENTRY_SLOTS_IN_USE;
                    entry->slotFlag = 1;
                    slot = 3;
                    k = 0;
                    row = rows;
                    while (k < 3) {
                        unsigned char (*sourceRow)[16] = source + k;
                        resetCount = k;
                        sefCopyRow(row[10], sourceRow[10]);
                        sefCopyRow(row[3], sourceRow[3]);
                        row++;
                        k++;
                    }
                    for (k = 0; k < (short)(unsigned short)entry->resetHalf && slot < 6; k++) {
                        if (entry->slotCounts[k] != 0) {
                            sefCopyRow(rows[slot], &entry->slotOffsets[k]);
                            sefCopyRow(rows[slot + 7], &entry->weightedOffsets[k]);
                            slot++;
                        }
                    }
                    if (slot < 6) {
                        for (k = 0; k < (short)(unsigned short)entry->resetHalf && slot < 6; k++) {
                            if (entry->slotCounts[k] == 0) {
                                sefCopyRow(rows[slot], &entry->slotOffsets[k]);
                                sefCopyRow(rows[slot + 7], &entry->weightedOffsets[k]);
                                slot++;
                            }
                        }
                    }
                }
            }
        }
    }
}

void x2_sefAccumulateEntryInfluence(Vector4 *position, int *laneOffsets, float radius) {
    SefLinkedContext *context;
    SefEntry *entry;
    Vector4 slotVector;
    Vector4 difference;
    float radiusSquared;
    float dot;
    float weight;
    Vector4 *row;
    short resetIndex;
    int index;
    int k;

    radiusSquared = radius * radius;
    context = x2_sefGetBattleData();
    for (index = 0; index < x2_sefEntryTable.entryCount; index++) {
        entry = &x2_sefEntryTable.entries[index];
        if (entry->id == 0 || entry->resetHalf >= 16 || entry->mode == 2) {
            continue;
        }
        if (x2_sefCopyRecordSlotVector(&slotVector, entry->id, 3) == 0) {
            continue;
        }
        sefSubXYZ(&difference, position, &slotVector);
        dot = x2_MMathVectorDotProduct(&difference, &difference);
        if (dot < radiusSquared) {
            weight = zgs_console_div(radiusSquared - dot, radiusSquared) * 0.0078125f; /* 1/128 */
            if (entry->resetHalf == 0) {
                row = (Vector4 *)sefActorLightRows(entry->id);
                for (k = 2; k >= 0; k--) {
                    row[10] = sefOrigin();
                    row[3] = sefOrigin();
                    row++;
                }
                memset(entry->slotCounts, 0, sizeof(entry->slotCounts));
            }
            if (context->kind1Key == entry->id || context->kind0Key == entry->id || context->kind5Key == entry->id) {
                entry->slotCounts[entry->resetHalf]++;
            }
            resetIndex = entry->resetHalf;
            sefCopyQuadword(&entry->slotOffsets[resetIndex], &difference);
            entry->weightedOffsets[resetIndex].vector.x = (float)laneOffsets[0] * weight;
            entry->weightedOffsets[entry->resetHalf].vector.y = (float)laneOffsets[1] * weight;
            entry->weightedOffsets[entry->resetHalf].vector.z = (float)laneOffsets[2] * weight;
            entry->weightedOffsets[entry->resetHalf].vector.w = 0.0f;
            entry->resetHalf++;
        }
    }
}

/* Counts every group timer down by one frame, stopping at zero. */
void x2_sefTickGroupTimers(void) {
    SefGroupEntry *entry;
    int index;

    entry = x2_sefGroupTable;
    for (index = SEF_GROUP_ENTRY_COUNT - 1; index >= 0; index--) {
        if (entry->remaining > 0) {
            entry->remaining = entry->remaining - 1;
        }
        entry++;
    }
}

/*
 * Writes the origin vector (0, 0, 0, 1) to center, then copies the centre of the first table entry whose owner and key
 * match. Leaves center as the origin when no entry matches.
 */
void x2_sefGetGroupCenter(float *center, int owner, unsigned short key) {
    SefGroupEntry *entry;
    int index;

    Vu0SetOrigin(center);
    entry = x2_sefGroupTable;
    for (index = 0; index < SEF_GROUP_ENTRY_COUNT; index++) {
        if (entry->owner == owner && entry->key == key) {
            QuadwordCopyT0(center, entry->center);
            return;
        }
        entry++;
    }
}

/* Copies a group centre into its timer entry. */
static inline void sefGroupStoreCenter(SefGroupEntry *entry, Vector4 *centre) {
    QuadwordCopyT0(entry->center, centre);
}

#define SEF_GROUP_MEMBER_MAX 24
#define SEF_GROUP_TIMER_FRAMES 600

/*
 * Gathers the live effect records owned by owner under key. Each distinct object is counted once and its position is
 * summed into the group centre; the centre is averaged when two or more objects contributed. The centre is written to
 * the table entry for (owner, key) if one exists, otherwise to the first free entry, which gets a 600-frame timer.
 */
void x2_sefRegisterGroupCenter(int owner, unsigned short key) {
    int index;
    int seenCount;
    int seenIndex;
    SefEffectRecord *records;
    SefEffectRecord *record;
    XenoActor *object;
    void *seen[SEF_GROUP_MEMBER_MAX];
    AlignedVector4 sum;
    Vector4 *center;
    SefGroupEntry *entry;

    records = x2_sefGetScheduler();
    center = &sum;
    seenCount = 0;
    Vu0SetOrigin(center);
    for (index = 0; index < x2_sefEffectRecordCount; index++) {
        record = &records[index];
        if (record->inUse == 0 || record->ownerKey != owner) {
            continue;
        }
        object = record->object;
        if (object == 0 || record->value != key) {
            continue;
        }
        if (record->flags & SEF_RECORD_EXCLUDE_FLAG) {
            continue;
        }
        for (seenIndex = 0; seenIndex < seenCount; seenIndex++) {
            if (seen[seenIndex] == record->object) {
                break;
            }
        }
        if (seenIndex != seenCount) {
            continue;
        }
        /* center.xyz += the object's position */
        sefAddXYZ(center, center, &object->position);
        seen[seenCount] = object;
        seenCount++;
        if (seenCount >= SEF_GROUP_MEMBER_MAX) {
            break;
        }
    }
    if (seenCount >= 2) {
        x2_MMathDivVectorS(center, center, (float)seenCount);
    }

    for (index = 0; index < SEF_GROUP_ENTRY_COUNT; index++) {
        entry = &x2_sefGroupTable[index];
        if (entry->owner == owner && entry->key == key) {
            entry->remaining = SEF_GROUP_TIMER_FRAMES;
            entry->key = key;
            sefGroupStoreCenter(entry, center);
            return;
        }
    }

    for (index = 0; index < SEF_GROUP_ENTRY_COUNT; index++) {
        entry = &x2_sefGroupTable[index];
        if (entry->remaining == 0) {
            entry->remaining = SEF_GROUP_TIMER_FRAMES;
            entry->owner = owner;
            entry->key = key;
            sefGroupStoreCenter(entry, center);
            return;
        }
    }
}

/* One of the SEF_SPAWN_SLOT_COUNT effect slots of sefEffectSlots (SEF_SPAWN_SLOT_SIZE bytes): sefUpdateEffectSlots
 * respawns its effect count times per update around position until age reaches lifetime, then frees the slot. */
typedef struct SefSpawnSlot {
    Vector4 position;  /* +0x00 */
    Vector4 direction; /* +0x10: the scale block of sefCreateEffectCf2 */
    Vector4 scale;     /* +0x20: scales the noise offset */
    int effectId;      /* +0x30: 0 marks a free slot */
    float angle;       /* +0x34: Y rotation of the offsets */
    short lifetime;    /* +0x38 */
    short age;         /* +0x3a */
    short count;       /* +0x3c */
    short largeVolume; /* +0x3e: set when the scale volume is 9 or more */
} SefSpawnSlot;

static SefSpawnSlot sefEffectSlots[SEF_SPAWN_SLOT_COUNT];

/* Clears the whole effect slot table sefEffectSlots: 32 records of 0x40 bytes. */
void x2_sefResetEffectSlots(void) {
    x2_sefMemZero(sefEffectSlots, sizeof(sefEffectSlots));
}

extern const char x2_sefSclLogLabel[];
extern const char x2_sefSizeLogLabel[];
const char x2_sefSpawnCountLogFormat[32] = "max=%d 2=%d t=%d";

/* Spawns one effect into the first free slot of sefEffectSlots, after the canonical-id and count checks. */
void x2_sefSpawnEffect(int effectId, Vector4 *position, Vector4 *direction, Vector4 *scale, float angle, int count) {
    SefSpawnSlot *slot = sefEffectSlots;
    int slotIndex;
    int canonicalId;
    int canonicalDiffers;
    int inRange;
    int lookupOut;
    int volume;
    int spawnCount;
    int smallScale;

    if (effectId <= 0) {
        return;
    }
    if (effectId == SEF_SPAWN_SPECIAL_ID) {
        if (x2_scGetKeyRecordFirst(effectId, &lookupOut) == 0) {
            x2_sefStartEffectKeyDefault(0, SEF_SPAWN_SPECIAL_ID);
        }
        x2_sefCreateEffectCf2(SEF_SPAWN_SPECIAL_ID, position, 0, direction, -1);
        return;
    }
    canonicalId = x2_sefCanonicalEffectId(effectId);
    canonicalDiffers = canonicalId != SEF_SPAWN_ID_BASE;
    inRange = (unsigned int)(effectId - SEF_SPAWN_ID_BASE) < 100u;
    if ((unsigned int)(effectId - 0x100C838A) < 3u) {
        if (count >= 17) {
            count >>= 1;
        }
    }
    if (direction != 0) {
        x2_LOG(direction, x2_sefSclLogLabel);
    }
    if (scale != 0) {
        x2_LOG(scale, x2_sefSizeLogLabel);
    }

    for (slotIndex = 0; slotIndex < SEF_SPAWN_SLOT_COUNT; ++slotIndex, ++slot) {
        if (slot->effectId != 0) {
            continue;
        }
        volume = 0;
        if (position != 0) {
            QuadwordCopyT0(&slot->position, position);
        } else {
            Vu0SetOrigin(&slot->position);
        }
        if (direction != 0) {
            QuadwordCopyT0(&slot->direction, direction);
        } else {
            sefSetOnes(&slot->direction);
        }
        slot->direction.w = 1.0f;
        slot->largeVolume = 0;

        if (scale != 0) {
            slot->scale = *scale;
            volume = (int)(slot->scale.x + 0.9f) * (int)(slot->scale.y + 0.9f) * (int)(slot->scale.z + 0.9f);
            spawnCount = volume;
            if (count > 0) {
                if (count < volume) {
                    if (volume < SEF_SPAWN_LARGE_VOLUME) {
                        spawnCount = volume / count + 2;
                    } else {
                        spawnCount = volume / count;
                    }
                } else {
                    count = 0;
                    if (volume < SEF_SPAWN_LARGE_VOLUME) {
                        spawnCount = volume + 2;
                    }
                }
            }
            if (spawnCount <= 0) {
                spawnCount = 3;
            }
            slot->count = spawnCount;
            smallScale = volume < SEF_SPAWN_LARGE_VOLUME;
        } else {
            sefSetOnes(&slot->scale);
            slot->count = 3;
            smallScale = 1;
        }

        if (!smallScale) {
            float factor;
            int shift;

            factor = 4.0f;
            if (volume < 64) {
                factor = 2.0f;
            }
            shift = volume >= 64 ? 4 : 2;
            if (volume >= 80) {
                shift = 4;
            }

            Vu0SefScaleVectorXYZ(&slot->direction, &slot->direction, factor);
            slot->largeVolume = 1;
            slot->count = slot->count >> shift;
            if (slot->count == 0) {
                slot->count = 1;
            }
            if (count >= 10) {
                count >>= 1;
            }
        } else {
            Vu0SefScaleVectorXYZ(&slot->direction, &slot->direction, 1.2f);
        }

        x2_LOG(&slot->direction, x2_sefSpawnCountLogFormat, slot->count, volume, slot->count * count);

        slot->age = 0;
        slot->lifetime = count;
        slot->angle = angle;
        slot->effectId = effectId;
        slot->scale.w = 1.0f;
        if (canonicalDiffers) {
            short half = (short)slot->count >> 1;

            slot->count = half;
            if (half == 0) {
                slot->count = 1;
            }
        }
        if (inRange) {
            return;
        }
        slot->count = 1;
        if (direction != 0) {
            QuadwordCopyT0(&slot->direction, direction);
        } else {
            sefSetOnes(&slot->direction);
        }
        slot->lifetime = 1;
        slot->largeVolume = 0;
        Vu0SetOrigin(&slot->scale);
        return;
    }
}

/* For each live slot: spawns count records at noise offsets (y lifted by 0.5, scaled, rotated by angle around Y)
 * around position, then ages the slot and frees it once age reaches lifetime. */
void x2_sefUpdateEffectSlots(void) {
    Vector4 offset;
    Matrix4 rotation;
    SefSpawnSlot *slot;
    int slotIndex;
    int spawnIndex;

    slot = sefEffectSlots;
    for (slotIndex = 0; slotIndex < SEF_SPAWN_SLOT_COUNT; slotIndex++, slot++) {
        if (slot->effectId != 0) {
            x2_MMathRotateMatrixY(&rotation, 0, slot->angle);
            for (spawnIndex = 0; spawnIndex < slot->count; spawnIndex++) {
                x2_sefNoiseNextVector(&offset);
                offset.y += 0.5f;
                /* offset.xyz *= scale.xyz */
                Vu0SefMulVectorXYZ(&offset, &offset, &slot->scale);
                x2_MMathApplyMatrix(&offset, &rotation, &offset);
                Vu0SefAddVectorXYZ(&offset, &offset, &slot->position);
                x2_sefCreateEffectCf2(slot->effectId, &offset, 0, &slot->direction, -1);
            }
            slot->age++;
            if (slot->age >= slot->lifetime) {
                slot->effectId = 0;
            }
        }
    }
}

/* Forwards to sefSpawnEffect with the caller's arguments unchanged (tail call in the binary). */
void x2_sefSpawnEffectById(int effectId, Vector4 *position, Vector4 *outVector, Vector4 *scale, float radius, int count) {
    x2_sefSpawnEffect(effectId, position, outVector, scale, radius, count);
}

void x2_sefSpawnEffectByName(signed char *name, Vector4 *position, Vector4 *outVector, Vector4 *scale, float radius,
                          int count) {
    x2_sefSpawnEffectById(x2_srsEffectNameToID(name), position, outVector, scale, radius, count);
}

/* Load wait table loadWaitTable: sixteen ids, sixteen try counters, sixteen slot values and the ring head. */
#define SEF_LOAD_WAIT_RING 16
#define SEF_LOAD_WAIT_MAX_TRIES 300
#define SEF_LOAD_STATUS_BUSY -2
typedef struct LoadWaitTable {
    int id[SEF_LOAD_WAIT_RING];
    unsigned short tries[SEF_LOAD_WAIT_RING];
    short slot[SEF_LOAD_WAIT_RING];
    short head;
} LoadWaitTable;

/* The 144-byte original object at loadWaitTable: the 132-byte LoadWaitTable plus 12 bytes the original reserves after
 * it. */
typedef struct LoadWaitTableBlock {
    LoadWaitTable table;
    unsigned char unmodeled_84[0x90 - 0x84];
} LoadWaitTableBlock;

static LoadWaitTableBlock loadWaitTable;

/* Adds id with its slot value to loadWaitTable; an id of 0 clears the whole table. */
void x2_sefSetLoadQue(int id, int slot) {
    LoadWaitTable *table;
    int i;
    int ringEnd;

    table = &loadWaitTable.table;
    if (id == 0) {
        memset(table, 0, sizeof(*table));
    } else {
        ringEnd = (table->head - 1) & (SEF_LOAD_WAIT_RING - 1);
        for (i = table->head; i != ringEnd; i = (i + 1) & (SEF_LOAD_WAIT_RING - 1)) {
            if (table->id[i] == id) {
                return;
            }
        }
        for (i = table->head; i != ringEnd; i = (i + 1) & (SEF_LOAD_WAIT_RING - 1)) {
            if (table->id[i] == 0) {
                table->id[i] = id;
                table->slot[i] = slot;
                table->tries[i] = 0;
                return;
            }
        }
    }
}

/* Retries each id of the ring from head with srsLoadEffectSlot; an entry still busy (-2) keeps the poll waiting until
 * 300 tries. */
void x2_sefExecLoadQue(void) {
    LoadWaitTable *table;
    int i;
    int ringEnd;
    int loadResult;

    table = &loadWaitTable.table;
    ringEnd = (table->head - 1) & (SEF_LOAD_WAIT_RING - 1);
    for (i = table->head; i != ringEnd; i = (i + 1) & (SEF_LOAD_WAIT_RING - 1)) {
        if (table->id[i] != 0) {
            loadResult = x2_srsLoadEffectSlot(0, table->id[i], table->slot[i]);
            if (loadResult == SEF_LOAD_STATUS_BUSY) {
                table->tries[i]++;
                if ((short)table->tries[i] < SEF_LOAD_WAIT_MAX_TRIES) {
                    return;
                }
            }
            table->id[i] = 0;
            table->tries[i] = 0;
            table->slot[i] = 0;
            table->head = (table->head + 1) & (SEF_LOAD_WAIT_RING - 1);
        }
    }
}

/* Returns 1 when any id is set in loadWaitTable, else 0. */
int x2_sefLoadQueBusy(void) {
    int i;

    for (i = 0; i < SEF_LOAD_WAIT_RING; i++) {
        if (loadWaitTable.table.id[i] != 0) {
            return 1;
        }
    }
    return 0;
}

/* Returns 1 while the load wait table (sefLoadQueBusy) holds an id or the srs read counter is positive. */
int x2_sefCheckLoad(void) {
    if (x2_sefLoadQueBusy() != 0) {
        return 1;
    }
    return x2_srsLeaveCdRead() > 0;
}

/* Returns once the CD status test xglCdServiceIfPending reports idle. */
void x2_xglCdWaitUntilIdle(void) {
    while (x2_xglCdServiceIfPending() != 0) {
    }
}

/* The fog override block (sef.h SefFogOverride): the flag word set when either override vector was supplied, the fog
 * distances (vector A) and the fog colour (vector B); sefGetFogOverrideBlock hands out its address. The original has
 * three objects at consecutive addresses (sefOverrideFlag, sefOverrideVectorA, sefOverrideVectorB). */
static SefFogOverride sefFogOverride;

/*
 * Copies the two override vectors; a null source resets that vector to the
 * origin (0, 0, 0, 1). The flag records whether any override was given.
 */
void x2_sefSetFogOverride(Vector4 *vectorA, Vector4 *vectorB) {
    if (vectorA != 0) {
        QuadwordCopyT0(sefFogOverride.dist, vectorA);
    } else {
        Vu0SetOrigin(sefFogOverride.dist);
    }
    if (vectorB != 0) {
        QuadwordCopyT0(&sefFogOverride.fogColor, vectorB);
    } else {
        Vu0SetOrigin(&sefFogOverride.fogColor);
    }
    sefFogOverride.enabled = vectorA != 0 || vectorB != 0;
}

SefFogOverride *x2_sefGetFogOverrideBlock(void) {
    return &sefFogOverride;
}

/* sefFlagWord is one flag word; sefExecEffect tests bit 1 of it through sefFlagTest. */
extern int x2_sefFlagWord;

void x2_sefFlagSet(int mask) {
    x2_sefFlagWord |= mask;
}

void x2_sefFlagClear(int mask) {
    x2_sefFlagWord &= ~mask;
}

int x2_sefFlagTest(int mask) {
    return x2_sefFlagWord & mask;
}

void x2_sefFlagToggle(int mask) {
    x2_sefFlagWord ^= mask;
}

/* Clears the skip-step flag of an effect record in use (a cell record through sefObjectClearFlags). */
void x2_sefClearEnabledFlag(SefEffectRecord *record) {
    if (record != 0) {
        if (record->inUse != 0) {
            if (record->cellSlot != 0) {
                x2_sefObjectClearFlags(sefCellOf(record), SEF_RECORD_SKIP_STEP);
            } else {
                record->flags &= ~SEF_RECORD_SKIP_STEP;
            }
        }
    }
}

void x2_sefPauseControl(int selector) {
    if (selector < 0) {
        x2_sefFlagToggle(1);
        return;
    }
    if (selector > 0) {
        x2_sefFlagSet(1);
        return;
    }
    x2_sefFlagClear(1);
}

/*
 * Returns 1 when a record among the first sefEffectRecordCount has its in_use word set
 * and its owner equal to owner, otherwise 0.
 */
int x2_sefOwnerInUse(int effectKey) {
    int recordIndex;
    SefEffectRecord *records;

    records = x2_sefGetScheduler();
    for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex += 1) {
        if (records[recordIndex].inUse != 0 && records[recordIndex].ownerKey == effectKey) {
            return 1;
        }
    }
    return 0;
}

int x2_sefOwnerPairInUse(void *owner, int ownerKey) {
    SefEffectRecord *records;
    int recordIndex;

    records = x2_sefGetScheduler();
    for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex += 1) {
        if (records[recordIndex].inUse != 0 && records[recordIndex].ownerKey == ownerKey &&
            records[recordIndex].owner == owner) {
            return 1;
        }
    }
    return 0;
}

int x2_sefOwnerGroupInUse(int owner, unsigned short value) {
    SefEffectRecord *cursor;
    int recordIndex;

    cursor = x2_sefGetScheduler();
    for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex += 1) {
        if (cursor->inUse != 0 && cursor->ownerKey == owner && cursor->value == value) {
            return 1;
        }
        cursor += 1;
    }
    return 0;
}

int x2_sefCountOwnerGroupRecords(int effectKey, unsigned short value) {
    SefEffectRecord *cursor;
    int recordIndex;
    int count;

    count = 0;
    cursor = x2_sefGetScheduler();
    for (recordIndex = 0; recordIndex < x2_sefEffectRecordCount; recordIndex += 1) {
        if (cursor->inUse != 0 && cursor->ownerKey == effectKey && cursor->value == value) {
            if ((cursor->flags & SEF_RECORD_EXCLUDE_FLAG) == 0) {
                count += 1;
            }
        }
        cursor += 1;
    }
    return count;
}

void x2_sefClearOwnerGroupFlags(int effectKey, unsigned short value, int mask) {
    SefEffectRecord *cursor;
    int slot;
    int scanLimit;
    int recordCount;
    int flags;
    int keepBit;

    cursor = x2_sefGetScheduler();
    scanLimit = x2_sefEffectRecordCount;
    slot = 0;
    if (scanLimit > 0) {
        keepBit = SEF_RECORD_EXCLUDE_FLAG;
        recordCount = scanLimit;
        do {
            if (cursor->inUse != 0 && cursor->ownerKey == effectKey && cursor->value == value) {
                flags = cursor->flags;
                if ((flags & keepBit) == 0) {
                    cursor->flags = flags & ~mask;
                    scanLimit = recordCount;
                }
            }
            slot += 1;
            cursor += 1;
        } while (slot < scanLimit);
    }
}

int x2_sefIsFinishEffect(int effectKey) {
    SefEffectRecord *table;
    SefEffectRecord *cursor;
    int slot;
    int count;
    int flags;

    table = x2_sefGetScheduler();
    count = 0;
    if (effectKey == 0) {
        return 1;
    }
    if (x2_sefEffectRecordCount > 0) {
        cursor = table;
        for (slot = 0; slot < x2_sefEffectRecordCount; slot += 1) {
            if (cursor->inUse != 0) {
                flags = cursor->flags;
                if ((flags & 0x40) == 0) {
                    if ((flags & 0x02000000) != 0) {
                        if (effectKey == 0 || cursor->ownerKey == effectKey) {
                            count += 1;
                        }
                    }
                }
            }
            cursor += 1;
        }
    }
    return count == 0;
}

int x2_sefIsFinishEffect2(int effectKey) {
    SefEffectRecord *table;
    SefEffectRecord *cursor;
    int canonicalKey;
    int slot;
    int count;

    table = x2_sefGetScheduler();
    count = 0;
    if (effectKey <= 0) {
        return 1;
    }
    canonicalKey = x2_sefCanonicalEffectId(effectKey);
    if (x2_sefEffectRecordCount > 0) {
        cursor = table;
        for (slot = 0; slot < x2_sefEffectRecordCount; slot += 1) {
            if (cursor->inUse != 0 &&
                (cursor->ownerKey == effectKey || x2_sefCanonicalEffectId(cursor->ownerKey) == canonicalKey)) {
                count += 1;
            }
            cursor += 1;
        }
    }
    return count == 0;
}

int x2_sefHasEntryId(int entryId) {
    SefEffectRecord *table;
    int slot;

    table = x2_sefGetScheduler();
    for (slot = 0; slot < x2_sefEffectRecordCount; slot += 1) {
        if (table[slot].inUse != 0 && table[slot].entryId == entryId) {
            return 1;
        }
    }
    return 0;
}

/*
 * Calls sefFreeScheduler with the index of each record whose in_use word is set
 * and whose owner matches owner (every record when owner is negative), clears
 * sefEffectRecordHead when owner is negative, then calls sefReleaseByKey with owner.
 */
void x2_sefKillEffect(int effectKey) {
    int slot;
    SefEffectRecord *table;
    SefEffectRecord *cursor;

    slot = 0;
    table = x2_sefGetScheduler();
    if (effectKey < 0) {
        x2_sefEffectRecordHead = 0;
    }
    if (x2_sefEffectRecordCount > 0) {
        cursor = table;
        do {
            if (cursor->inUse != 0 && (effectKey < 0 || cursor->ownerKey == effectKey)) {
                x2_sefFreeScheduler(slot);
            }
            slot += 1;
            cursor += 1;
        } while (slot < x2_sefEffectRecordCount);
    }
    x2_sefReleaseByKey(effectKey);
}

int x2_sefCountMarkedEntries(SefEffectRecord *record) {
    int count;
    int i;

    count = 0;
    if (record != 0) {
        for (i = 0; i < 32; i += 1) {
            if (record->entries[i].state != 0) {
                if (record->entries[i].flags & 0x8000) {
                    count += 1;
                }
            }
        }
    }
    return count;
}

/* Applies mode to every record in use whose ownerKey is key and whose owner is owner: releases it, sets and clears
 * flag 0x80, sets and clears the gate, or sets flags 0x880. */
void x2_sefApplyRecordMode(void *owner, int ownerKey, int mode) {
    SefEffectRecord *table;
    SefEffectRecord *cursor;
    int slot;
    int count;
    /* Block-scope prototype: the call below is compiled as a call to a not yet defined function. */
    extern void x2_sefFreeScheduler(int index);

    table = x2_sefGetScheduler();
    slot = 0;
    if (x2_sefEffectRecordCount > 0) {
        cursor = table;
        count = x2_sefEffectRecordCount;
        do {
            if (cursor->inUse != 0 && cursor->ownerKey == ownerKey && cursor->owner == owner) {
                if (mode == SEF_RECORD_MODE_RELEASE) {
                    x2_sefFreeScheduler(slot);
                    count = x2_sefEffectRecordCount;
                } else if (mode == SEF_RECORD_MODE_SET_FLAG_80) {
                    cursor->flags |= 0x80;
                    count = x2_sefEffectRecordCount;
                } else if (mode == SEF_RECORD_MODE_CLEAR_FLAG_80) {
                    cursor->flags &= ~0x80;
                    count = x2_sefEffectRecordCount;
                } else if (mode == SEF_RECORD_MODE_GATE_ON) {
                    cursor->gate = 1;
                } else if (mode == SEF_RECORD_MODE_GATE_OFF) {
                    cursor->gate = 0;
                } else if (mode == SEF_RECORD_MODE_FLAGS_880) {
                    cursor->flags |= 0x880;
                    count = x2_sefEffectRecordCount;
                }
            }
            cursor += 1;
            slot += 1;
        } while (slot < count);
    }
}

void x2_sefSetOwnerFlags(int effectKey, int flags) {
    SefEffectRecord *records;
    SefEffectRecord *cursor;
    int count;
    int savedCount;
    int i;

    records = x2_sefGetScheduler();
    count = x2_sefEffectRecordCount;
    i = 0;
    if (count > 0) {
        cursor = records;
        savedCount = count;
        do {
            if (cursor->inUse != 0) {
                if (effectKey < 0 || cursor->ownerKey == effectKey) {
                    cursor->flags |= flags;
                    count = savedCount;
                }
            }
            i++;
            cursor++;
        } while (i < count);
    }
    x2_sefSetSlotFlags(effectKey, flags);
}

/* Clears the mask bits of every in-use record whose owner matches (any record when owner is negative), then calls
 * sefClearSlotFlags with the same owner and mask. */
void x2_sefClearOwnerFlags(int effectKey, int mask) {
    SefEffectRecord *table;
    SefEffectRecord *record;
    int count;
    int i;

    table = x2_sefGetScheduler();
    count = x2_sefEffectRecordCount;
    i = 0;
    if (count > 0) {
        record = table;
        do {
            if (record->inUse != 0 && (effectKey < 0 || record->ownerKey == effectKey)) {
                record->flags &= ~mask;
                count = x2_sefEffectRecordCount;
            }
            i += 1;
            record += 1;
        } while (i < count);
    }
    x2_sefClearSlotFlags(effectKey, mask);
}

/* The light set of a unit actor as sefSetGateBlocks writes it: the first 0x70 bytes (the three directions and what
 * follows them) and the 0x80 bytes from the colours on, copied from the front and the tail of a light set block. */
#define SEF_GATE_FRONT_BYTES offsetof(XenoLight, colors)
#define SEF_GATE_TAIL_BYTES (offsetof(XenoLight, fourthDirection) - offsetof(XenoLight, colors))

/* Bit of XenoActor.drawFlags: set when sefSetGateBlocks gives the actor its free light source (owner zero). */
#define SEF_GATE_BLOCK_CLOSED 0x8

void x2_sefSetGateBlocks(int owner, int reset) {
    const unsigned char *ownedSource;
    const unsigned char *freeSource;
    BattleUnit **table;
    BattleUnit *entry;
    XenoActor *block;
    int count;
    int i;
    int k;

    ownedSource = x2_sefLightSetActiveGet();
    freeSource = x2_sefLightSetDefaultGet();
    count = x2_unitTblGet(UNIT_SIDE_ALL, &table);
    for (i = 0; i < count; i += 1) {
        entry = table[i];
        if (entry != 0) {
            block = entry->unit;
            if (owner != 0) {
                memcpy(&block->light, ownedSource, SEF_GATE_FRONT_BYTES);
                memcpy(block->light.colors, ownedSource + SEF_GATE_FRONT_BYTES, SEF_GATE_TAIL_BYTES);
                block->drawFlags &= ~SEF_GATE_BLOCK_CLOSED;
            } else {
                memcpy(&block->light, freeSource, SEF_GATE_FRONT_BYTES);
                memcpy(block->light.colors, freeSource + SEF_GATE_FRONT_BYTES, SEF_GATE_TAIL_BYTES);
                if (reset != 0) {
                    for (k = 0; k < 3; k += 1) {
                        memset(block->light.directions[k], 0, sizeof(block->light.directions[k]));
                    }
                    for (k = 0; k < 3; k += 1) {
                        memset(block->light.colors[k], 0, sizeof(block->light.colors[k]));
                    }
                }
                block->drawFlags |= SEF_GATE_BLOCK_CLOSED;
            }
        }
    }
}

/* Key group id (ownerKey >> 12) whose records sefUpdateGroupGate gates, and the record flag it toggles. */
#define SEF_GATE_GROUP_ID 350
#define SEF_RECORD_GATE_FLAG 0x400000

void x2_sefUpdateGroupGate(int owner, int enable, int reset) {
    SefEffectRecord *table;
    SefEffectRecord *cursor;
    int slot;
    int scanLimit;
    int recordCount;
    int groupKind;
    int gateOwned;
    int flagSetBit;
    int flagClearMask;

    table = x2_sefGetScheduler();
    if (enable > 0) {
        x2_sefSetGateBlocks(owner, reset);
        if (x2_sefGateOwnerZeroFlag != 0 && reset != 0) {
            x2_sefGateOwnerZeroFlag += 1;
        }
    }
    scanLimit = x2_sefEffectRecordCount;
    slot = 0;
    if (scanLimit > 0) {
        cursor = table;
        groupKind = SEF_GATE_GROUP_ID;
        flagClearMask = ~SEF_RECORD_GATE_FLAG;
        gateOwned = 1;
        flagSetBit = SEF_RECORD_GATE_FLAG;
        recordCount = scanLimit;
        do {
            if (cursor->inUse != 0) {
                if ((cursor->ownerKey >> 12) == groupKind) {
                    if (owner != 0) {
                        scanLimit = recordCount;
                        cursor->gate = gateOwned;
                        cursor->flags &= flagClearMask;
                    } else {
                        scanLimit = recordCount;
                        cursor->gate = 0;
                        cursor->flags |= flagSetBit;
                    }
                }
            }
            cursor += 1;
            slot += 1;
        } while (slot < scanLimit);
    }
}

short x2_sefGateIdList[] = {55, 56, 57, 0};

/*
 * Scans the zero-terminated short table sefGateIdList for id. When id is listed,
 * sefGateOwnerZeroFlag takes whether owner is zero and sefUpdateGroupGate runs for owner.
 */
void x2_sefSetGateForId(int owner, int id) {
    int i;
    int found;

    found = 0;
    if (x2_sefGateIdList[0] != 0) {
        i = 0;
        do {
            if (id == x2_sefGateIdList[i]) {
                found = 1;
            }
            i += 1;
        } while (x2_sefGateIdList[i] != 0);
    }
    if (found != 0) {
        x2_sefGateOwnerZeroFlag = owner == 0;
        x2_sefUpdateGroupGate(owner, id, found);
    }
}

short x2_sefDefaultGateIdList[] = {2, 12, 13, 0};

void x2_sefSetGateDefault(int first, int second) {
    short *cursor;
    short entry;

    x2_sefGateOwnerZeroFlag = first == 0;
    if (x2_sefDefaultGateIdList[0] != 0) {
        cursor = x2_sefDefaultGateIdList;
        do {
            cursor += 1;
            entry = *cursor;
        } while (entry != 0);
    }
    x2_sefUpdateGroupGate(first, second, 1);
}

/* Set by sefSetCurrentOwner after sefKillEffect(-1); this file has no other reader. */
int x2_sefFlagWord = 0;
int x2_sefCurrentOwner = 0;
unsigned int x2_sefRandSeed = 2599403U;
int x2_sefNoiseReady = 0;
/* The built-in table of the 64 effect records (sefStartWithMemory can move the records into a block of the caller). */
static SefEffectRecord _scheduler[64];
SefEffectRecord *x2_sefEffectRecords = _scheduler;
short x2_sefLinkedPartIndex = 0;
const char x2_sefSclLogLabel[8] = "scl";
const char x2_sefSizeLogLabel[8] = "size";

/* Changes the current owner: releases every effect record, then stores owner in sefCurrentOwner. */
void x2_sefSetCurrentOwner(int effectKey) {
    x2_sefKillEffect(-1);
    x2_sefCurrentOwner = effectKey;
}

/* Returns the current owner set by sefSetCurrentOwner. */
int x2_sefGetCurrentOwner(void) {
    return x2_sefCurrentOwner;
}

/* One slot of the SEF_HANDLE_SLOT_COUNT-slot handle table sefHandleSlots: the value (a buffer) a handle was
 * registered with, and the handle (an effect key). This file never reads the last four bytes. */
typedef struct SefHandleSlot {
    void *value;
    int handle;
    u8 unmodeled_08[4];
} SefHandleSlot;

SefHandleSlot x2_sefHandleSlots[48] = {0};

/* Clears the 48-slot handle table, calls srsReleaseOtherOwnerEffectSlots, then refills the
 * slots from the records of srsRecordTable that hold a buffer: the eight wait-slot
 * records first, then the 48 effect slots. Each refilled slot takes the record's key, with value 0. */
void x2_sefResetHandleSlots(void) {
    int count;
    int i;

    memset(x2_sefHandleSlots, 0, SEF_HANDLE_SLOT_COUNT * sizeof(SefHandleSlot));
    count = 0;
    x2_srsReleaseOtherOwnerEffectSlots();
    for (i = 0; i < 8; i++) {
        if (x2_srsRecordTable.waitSlots[i].handle != 0) {
            x2_sefHandleSlots[count].value = 0;
            x2_sefHandleSlots[count].handle = x2_srsRecordTable.waitSlots[i].key;
            count++;
        }
    }
    for (i = 0; i < SEF_HANDLE_SLOT_COUNT; i++) {
        if (x2_srsRecordTable.slots[i].handle != 0) {
            x2_sefHandleSlots[count].value = 0;
            x2_sefHandleSlots[count].handle = x2_srsRecordTable.slots[i].key;
            count++;
        }
    }
}

void x2_sefDummy_00265400(void) {}

/* Registers handle with value in the first free slot, unless the handle is
 * already in the table. */
void x2_sefRegisterHandle(int handle, void *value) {
    int freeSlot;
    int i;

    freeSlot = -1;
    for (i = 0; i < SEF_HANDLE_SLOT_COUNT; i++) {
        if (x2_sefHandleSlots[i].handle == handle) {
            break;
        }
        if (freeSlot < 0 && x2_sefHandleSlots[i].handle == 0) {
            freeSlot = i;
        }
    }
    if (i == SEF_HANDLE_SLOT_COUNT) {
        x2_sefHandleSlots[freeSlot].value = value;
        x2_sefHandleSlots[freeSlot].handle = handle;
    }
}

/* Clears every slot whose handle srsIsEffectImageKey accepts. */
void x2_sefPruneHandleSlots(void) {
    SefHandleSlot *slot;
    int handle;
    int i;

    slot = x2_sefHandleSlots;
    for (i = 0; i < SEF_HANDLE_SLOT_COUNT; i++) {
        handle = slot->handle;
        if (handle != 0 && x2_srsIsEffectImageKey(handle) != 0) {
            slot->value = 0;
            slot->handle = 0;
        }
        slot++;
    }
}

/* Calls sefStartEffectKeyDefault with the value and the handle of every registered slot. */
void x2_sefDispatchHandleSlots(void) {
    SefHandleSlot *slot;
    int handle;
    int i;

    slot = x2_sefHandleSlots;
    for (i = 0; i < SEF_HANDLE_SLOT_COUNT; i++) {
        handle = slot->handle;
        if (handle != 0) {
            x2_sefStartEffectKeyDefault(slot->value, handle);
        }
        slot++;
    }
}

static SefSavedEffect sefEffectRecordList[64];
extern int x2_sefEffectListSavedFlag;

/* Key of the record that sefPushEffect never saves. */
#define SEF_SAVE_EXCLUDED_KEY 0x10000021

/* Number of entries of sefEffectRecordList (the saved effect records). */
#define SEF_EFFECT_LIST_COUNT 64

/* Copies one vector. */
static inline void sefCopyListVector(Vector4 *destination, const void *source) {
    memmove(destination, source, sizeof(Vector4));
}

/* Clears the sefEffectRecordList list, sets sefEffectListSavedFlag to 1 and calls sefResetHandleSlots.
 * Copies the in-use records that pass its flag and key tests into the list
 * (0x50-byte entries), registers their handles through sefRegisterHandle, and
 * passes the list and its count to sefCollectPersistentSlots. */
void x2_sefPushEffect(void) {
    SefEffectRecord *record;
    int count;
    int i;

    count = 0;
    record = x2_sefGetScheduler();
    memset(sefEffectRecordList, 0, SEF_EFFECT_LIST_COUNT * sizeof(SefSavedEffect));
    x2_sefEffectListSavedFlag = 1;
    x2_sefResetHandleSlots();
    for (i = 0; i < x2_sefEffectRecordCount; i++, record++) {
        if (record->inUse != 0 && count < x2_sefEffectRecordCount && record->ownerKey != SEF_SAVE_EXCLUDED_KEY &&
            (record->flags & 0x04000000)) {
            x2_sefRegisterHandle(record->ownerKey, 0);
            sefCopyListVector(&sefEffectRecordList[count].position, &record->position);
            sefCopyListVector(&sefEffectRecordList[count].rotation, &record->rotation);
            sefCopyListVector(&sefEffectRecordList[count].scale, &record->scale);
            sefEffectRecordList[count].flags = record->flags;
            sefEffectRecordList[count].owner = record->owner;
            sefEffectRecordList[count].key = record->ownerKey;
            sefEffectRecordList[count].object = record->object;
            sefEffectRecordList[count].gate = record->gate;
            sefEffectRecordList[count].cellSlot = record->cellSlot;
            sefEffectRecordList[count].slotIndex = i;
            count++;
        }
    }
    x2_sefCollectPersistentSlots(sefEffectRecordList, count);
}

/* Releases every record, dispatches the handle slots, then re-creates each
 * entry of the sefEffectRecordList list through sefCreateEffectCf2 and copies its fields back. */
void x2_sefPopEffect(void) {
    SefEffectRecord *record;
    int i;

    x2_sefKillEffect(-1);
    x2_sefDispatchHandleSlots();
    x2_sefEffectListSavedFlag = 0;
    for (i = 0; i < x2_sefEffectRecordCount; i++) {
        if (sefEffectRecordList[i].key != 0 && &sefEffectRecordList[i].key != 0) {
            record = x2_sefCreateEffectCf2(sefEffectRecordList[i].key, &sefEffectRecordList[i].position,
                                        &sefEffectRecordList[i].rotation, &sefEffectRecordList[i].scale,
                                        sefEffectRecordList[i].slotIndex);
            if (record == 0) {
                continue;
            }
            record->owner = sefEffectRecordList[i].owner;
            record->flags = sefEffectRecordList[i].flags;
            record->object = sefEffectRecordList[i].object;
            record->gate = sefEffectRecordList[i].gate;
        }
    }
}

/* Calls sefGetScheduler and returns its table, then spins for a count that follows sefEffectRecordCount. */
void *x2_sefGetEffectRecordsAfterScan(void) {
    void *records;
    int i;

    records = x2_sefGetScheduler();
    i = x2_sefEffectRecordCount;
    if (i > 0) {
        for (i = i - 1; i != 0; i--) {
        }
    }
    return records;
}

/* The counts of the 57 effect entries and their sum (entry 57). */
SefEntryCounts sefEntryCounts[SEF_ENTRY_COUNTS_COUNT];

SefCameraState x2_sefCameraState = {0};
