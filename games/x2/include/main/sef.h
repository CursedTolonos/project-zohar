#ifndef INCLUDE_MAIN_SEF_H
#define INCLUDE_MAIN_SEF_H

#include <stdint.h>
#include "shared.h"
#include "main/sdv.h"

/* Functions of src/main/sef.c that other files call. */

#define SEF_TABLE_RECORD_SIZE 0xA70

/* A track key whose time is 0x400 ends the track: no key follows it. */
#define SEF_TRACK_END_KEY 0x400
#define SEF_LIST_END 1024
/* Effect record flags (record +0x44): running is set while the record runs its script; slots loaded is cleared when
 * sefInitEffectTbl fails; pending is cleared by the frame-3 update; the skip bits exclude a record from registering and
 * from stepping. */
#define SEF_RECORD_RUNNING 0x2
#define SEF_RECORD_SKIP_REGISTER 0x400
#define SEF_RECORD_SKIP_STEP 0x400000
#define SEF_RECORD_SLOTS_LOADED 0x2000000
#define SEF_RECORD_PENDING 0x10000000
/* Record flag that sefCountOwnerGroupRecords does not count and sefClearOwnerGroupFlags keeps. */
#define SEF_RECORD_EXCLUDE_FLAG 0x8000000
/* Pending bit of gameWork.control that holds the effect draw passes back (the X1 SEF_DRAW_FLAG_PENDING value). */
#define SEF_DRAW_FLAG_PENDING 0x04000000
/* Canonical spawn id of the first id range (see sefCanonicalEffectId). */
#define SEF_SPAWN_ID_BASE 0x100C8384

/* Modes of scKeyRecordMode read by sefStartEffect and sefCreateEffect2: 0x3E takes the group path, 0x3D sets record
 * flag 0x800000. */
#define SEF_START_MODE_FLAG 0x3D
#define SEF_START_MODE_GROUP 0x3E

/* Scale volume (cells of the scale box) from which a spawn is large: smaller ones get a count of their own. */
#define SEF_SPAWN_LARGE_VOLUME 9
/* Effect slot table: SEF_SPAWN_SLOT_COUNT slots of SEF_SPAWN_SLOT_SIZE bytes each. */
#define SEF_SPAWN_SLOT_COUNT 32
#define SEF_SPAWN_SLOT_SIZE 0x40
/* Spawn ids: the canonical base, and the special id that spawns through the record path (scGetKeyRecordFirst lookup).
 */
#define SEF_SPAWN_SPECIAL_ID 0x10000035
/* Entries of the handle table sefHandleSlots. */
#define SEF_HANDLE_SLOT_COUNT 48

/* Shape kinds of sefGetOfsRange (the emission shape of a particle). */
enum SefShapeKind {
    SEF_SHAPE_SPHERE_RANDOM = 0,
    SEF_SHAPE_SPHERE = 1,
    SEF_SHAPE_CUBE_CENTER = 2,
    SEF_SHAPE_CUBE_TOP = 3,
    SEF_SHAPE_CUBE_BOTTOM = 4,
    SEF_SHAPE_CIRCLE_TURNED = 5,
    SEF_SHAPE_CIRCLE_RANDOM = 6
};

/* Modes of sefApplyRecordMode. */
enum SefRecordMode {
    SEF_RECORD_MODE_RELEASE = 1,
    SEF_RECORD_MODE_SET_FLAG_80,
    SEF_RECORD_MODE_CLEAR_FLAG_80,
    SEF_RECORD_MODE_GATE_ON,
    SEF_RECORD_MODE_GATE_OFF,
    SEF_RECORD_MODE_FLAGS_880
};

typedef struct SefEffectEntry {
    signed char lineIndex[32]; /* +0x00: 32 line indices, negative means none (sv_get_image_item.c's view) */
    signed char sortKey[32];   /* +0x20: the second byte of each line */
    intptr_t state; /* +0x40: 0 while free; 1 or 2 for an entry without a line script (no lines start), else the
                       address of its line script table */
    int flags;
    short key;
    unsigned char lineCount;  /* +0x4a: lines started so far */
    signed char speedPercent; /* the speed percentage of the entry */
} SefEffectEntry;

