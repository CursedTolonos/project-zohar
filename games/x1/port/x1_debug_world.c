/* The game's layers of the debug drawing in the world (zohar/zdbg_world.h): the field's walk
 * mesh with its floor attributes, the camera zones, the event trigger areas, the entrances and
 * exits, the actors, the grounds of other characters and of enemies, the footstep materials,
 * the floor lights, the placement points, the lights, the skeletons, the script threads that
 * drive characters, and in a battle its units, positions and camera target.
 *
 * Everything drawn here is read from the game's own records while the game's threads are
 * parked: the map's collision and layout file (.id) through Undulate.c, the actor array, the
 * field loop's state and the studio cameras. The destinations of exits come from the scene's
 * script, read from the pack (the volume named by the scene text), never from the running
 * script machine. Nothing here writes to the game.
 *
 * What the data holds, as the game reads it:
 * - The walk floors are the meshes of the direct list (0x000). The player walks on the one of
 *   its data_header, header 0 when it has none. A move stops at an open edge and at an edge
 *   whose neighbour has a wall attribute (bits 0 to 2).
 * - The camera zones are the triangles of record 2 (list 0x302), first header only, which
 *   GameCamera probes under the player: an attribute with bits 27 to 29 equal to 4 selects the
 *   camera definition (bits 20 to 26) + 1, and any other value keeps the camera in use.
 * - Event triggers are of two kinds. Locator pairs of group 7 (Check_Locater): the first
 *   locator's w selects the shape (a line, a circle, a square), and the pair number is the
 *   event id given to the script's KickEvent. Floor scripts: walk floor triangles whose
 *   attribute has a number n in bits 8 to 12 and no kind in bits 13 to 15 run the script's
 *   entered(n - 1) while the player stands on them (checkAttr in game.c).
 * - Entrances are the locators of group 1 (MapChangeResource puts the player on locator n for
 *   entrance n). Exits are the triggers whose script handler calls Runtime.jumpCF or
 *   jumpEvent. */
#include "x1_debug_content.h"
#include "x1_debug_actions.h"
#include "x1_files.h"
#include "x1_frame.h"
#include "x1_freecam.h"
#include "x1_overlay.h"
#include "x1_script_debug.h"

#include "main/Undulate.h"
#include "main/act_1.h"
#include "main/game.h"
#include "main/game_camera.h"
#include "main/game_loop_state.h"
#include "main/jnt.h"
#include "main/nml_model_set.h"
#include "main/xgl_light.h"
#include "main/xgl_studio.h"
#include "ov01/battle_init.h"
#include "ov01/actor.h"
#include "ov01/calc.h"
#include "ov01/m_cam.h"
#include "ov01/unit_cmd.h"

#include "zohar/zbc.h"
#include "zohar/zdbg.h"
#include "zohar/zdbg_content.h"
#include "zohar/zdbg_world.h"
#include "zohar/zfs.h"
#include "zohar/zlog.h"
#include "zohar/zr.h"
#include "zohar/zstr.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef printf

#define OVERLAY_FIELD 1

extern Actor x1_actor[ACTOR_COUNT];
extern signed char x1_collflg;
extern signed char x1_dispflg;
extern signed char x1_lineflg;
char x1_Get_LocaterType_Angle(float angle);
/* main/xgl_studio.c, main/game_bg_draw_type.c, ov01/data_unit_org_get.c */
StudioLight *x1_xglStudioGetLight2(void);
extern StudioLight x1_GameIdLight[16];
void *x1_dataPosTblGet(int id);
short x1_dataPosLineGet(int id);

/* UnduDataGetHeader lists (Undulate.c). */
#define LIST_WALK 0x000
#define LIST_ENTRANCES 0x201
#define LIST_EVENTS 0x207
#define LIST_CAMERA_ZONES 0x302

/* Check_Locater reads pairs below this identifier. */
#define EVENT_LOCATOR_LIMIT 100
#define EVENT_PAIRS (EVENT_LOCATOR_LIMIT / 2)
/* Floor script numbers: bits 8 to 12. */
#define FLOOR_SCRIPTS 32

/* The camera zone test of GameCamera (game_camera.c). */
#define CAMERA_ZONE_MASK 0x38000000u
#define CAMERA_ZONE_SELECT 0x20000000u
#define CAMERA_ZONE_SHIFT 20
#define CAMERA_ZONE_INDEX_MASK 0x7f
#define CAMERA_ZONES 128
/* A zone that keeps the camera in use, for the arrays below. */
#define CAMERA_ZONE_KEEP CAMERA_ZONES

/* The class of the actor id word, as GameDispTag colours its tags. */
#define ID_CLASS_MASK 0xf000

/* Up in the game's world: the floors' normals point to +y. */
#define UP 1.0f

#define RGBA(r, g, b, a) ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16 | (uint32_t)(a) << 24)

static const char *text(const char *key) {
    return zstr_get(key);
}

/* ---- When there is a world to draw ---- */

static int in_field(void) {
    return x1_overlay_current() == OVERLAY_FIELD && x1_GameLoopState.kind != GAME_MODE_BATTLE &&
           x1_UnduDataGetHeader(LIST_WALK, UNDU_HEADER_DIRECT) != 0;
}

static const char *need_field(void *user) {
    (void)user;
    return in_field() ? 0 : "x1.world.need_field";
}

/* A battle shows its stage: the battle overlay (the field's) with the battle's mode. */
static int in_battle(void) {
    return x1_overlay_current() == OVERLAY_FIELD && x1_GameLoopState.kind == GAME_MODE_BATTLE;
}

static const char *need_battle(void *user) {
    (void)user;
    return in_battle() ? 0 : "x1.world.need_battle";
}

static const char *need_world(void *user) {
    (void)user;
    return in_field() || in_battle() ? 0 : "x1.world.need_world";
}

/* ---- Labels near the player ----
 *
 * Labels farther than sLabelRange from the player (in a battle from the battle camera's target)
 * are left out, so that a crowded map stays readable. 0 shows every label. */

static int sLabelRange = 30;

static int reference_point(float out[3]) {
    if (in_battle()) {
        Vector4 target;
        if (!x1_MCamIsActive())
            return 0;
        x1_MCamGetCurrentCoord(&target, 1);
        out[0] = target.x;
        out[1] = target.y;
        out[2] = target.z;
        return 1;
    }
    if (x1_GameLoopState.controlled_actor == 0)
        return 0;
    out[0] = x1_GameLoopState.controlled_actor->position.x;
    out[1] = x1_GameLoopState.controlled_actor->position.y;
    out[2] = x1_GameLoopState.controlled_actor->position.z;
    return 1;
}

int x1_debug_world_reference_point(float out[3]) {
    return reference_point(out);
}

static int label_near(const float at[3]) {
    float c[3], dx, dy, dz;
    if (sLabelRange <= 0 || !reference_point(c))
        return 1;
    dx = at[0] - c[0];
    dy = at[1] - c[1];
    dz = at[2] - c[2];
    return dx * dx + dy * dy + dz * dz <= (float)sLabelRange * (float)sLabelRange;
}

#define world_label(at, ...)                                                                                           \
    do {                                                                                                               \
        if (label_near(at))                                                                                            \
            zdbg_world_text(at, __VA_ARGS__);                                                                          \
    } while (0)

/* The camera of the picture: the first active studio camera, the one GameDispTag projects its
 * tags with (the battle's camera writes the same studio camera). Its view matrix takes the world
 * to clip space, and its screen scale and offset take the result to the drawing area of 4096
 * units with the picture centred on 2048. */
static bool view_source(void *user, ZdbgWorldView *out) {
    const StudioCamera *camera = 0;
    int id;

    (void)user;
    if (!in_field() && !in_battle())
        return false;
    /* While the free camera is on, the picture is drawn with its copy (x1_freecam.h). */
    camera = x1_freecam_view_camera();
    for (id = 0; camera == 0 && id < STUDIO_CAMERA_COUNT; id++) {
        const StudioCamera *candidate = x1_xglStudioGetCamera2(id);
        if (candidate != 0 && candidate->active == 1) {
            camera = candidate;
            break;
        }
    }
    if (camera == 0)
        return false;
    {
        const int picture_width = x1_frame_picture_width();

        memcpy(out->m, &camera->viewMatrix[0][0], sizeof(out->m));
        out->scale[0] = camera->screenScale.x;
        out->scale[1] = camera->screenScale.y;
        out->offset[0] = camera->screenOffset.x - (2048.0f - (float)(picture_width / 2));
        out->offset[1] = camera->screenOffset.y - (2048.0f - ZR_GAME_HEIGHT / 2);
        out->width = (float)picture_width;
        out->height = ZR_GAME_HEIGHT;
    }
    return true;
}

/* The walk floor of the player. */
static const LayoutHeader *player_floor(void) {
    const Actor *player = x1_GameLoopState.controlled_actor;
    if (player != 0 && player->data_header != 0)
        return player->data_header;
    return x1_UnduDataGetHeader(LIST_WALK, UNDU_HEADER_DIRECT);
}