struct SefEffectLoadEntry;

typedef struct SefEffectRecord {
    Vector4 position;    /* +0x00: the point sefTransformClipPoint takes */
    Vector4 rotation;    /* +0x10: copied from sefCreateEffectCf2's rotation block, cleared by sefCreateScheduler2 */
    Vector4 scale;       /* +0x20: copied from sefCreateEffectCf2's scale block, (1, 1, 1) at creation */
    Vector4 vertexScale; /* +0x30: copied by sefSetRecordBlock, (1, 1, 1) at creation */
    int cellSlot;        /* +0x40 */
    int flags;           /* +0x44: sefSetRecordOwnerMarked sets 0x400 */
    struct SefEffectLoadEntry *inUse; /* +0x48: the load table of the effect slots, 0 while the record is free */
    void *loadTag; /* +0x4c: the script record the offsets of the record's tables start from; copied to sefCurrentLoadTag */
    void *owner;   /* +0x50: the actor (or the map record) the effect belongs to: request word p0 */
    void *ownerHigh;     /* +0x54: the high word of the owner pair, registered with sefRegisterEntry */
    void *object;                  /* +0x58: the object (an actor) the record belongs to: request word p2 */
    void *values[3];               /* +0x5c: set by sefSetRecordValues (actors): request words p3..p5 */
    void *requestTail;             /* +0x68: request word p6, copied to the request by sefSpawnRecordChildren */
    short entryId;                 /* +0x6c: the key-table entry index + 9 of the record */
    short gate;                    /* +0x6e */
    float coord_a;                 /* +0x70 */
    int ownerKey;                  /* +0x74 */
    float coord_b;                 /* +0x78 */
    unsigned char spawnEnabled;    /* +0x7c: sefSpawnRecordChildren spawns nothing when it is zero */
    unsigned char unmodeled_07d;
    unsigned short spawnBits; /* +0x7e: bits 0..7 pick kinds 0x136008..0x136001, bits 12..15 pick kind 0x136009 + n */
    unsigned char unmodeled_080[0x82 - 0x80];
    unsigned short loadFlags;   /* +0x82: the third argument of sefInitEffectTbl */
    SefEffectEntry entries[32]; /* +0x84 */
    SdvSequence effectSeq;      /* +0xa04: the effect sequence that sdvExecEffectSeq steps */
    SdvSequence shadowSeq;      /* +0xa0c: the shadow sequence that sdvExecShadowSeq steps */
    SdvSequence alter;          /* +0xa14 */
    SdvCameraSchedule camera;   /* +0xa1c: the camera block (0x28 bytes) that sdvSelectCamera fills */
    SdvSpecial special;         /* +0xa44 */
    SdvSequence wind;           /* +0xa54 */
    float fieldA5C;             /* +0xa5c: zeroed by sefCreateScheduler2, copied to the request +0x314 */
    float cullRadius;           /* +0xa60: set to 8.0 by sefCreateScheduler2 */
    unsigned short value;       /* +0xa64 */
    short remaining;            /* +0xa66 */
    short slotIndex;            /* +0xa68: the second argument of sefInitEffectTbl; negative skips the load */
    signed char linkValue;      /* +0xa6a: the link byte of the entry sefInitEffectTbl linked to (-1 when none) */
    unsigned char effectType;   /* +0xa6b: the effect type srsAnalyzeEftNo returns for the record's effect number */
    unsigned char requestMode;  /* +0xa6c: copied from the request's mode byte (read as a signed char) */
    unsigned char unmodeled_a6d[SEF_TABLE_RECORD_SIZE - 0xa6d];
} SefEffectRecord;

SefEffectRecord *x2_sefCreateEffectCf(int effectId, const Vector4 *position, Vector4 *rotation);
SefEffectRecord *x2_sefSpawnEffectRecordByCode(signed char *text, const Vector4 *position, Vector4 *rotation,
                                            Vector4 *scale);
void x2_sefSetSlotDirectionDefault(Matrix4 *destination, const Vector4 *direction);
void x2_sefSetSlotDirectionBetweenDefault(void *state, Vector4 *minuend, Vector4 *subtrahend);
void x2_sefGetCubePosBtm(Vector4 *pos, const Vector4 *extent);
void x2_sefGetCubePosTop(Vector4 *pos, const Vector4 *extent);

SefEffectRecord *x2_sefGetScheduler(void);
void x2_sefFreeScheduler(int index);

void x2_sefClearLineDataRecords(void);
void x2_sefClearHandleTable(void);
float x2_srsAtan2(float x, float y);

void x2_sefInitEffectBattle(void);
void x2_sefProgressEffect(SefEffectRecord *record, float frames);
void x2_sefExecEffectSteps(SefEffectRecord *record, float frames, float step);

void x2_sefCreateEffect(void *object);
void x2_sefStartEffectAtPosition(void *object, const Vector4 *position);

int x2_sefStartEffectKeyDefault(void *buffer, int effectKey);
void x2_sefLoadEffectCfName(void *buffer, signed char *text);

/* Spawns the effect record for an effect id. Inside an entry (scKeyRecordEntry set) it hands the remapped key to
 * sefCreateKindResourceSlot; otherwise it creates a record, copies the two optional quadword blocks into it and marks
 * it. */
SefEffectRecord *x2_sefCreateEffectCf2(int effectId, const Vector4 *position, Vector4 *rotation, Vector4 *scale,
                                    int slotIndex);

int x2_sefCanonicalEffectId(int effectId);

/*
 * The request of an effect record (0x38 bytes in the original; offsets in the comments are the original's): the seven
 * request words p0..p6 (the actors and objects the effect refers to), the effect key and its time scale, the spawn
 * block and the mode. sefSpawnRecordChildren builds one from a record; sefStartEffect and sefCreateEffect2 copy one
 * into the request buffer.
 */
typedef struct SefRecordRequest {
    void *owner;     /* +0x00: p0, the record owner */
    void *ownerHigh; /* +0x04: p1 */
    void *object;    /* +0x08: p2, the record object, or the owner when that is null */
    void *values[3]; /* +0x0c: p3..p5, the record values */
    void *tail;      /* +0x18: p6, the record requestTail */
    int kind;        /* +0x1c: the effect key */
    float scale;     /* +0x20: the time scale */
    unsigned char spawnEnabled; /* +0x24 */
    unsigned char unmodeled_25;
    unsigned short spawnBits; /* +0x26 */
    unsigned char unmodeled_28[2];
    unsigned short loadFlags; /* +0x2a */
    unsigned char mode;       /* +0x2c: read as a signed char */
    unsigned char unmodeled_2d[0x38 - 0x2d];
} SefRecordRequest;

/*
 * The request buffer (sefRequestBuffer; 0x340 bytes in the original, offsets in the comments are the original's):
 * the request of the running record, the matrices of its actors, the line the request follows and the effect entries
 * of the request words. The sdv sequences read the actors (source, target, links), the kind functions the keys and the
 * kind tables.
 */