static void set3(float *out, float x, float y, float z) {
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

static void centre_of(const UnduDebugTriangle *t, float out[3]) {
    int i;
    for (i = 0; i < 3; i++)
        out[i] = (t->corner[0][i] + t->corner[1][i] + t->corner[2][i]) / 3.0f;
}

static int floor_script_of(unsigned long long attribute) {
    if ((attribute & 0xe000) != 0)
        return 0;
    return (int)((attribute & 0x1f00) >> 8);
}

/* ---- Exit destinations, from the scene's script ----
 *
 * The scene script's Stage class handles the floor scripts in entered(I)V, by its argument, and
 * the event locators in KickEvent(II)V, by its second argument. A handler picks the case with a
 * tableswitch, a lookupswitch or compares of the argument with constants, and a case that leaves
 * the place calls Runtime.jumpCF(scene, entrance) or Runtime.jumpEvent(event) with constants.
 * The code of a case is taken from its first instruction to the next case's first instruction,
 * and calls of the class's own methods in it are followed one level deep. Where a jump depends
 * on story flags, every destination found is listed. */

typedef struct Destination {
    unsigned char event; /* jumpEvent */
    int scene;
    int entrance;
} Destination;

#define DESTINATIONS 4

typedef struct CaseExits {
    int count;
    Destination to[DESTINATIONS];
} CaseExits;

typedef struct SceneExits {
    int scene;   /* current_event_id the table was read for, -1 for none */
    int found;   /* the script was read */
    char script[24];
    CaseExits entered[FLOOR_SCRIPTS];
    CaseExits kick[EVENT_PAIRS];
} SceneExits;

static SceneExits sExits = {.scene = -1};

enum {
    TAG_UTF8 = 1,
    TAG_INTEGER = 3,
    TAG_FLOAT = 4,
    TAG_LONG = 5,
    TAG_DOUBLE = 6,
    TAG_CLASS = 7,
    TAG_STRING = 8,
    TAG_FIELD = 9,
    TAG_METHOD = 10,
    TAG_INTERFACE_METHOD = 11,
    TAG_NAME_AND_TYPE = 12
};

enum {
    OP_ICONST_M1 = 0x02,
    OP_ICONST_5 = 0x08,
    OP_BIPUSH = 0x10,
    OP_SIPUSH = 0x11,
    OP_LDC = 0x12,
    OP_LDC_W = 0x13,
    OP_ILOAD = 0x15,
    OP_ILOAD_0 = 0x1A,
    OP_ILOAD_3 = 0x1D,
    OP_IFEQ = 0x99,
    OP_IFNE = 0x9A,
    OP_IF_ICMPEQ = 0x9F,
    OP_IF_ICMPNE = 0xA0,
    OP_TABLESWITCH = 0xAA,
    OP_LOOKUPSWITCH = 0xAB,
    OP_INVOKEVIRTUAL = 0xB6,
    OP_INVOKESPECIAL = 0xB7,
    OP_INVOKESTATIC = 0xB8
};

typedef struct Constant {
    unsigned char tag;
    unsigned int a, b;
    const unsigned char *text;
    unsigned int length;
} Constant;

typedef struct Method {
    unsigned int name, descriptor;
    const unsigned char *code;
    unsigned int length;
} Method;

#define METHODS 128

typedef struct ClassFile {
    Constant *constants;
    unsigned int constant_count;
    unsigned int this_class, super_class;
    Method methods[METHODS];
    int method_count;
} ClassFile;

static unsigned int be16(const unsigned char *p) {
    return (unsigned int)(p[0] << 8 | p[1]);
}

static unsigned int be32(const unsigned char *p) {
    return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 | (unsigned int)p[2] << 8 | p[3];
}

static unsigned int le16(const unsigned char *p) {
    return (unsigned int)(p[0] | p[1] << 8);
}

static unsigned int le32(const unsigned char *p) {
    return (unsigned int)p[0] | (unsigned int)p[1] << 8 | (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24;
}

static int utf8_is(const ClassFile *c, unsigned int index, const char *s) {
    size_t n = strlen(s);
    const Constant *k;
    if (index == 0 || index >= c->constant_count)
        return 0;
    k = &c->constants[index];
    return k->tag == TAG_UTF8 && k->length == n && memcmp(k->text, s, n) == 0;
}

/* Whether constant index is a Class named s. */
static int class_is(const ClassFile *c, unsigned int index, const char *s) {
    return index > 0 && index < c->constant_count && c->constants[index].tag == TAG_CLASS &&
           utf8_is(c, c->constants[index].a, s);
}

static int same_utf8(const ClassFile *c, unsigned int a, unsigned int b) {
    const Constant *x, *y;
    if (a == 0 || b == 0 || a >= c->constant_count || b >= c->constant_count)
        return 0;
    x = &c->constants[a];
    y = &c->constants[b];
    return x->tag == TAG_UTF8 && y->tag == TAG_UTF8 && x->length == y->length &&
           memcmp(x->text, y->text, x->length) == 0;
}

/* Reads a class file's constants and the code of its methods. Returns 0 when it is damaged. */
static int read_class(const unsigned char *data, size_t size, ClassFile *c) {
    size_t at = 10;
    unsigned int i, count, pass;

    memset(c, 0, sizeof(*c));
    if (size < 10 || be32(data) != 0xCAFEBABEu)
        return 0;
    c->constant_count = be16(data + 8);
    c->constants = calloc(c->constant_count ? c->constant_count : 1, sizeof(Constant));
    if (c->constants == 0)
        return 0;
#define NEED(n)                                                                                                        \
    do {                                                                                                               \
        if ((n) > size - at)                                                                                           \
            return 0;                                                                                                  \
    } while (0)
    for (i = 1; i < c->constant_count; i++) {
        Constant *k = &c->constants[i];
        NEED(1);
        k->tag = data[at++];
        switch (k->tag) {
        case TAG_UTF8: {
            unsigned int length;
            NEED(2);
            length = be16(data + at);
            at += 2;
            NEED(length);
            k->text = data + at;
            k->length = length > 0 && data[at + length - 1] == 0 ? length - 1 : length;
            at += length;
            break;
        }
        case TAG_INTEGER:
        case TAG_FLOAT:
            NEED(4);
            k->a = be32(data + at);
            at += 4;
            break;
        case TAG_LONG:
        case TAG_DOUBLE:
            NEED(8);
            at += 8;
            i++;
            break;
        case TAG_CLASS:
        case TAG_STRING:
            NEED(2);
            k->a = be16(data + at);
            at += 2;
            break;
        case TAG_FIELD:
        case TAG_METHOD:
        case TAG_INTERFACE_METHOD:
        case TAG_NAME_AND_TYPE:
            NEED(4);
            k->a = be16(data + at);
            k->b = be16(data + at + 2);
            at += 4;
            break;
        default: return 0;
        }
    }
    NEED(8);
    c->this_class = be16(data + at + 2);
    c->super_class = be16(data + at + 4);
    count = be16(data + at + 6);
    at += 8;
    NEED((size_t)count * 2);
    at += (size_t)count * 2;
    for (pass = 0; pass < 2; pass++) {
        unsigned int members, m;
        NEED(2);
        members = be16(data + at);
        at += 2;
        for (m = 0; m < members; m++) {
            unsigned int name, descriptor, attributes, a;
            NEED(8);
            name = be16(data + at + 2);
            descriptor = be16(data + at + 4);
            attributes = be16(data + at + 6);
            at += 8;
            for (a = 0; a < attributes; a++) {
                unsigned int attribute_name, length;
                NEED(6);
                attribute_name = be16(data + at);
                length = be32(data + at + 2);
                at += 6;
                NEED(length);
                if (pass == 1 && utf8_is(c, attribute_name, "Code") && length >= 8 && c->method_count < METHODS) {
                    unsigned int code_length = be32(data + at + 4);
                    if (code_length <= length - 8) {
                        Method *method = &c->methods[c->method_count++];
                        method->name = name;
                        method->descriptor = descriptor;
                        method->code = data + at + 8;
                        method->length = code_length;
                    }
                }
                at += length;
            }
        }
    }
#undef NEED
    return 1;
}

static const Method *find_method(const ClassFile *c, const char *name, const char *descriptor) {
    int i;
    for (i = 0; i < c->method_count; i++) {
        if (utf8_is(c, c->methods[i].name, name) && utf8_is(c, c->methods[i].descriptor, descriptor))
            return &c->methods[i];
    }
    return 0;
}

/* The method of this class that a method reference names, or null for another class's. */
static const Method *own_method(const ClassFile *c, unsigned int reference) {
    const Constant *ref, *pair;
    int i;
    if (reference == 0 || reference >= c->constant_count)
        return 0;
    ref = &c->constants[reference];
    if (ref->tag != TAG_METHOD || ref->a != c->this_class || ref->b >= c->constant_count)
        return 0;
    pair = &c->constants[ref->b];
    if (pair->tag != TAG_NAME_AND_TYPE)
        return 0;
    for (i = 0; i < c->method_count; i++) {
        if (same_utf8(c, c->methods[i].name, pair->a) && same_utf8(c, c->methods[i].descriptor, pair->b))
            return &c->methods[i];
    }
    return 0;
}

/* 1 for Runtime.jumpCF(II)V, 2 for Runtime.jumpEvent(I)V, 0 for another method. */
static int jump_native(const ClassFile *c, unsigned int reference) {
    const Constant *ref, *pair;
    if (reference == 0 || reference >= c->constant_count)
        return 0;
    ref = &c->constants[reference];
    if (ref->tag != TAG_METHOD || !class_is(c, ref->a, "xeno/util/Runtime") || ref->b >= c->constant_count)
        return 0;
    pair = &c->constants[ref->b];
    if (pair->tag != TAG_NAME_AND_TYPE)
        return 0;
    if (utf8_is(c, pair->a, "jumpCF") && utf8_is(c, pair->b, "(II)V"))
        return 1;
    if (utf8_is(c, pair->a, "jumpEvent") && utf8_is(c, pair->b, "(I)V"))
        return 2;
    return 0;
}

/* The constant an instruction pushes: 1 and the value, or 0 for anything else. */
static int constant_of(const ClassFile *c, const ZbcInstruction *in, int *value) {
    if (!in->known)
        return 0;
    if (in->opcode >= OP_ICONST_M1 && in->opcode <= OP_ICONST_5) {
        *value = (int)in->opcode - 3;
        return 1;
    }
    if (in->opcode == OP_BIPUSH || in->opcode == OP_SIPUSH) {
        *value = in->value;
        return 1;
    }
    if ((in->opcode == OP_LDC || in->opcode == OP_LDC_W) && (unsigned int)in->value < c->constant_count &&
        c->constants[in->value].tag == TAG_INTEGER) {
        *value = (int)c->constants[in->value].a;
        return 1;
    }
    return 0;
}

/* The local an iload reads, or -1. */
static int load_of(const ZbcInstruction *in) {
    if (in->opcode == OP_ILOAD)
        return in->value;
    if (in->opcode >= OP_ILOAD_0 && in->opcode <= OP_ILOAD_3)
        return in->opcode - OP_ILOAD_0;
    return -1;
}

/* The flags of a jumpCF destination above the scene number (runtime.c's RUNTIME_JUMP_FLAGS_MASK:
 * 0x10000 keeps the music sequences playing). */
#define JUMP_FLAGS_MASK 0xF0000

static void add_destination(CaseExits *exits, int event, int scene, int entrance) {
    int i;
    if (!event)
        scene &= ~JUMP_FLAGS_MASK;
    for (i = 0; i < exits->count; i++) {
        if (exits->to[i].event == event && exits->to[i].scene == scene && exits->to[i].entrance == entrance)
            return;
    }
    if (exits->count < DESTINATIONS) {
        exits->to[exits->count].event = (unsigned char)event;
        exits->to[exits->count].scene = scene;
        exits->to[exits->count].entrance = entrance;
        exits->count++;
    }
}

/* Collects the jumps with constant arguments of code[from, to), following the class's own
 * methods depth levels deep. */
static void collect_jumps(const ClassFile *c, const Method *method, unsigned int from, unsigned int to, int depth,
                          CaseExits *exits) {
    int known[3] = {0, 0, 0}, values[3] = {0, 0, 0};
    unsigned int pc = 0;

    while (pc < method->length && pc < to) {
        ZbcInstruction in;
        int value = 0, kind;

        zbc_decode(method->code, method->length, pc, &in);
        if (in.length == 0)
            break;
        if (pc >= from) {
            if (in.opcode == OP_INVOKESTATIC && (kind = jump_native(c, (unsigned int)in.value)) != 0) {
                if (kind == 1 && known[1] && known[2])
                    add_destination(exits, 0, values[1], values[2]);
                else if (kind == 2 && known[2])
                    add_destination(exits, 1, values[2], -1);
            } else if ((in.opcode == OP_INVOKEVIRTUAL || in.opcode == OP_INVOKESPECIAL ||
                        in.opcode == OP_INVOKESTATIC) &&
                       depth > 0) {
                const Method *callee = own_method(c, (unsigned int)in.value);
                if (callee != 0 && callee != method)
                    collect_jumps(c, callee, 0, callee->length, depth - 1, exits);
            }
        }
        known[0] = known[1];
        values[0] = values[1];
        known[1] = known[2];
        values[1] = values[2];
        known[2] = constant_of(c, &in, &value);
        values[2] = value;
        pc += in.length;
    }
}

#define STARTS 256

typedef struct Dispatch {
    int value;
    unsigned int from, to; /* to 0: up to the next start */
} Dispatch;

static void add_start(unsigned int *starts, int *count, unsigned int pc) {
    if (*count < STARTS)
        starts[(*count)++] = pc;
}

/* Splits a handler by the value of one of its int arguments (local) and fills cases[0 ..
 * case_count) with the jumps of each case. Without a dispatch on the argument every case gets
 * the jumps of the whole method. */
static void split_handler(const ClassFile *c, const Method *method, int local, CaseExits *cases, int case_count) {
    Dispatch found[STARTS];
    unsigned int starts[STARTS];
    int found_count = 0, start_count = 0, i;
    ZbcInstruction window[3];
    int filled = 0;
    unsigned int pc = 0;

    memset(window, 0, sizeof(window));
    while (pc < method->length) {
        ZbcInstruction in;
        zbc_decode(method->code, method->length, pc, &in);
        if (in.length == 0)
            break;
        if ((in.opcode == OP_TABLESWITCH || in.opcode == OP_LOOKUPSWITCH) && filled >= 1 &&
            load_of(&window[2]) == local) {
            unsigned int base = (pc + 4) & ~3u;
            if (base + 12 <= method->length) {
                add_start(starts, &start_count, pc + be32(method->code + base));
                if (in.opcode == OP_TABLESWITCH) {
                    int low = (int)be32(method->code + base + 4), high = (int)be32(method->code + base + 8);
                    int k;
                    for (k = low; k <= high && base + 12 + (unsigned int)(k - low) * 4 + 4 <= method->length; k++) {
                        unsigned int target = pc + be32(method->code + base + 12 + (unsigned int)(k - low) * 4);
                        add_start(starts, &start_count, target);
                        if (found_count < STARTS)
                            found[found_count++] = (Dispatch){k, target, 0};
                    }
                } else {
                    unsigned int pairs = be32(method->code + base + 4), k;
                    for (k = 0; k < pairs && base + 8 + k * 8 + 8 <= method->length; k++) {
                        int match = (int)be32(method->code + base + 8 + k * 8);
                        unsigned int target = pc + be32(method->code + base + 12 + k * 8);
                        add_start(starts, &start_count, target);
                        if (found_count < STARTS)
                            found[found_count++] = (Dispatch){match, target, 0};
                    }
                }
            }
        } else if ((in.opcode == OP_IF_ICMPEQ || in.opcode == OP_IF_ICMPNE) && filled >= 2) {
            int value = 0, ok = 0;
            if (load_of(&window[1]) == local && constant_of(c, &window[2], &value))
                ok = 1;
            else if (load_of(&window[2]) == local && constant_of(c, &window[1], &value))
                ok = 1;
            if (ok && found_count < STARTS) {
                if (in.opcode == OP_IF_ICMPNE)
                    found[found_count++] = (Dispatch){value, pc + in.length, (unsigned int)in.value};
                else
                    found[found_count++] = (Dispatch){value, (unsigned int)in.value, 0};
                add_start(starts, &start_count, (unsigned int)in.value);
            }
        } else if ((in.opcode == OP_IFEQ || in.opcode == OP_IFNE) && filled >= 1 && load_of(&window[2]) == local &&
                   found_count < STARTS) {
            /* A test of the argument against 0. */
            if (in.opcode == OP_IFNE)
                found[found_count++] = (Dispatch){0, pc + in.length, (unsigned int)in.value};
            else
                found[found_count++] = (Dispatch){0, (unsigned int)in.value, 0};
            add_start(starts, &start_count, (unsigned int)in.value);
        }
        window[0] = window[1];
        window[1] = window[2];
        window[2] = in;
        if (filled < 3)
            filled++;
        pc += in.length;
    }
    if (found_count == 0) {
        CaseExits all;
        memset(&all, 0, sizeof(all));
        collect_jumps(c, method, 0, method->length, 1, &all);
        for (i = 0; i < case_count; i++)
            cases[i] = all;
        return;
    }
    for (i = 0; i < found_count; i++) {
        unsigned int to = found[i].to;
        int k;
        if (found[i].value < 0 || found[i].value >= case_count)
            continue;
        if (to == 0 || to <= found[i].from) {
            to = method->length;
            for (k = 0; k < start_count; k++) {
                if (starts[k] > found[i].from && starts[k] < to)
                    to = starts[k];
            }
        }
        collect_jumps(c, method, found[i].from, to, 1, &cases[found[i].value]);
    }
}

static unsigned char *read_file(const char *path, size_t *size) {
    ZfsSystem *fs = x1_files_system();
    ZfsFile *file = fs ? zfs_open(fs, path) : 0;
    unsigned char *data = 0;
    int64_t length;

    if (!file)
        return 0;
    length = zfs_size(file);
    if (length > 0 && length < (64 << 20))
        data = malloc((size_t)length + 1);
    if (data && zfs_read(file, 0, data, length) != Z_OK) {
        free(data);
        data = 0;
    }
    if (data) {
        data[length] = 0;
        *size = (size_t)length;
    }
    zfs_close(file);
    return data;
}

/* The volume name of a scene text's "script" line, or 0. */
static int scene_script(const char *s, char *name, size_t size) {
    const char *line = s;
    while (line && *line) {
        if (strncmp(line, "script", 6) == 0 && (line[6] == ' ' || line[6] == '\t')) {
            const char *p = line + 6;
            size_t n = 0;
            while (*p == ' ' || *p == '\t')
                p++;
            while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ';' && n + 1 < size)
                name[n++] = *p++;
            name[n] = 0;
            return n > 0;
        }
        line = strchr(line, '\n');
        if (line)
            line++;
    }
    return 0;
}

/* Reads the exits of the current scene's script when the scene changed. */
static const SceneExits *scene_exits(void) {
    int scene = x1_GameLoopState.current_event_id;
    char path[96];
    size_t size = 0, at;
    unsigned char *data;
    unsigned int groups, g;

    if (sExits.scene == scene)
        return &sExits;
    memset(&sExits, 0, sizeof(sExits));
    sExits.scene = scene;
    snprintf(path, sizeof(path), "data\\scene\\%s%04d.txt", (scene & 0x10000000) ? "ev" : "cf",
             (scene & 0x0FFFFFFF) % 10000);
    data = read_file(path, &size);
    if (data == 0)
        return &sExits;
    if (!scene_script((const char *)data, sExits.script, sizeof(sExits.script))) {
        free(data);
        return &sExits;
    }
    free(data);
    snprintf(path, sizeof(path), "data\\scene\\%s.evt", sExits.script);
    data = read_file(path, &size);
    if (data == 0)
        return &sExits;
    if (size >= 12 && memcmp(data, "FL00", 4) == 0) {
        groups = le16(data + 6);
        at = 12;
        for (g = 0; g < groups && at + 8 <= size; g++) {
            unsigned int entries = le16(data + at + 6), e;
            at += 8;
            for (e = 0; e < entries && at + 16 <= size; e++) {
                unsigned int offset = le32(data + at + 8), length = le32(data + at + 12);
                ClassFile c;
                at += 16;
                if (offset > size || length > size - offset)
                    continue;
                if (read_class(data + offset, length, &c) && class_is(&c, c.super_class, "xeno/Stage")) {
                    const Method *entered = find_method(&c, "entered", "(I)V");
                    const Method *kick = find_method(&c, "KickEvent", "(II)V");
                    sExits.found = 1;
                    if (entered)
                        split_handler(&c, entered, 1, sExits.entered, FLOOR_SCRIPTS);
                    if (kick)
                        split_handler(&c, kick, 2, sExits.kick, EVENT_PAIRS);
                }
                free(c.constants);
            }
        }
    }
    free(data);
    return &sExits;
}

/* "cf0241:5 / ev1900" */
static void exits_text(const CaseExits *exits, char *out, size_t size) {
    size_t used = 0;
    int i;
    out[0] = 0;
    for (i = 0; i < exits->count && used < size; i++) {
        const Destination *d = &exits->to[i];
        int n;
        if (d->event)
            n = snprintf(out + used, size - used, "%sev%04d", i ? " / " : "", d->scene % 10000);
        else
            n = snprintf(out + used, size - used, "%scf%04d:%d", i ? " / " : "", d->scene % 10000, d->entrance);
        if (n < 0)
            break;
        used += (size_t)n;
    }
}

/* ---- Walk mesh ---- */

/* The fill of a floor attribute class, 0 for a plain floor. */
static uint32_t walk_fill(unsigned long long attribute, int alpha) {
    unsigned int low = (unsigned int)attribute;
    if (low & 7)
        return RGBA(230, 40, 40, alpha); /* wall */
    if (floor_script_of(attribute))
        return RGBA(240, 220, 40, alpha); /* floor script */
    if ((low & 0x00300000) != 0 && (low & CAMERA_ZONE_SELECT) == 0)
        return RGBA(200, 60, 220, alpha); /* ladder or its arrival point */
    if ((low & 0x0f000000) != 0 && (low & CAMERA_ZONE_SELECT) == 0)
        return RGBA(40, 110, 240, alpha); /* conveyor */
    if (low & 0x10)
        return RGBA(40, 220, 230, alpha); /* walk only */
    if ((low & 0xe000) == 0x4000)
        return RGBA(40, 200, 140, alpha); /* height from the height table */
    if ((low & 0x8000) && (low & 0x0f00))
        return RGBA(170, 120, 60, alpha); /* footstep effect */
    return 0;
}

typedef struct WalkPass {
    int bright;
    int mesh;
} WalkPass;

/* The pick tag of a shape of a mesh: the mesh number and the triangle, both from 1. */
static uint64_t triangle_tag(int mesh, int index) {
    return (uint64_t)(unsigned int)(mesh + 1) << 32 | (uint64_t)(unsigned int)(index + 1);
}

static void walk_triangle(void *user, const UnduDebugTriangle *t) {
    const WalkPass *w = user;
    int bright = w->bright;
    uint32_t fill = walk_fill(t->attribute, bright ? 70 : 30);
    int edge;

    zdbg_world_pick_tag(triangle_tag(w->mesh, t->index));
    if (fill)
        zdbg_world_triangle(t->corner[0], t->corner[1], t->corner[2], 0, fill);
    for (edge = 0; edge < 3; edge++) {
        int blocked;
        if (!(t->owned & (1 << edge)))
            continue;
        blocked = (t->open & (1 << edge)) || (t->neighbor_attribute[edge] & 7) || (t->attribute & 7);
        zdbg_world_line(t->corner[edge], t->corner[(edge + 1) % 3],
                        blocked ? RGBA(255, 60, 50, bright ? 255 : 120)
                                : RGBA(220, 230, 240, bright ? 110 : 45));
    }
}

static void emit_walk(void *user) {
    const LayoutHeader *current = player_floor();
    const LayoutHeader *mesh;
    int i;
    (void)user;
    for (i = 0; (mesh = x1_UnduDataGetHeader(LIST_WALK, UNDU_HEADER_DIRECT + i)) != 0; i++) {
        WalkPass w;
        w.bright = mesh == current;
        w.mesh = i;
        x1_UnduDebugMesh(mesh, walk_triangle, &w);
    }
}

/* ---- Camera zones ---- */

static int zone_of(unsigned long long attribute) {
    unsigned int low = (unsigned int)attribute;
    if ((low & CAMERA_ZONE_MASK) == CAMERA_ZONE_SELECT)
        return (int)((low >> CAMERA_ZONE_SHIFT) & CAMERA_ZONE_INDEX_MASK) + 1;
    return CAMERA_ZONE_KEEP;
}

typedef struct ZoneWork {
    int pass;
    double sum[CAMERA_ZONES + 1][3];
    double area[CAMERA_ZONES + 1];
    float best[CAMERA_ZONES + 1][3];
    float best_distance[CAMERA_ZONES + 1];
} ZoneWork;

static ZoneWork sZones;

static uint32_t zone_colour(int zone, int alpha) {
    static const unsigned char palette[12][3] = {{230, 90, 70},  {80, 170, 240}, {120, 210, 90}, {240, 190, 60},
                                                 {190, 110, 230}, {60, 210, 200}, {240, 130, 190}, {160, 160, 70},
                                                 {90, 120, 230}, {230, 140, 60}, {150, 230, 160}, {200, 80, 120}};
    const unsigned char *p;
    if (zone == CAMERA_ZONE_KEEP)
        return RGBA(150, 150, 150, alpha);
    p = palette[zone % 12];
    return RGBA(p[0], p[1], p[2], alpha);
}

static void zone_triangle(void *user, const UnduDebugTriangle *t) {
    ZoneWork *w = user;
    int zone = zone_of(t->attribute);
    float centre[3];
    int edge;

    centre_of(t, centre);
    if (w->pass == 0) {
        float ux = t->corner[1][0] - t->corner[0][0], uz = t->corner[1][2] - t->corner[0][2];
        float vx = t->corner[2][0] - t->corner[0][0], vz = t->corner[2][2] - t->corner[0][2];
        double area = fabs((double)ux * vz - (double)uz * vx) * 0.5 + 1e-6;
        w->sum[zone][0] += centre[0] * area;
        w->sum[zone][1] += centre[1] * area;
        w->sum[zone][2] += centre[2] * area;
        w->area[zone] += area;
        return;
    }
    if (w->pass == 1) {
        double m[3];
        float d;
        int i;
        for (i = 0; i < 3; i++)
            m[i] = w->sum[zone][i] / w->area[zone];
        d = (float)((centre[0] - m[0]) * (centre[0] - m[0]) + (centre[2] - m[2]) * (centre[2] - m[2]));
        if (w->best_distance[zone] < 0 || d < w->best_distance[zone]) {
            w->best_distance[zone] = d;
            memcpy(w->best[zone], centre, sizeof(centre));
        }
        return;
    }
    zdbg_world_pick_tag((uint64_t)zone + 1);
    zdbg_world_triangle(t->corner[0], t->corner[1], t->corner[2], 0,
                        zone_colour(zone, zone == x1_GameLoopState.camera_index ? 110 : 55));
    for (edge = 0; edge < 3; edge++) {
        if (!(t->owned & (1 << edge)))
            continue;
        if ((t->open & (1 << edge)) || zone_of(t->neighbor_attribute[edge]) != zone)
            zdbg_world_line(t->corner[edge], t->corner[(edge + 1) % 3], RGBA(255, 255, 255, 200));
    }
}

static void emit_camera_zones(void *user) {
    const LayoutHeader *mesh = x1_UnduDataGetHeader(LIST_CAMERA_ZONES, UNDU_HEADER_DIRECT);
    ZoneWork *w = &sZones;
    int zone;
    (void)user;
    if (mesh == 0)
        return;
    memset(w, 0, sizeof(*w));
    for (zone = 0; zone <= CAMERA_ZONES; zone++)
        w->best_distance[zone] = -1;
    for (w->pass = 0; w->pass < 3; w->pass++)
        x1_UnduDebugMesh(mesh, zone_triangle, w);
    for (zone = 0; zone <= CAMERA_ZONES; zone++) {
        if (w->area[zone] <= 0)
            continue;
        if (zone == CAMERA_ZONE_KEEP)
            world_label(w->best[zone], RGBA(200, 200, 200, 255), "%s", text("x1.world.zone_keep"));
        else if (zone == x1_GameLoopState.camera_index)
            world_label(w->best[zone], RGBA(255, 255, 255, 255), "%s %d (%s)", text("x1.world.camera"), zone,
                            text("x1.world.now"));
        else
            world_label(w->best[zone], zone_colour(zone, 255), "%s %d", text("x1.world.camera"), zone);
    }
}

/* ---- Triggers and exits ---- */

typedef struct ScriptAreas {
    int pass;
    int exits_only;
    const SceneExits *exits;
    double sum[FLOOR_SCRIPTS][3];
    double count[FLOOR_SCRIPTS];
    float best[FLOOR_SCRIPTS][3];
    float best_distance[FLOOR_SCRIPTS];
} ScriptAreas;

static ScriptAreas sAreas;

/* Pick tags of the trigger and entrance layers: the kind in the high word. */
#define TAG_AREA (1ull << 32)
#define TAG_EVENT (2ull << 32)
#define TAG_ENTRANCE (3ull << 32)

static int area_shown(const ScriptAreas *w, int n) {
    if (n <= 0)
        return 0;
    return !w->exits_only || (w->exits->found && w->exits->entered[n - 1].count > 0);
}

static void area_triangle(void *user, const UnduDebugTriangle *t) {
    ScriptAreas *w = user;
    int n = floor_script_of(t->attribute);
    float centre[3];
    int edge;
    uint32_t colour = w->exits_only ? RGBA(255, 150, 40, 255) : RGBA(240, 220, 40, 255);

    if (!area_shown(w, n))
        return;
    centre_of(t, centre);
    if (w->pass == 0) {
        int i;
        for (i = 0; i < 3; i++)
            w->sum[n][i] += centre[i];
        w->count[n] += 1;
        return;
    }
    if (w->pass == 1) {
        float d = (float)((centre[0] - w->sum[n][0] / w->count[n]) * (centre[0] - w->sum[n][0] / w->count[n]) +
                          (centre[2] - w->sum[n][2] / w->count[n]) * (centre[2] - w->sum[n][2] / w->count[n]));
        if (w->best_distance[n] < 0 || d < w->best_distance[n]) {
            w->best_distance[n] = d;
            memcpy(w->best[n], centre, sizeof(centre));
        }
        return;
    }
    zdbg_world_pick_tag(TAG_AREA | (uint64_t)n);
    zdbg_world_triangle(t->corner[0], t->corner[1], t->corner[2], 0, (colour & 0x00ffffffu) | 0x50000000u);
    for (edge = 0; edge < 3; edge++) {
        if ((t->open & (1 << edge)) || floor_script_of(t->neighbor_attribute[edge]) != n)
            zdbg_world_line(t->corner[edge], t->corner[(edge + 1) % 3], colour);
    }
}

static void emit_areas(int exits_only) {
    ScriptAreas *w = &sAreas;
    const LayoutHeader *mesh = player_floor();
    char where[96];
    int n;

    memset(w, 0, sizeof(*w));
    w->exits_only = exits_only;
    w->exits = scene_exits();
    for (n = 0; n < FLOOR_SCRIPTS; n++)
        w->best_distance[n] = -1;
    for (w->pass = 0; w->pass < 3; w->pass++)
        x1_UnduDebugMesh(mesh, area_triangle, w);
    for (n = 1; n < FLOOR_SCRIPTS; n++) {
        if (w->count[n] <= 0)
            continue;
        exits_text(&w->exits->entered[n - 1], where, sizeof(where));
        if (where[0])
            world_label(w->best[n], RGBA(255, 190, 90, 255), "%s %d -> %s", text("x1.world.area"), n - 1, where);
        else
            world_label(w->best[n], RGBA(240, 220, 40, 255), "%s %d", text("x1.world.area"), n - 1);
    }
}

static const char *const kKindKeys[8] = {
    "x1.world.kind.none",          "x1.world.kind.line_button", "x1.world.kind.line_touch",
    "x1.world.kind.circle_button", "x1.world.kind.square_facing", "x1.world.kind.square_button",
    "x1.world.kind.square_touch",  "x1.world.kind.none"};

/* The locator pairs of group 7, read as Check_Locater reads them (by identifier). */
static void emit_event_pairs(int exits_only) {
    const SceneExits *exits = scene_exits();
    int pair;

    for (pair = 0; pair < EVENT_PAIRS; pair++) {
        const LayoutHeader *first = x1_UnduDataGetHeader(LIST_EVENTS, (unsigned int)(pair * 2));
        const LayoutHeader *second = x1_UnduDataGetHeader(LIST_EVENTS, (unsigned int)(pair * 2 + 1));
        float a[3], b[3], label[3], dx, dz, radius;
        int kind;
        uint32_t colour;
        char where[96];

        if (first == 0 || second == 0)
            break;
        exits_text(&exits->kick[pair], where, sizeof(where));
        if (exits_only && !where[0])
            continue;
        kind = x1_Get_LocaterType_Angle(first->locator.w);
        zdbg_world_pick_tag(TAG_EVENT | (uint64_t)pair);
        set3(a, first->locator.x, first->locator.y, first->locator.z);
        set3(b, second->locator.x, second->locator.y, second->locator.z);
        dx = b[0] - a[0];
        dz = b[2] - a[2];
        radius = sqrtf(dx * dx + dz * dz);
        memcpy(label, a, sizeof(label));
        switch (kind) {
        case 1:
        case 2: {
            /* A line the player crosses: drawn with posts, since the test ignores height. */
            float a_up[3], b_up[3];
            colour = kind == 1 ? RGBA(255, 150, 40, 255) : RGBA(255, 70, 70, 255);
            set3(a_up, a[0], a[1] + UP, a[2]);
            set3(b_up, b[0], b[1] + UP, b[2]);
            zdbg_world_line(a, b, colour);
            zdbg_world_line(a_up, b_up, colour);
            zdbg_world_line(a, a_up, colour);
            zdbg_world_line(b, b_up, colour);
            set3(label, (a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f + UP * 0.5f, (a[2] + b[2]) * 0.5f);
            break;
        }
        case 3:
            colour = RGBA(90, 230, 90, 255);
            zdbg_world_circle(a, radius, 1, colour);
            break;
        case 4:
        case 5:
        case 6: {
            float square[12];
            colour = kind == 6 ? RGBA(230, 80, 230, 255) : RGBA(80, 160, 255, 255);
            set3(square + 0, a[0] - radius, a[1], a[2] - radius);
            set3(square + 3, a[0] + radius, a[1], a[2] - radius);
            set3(square + 6, a[0] + radius, a[1], a[2] + radius);
            set3(square + 9, a[0] - radius, a[1], a[2] + radius);
            zdbg_world_convex(square, 4, colour, (colour & 0x00ffffffu) | 0x30000000u);
            break;
        }
        default: {
            /* No handler: Check_Locater stops here but nothing fires. */
            float c[3], d[3];
            colour = RGBA(160, 160, 160, 255);
            set3(c, a[0] - 0.3f, a[1], a[2] - 0.3f);
            set3(d, a[0] + 0.3f, a[1], a[2] + 0.3f);
            zdbg_world_line(c, d, colour);
            set3(c, a[0] - 0.3f, a[1], a[2] + 0.3f);
            set3(d, a[0] + 0.3f, a[1], a[2] - 0.3f);
            zdbg_world_line(c, d, colour);
            break;
        }
        }
        if (kind < 0 || kind > 7)
            kind = 0;
        if (where[0])
            world_label(label, RGBA(255, 190, 90, 255), "%s %d %s -> %s", text("x1.world.event"), pair,
                            text(kKindKeys[kind]), where);
        else
            world_label(label, colour, "%s %d %s", text("x1.world.event"), pair, text(kKindKeys[kind]));
    }
}

static void emit_triggers(void *user) {
    (void)user;
    emit_areas(0);
    emit_event_pairs(0);
}

/* ---- Entrances and exits ---- */

static void emit_entrances(void *user) {
    const LayoutHeader *locator;
    int i;
    (void)user;
    for (i = 0; (locator = x1_UnduDataGetHeader(LIST_ENTRANCES, UNDU_HEADER_DIRECT + i)) != 0; i++) {
        float at[3], tip[3], left[3], right[3], label[3];
        float yaw = locator->locator.w, s = sinf(yaw), c = cosf(yaw);
        uint32_t colour = i == x1_GameLoopState.entrance ? RGBA(90, 255, 120, 255) : RGBA(80, 220, 255, 255);

        zdbg_world_pick_tag(TAG_ENTRANCE | (uint64_t)i);
        set3(at, locator->locator.x, locator->locator.y, locator->locator.z);
        set3(tip, at[0] + s * 0.8f, at[1], at[2] + c * 0.8f);
        set3(left, at[0] + s * 0.55f - c * 0.15f, at[1], at[2] + c * 0.55f + s * 0.15f);
        set3(right, at[0] + s * 0.55f + c * 0.15f, at[1], at[2] + c * 0.55f - s * 0.15f);
        zdbg_world_circle(at, 0.3f, 1, colour);
        zdbg_world_line(at, tip, colour);
        zdbg_world_line(tip, left, colour);
        zdbg_world_line(tip, right, colour);
        /* Entrances at the same point share one label, written by the first of them. */
        {
            char numbers[96];
            size_t used = 0;
            int j, first = 1, now = 0;
            const LayoutHeader *other;
            for (j = 0; j < i && first; j++) {
                other = x1_UnduDataGetHeader(LIST_ENTRANCES, UNDU_HEADER_DIRECT + j);
                if (other != 0 && fabsf(other->locator.x - at[0]) < 0.01f &&
                    fabsf(other->locator.y - at[1]) < 0.01f && fabsf(other->locator.z - at[2]) < 0.01f)
                    first = 0;
            }
            if (!first)
                continue;
            numbers[0] = 0;
            for (j = i; (other = x1_UnduDataGetHeader(LIST_ENTRANCES, UNDU_HEADER_DIRECT + j)) != 0; j++) {
                int n;
                if (fabsf(other->locator.x - at[0]) >= 0.01f || fabsf(other->locator.y - at[1]) >= 0.01f ||
                    fabsf(other->locator.z - at[2]) >= 0.01f)
                    continue;
                if (j == x1_GameLoopState.entrance)
                    now = 1;
                n = snprintf(numbers + used, sizeof(numbers) - used, "%s%d", used ? ", " : "", j);
                if (n < 0 || (size_t)n >= sizeof(numbers) - used)
                    break;
                used += (size_t)n;
            }
            set3(label, at[0], at[1] + UP * 0.4f, at[2]);
            if (now)
                world_label(label, RGBA(90, 255, 120, 255), "%s %s (%s)", text("x1.world.entrance"), numbers,
                                text("x1.world.now"));
            else
                world_label(label, colour, "%s %s", text("x1.world.entrance"), numbers);
        }
    }
    emit_areas(1);
    emit_event_pairs(1);
}

/* ---- Actors ---- */

static void emit_actors(void *user) {
    int i;
    (void)user;
    for (i = 0; i < ACTOR_COUNT; i++) {
        const Actor *a = &x1_actor[i];
        float at[3], tip[3], label[3];
        float radius, s, c;
        uint32_t colour;

        if (a->inUseId == 0)
            continue;
        if (a->parent != 0) {
            /* An actor bound to another one (ACT_setRelation): a face takes its place from the
             * head joint of its body (JC_face), so its own position field is not where it is
             * drawn. ACT_create(-2) gives it the last free slot, and its id is the body's id plus
             * 0x10000, of which the id word keeps the low half: the player's face is the actor
             * near slot 63 with the player's id. It is named beside its body's label. */
            int parent = (int)(a->parent - x1_actor);
            if (parent < 0 || parent >= ACTOR_COUNT)
                continue;
            colour = RGBA(200, 200, 120, 255);
            set3(label, a->parent->position.x, a->parent->position.y + UP * 0.45f, a->parent->position.z);
            world_label(label, colour, "%d %04x %s %d", i, (unsigned int)(unsigned short)a->inUseId,
                        text(a->kind == 1 ? "x1.world.face_of" : "x1.world.bound_to"), parent);
            continue;
        }
        /* GameDispTag's colours: the player's kind, characters, enemies, others. */
        if (a == x1_GameLoopState.controlled_actor)
            colour = RGBA(255, 255, 255, 255);
        else if (a->kind == 1)
            colour = RGBA(255, 153, 51, 255);
        else if ((a->inUseId & ID_CLASS_MASK) == 0)
            colour = RGBA(51, 153, 255, 255);
        else if ((a->inUseId & ID_CLASS_MASK) == 0x4000)
            colour = RGBA(51, 255, 51, 255);
        else if ((a->inUseId & ID_CLASS_MASK) == 0x2000)
            colour = RGBA(255, 51, 51, 255);
        else
            colour = RGBA(220, 220, 220, 255);
        radius = a->body_radius > 0.01f && a->body_radius < 20.0f ? a->body_radius : 0.35f;
        s = sinf(a->rotation.y);
        c = cosf(a->rotation.y);
        zdbg_world_pick_tag((uint64_t)i + 1);
        set3(at, a->position.x, a->position.y, a->position.z);
        set3(tip, at[0] + s * radius * 1.8f, at[1], at[2] + c * radius * 1.8f);
        zdbg_world_circle(at, radius, 1, colour);
        zdbg_world_line(at, tip, colour);
        set3(label, at[0], at[1] + UP * 0.2f, at[2]);
        world_label(label, colour, "%d %04x", i, (unsigned int)(unsigned short)a->inUseId);
    }
}

/* ---- The other ground layers: records 0, 3, 4 and 6 ---- */

#define REGION_CLASSES 64

typedef struct RegionWork {
    int pass;
    int (*classify)(unsigned long long attribute); /* 0: nothing to show */
    uint32_t (*colour)(int region, int alpha);
    void (*name)(int region, char *out, size_t size);
    double sum[REGION_CLASSES][3];
    double area[REGION_CLASSES];
    float best[REGION_CLASSES][3];
    float best_distance[REGION_CLASSES];
} RegionWork;

static RegionWork sRegions;

static void region_triangle(void *user, const UnduDebugTriangle *t) {
    RegionWork *w = user;
    int region = w->classify(t->attribute);
    float centre[3];
    int edge;

    centre_of(t, centre);
    zdbg_world_pick_tag(region > 0 && region < REGION_CLASSES ? (uint64_t)region : 0);
    if (region <= 0 || region >= REGION_CLASSES) {
        /* Plain ground: its open edges only, faint, so that the shape of the layer shows. */
        if (w->pass == 2) {
            for (edge = 0; edge < 3; edge++) {
                if ((t->owned & (1 << edge)) && (t->open & (1 << edge)))
                    zdbg_world_line(t->corner[edge], t->corner[(edge + 1) % 3], RGBA(200, 210, 220, 70));
            }
        }
        return;
    }
    if (w->pass == 0) {
        float ux = t->corner[1][0] - t->corner[0][0], uz = t->corner[1][2] - t->corner[0][2];
        float vx = t->corner[2][0] - t->corner[0][0], vz = t->corner[2][2] - t->corner[0][2];
        double area = fabs((double)ux * vz - (double)uz * vx) * 0.5 + 1e-6;
        w->sum[region][0] += centre[0] * area;
        w->sum[region][1] += centre[1] * area;
        w->sum[region][2] += centre[2] * area;
        w->area[region] += area;
        return;
    }
    if (w->pass == 1) {
        double m[3];
        float d;
        int i;
        for (i = 0; i < 3; i++)
            m[i] = w->sum[region][i] / w->area[region];
        d = (float)((centre[0] - m[0]) * (centre[0] - m[0]) + (centre[2] - m[2]) * (centre[2] - m[2]));
        if (w->best_distance[region] < 0 || d < w->best_distance[region]) {
            w->best_distance[region] = d;
            memcpy(w->best[region], centre, sizeof(centre));
        }
        return;
    }
    zdbg_world_triangle(t->corner[0], t->corner[1], t->corner[2], 0, w->colour(region, 70));
    for (edge = 0; edge < 3; edge++) {
        if (!(t->owned & (1 << edge)))
            continue;
        if ((t->open & (1 << edge)) || w->classify(t->neighbor_attribute[edge]) != region)
            zdbg_world_line(t->corner[edge], t->corner[(edge + 1) % 3], w->colour(region, 230));
    }
}

/* Draws every mesh of a record (list 0x300 + record) by the regions of classify, with one
 * label per region. Returns the meshes drawn. */
static int emit_regions(unsigned int list, int (*classify)(unsigned long long), uint32_t (*colour)(int, int),
                        void (*name)(int, char *, size_t)) {
    RegionWork *w = &sRegions;
    const LayoutHeader *mesh;
    int i, region, meshes = 0;
    char words[96];

    memset(w, 0, sizeof(*w));
    w->classify = classify;
    w->colour = colour;
    w->name = name;
    for (region = 0; region < REGION_CLASSES; region++)
        w->best_distance[region] = -1;
    for (i = 0; (mesh = x1_UnduDataGetHeader(list, UNDU_HEADER_DIRECT + i)) != 0; i++) {
        for (w->pass = 0; w->pass < 3; w->pass++)
            x1_UnduDebugMesh(mesh, region_triangle, w);
        meshes++;
    }
    for (region = 1; region < REGION_CLASSES; region++) {
        if (w->area[region] <= 0)
            continue;
        name(region, words, sizeof(words));
        world_label(w->best[region], colour(region, 255), "%s", words);
    }
    return meshes;
}

static const unsigned char kPalette[12][3] = {{230, 90, 70},  {80, 170, 240}, {120, 210, 90}, {240, 190, 60},
                                              {190, 110, 230}, {60, 210, 200}, {240, 130, 190}, {160, 160, 70},
                                              {90, 120, 230}, {230, 140, 60}, {150, 230, 160}, {200, 80, 120}};

static uint32_t palette_colour(int n, int alpha) {
    const unsigned char *p = kPalette[n % 12];
    return RGBA(p[0], p[1], p[2], alpha);
}

/* Records 0 and 4: walls (bits 0 to 2) and the territories TM_Check_Move keeps an enemy in,
 * bits 24 to 28: 8 to 15 are territories 1 to 8 (record 4), 24 to 26 territories 11 to 13
 * (record 0). Region 1 is a wall, 2 + n territory n. */
static int ground_class(unsigned long long attribute) {
    unsigned int low = (unsigned int)attribute;
    unsigned int high = (low >> 24) & 0x1f;
    if (low & 7)
        return 1;
    if (high >= 8 && high <= 15)
        return 2 + (int)(high - 7);
    if (high >= 24 && high <= 26)
        return 2 + (int)(high - 13);
    return 0;
}

static uint32_t ground_colour(int region, int alpha) {
    if (region == 1)
        return RGBA(230, 40, 40, alpha);
    return palette_colour(region, alpha);
}

static void ground_name(int region, char *out, size_t size) {
    if (region == 1)
        snprintf(out, size, "%s", text("x1.world.wall"));
    else
        snprintf(out, size, "%s %d", text("x1.world.territory"), region - 2);
}

static void emit_npc_ground(void *user) {
    (void)user;
    emit_regions(0x300, ground_class, ground_colour, ground_name);
}

static void emit_enemy_ground(void *user) {
    (void)user;
    emit_regions(0x304, ground_class, ground_colour, ground_name);
}

/* Record 3: the ground material of the player's footstep sound (Footstep in act_3.c): attribute
 * 0x2300 to 0x2600, the sound moved by 0, 4, 8 or 12. */
static int footstep_class(unsigned long long attribute) {
    unsigned int value = (unsigned int)attribute & 0xff00;
    if (value >= 0x2300 && value <= 0x2600)
        return 1 + (int)((value - 0x2300) >> 8);
    return 0;
}

static uint32_t footstep_colour(int region, int alpha) {
    static const unsigned char colours[4][3] = {{170, 170, 170}, {200, 150, 80}, {90, 160, 230}, {120, 210, 110}};
    const unsigned char *c = colours[(region - 1) & 3];
    return RGBA(c[0], c[1], c[2], alpha);
}

static void footstep_name(int region, char *out, size_t size) {
    snprintf(out, size, "%s %d (+%d)", text("x1.world.footstep"), region - 1, (region - 1) * 4);
}

static void emit_footsteps(void *user) {
    (void)user;
    emit_regions(0x303, footstep_class, footstep_colour, footstep_name);
}

/* Record 6: floor lights (GameIdLightSet): kind 3 in bits 13 to 15, the light set in bits 8 to
 * 12, which a character standing there takes from GameIdLight. */
static int floor_light_class(unsigned long long attribute) {
    unsigned int low = (unsigned int)attribute;
    if ((low & 0xE000) == 0x6000)
        return (int)((low & 0x1F00) >> 8);
    return 0;
}

static uint32_t floor_light_colour(int region, int alpha) {
    /* The colour of the set's first parallel light, kept visible. */
    const StudioLight *light = &x1_GameIdLight[(region - 1) & 15];
    float r = light->lights[0].color.x, g = light->lights[0].color.y, b = light->lights[0].color.z;
    float top = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (top <= 0.05f)
        return palette_colour(region, alpha);
    return RGBA((int)(r / top * 255.0f), (int)(g / top * 255.0f), (int)(b / top * 255.0f), alpha);
}

static void floor_light_name(int region, char *out, size_t size) {
    snprintf(out, size, "%s %d", text("x1.world.floor_light"), region);
}

static void emit_floor_lights(void *user) {
    (void)user;
    emit_regions(0x306, floor_light_class, floor_light_colour, floor_light_name);
}

/* ---- Placement locators of groups 4 to 6 ----
 *
 * Scripts put characters on the locators of group 4 (and 5) with Chr.setLocation and effects on
 * those of group 6 with Effect.setLocation (layout.c): a point and a facing. */

static void emit_placements(void *user) {
    static const struct {
        unsigned int list;
        const char *key;
        unsigned char r, g, b;
    } groups[3] = {{0x204, "x1.world.place_character", 120, 230, 255},
                   {0x205, "x1.world.place_character", 160, 200, 255},
                   {0x206, "x1.world.place_effect", 255, 170, 220}};
    int g, i;
    (void)user;
    for (g = 0; g < 3; g++) {
        const LayoutHeader *locator;
        uint32_t colour = RGBA(groups[g].r, groups[g].g, groups[g].b, 255);
        for (i = 0; (locator = x1_UnduDataGetHeader(groups[g].list, UNDU_HEADER_DIRECT + i)) != 0; i++) {
            float at[3], tip[3], label[3];
            float s = sinf(locator->locator.w), c = cosf(locator->locator.w);
            zdbg_world_pick_tag((uint64_t)(g + 1) << 16 | (uint64_t)(i + 1));
            set3(at, locator->locator.x, locator->locator.y, locator->locator.z);
            set3(tip, at[0] + s * 0.5f, at[1], at[2] + c * 0.5f);
            if (g == 2) {
                zdbg_world_sphere(at, 0.15f, colour);
            } else {
                zdbg_world_circle(at, 0.25f, 1, colour);
                zdbg_world_line(at, tip, colour);
            }
            set3(label, at[0], at[1] + UP * 0.3f, at[2]);
            world_label(label, colour, "%s %d:%d", text(groups[g].key), (int)(groups[g].list & 0xff), i);
        }
    }
}

/* ---- Battle ---- */

/* The units of the battle (unit_cmd.c's table): slots 0 to 2 the party, 3 to 7 the enemies. */
static void emit_battle_units(void *user) {
    int i;
    (void)user;
    for (i = 0; i < 8; i++) {
        BattleUnit *unit = x1_unitPtrGet(i);
        const Actor *a;
        const CalcUnitParam *up;
        float at[3], tip[3], label[3], radius = 0.6f, s, c;
        uint32_t colour;
        int dead, enemy;

        if (unit == 0 || unit->work == 0 || unit->x1_actor == 0)
            continue;
        a = unit->x1_actor;
        enemy = (unit->work->flags & ACTOR_FLAG_ENEMY) != 0;
        dead = (unit->work->flags & ACTOR_FLAG_DEAD) != 0;
        colour = dead ? RGBA(150, 150, 150, 255) : enemy ? RGBA(255, 80, 70, 255) : RGBA(80, 170, 255, 255);
        zdbg_world_pick_tag((uint64_t)i + 1);
        s = sinf(a->rotation.y);
        c = cosf(a->rotation.y);
        set3(at, a->position.x, a->position.y, a->position.z);
        set3(tip, at[0] + s * radius * 1.8f, at[1], at[2] + c * radius * 1.8f);
        zdbg_world_circle(at, radius, 1, colour);
        zdbg_world_line(at, tip, colour);
        /* Where its command sends it, and the unit it aims at. */
        {
            const Vector4 *goal = &unit->work->cmdTarget.vector;
            float to[3];
            set3(to, goal->x, a->position.y, goal->z);
            if (fabsf(to[0] - at[0]) + fabsf(to[2] - at[2]) > 0.05f && fabsf(goal->x) + fabsf(goal->z) > 0.0f) {
                zdbg_world_line(at, to, RGBA(255, 255, 255, 120));
                zdbg_world_circle(to, 0.15f, 1, RGBA(255, 255, 255, 160));
            }
            if (unit->work->targetUnit != 0 && unit->work->targetUnit != unit &&
                unit->work->targetUnit->x1_actor != 0) {
                const Actor *t = unit->work->targetUnit->x1_actor;
                float there[3];
                set3(there, t->position.x, t->position.y + UP * 0.1f, t->position.z);
                set3(to, at[0], at[1] + UP * 0.1f, at[2]);
                zdbg_world_line(to, there, RGBA(255, 230, 80, 140));
            }
        }
        up = x1_calcUPGet(unit);
        set3(label, at[0], at[1] + UP * 0.3f, at[2]);
        if (up != 0)
            world_label(label, colour, "%s %d %s, %s %d", text("x1.world.slot"), i,
                        text(enemy ? "x1.world.enemy" : "x1.world.party"), text("x1.world.position"), up->posId);
        else
            world_label(label, colour, "%s %d", text("x1.world.slot"), i);
    }
}

/* The places units stand on (data_unit_org_get.c's position table, the party on the positive
 * side, the enemies mirrored) and the battle camera's two points. */
#define BATTLE_POSITIONS 36
#define TAG_STAGE_POSITION (1ull << 32)
#define TAG_STAGE_CAMERA (2ull << 32)

static void emit_battle_stage(void *user) {
    int i, side;
    (void)user;
    for (i = 1; i < BATTLE_POSITIONS; i++) {
        const Vector4 *p = x1_dataPosTblGet(i);
        if (p->x == 0.0f && p->z == 0.0f)
            continue;
        for (side = 0; side < 2; side++) {
            float at[3], a[3], b[3], label[3];
            uint32_t colour = side ? RGBA(255, 150, 140, 200) : RGBA(150, 200, 255, 200);
            zdbg_world_pick_tag(TAG_STAGE_POSITION | (uint64_t)side << 16 | (uint64_t)i);
            set3(at, side ? -p->x : p->x, p->y, p->z);
            set3(a, at[0] - 0.2f, at[1], at[2]);
            set3(b, at[0] + 0.2f, at[1], at[2]);
            zdbg_world_line(a, b, colour);
            set3(a, at[0], at[1], at[2] - 0.2f);
            set3(b, at[0], at[1], at[2] + 0.2f);
            zdbg_world_line(a, b, colour);
            set3(label, at[0], at[1] + UP * 0.1f, at[2]);
            world_label(label, colour, "%d/%d", side ? -i : i, x1_dataPosLineGet(i));
        }
    }
    if (x1_MCamIsActive()) {
        Vector4 eye, target;
        float e[3], t[3];
        x1_MCamGetCurrentCoord(&eye, 0);
        x1_MCamGetCurrentCoord(&target, 1);
        set3(e, eye.x, eye.y, eye.z);
        set3(t, target.x, target.y, target.z);
        zdbg_world_pick_tag(TAG_STAGE_CAMERA);
        zdbg_world_sphere(t, 0.3f, RGBA(255, 255, 255, 255));
        zdbg_world_line(e, t, RGBA(255, 255, 255, 120));
        world_label(t, RGBA(255, 255, 255, 255), "%s", text("x1.world.camera_target"));
    }
}

/* ---- Skeletons ----
 *
 * An actor's joint matrices (jointMatrices, built by the joint producer every frame) are in the
 * world with the translation in row 3. A joint's parent is the matrix_index of its channel in
 * the skeleton file (actor->move), always a smaller index. */

static const struct JntStaticChannel *skeleton_channels(const Actor *a, int *count) {
    const JntHairIdSource *source = a->move;
    if (source == 0 || source->channel_limit == 0 || source->channel_limit > 512)
        return 0;
    *count = source->channel_limit;
    if (source->version >= 2) {
        const unsigned char *header = (const unsigned char *)&source->attribute_size;
        if (source->attribute_size <= 0 || source->attribute_size > 0x10000)
            return 0;
        return (const struct JntStaticChannel *)(header + source->attribute_size);
    }
    return (const struct JntStaticChannel *)&source->attribute_size;
}

/* The world place of joint j. The root (joint 0) is built from the actor's transform in the
 * world. The joints of the body, hair and marker ranges are kept relative to the root (the model
 * renderer places the model with the root), while the attach points of the last range, which
 * accessories and weapons take, are in the world already. */
static void joint_place(const Matrix4 *m, int j, int world_from, float out[3]) {
    const float *t = m[j][3];
    int k;
    if (j == 0 || j >= world_from) {
        set3(out, t[0], t[1], t[2]);
        return;
    }
    for (k = 0; k < 3; k++)
        out[k] = t[0] * m[0][0][k] + t[1] * m[0][1][k] + t[2] * m[0][2][k] + m[0][3][k];
}

static void emit_skeleton_parts(int numbers) {
    float centre[3];
    int has_centre = reference_point(centre);
    int i, j;

    for (i = 0; i < ACTOR_COUNT; i++) {
        const Actor *a = &x1_actor[i];
        const struct JntStaticChannel *channels;
        const Matrix4 *m;
        int count = 0, world_from;
        uint32_t colour;

        if (a->inUseId == 0 || a->parent != 0 || a->jointMatrices == 0 ||
            (channels = skeleton_channels(a, &count)) == 0)
            continue;
        m = a->jointMatrices;
        world_from = count - ((const JntHairIdSource *)a->move)->additional_secondary_count;
        /* Only actors near the player: a crowd of skeletons is unreadable. */
        if (has_centre) {
            float dx = m[0][3][0] - centre[0], dz = m[0][3][2] - centre[2];
            if (dx * dx + dz * dz > 40.0f * 40.0f)
                continue;
        }
        colour = RGBA(120, 255, 200, 220);
        for (j = 1; j < count; j++) {
            int parent = channels[j].matrix_index;
            float p[3], q[3];
            /* Marker joints (type 6) have no matrix of their own. */
            if (parent >= j || parent == 0xFFFF || channels[j].type == 6)
                continue;
            joint_place(m, j, world_from, p);
            zdbg_world_pick_tag((uint64_t)(i + 1) << 16 | (uint64_t)j);
            if (numbers) {
                world_label(p, j >= world_from ? RGBA(255, 220, 120, 230) : colour, "%d", j);
            } else {
                /* An attach point hangs from its body joint, which the same rule places. */
                joint_place(m, parent, world_from, q);
                zdbg_world_line(q, p, j >= world_from ? RGBA(255, 220, 120, 200) : colour);
            }
        }
    }
}

static void emit_skeletons(void *user) {
    (void)user;
    emit_skeleton_parts(0);
}

static void emit_joint_numbers(void *user) {
    (void)user;
    emit_skeleton_parts(1);
}

/* ---- Lights ----
 *
 * The scene's light set (the current studio's: an ambient colour and three parallel lights), the
 * global point lights, the point lights of characters and the characters lit by a floor light.
 * A parallel light is an arrow that comes from the direction the light comes from (its
 * direction points to the light, as the model renderer's lighting reads it) and ends at the
 * player, in a battle at the battle camera's target. */

#define TAG_LIGHT_PARALLEL (1ull << 32)
#define TAG_LIGHT_POINT (2ull << 32)
#define TAG_LIGHT_ACTOR (3ull << 32)

static uint32_t light_colour(float r, float g, float b) {
    float top = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (top <= 0.0f)
        return RGBA(90, 90, 90, 255);
    if (top < 1.0f)
        top = 1.0f;
    return RGBA((int)(r / top * 255.0f), (int)(g / top * 255.0f), (int)(b / top * 255.0f), 255);
}

static void emit_lights(void *user) {
    const StudioLight *light = x1_xglStudioGetLight2();
    float centre[3];
    int i, k;
    (void)user;

    if (reference_point(centre)) {
        float top[3];
        centre[1] += UP * (in_battle() ? 0.0f : 1.2f);
        for (i = 0; i < 3; i++) {
            const StudioLightEntry *e = &light->lights[i];
            float d[3], from[3], left[3], right[3], length;
            uint32_t colour;
            set3(d, e->direction.x, e->direction.y, e->direction.z);
            length = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (length <= 0.0f)
                continue;
            for (k = 0; k < 3; k++)
                d[k] /= length;
            colour = light_colour(e->color.x, e->color.y, e->color.z);
            zdbg_world_pick_tag(TAG_LIGHT_PARALLEL | (uint64_t)i);
            set3(from, centre[0] + d[0] * 3.0f, centre[1] + d[1] * 3.0f, centre[2] + d[2] * 3.0f);
            zdbg_world_line(from, centre, colour);
            /* The head, in the plane of the arrow and the vertical. */
            {
                float side[3] = {d[2], 0.0f, -d[0]};
                float n = sqrtf(side[0] * side[0] + side[2] * side[2]);
                if (n < 0.01f)
                    set3(side, 1.0f, 0.0f, 0.0f);
                else
                    set3(side, side[0] / n, 0.0f, side[2] / n);
                for (k = 0; k < 3; k++) {
                    left[k] = centre[k] + d[k] * 0.5f + side[k] * 0.2f;
                    right[k] = centre[k] + d[k] * 0.5f - side[k] * 0.2f;
                }
                zdbg_world_line(centre, left, colour);
                zdbg_world_line(centre, right, colour);
            }
            world_label(from, colour, "%s %d (%.2f %.2f %.2f)", text("x1.world.light"), i + 1, e->color.x, e->color.y,
                        e->color.z);
        }
        set3(top, centre[0], centre[1] + UP * 0.6f, centre[2]);
        world_label(top, light_colour(light->ambient_color.x, light->ambient_color.y, light->ambient_color.z),
                    "%s (%.2f %.2f %.2f)", text("x1.world.ambient"), light->ambient_color.x, light->ambient_color.y,
                    light->ambient_color.z);
    }
    for (i = 0; i < 3; i++) {
        Vector4 position, color;
        float at[3];
        int on = x1_nmlModelGetGlobalPointLight((unsigned int)i, &position, &color);
        if (!on && color.x == 0.0f && color.y == 0.0f && color.z == 0.0f)
            continue;
        set3(at, position.x, position.y, position.z);
        zdbg_world_pick_tag(TAG_LIGHT_POINT | (uint64_t)i);
        zdbg_world_sphere(at, 0.3f, light_colour(color.x, color.y, color.z));
        world_label(at, light_colour(color.x, color.y, color.z), "%s %d", text("x1.world.point_light"), i);
    }
    for (i = 0; i < ACTOR_COUNT; i++) {
        const Actor *a = &x1_actor[i];
        if (a->inUseId == 0)
            continue;
        if (a->drawEnv.flags & 0x20) {
            for (k = 0; k < 3; k++) {
                const float *c = a->drawEnv.lightColor[k];
                float at[3];
                if (c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f)
                    continue;
                set3(at, a->drawEnv.lightPosition[k][0], a->drawEnv.lightPosition[k][1],
                     a->drawEnv.lightPosition[k][2]);
                zdbg_world_pick_tag(TAG_LIGHT_ACTOR | (uint64_t)(i * 4 + k));
                zdbg_world_sphere(at, 0.2f, light_colour(c[0], c[1], c[2]));
                world_label(at, light_colour(c[0], c[1], c[2]), "%s %d.%d", text("x1.world.point_light"), i, k);
            }
        }
        if (a->parent == 0 && (a->flags & 0x8000) && a->unmodeled_92[0] != 0) {
            float at[3];
            const StudioLight *set = &x1_GameIdLight[(a->unmodeled_92[0] - 1) & 15];
            set3(at, a->position.x, a->position.y + UP * 1.9f, a->position.z);
            world_label(at, light_colour(set->lights[0].color.x, set->lights[0].color.y, set->lights[0].color.z),
                        "%s %d", text("x1.world.floor_light"), a->unmodeled_92[0]);
        }
    }
}

/* ---- Scripts on characters ----
 *
 * How the script machine ties a thread to an actor, read without changing anything:
 * - an actor made for a script object (Chr, Unit) keeps that object in java_object, and the
 *   object's own thread (JThread.object) runs its methods: the character's thread;
 * - a thread that waits for an actor (JTHREAD_waitFor: the actor's busy flag 0x2 clear, which a
 *   move or a motion sets, or the actor's signal) keeps the actor in wait_target.
 * Other natives (Chr.move, Chr.setMotion and the rest) act on an actor through their argument
 * and leave no trace in the thread once they return, so a scene thread that moves a character
 * without waiting for it is not seen here. */

static const char *short_class(const char *name) {
    const char *slash = strrchr(name, '/');
    return slash ? slash + 1 : name;
}

static void thread_name(const JThread *thread, char *out, size_t size) {
    const JavaMethod *method = x1_script_debug_current_method(thread, 0);
    const char *object_class = x1_script_debug_object_class(thread);
    snprintf(out, size, "%s.%s", short_class(strcmp(object_class, "?") ? object_class : x1_script_debug_class_name(method)),
             x1_script_debug_method_name(method));
}

/* What a thread does now, in a few words. */
static void thread_wait(const JThread *thread, char *out, size_t size) {
    unsigned int flags = thread->flags;
    int kind = thread->wait_kind & JTHREAD_WAIT_KIND_MASK;

    if (flags & JTHREAD_FLAG_FAULTED)
        snprintf(out, size, "%s", text("x1.world.script.faulted"));
    else if (flags & JTHREAD_FLAG_DONE)
        snprintf(out, size, "%s", text("x1.world.script.done"));
    else if (!(flags & JTHREAD_FLAG_RUNNABLE))
        snprintf(out, size, "%s", text("x1.world.script.idle"));
    else if (!(flags & JTHREAD_FLAGS_BUSY))
        snprintf(out, size, "%s", text("x1.world.script.running"));
    else {
        switch (kind) {
        case JTHREAD_WAIT_FRAMES: {
            int left = thread->wait_parameter - thread->wait_target.elapsed_frames;
            snprintf(out, size, "%s %d", text("x1.world.script.timer"), left > 0 ? left : 0);
            break;
        }
        case JTHREAD_WAIT_THREAD: snprintf(out, size, "%s", text("x1.world.script.wait_thread")); break;
        case JTHREAD_WAIT_COMPONENT: snprintf(out, size, "%s", text("x1.world.script.wait_window")); break;
        case JTHREAD_WAIT_ACTOR_IDLE:
        case JTHREAD_WAIT_ACTOR_IDLE_2: {
            const Actor *a = thread->wait_target.object;
            int n = a ? (int)(a - x1_actor) : -1;
            snprintf(out, size, "%s %d", text("x1.world.script.wait_actor"), n >= 0 && n < ACTOR_COUNT ? n : -1);
            break;
        }
        case JTHREAD_WAIT_SIGNAL: {
            const Actor *a = thread->wait_target.object;
            int n = a ? (int)(a - x1_actor) : -1;
            snprintf(out, size, "%s %d = %d", text("x1.world.script.wait_signal"), n >= 0 && n < ACTOR_COUNT ? n : -1,
                     thread->wait_parameter);
            break;
        }
        case JTHREAD_WAIT_GAME: snprintf(out, size, "%s", text("x1.world.script.wait_game")); break;
        default: {
            /* A native call that has not returned yet (a window, a move that the native waits
             * for itself): the call it is in. */
            int depth = thread->frame_depth;
            if (depth > 0 && depth <= thread->frame_limit && thread->frames[depth - 1].callee != 0)
                snprintf(out, size, "%s %s.%s", text("x1.world.script.in_call"),
                         short_class(x1_script_debug_class_name(thread->frames[depth - 1].callee)),
                         x1_script_debug_method_name(thread->frames[depth - 1].callee));
            else
                snprintf(out, size, "%s", text("x1.world.script.waiting"));
            break;
        }
        }
    }
}

static int waits_for_actor(const JThread *thread, const Actor *a) {
    int kind = thread->wait_kind & JTHREAD_WAIT_KIND_MASK;
    return (thread->flags & JTHREAD_FLAG_RUNNABLE) && (thread->flags & JTHREAD_FLAGS_BUSY) &&
           (kind == JTHREAD_WAIT_ACTOR_IDLE || kind == JTHREAD_WAIT_ACTOR_IDLE_2 || kind == JTHREAD_WAIT_SIGNAL) &&
           thread->wait_target.object == a;
}

/* The threads tied to an actor (at most two), as "Class.method: what it does | ...". Returns how
 * many, and sets *own when one of them is the character's own thread. */
static int actor_scripts(const Actor *a, char *line, size_t size, int *own) {
    const JThread *thread;
    char name[96], wait[64];
    size_t used = 0;
    int ties = 0;

    line[0] = 0;
    *own = 0;
    for (thread = x1_script_debug_first_thread(); thread != 0 && ties < 2; thread = x1_script_debug_next_thread(thread)) {
        int mine = a->java_object != 0 && thread->object == a->java_object;
        if (!mine && !waits_for_actor(thread, a))
            continue;
        if (mine && !(thread->flags & JTHREAD_FLAG_RUNNABLE) && !(thread->flags & JTHREAD_FLAG_FAULTED))
            continue; /* the character's thread with nothing to run */
        *own |= mine;
        thread_name(thread, name, sizeof(name));
        thread_wait(thread, wait, sizeof(wait));
        used += (size_t)snprintf(line + used, used < size ? size - used : 0, "%s%s: %s", ties ? " | " : "", name, wait);
        if (used >= size)
            used = size - 1;
        ties++;
    }
    return ties;
}

static void emit_script_actors(void *user) {
    int i;
    (void)user;
    for (i = 0; i < ACTOR_COUNT; i++) {
        const Actor *a = &x1_actor[i];
        char line[200];
        int ties, own;
        float at[3], label[3];
        uint32_t colour;

        if (a->inUseId == 0 || a->parent != 0)
            continue;
        ties = actor_scripts(a, line, sizeof(line), &own);
        zdbg_world_pick_tag((uint64_t)i + 1);
        set3(at, a->position.x, a->position.y, a->position.z);
        set3(label, at[0], at[1] + UP * 1.9f, at[2]);
        if (a == x1_GameLoopState.controlled_actor) {
            int held = x1_GameLoopState.kind != GAME_MODE_CF_MAIN ||
                       (x1_GameLoopState.flags & GAME_FLAG_ENTERED_SCRIPT) ||
                       (x1_GameLoopState.flags_wide & (GAME_FLAG_NO_TALK_POINT | GAME_FLAG_ACTOR_HOLD));
            colour = held ? RGBA(255, 140, 60, 255) : RGBA(120, 255, 120, 255);
            zdbg_world_circle(at, 0.5f, 1, colour);
            if (ties)
                world_label(label, colour, "%s: %s", text(held ? "x1.world.script.held" : "x1.world.script.free"), line);
            else
                world_label(label, colour, "%s", text(held ? "x1.world.script.held" : "x1.world.script.free"));
            continue;
        }
        if (!ties)
            continue;
        colour = own ? RGBA(255, 200, 80, 255) : RGBA(255, 140, 60, 255);
        zdbg_world_circle(at, 0.5f, 1, colour);
        world_label(label, colour, "%s", line);
    }
}

/* ---- The panel's note on the original's own drawing ---- */

static int run_label_range(void *user, const int *values, const char *const *texts, char *result, size_t size) {
    char number[16];
    const char *args[1] = {number};
    (void)user;
    (void)texts;
    sLabelRange = values[0];
    snprintf(number, sizeof(number), "%d", values[0]);
    x1_debug_result(result, size, values[0] > 0 ? "x1.world.label_range.done" : "x1.world.label_range.all", args, 1);
    return Z_OK;
}

/* Writes what every layer gives now to the log, also for layers that are off: for checks from
 * the command line. Reads only. */
static int run_measure(void *user, const int *values, const char *const *texts, char *result, size_t size) {
    int channel = zlog_channel("x1"), i, count = zdbg_world_layer_count();
    (void)user;
    (void)values;
    (void)texts;
    for (i = 0; i < count; i++) {
        const char *id = 0;
        bool on = false;
        ZdbgWorldStats last, now;
        if (!zdbg_world_layer_info(i, &id, &on, &last) || id == 0 || strncmp(id, "x1.", 3) != 0)
            continue;
        memset(&now, 0, sizeof(now));
        if (zdbg_world_layer_measure(id, &now) == Z_OK)
            zlog_write(channel, ZLOG_INFO, "world layer %s: %d shapes, %d in view, %d labels", id, now.submitted,
                       now.drawn, now.labels);
        else
            zlog_write(channel, ZLOG_INFO, "world layer %s: unavailable now", id);
    }
    snprintf(result, size, "%d layers measured", count);
    return Z_OK;
}

/* Writes to the log where an actor is in the game picture, at its feet and at its chest (0.9 above
 * its position): for checks of the pick tool from the command line. slot -1 is the player in a
 * field and the first party unit in a battle. Reads only. */
static int run_actor_pixel(void *user, const int *values, const char *const *texts, char *result, size_t size) {
    int slot = values[0];
    const Actor *a;
    float feet[3], chest[3], p[2], q[2];
    (void)user;
    (void)texts;
    if (slot < 0) {
        a = x1_GameLoopState.controlled_actor;
        if (in_battle()) {
            BattleUnit *unit = x1_unitPtrGet(0);
            a = unit != 0 ? unit->x1_actor : 0;
        }
        slot = a != 0 ? (int)(a - x1_actor) : -1;
    }
    if (slot < 0 || slot >= ACTOR_COUNT || x1_actor[slot].inUseId == 0) {
        snprintf(result, size, "no actor");
        return Z_ERROR_NOT_FOUND;
    }
    a = &x1_actor[slot];
    set3(feet, a->position.x, a->position.y, a->position.z);
    set3(chest, a->position.x, a->position.y + UP * 0.9f, a->position.z);
    if (!zdbg_world_project(feet, p) || !zdbg_world_project(chest, q)) {
        snprintf(result, size, "actor %d is not in view", slot);
        return Z_ERROR_RANGE;
    }
    zlog_write(zlog_channel("x1"), ZLOG_INFO, "actor %d id %04x at %.3f %.3f %.3f: feet at pixel %.0f %.0f, chest at pixel %.0f %.0f",
               slot, (unsigned int)(unsigned short)a->inUseId, feet[0], feet[1], feet[2], p[0], p[1], q[0], q[1]);
    snprintf(result, size, "actor %d: chest at pixel %.0f %.0f", slot, q[0], q[1]);
    return Z_OK;
}

static void panel_extra(void *user) {
    char line[160];
    int range = sLabelRange;
    (void)user;
    if (zdbg_input_int(text("x1.world.label_range"), &range)) {
        char request[64];
        snprintf(request, sizeof(request), "x1.world_label_range metres=%d", range < 0 ? 0 : range > 1000 ? 1000 : range);
        zdbg_action_request(request);
    }
    zdbg_tooltip(text("x1.world.label_range.help"));
    zdbg_text_wrapped("%s", text("x1.world.original"));
    snprintf(line, sizeof(line), "%s: %s, %s: %s, %s: %s", text("x1.debug.display.collision"),
             text(x1_collflg ? "x1.world.on" : "x1.world.off"), text("x1.debug.display.objects"),
             text(x1_dispflg ? "x1.world.on" : "x1.world.off"), text("x1.debug.display.shots"),
             text(x1_lineflg ? "x1.world.on" : "x1.world.off"));
    zdbg_text_wrapped("%s", line);
    if (zdbg_game_changes_allowed()) {
        if (zdbg_button(text("x1.world.open_original")))
            zdbg_action_request("base.panel panel=x1.collision open=1");
    } else {
        zdbg_text_state(ZDBG_STATE_INACTIVE, "%s", text("x1.world.original_needs_tools"));
    }
}

int x1_debug_world_exit_text(int event, int number, char *out, size_t size) {
    const SceneExits *exits = scene_exits();
    if (size == 0)
        return 0;
    out[0] = 0;
    if (!exits->found || number < 0 || number >= (event ? EVENT_PAIRS : FLOOR_SCRIPTS))
        return 0;
    exits_text(event ? &exits->kick[number] : &exits->entered[number], out, size);
    return out[0] != 0;
}

int x1_debug_world_has_exit(int event, int number) {
    const SceneExits *exits = scene_exits();
    return exits->found && number >= 0 && number < (event ? EVENT_PAIRS : FLOOR_SCRIPTS) &&
           (event ? exits->kick[number].count : exits->entered[number].count) > 0;
}

/* ---- What a picked shape is (zdbg_world_pick, the pick tool) ----
 *
 * Each layer tags its shapes with zdbg_world_pick_tag, and these turn a tag back into a sentence,
 * reading the same records again. */

static void say(char *out, size_t size, const char *key, const char *a, const char *b, const char *c, const char *d) {
    const char *args[4] = {a, b, c, d};
    zstr_format(out, size, key, args, d ? 4 : c ? 3 : b ? 2 : a ? 1 : 0);
}

/* Appends a line to a text of several lines. */
static void add_line(char *out, size_t size, const char *line) {
    size_t used = strlen(out);
    if (line[0] == 0 || used + 2 >= size)
        return;
    snprintf(out + used, size - used, "%s%s", used ? "\n" : "", line);
}

static void point_text(const float p[3], char *out, size_t size) {
    snprintf(out, size, "%.2f %.2f %.2f", p[0], p[1], p[2]);
}

/* The floor kinds of a walk floor attribute, as the walk mesh layer colours them. */
static void floor_words(unsigned long long attribute, char *out, size_t size) {
    unsigned int low = (unsigned int)attribute;
    int n = floor_script_of(attribute);
    char number[16], where[96];
    out[0] = 0;
    if (low & 7)
        add_line(out, size, text("x1.pick.floor.wall"));
    if (n) {
        char line[160];
        snprintf(number, sizeof(number), "%d", n - 1);
        if (x1_debug_world_exit_text(0, n - 1, where, sizeof(where)))
            say(line, sizeof(line), "x1.pick.floor.script_to", number, where, 0, 0);
        else
            say(line, sizeof(line), "x1.pick.floor.script", number, 0, 0, 0);
        add_line(out, size, line);
    }
    if ((low & 0x00300000) != 0 && (low & CAMERA_ZONE_SELECT) == 0)
        add_line(out, size, text("x1.pick.floor.ladder"));
    if ((low & 0x0f000000) != 0 && (low & CAMERA_ZONE_SELECT) == 0)
        add_line(out, size, text("x1.pick.floor.conveyor"));
    if (low & 0x10)
        add_line(out, size, text("x1.pick.floor.walk_only"));
    if ((low & 0xe000) == 0x4000)
        add_line(out, size, text("x1.pick.floor.height"));
    if ((low & 0x8000) && (low & 0x0f00))
        add_line(out, size, text("x1.pick.floor.footstep"));
    if (out[0] == 0)
        add_line(out, size, text("x1.pick.floor.plain"));
    /* One line: the kinds joined by commas. */
    for (char *c = out; *c; c++) {
        if (*c == '\n')
            *c = ',';
    }
}

typedef struct FindTriangle {
    int index;
    int found;
    UnduDebugTriangle triangle;
} FindTriangle;

static void find_triangle(void *user, const UnduDebugTriangle *t) {
    FindTriangle *f = user;
    if (!f->found && t->index == f->index) {
        f->found = 1;
        f->triangle = *t;
    }
}

static void describe_walk(void *user, uint64_t tag, char *out, size_t size) {
    int mesh_number = (int)(tag >> 32) - 1, index = (int)(tag & 0xffffffffu) - 1;
    const LayoutHeader *mesh = x1_UnduDataGetHeader(LIST_WALK, UNDU_HEADER_DIRECT + (unsigned int)mesh_number);
    FindTriangle f;
    char a[16], b[16], c[24], d[200], line[300];
    int edge;
    (void)user;
    out[0] = 0;
    if (mesh_number < 0 || mesh == 0)
        return;
    memset(&f, 0, sizeof(f));
    f.index = index;
    x1_UnduDebugMesh(mesh, find_triangle, &f);
    if (!f.found)
        return;
    snprintf(a, sizeof(a), "%d", mesh_number);
    snprintf(b, sizeof(b), "%d", index);
    snprintf(c, sizeof(c), "0x%llx", f.triangle.attribute);
    floor_words(f.triangle.attribute, d, sizeof(d));
    say(line, sizeof(line), mesh == player_floor() ? "x1.pick.walk_player" : "x1.pick.walk", a, b, c, d);
    add_line(out, size, line);
    /* The edges: open, or the neighbour's attribute. */
    d[0] = 0;
    for (edge = 0; edge < 3; edge++) {
        size_t used = strlen(d);
        if (f.triangle.open & (1 << edge))
            snprintf(d + used, sizeof(d) - used, "%s%s", edge ? ", " : "", text("x1.pick.edge_open"));
        else
            snprintf(d + used, sizeof(d) - used, "%s0x%llx", edge ? ", " : "", f.triangle.neighbor_attribute[edge]);
    }
    say(line, sizeof(line), "x1.pick.edges", d, 0, 0, 0);
    add_line(out, size, line);
}

static void describe_zone(void *user, uint64_t tag, char *out, size_t size) {
    int zone = (int)tag - 1;
    char a[16];
    (void)user;
    if (zone == CAMERA_ZONE_KEEP) {
        say(out, size, "x1.pick.zone_keep", 0, 0, 0, 0);
        return;
    }
    snprintf(a, sizeof(a), "%d", zone);
    say(out, size, zone == x1_GameLoopState.camera_index ? "x1.pick.zone_now" : "x1.pick.zone", a, 0, 0, 0);
}

static void describe_trigger(void *user, uint64_t tag, char *out, size_t size) {
    int n = (int)(tag & 0xffffffffu);
    char a[16], where[96], line[200];
    (void)user;
    out[0] = 0;
    snprintf(a, sizeof(a), "%d", (tag & ~0xffffffffull) == TAG_AREA ? n - 1 : n);
    if ((tag & ~0xffffffffull) == TAG_AREA) {
        say(line, sizeof(line), "x1.pick.area", a, 0, 0, 0);
        add_line(out, size, line);
        if (x1_debug_world_exit_text(0, n - 1, where, sizeof(where))) {
            say(line, sizeof(line), "x1.pick.goes_to", where, 0, 0, 0);
            add_line(out, size, line);
        }
    } else if ((tag & ~0xffffffffull) == TAG_EVENT) {
        const LayoutHeader *first = x1_UnduDataGetHeader(LIST_EVENTS, (unsigned int)(n * 2));
        int kind = first ? x1_Get_LocaterType_Angle(first->locator.w) : 0;
        if (kind < 0 || kind > 7)
            kind = 0;
        say(line, sizeof(line), "x1.pick.event", a, text(kKindKeys[kind]), 0, 0);
        add_line(out, size, line);
        if (x1_debug_world_exit_text(1, n, where, sizeof(where))) {
            say(line, sizeof(line), "x1.pick.goes_to", where, 0, 0, 0);
            add_line(out, size, line);
        }
    } else if ((tag & ~0xffffffffull) == TAG_ENTRANCE) {
        const LayoutHeader *locator = x1_UnduDataGetHeader(LIST_ENTRANCES, UNDU_HEADER_DIRECT + (unsigned int)n);
        float at[3];
        char b[48], c[16];
        if (locator == 0)
            return;
        set3(at, locator->locator.x, locator->locator.y, locator->locator.z);
        point_text(at, b, sizeof(b));
        snprintf(c, sizeof(c), "%.0f", locator->locator.w * 57.29578f);
        say(line, sizeof(line), n == x1_GameLoopState.entrance ? "x1.pick.entrance_used" : "x1.pick.entrance", a, b,
            c, 0);
        add_line(out, size, line);
    }
}

void x1_debug_world_actor_text(int slot, char *out, size_t size) {
    const Actor *a;
    char number[16], id[16], line[300], where[48], facing[16], scripts[200];
    const char *kind;
    int i, own;

    if (size == 0)
        return;
    out[0] = 0;
    if (slot < 0 || slot >= ACTOR_COUNT)
        return;
    a = &x1_actor[slot];
    snprintf(number, sizeof(number), "%d", slot);
    snprintf(id, sizeof(id), "%04x", (unsigned int)(unsigned short)a->inUseId);
    if (a->inUseId == 0) {
        say(out, size, "x1.pick.actor_free", number, 0, 0, 0);
        return;
    }
    if (a->parent != 0) {
        int parent = (int)(a->parent - x1_actor);
        char of[16];
        snprintf(of, sizeof(of), "%d", parent);
        say(line, sizeof(line), a->kind == 1 ? "x1.pick.actor_face" : "x1.pick.actor_bound", number, id, of, 0);
        add_line(out, size, line);
        a = a->parent;
    } else {
        /* The classes of the Characters layer's colours. */
        if (a == x1_GameLoopState.controlled_actor)
            kind = "x1.pick.class.player";
        else if (a->kind == 1)
            kind = "x1.pick.class.party";
        else if ((a->inUseId & ID_CLASS_MASK) == 0)
            kind = "x1.pick.class.person";
        else if ((a->inUseId & ID_CLASS_MASK) == 0x4000)
            kind = "x1.pick.class.enemy";
        else
            kind = "x1.pick.class.other";
        say(line, sizeof(line), "x1.pick.actor", number, id, text(kind), 0);
        add_line(out, size, line);
    }
    {
        float at[3];
        set3(at, a->position.x, a->position.y, a->position.z);
        point_text(at, where, sizeof(where));
        snprintf(facing, sizeof(facing), "%.0f", a->rotation.y * 57.29578f);
        say(line, sizeof(line), "x1.pick.position", where, facing, 0, 0);
        add_line(out, size, line);
    }
    if (in_battle()) {
        for (i = 0; i < 8; i++) {
            BattleUnit *unit = x1_unitPtrGet(i);
            const CalcUnitParam *up;
            char u[16], position[16];
            if (unit == 0 || unit->work == 0 || unit->x1_actor != a)
                continue;
            up = x1_calcUPGet(unit);
            snprintf(u, sizeof(u), "%d", i);
            snprintf(position, sizeof(position), "%d", up ? up->posId : -1);
            say(line, sizeof(line), "x1.pick.battle_unit", u,
                text((unit->work->flags & ACTOR_FLAG_ENEMY) ? "x1.world.enemy" : "x1.world.party"), position, 0);
            add_line(out, size, line);
        }
    }
    if (actor_scripts(a, scripts, sizeof(scripts), &own))
        say(line, sizeof(line), "x1.pick.scripts", scripts, 0, 0, 0);
    else
        say(line, sizeof(line), "x1.pick.no_script", 0, 0, 0, 0);
    add_line(out, size, line);
}

static void describe_actor(void *user, uint64_t tag, char *out, size_t size) {
    (void)user;
    x1_debug_world_actor_text((int)tag - 1, out, size);
}

static void describe_region(void (*name)(int, char *, size_t), uint64_t tag, char *out, size_t size) {
    out[0] = 0;
    if (tag == 0)
        return;
    name((int)tag, out, size);
}

static void describe_ground(void *user, uint64_t tag, char *out, size_t size) {
    (void)user;
    describe_region(ground_name, tag, out, size);
}

static void describe_footstep(void *user, uint64_t tag, char *out, size_t size) {
    (void)user;
    describe_region(footstep_name, tag, out, size);
}

static void describe_floor_light(void *user, uint64_t tag, char *out, size_t size) {
    (void)user;
    describe_region(floor_light_name, tag, out, size);
}

static void describe_placement(void *user, uint64_t tag, char *out, size_t size) {
    static const unsigned int lists[3] = {0x204, 0x205, 0x206};
    int g = (int)(tag >> 16) - 1, i = (int)(tag & 0xffff) - 1;
    const LayoutHeader *locator;
    char a[16], b[48];
    float at[3];
    (void)user;
    out[0] = 0;
    if (g < 0 || g > 2 || i < 0 || (locator = x1_UnduDataGetHeader(lists[g], UNDU_HEADER_DIRECT + (unsigned int)i)) == 0)
        return;
    snprintf(a, sizeof(a), "%d:%d", (int)(lists[g] & 0xff), i);
    set3(at, locator->locator.x, locator->locator.y, locator->locator.z);
    point_text(at, b, sizeof(b));
    say(out, size, "x1.pick.place", text(g == 2 ? "x1.world.place_effect" : "x1.world.place_character"), a, b, 0);
}

static void describe_light(void *user, uint64_t tag, char *out, size_t size) {
    int n = (int)(tag & 0xffffffffu);
    char a[16], b[64], c[64];
    (void)user;
    out[0] = 0;
    if ((tag & ~0xffffffffull) == TAG_LIGHT_PARALLEL && n >= 0 && n < 3) {
        const StudioLightEntry *e = &x1_xglStudioGetLight2()->lights[n];
        snprintf(a, sizeof(a), "%d", n + 1);
        snprintf(b, sizeof(b), "%.2f %.2f %.2f", e->color.x, e->color.y, e->color.z);
        snprintf(c, sizeof(c), "%.2f %.2f %.2f", e->direction.x, e->direction.y, e->direction.z);
        say(out, size, "x1.pick.light", a, b, c, 0);
    } else if ((tag & ~0xffffffffull) == TAG_LIGHT_POINT) {
        Vector4 position, color;
        x1_nmlModelGetGlobalPointLight((unsigned int)n, &position, &color);
        snprintf(a, sizeof(a), "%d", n);
        snprintf(b, sizeof(b), "%.2f %.2f %.2f", color.x, color.y, color.z);
        say(out, size, "x1.pick.point_light", a, b, 0, 0);
    } else if ((tag & ~0xffffffffull) == TAG_LIGHT_ACTOR && n / 4 < ACTOR_COUNT) {
        const float *colour = x1_actor[n / 4].drawEnv.lightColor[n % 4 < 3 ? n % 4 : 0];
        snprintf(a, sizeof(a), "%d", n / 4);
        snprintf(b, sizeof(b), "%d", n % 4);
        snprintf(c, sizeof(c), "%.2f %.2f %.2f", colour[0], colour[1], colour[2]);
        say(out, size, "x1.pick.actor_light", a, b, c, 0);
    }
}

static void describe_joint(void *user, uint64_t tag, char *out, size_t size) {
    char a[16], b[16];
    (void)user;
    snprintf(a, sizeof(a), "%d", (int)(tag >> 16) - 1);
    snprintf(b, sizeof(b), "%d", (int)(tag & 0xffff));
    say(out, size, "x1.pick.joint", b, a, 0, 0);
}

static void describe_battle_unit(void *user, uint64_t tag, char *out, size_t size) {
    BattleUnit *unit = x1_unitPtrGet((int)tag - 1);
    (void)user;
    out[0] = 0;
    if (unit == 0 || unit->x1_actor == 0)
        return;
    x1_debug_world_actor_text((int)(unit->x1_actor - x1_actor), out, size);
}

static void describe_stage(void *user, uint64_t tag, char *out, size_t size) {
    (void)user;
    if ((tag & ~0xffffffffull) == TAG_STAGE_CAMERA) {
        say(out, size, "x1.pick.camera_target", 0, 0, 0, 0);
    } else {
        int i = (int)(tag & 0xffff), side = (int)((tag >> 16) & 1);
        char a[16], b[16];
        snprintf(a, sizeof(a), "%d", side ? -i : i);
        snprintf(b, sizeof(b), "%d", x1_dataPosLineGet(i));
        say(out, size, "x1.pick.battle_position", a, b, text(side ? "x1.world.enemy" : "x1.world.party"), 0);
    }
}

/* ---- Registration ---- */

typedef void (*Describe)(void *user, uint64_t tag, char *out, size_t size);

static void add_layer_when(const char *id, const char *key, void (*emit)(void *), const char *(*unavailable)(void *),
                           Describe describe);

static void add_layer(const char *id, const char *key, void (*emit)(void *), Describe describe) {
    add_layer_when(id, key, emit, need_field, describe);
}

static void add_layer_when(const char *id, const char *key, void (*emit)(void *), const char *(*unavailable)(void *),
                           Describe describe) {
    ZdbgWorldLayerDesc d;
    char title[64], help[64];
    memset(&d, 0, sizeof(d));
    snprintf(title, sizeof(title), "x1.world.%s.title", key);
    snprintf(help, sizeof(help), "x1.world.%s.help", key);
    d.id = id;
    d.title_key = title;
    d.help_key = help;
    d.emit = emit;
    d.unavailable = unavailable;
    d.describe = describe;
    zdbg_add_world_layer(&d);
}

void x1_debug_world_register(void) {
    zdbg_world_set_view_source(view_source, 0);
    add_layer("x1.walk_mesh", "walk_mesh", emit_walk, describe_walk);
    add_layer("x1.camera_zones", "camera_zones", emit_camera_zones, describe_zone);
    add_layer("x1.triggers", "triggers", emit_triggers, describe_trigger);
    add_layer("x1.entrances", "entrances", emit_entrances, describe_trigger);
    add_layer_when("x1.actors", "actors", emit_actors, need_world, describe_actor);
    add_layer("x1.npc_ground", "npc_ground", emit_npc_ground, describe_ground);
    add_layer("x1.enemy_ground", "enemy_ground", emit_enemy_ground, describe_ground);
    add_layer("x1.footsteps", "footsteps", emit_footsteps, describe_footstep);
    add_layer("x1.floor_lights", "floor_lights", emit_floor_lights, describe_floor_light);
    add_layer("x1.placements", "placements", emit_placements, describe_placement);
    add_layer_when("x1.lights", "lights", emit_lights, need_world, describe_light);
    add_layer_when("x1.skeletons", "skeletons", emit_skeletons, need_world, describe_joint);
    add_layer_when("x1.joint_numbers", "joint_numbers", emit_joint_numbers, need_world, describe_joint);
    add_layer_when("x1.script_actors", "script_actors", emit_script_actors, need_world, describe_actor);
    add_layer_when("x1.battle_units", "battle_units", emit_battle_units, need_battle, describe_battle_unit);
    add_layer_when("x1.battle_stage", "battle_stage", emit_battle_stage, need_battle, describe_stage);
    {
        static const ZdbgParam range[] = {{"metres", ZDBG_PARAM_INT, 0, 1000, 30, 0}};
        ZdbgActionDesc a;
        memset(&a, 0, sizeof(a));
        a.id = "x1.world_label_range";
        a.label_key = "x1.world.action.label_range";
        a.help_key = "x1.world.action.label_range.help";
        a.audience = ZDBG_FOR_TESTER;
        a.params = range;
        a.param_count = 1;
        a.safe_point = ZDBG_AT_ANY_FRAME;
        a.run = run_label_range;
        zdbg_add_action(&a);
        memset(&a, 0, sizeof(a));
        a.id = "x1.world_measure";
        a.label_key = "Write what each world layer gives to the log";
        a.audience = ZDBG_FOR_DEVELOPER;
        a.safe_point = ZDBG_AT_ANY_FRAME;
        a.run = run_measure;
        zdbg_add_action(&a);
        {
            static const ZdbgParam slot[] = {{"slot", ZDBG_PARAM_INT, -1, ACTOR_COUNT - 1, -1, 0}};
            memset(&a, 0, sizeof(a));
            a.id = "x1.actor_pixel";
            a.label_key = "Write where an actor is in the game picture to the log";
            a.audience = ZDBG_FOR_DEVELOPER;
            a.params = slot;
            a.param_count = 1;
            a.safe_point = ZDBG_AT_ANY_FRAME;
            a.run = run_actor_pixel;
            zdbg_add_action(&a);
        }
    }
    zdbg_world_set_panel_extra(panel_extra, 0);
    zdbg_add_layout("tester", 0, "base.world");
}