typedef struct SefRequestBuffer {
    union {
        void *argument[7]; /* +0x00: the request words p0..p6 */
        struct {
            union {
                struct XenoActor *source; /* +0x00: p0 */
                void *kind1Key;
            };
            void *kind5Key; /* +0x04: p1 */
            union {
                struct XenoActor *target; /* +0x08: p2 */
                void *kind0Key;
            };
            union {
                struct XenoActor *links[3]; /* +0x0c: p3..p5, the actors SDV_KEY_LINK_1..3 select */
                struct {
                    void *kind2Key;
                    void *kind3Key;
                    void *kind4Key;
                };
            };
            void *kind6Key; /* +0x18: p6 */
        };
    };
    int kind;    /* +0x1c: the request's effect key */
    float scale; /* +0x20 */
    union {
        unsigned char waitHit; /* +0x24: nonzero: hit-wait rows report their row; also keeps a slot alive */
        unsigned char spawnEnabled;
    };
    unsigned char unmodeled_025;
    unsigned short spawnBits; /* +0x26 */
    unsigned char unmodeled_028[2];
    unsigned short loadFlags; /* +0x2a */
    short mode;               /* +0x2c: the request's mode */
    unsigned char unmodeled_02e[0x80 - 0x2e];
    union {
        Matrix4 matrix[8]; /* +0x080 */
        struct {
            Matrix4 kind64Matrix;     /* +0x080, copied for kind 64 */
            Matrix4 kind256Matrix;    /* +0x0C0, copied for kind 256 */
            Matrix4 kind128Matrix;    /* +0x100, copied for kinds 128 and 162 */
            Matrix4 kind1024Matrix;   /* +0x140, sefApplyPartTransform for bit 0x400 */
            Matrix4 kind2048Matrix;   /* +0x180, sefApplyPartTransform for bit 0x800 */
            Matrix4 kind4096Matrix;   /* +0x1C0, sefApplyPartTransform for bit 0x1000 */
            Matrix4 kind512Matrix;    /* +0x200, sefApplyPartTransform for bit 0x200 */
            Matrix4 kind128AltMatrix; /* +0x240, bit 0x80 when sefUseAltMatrix is set */
        };
    };
    unsigned char unmodeled_280[0x300 - 0x280];
    struct SefLocalData *parentLine; /* +0x300: the line the request follows (its matrix is the parent matrix), or 0 */
    int flags;                       /* +0x308: the running record's flags */
    int flagWord;                    /* +0x30C */
    unsigned char unmodeled_310[0x314 - 0x310];
    union {
        float kind1VectorY; /* +0x314: overrides y of the kind-1 slot vector when nonzero */
        float fieldA5C;     /* +0x314: the record's fieldA5C, copied by sefExecScheduler */
    };
    union {
        struct SefEntry *found[7]; /* +0x318: the effect entries of p0 (zero when p7 is set) and p1..p6 */
        struct {
            struct SefEntry *kind1Table;
            struct SefEntry *kind5Table;
            struct SefEntry *kind0Table;
            struct SefEntry *kind2Table;
            struct SefEntry *kind3Table;
            struct SefEntry *kind4Table;
            struct SefEntry *kind6Table;
        };
    };
} SefRequestBuffer;

/* The names the other files use for the request buffer. */
typedef SefRequestBuffer SefLinkedContext;
typedef SefRequestBuffer SefRequest;

SefLinkedContext *x2_sefGetBattleData(void);


void x2_sefMemClear(void *dest, unsigned int size);
void x2_sefMemZero(void *dest, int size);
void x2_sefMemFillWords(void *dest, int value, int size);

void x2_sefNoiseInit(void);

void x2_sefResetEffectSlots(void);

/* sefSlotTable: the effect number of each of the eight wait slots and the flag that asks
 * srsLoadPendingEffects (srs.c) to load its package. */
typedef struct SefSlotTable {
    short effectNo[8]; /* +0x00 */
    unsigned char unmodeled_10[0x20 - 0x10];
    short loadPending[8]; /* +0x20 */
} SefSlotTable;

int x2_sefCheckLoad(void);
void x2_sefReleaseID(int key);
void x2_sefSetGateForId(int owner, int id);
void x2_sefSetGateDefault(int owner, int id);
void x2_xglCdWaitUntilIdle(void);

int x2_sefFlagTest(int mask);

/* Counts the entries of record that are active and have flag 0x8000. */
int x2_sefCountMarkedEntries(SefEffectRecord *record);

int x2_sefCountOwnerGroupRecords(int owner, unsigned short value);
void x2_sefClearOwnerGroupFlags(int owner, unsigned short value, int mask);
void x2_sefKillEffect(int owner);
int x2_sefOwnerPairInUse(void *owner, int ownerKey);
int x2_sefGetEntryFlags(struct XenoActor *actor);
int x2_sefIsHitActor(struct XenoActor *actor);
int x2_sefEntryHasFlag2(struct XenoActor *actor);
void x2_sefPruneHandleSlots(void);
void x2_sefRegisterHandle(int handle, void *value);

/* Five words per effect entry, 0x14 bytes each (sefEntryCounts, cleared by the sef init chain). */
typedef struct SefEntryCounts {
    int worldSprites;  /* +0x00: packet space of the world sprites */
    int screenSprites; /* +0x04: packet space of the screen sprites */
    int modelPoints;   /* +0x08: point count of the models */
    int total;         /* +0x0c: the sum of the three counts (sefSumEntryCounts) */
    int unmodeled_10;
} SefEntryCounts;

extern SefEntryCounts sefEntryCounts[];
/* Address of the counter entry entry_index (sef_entry_counts.c). */
void *x2_sefEntryCountsEntryGet(int entry_index);
void x2_sefExecEffect(void);

struct XenoActor;
struct SefLocalData;
struct SefGroupObject;

/* Effect start, load and teardown. */
void x2_sefInitEffect(void);
void x2_sefInitEffectCf(void);
void x2_sefDestroyEffect(void);
void x2_sefDestroyEffectCf(void);
void x2_sefPushEffect(void);
void x2_sefPopEffect(void);
void x2_sefSetRenderHooks(void);
void x2_sefDrawEffect(void);
void x2_sefLoadEffect(int key, int group);
void x2_sefSetupPlayer(int key);
void x2_sefSetupEnemy(int key);
void x2_sefSetLoadQue(int id, int slot);
void x2_sefResetHandleSlots(void);
void x2_sefReleaseImageRecords(void);
int x2_sefExecScheduler(SefEffectRecord *only);

/* Effect records. */
void x2_sefDeleteEffectCf(SefEffectRecord *record);
void x2_sefSetRecordOwner(SefEffectRecord *record, void *owner);
void x2_sefSetRecordOwnerMarked(SefEffectRecord *record, void *owner);
void x2_sefSetRecordValues(SefEffectRecord *record, struct XenoActor *first, struct XenoActor *second,
                        struct XenoActor *third);
void x2_sefDestroyRecordEffectsClearFlag(SefEffectRecord *record);
void x2_sefApplyRecordMode(void *owner, int ownerKey, int mode);
void x2_sefReleaseUnitRecords(void *owner, int releaseAll);
void x2_sefSpawnEffectById(int effectId, Vector4 *position, Vector4 *outVector, Vector4 *scale, float radius, int count);
void x2_uwamonoReleaseOwnedRecords(SefEffectRecord *owner);

/* Owner keys. */
void x2_sefSetCurrentOwner(int owner);
int x2_sefGetCurrentOwner(void);
void x2_sefSetOwnerFlags(int owner, int flags);
void x2_sefClearOwnerFlags(int owner, int mask);
int x2_sefIsFinishEffect(int owner);
int x2_sefIsFinishEffect2(int owner);
int x2_sefHasEntryId(int entryId);
int x2_sefSearchMapperIndex(int key);

/* Geometry helpers of the effect scripts. */
void x2_sefApplyPartTransform(Vector4 *destination, Vector4 *source, int partKind);
void x2_sefGetCirclePos(Vector4 *pos, float radius);
int x2_sefGetKindVector(Vector4 *out, const void *unused, int index, int kind);
void x2_sefGetPosition(Vector4 *dest, const Vector4 *source, int kind);
Matrix4 *x2_sefGetPoint(Vector4 *dest, const Vector4 *source, int kind);
void x2_sefMergeMatrixPos(Matrix4 *dest, Matrix4 *matrix, const Vector4 *position);
void x2_sefCalcInvView(Matrix4 *dest);
/* The camera transform that the effects' draw passes made last (x2_sefCalcInvView). */
extern Matrix4 x2_sefCameraMatrix[1];
int x2_sefCalcRotTransSMatrix(const Vector4 *rotation, const Vector4 *translation, const Vector4 *scale, Matrix4 *out);
void x2_sefLoadRequestBuffer(void *p0, void *p1, void *p2, void *p3, void *p4, void *p5, void *p6, int p7);
float x2_sefNoiseNext(void);
float x2_sefRandf(void);
float x2_sefRandAngle(void);
void x2_sefNoiseNextVector(Vector4 *pos);
float x2_sefGetEntryScale(const void *id);
/* The fog override block sefSetFogOverride fills (the statics sefOverrideFlag and the two override vectors of sef.c,
 * one object in the original): the enabled word, four fog distances at +0x10 and the fog colour at +0x20. */
typedef struct SefFogOverride {
    int enabled;
    unsigned char unmodeled_04[0x10 - 0x04];
    float dist[4];
    Vector4 fogColor;
} SefFogOverride;

SefFogOverride *x2_sefGetFogOverrideBlock(void);
void x2_sefSetFogOverride(Vector4 *vectorA, Vector4 *vectorB);
struct SefLocalData *x2_sefGetLineAdr(int entryIndex);
unsigned char *x2_sevGetPtAllocator2(int slotIndex);
int x2_sefGetLinkedFlag(int linkIndex);

/* Actor access: the local matrix and the point of an actor's joint. */
int x2_sefActorMulLocalMatrix(struct XenoActor *actor, int input, void *output, int apply);
int x2_sefActorMulLocalVector(struct XenoActor *actor, int input, void *output, int apply);

/*
 * PORT: values of the effects that a picture between two logic frames shows on their way (sef.c). A record keeps,
 * once per logic frame, the values as the logic frame left them, and the values of the logic frame before as its
 * start when it kept them then too. A picture at the part r below 1 puts in the value at r of the way from the
 * start to the logic frame's value and gives the logic frame's value back after its draw.
 */
#define SEF_SHOW_VALUES_MAX 12
#define SEF_SHOW_NONE (~0ull)
typedef struct SefShowKept {
    unsigned long long logic; /* the logic frame whose values end holds, SEF_SHOW_NONE for none */
    unsigned char paired;     /* start holds the values of the logic frame before */
    unsigned short put;       /* one bit per value that holds the picture's value now */
    float start[SEF_SHOW_VALUES_MAX];
    float end[SEF_SHOW_VALUES_MAX];
    float shown[SEF_SHOW_VALUES_MAX];
} SefShowKept;
/* Keeps the values as logic frame logic left them. */
void x2_sefShowKeep(SefShowKept *kept, float *const *values, int count, unsigned long long logic);
/* Puts in the values at r of their way; a value that something wrote after the keep is left as it is. */
void x2_sefShowPut(SefShowKept *kept, float *const *values, int count, float r);
/* Gives back the logic frame's values that the put changed and nothing wrote since. */
void x2_sefShowTake(SefShowKept *kept, float *const *values, int count);
/* A record that is taken anew: it has no values of the logic frame before. */
void x2_sefShowForget(SefShowKept *kept);
/* 1 when the values shown at r are not the logic frame's own; place is how far apart the places (values 0 to 2)
 * are. For the pose check. */
int x2_sefShowDiffers(const SefShowKept *kept, int count, float r, float *place);
/* The pose check of the effects (X2_STEP_POSE): at the start of logic frame logic, the values shown at the part
 * reached of the logic frame before must be that logic frame's. */
void x2_sefStepAudit(unsigned long long logic, float reached);
/* The parts of sdv.c: the particles and the slots of the resource slots and the trails. */
void x2_sdvShowKeep(unsigned long long logic);
void x2_sdvShowPut(float r);
void x2_sdvShowTake(void);
void x2_sdvShowAudit(unsigned long long logic, float reached);

#endif /* INCLUDE_MAIN_SEF_H */
