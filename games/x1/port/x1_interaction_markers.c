#include "x1_interaction_markers.h"

#include "main/Undulate.h"
#include "main/act_1.h"
#include "main/field_interactions.h"
#include "main/game.h"
#include "main/game_radar.h"
#include "main/game_camera.h"
#include "main/game_loop_state.h"
#include "main/init_uwamono_sys.h"
#include "main/xgl_studio.h"
#include "main/xgl_thread.h"
#include "x1_autosave.h"
#include "x1_debug_content.h"
#include "x1_field_screens.h"
#include "x1_nml.h"

#include "engine/zgs_vec.h"
#include "zohar/zr.h"

#include <math.h>

#define INTERACTION_MARKER_LIMIT 16
#define INTERACTION_RADIUS 8.0f
#define INTERACTION_FLOOR_TOLERANCE 2.0f
#define INTERACTION_MARKER_MODE 5
#define INTERACTION_EXIT_AREAS 31

enum MarkerKind { MARK_ACTION, MARK_PASSAGE };

typedef struct InteractionMarker {
    ZgsVecScreenPoint screen;
    float distance;
    enum MarkerKind kind;
} InteractionMarker;

typedef struct MarkerFrame {
    int count;
    InteractionMarker markers[INTERACTION_MARKER_LIMIT];
} MarkerFrame;

typedef struct MarkerView {
    const StudioCamera *camera;
    const Vector4 *player;
    int half_width;
    MarkerFrame *frame;
} MarkerView;

typedef struct ExitCandidate {
    float distance;
    Vector4 position;
} ExitCandidate;

extern Actor x1_actor[ACTOR_COUNT];
extern MapUnitRecord x1_MapUnit[MAP_UNIT_COUNT];
extern void x1_nmlModelDirectDraw(int mode, void (*draw)(void *user), void *user);

static bool enabled;

void x1_interaction_markers_init(ZfsSystem *files) {
    int priority;
    enabled = files && zfs_mount_priority(files, "zohar\\x1\\interaction-markers.txt", &priority) &&
              priority >= ZFS_OVERRIDE_PRIORITY;
}

static float distance_xz(const Vector4 *a, const Vector4 *b) {
    const float x = a->x - b->x;
    const float z = a->z - b->z;
    return x * x + z * z;
}

static void add_marker(MarkerView *view, Vector4 position, float height, float stand_off, enum MarkerKind kind) {
    const float distance = distance_xz(&position, view->player);
    MarkerFrame *frame = view->frame;
    int slot = frame->count;
    ZgsVecScreenPoint screen;

    if (!isfinite(distance) || !isfinite(position.y) || !isfinite(view->player->y) ||
        distance > INTERACTION_RADIUS * INTERACTION_RADIUS ||
        fabsf(position.y - view->player->y) > INTERACTION_FLOOR_TOLERANCE)
        return;

    /* Put the badge just in front of a door's panel and keep the world's depth test enabled. */
    if (stand_off > 0.0f && distance > stand_off * stand_off) {
        const float fraction = stand_off / sqrtf(distance);
        position.x += (view->player->x - position.x) * fraction;
        position.z += (view->player->z - position.z) * fraction;
    }
    position.y += height;
    position.w = 1.0f;
    screen = zgs_vec_matrix_project(view->camera->viewMatrix, position, view->camera->screenScale,
                                    view->camera->screenOffset);
    if (!(screen.w > 0.0f) || screen.z <= 0 || screen.z > 0xffffff || screen.x < (2048 - view->half_width + 14) * 16 ||
        screen.x > (2048 + view->half_width - 14) * 16 || screen.y < X1_SCREEN_ORIGIN_Y + 18 * 16 ||
        screen.y > X1_SCREEN_ORIGIN_Y + (ZR_GAME_HEIGHT - 18) * 16)
        return;

    x1_radar_avoid_minimap(&screen.x, &screen.y);
    const float phase = (float)(x1_xglStepLogicFrame() % 48) + x1_StepPhase;
    screen.y -= (int)(48.0f * sinf(phase * (6.2831853f / 48.0f)));

    for (int i = 0; i < frame->count; i++) {
        InteractionMarker *other = &frame->markers[i];
        const int dx = other->screen.x - screen.x;
        const int dy = other->screen.y - screen.y;
        if (dx * dx + dy * dy < (24 * 16) * (24 * 16)) {
            if (other->kind > kind || (other->kind == kind && other->distance <= distance))
                return;
            *other = (InteractionMarker){screen, distance, kind};
            return;
        }
    }
    if (slot == INTERACTION_MARKER_LIMIT) {
        float furthest = distance;
        for (int i = 0; i < frame->count; i++) {
            if (frame->markers[i].distance > furthest) {
                slot = i;
                furthest = frame->markers[i].distance;
            }
        }
        if (slot == INTERACTION_MARKER_LIMIT)
            return;
    } else {
        frame->count++;
    }
    frame->markers[slot] = (InteractionMarker){screen, distance, kind};
}

static void mark_units(MarkerView *view) {
    for (int i = 0; i < MAP_UNIT_COUNT; i++) {
        MapUnitRecord *unit = &x1_MapUnit[i];
        const unsigned int flags = unit->flags;
        if (unit->serial == -1 || !(flags & MAP_UNIT_ACTIVE) || (flags & (MAP_UNIT_NO_DRAW | MAP_UNIT_HIDDEN)))
            continue;
        if (unit->uwamono.type == UWAMONO_TYPE_DOOR) {
            const int type = unit->uwamono.doorType;
            const int phase = unit->actionSub;
            if (phase != DOOR_PHASE_LINKED &&
                (type == DOOR_TYPE_AUTO || type == DOOR_TYPE_MJ ||
                 ((type == DOOR_TYPE_EVENT || type == DOOR_TYPE_HALF_AUTO) &&
                  (unit->uwamono.signal || phase == DOOR_PHASE_OPEN || phase == DOOR_PHASE_OPENING)))) {
                Vector4 position;
                x1_CheckDoorPos(unit, &position);
                add_marker(view, position, 1.2f, 0.35f, MARK_PASSAGE);
            }
        } else if (unit->uwamono.type == UWAMONO_TYPE_RET_SYMBOL) {
            add_marker(view, unit->position, 0.9f, 0.0f, MARK_PASSAGE);
        } else if ((((flags & MAP_UNIT_ITEM_BOX) && unit->actionSub == 0) ||
                    (flags & (MAP_UNIT_ITEM_SYMBOL | MAP_UNIT_SAVE_SYMBOL | MAP_UNIT_SHOP_SYMBOL)) ||
                    unit->uwamono.type == UWAMONO_TYPE_EVS_SYMBOL) &&
                   !(flags & MAP_UNIT_BROKEN)) {
            add_marker(view, unit->position, 1.35f, 0.15f, MARK_ACTION);
        }
    }
}

static void mark_actors(MarkerView *view, const Actor *player) {
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const Actor *actor = &x1_actor[i];
        if (actor != player && actor->inUseId && !(actor->flags & ACTOR_FLAG_HIDDEN) && actor->talk_method_name &&
            (actor->args.locator_flags & SCRIPT_FLAG_TALK))
            add_marker(view, actor->position, 1.9f, 0.0f, MARK_ACTION);
    }
}

static void mark_locators(MarkerView *view) {
    for (int i = 0; i < EVENT_LOCATOR_HEADER_LIMIT; i += 2) {
        const LayoutHeader *first = x1_UnduDataGetHeader(EVENT_LOCATOR_DATA_INDEX, (unsigned int)i);
        const LayoutHeader *second = x1_UnduDataGetHeader(EVENT_LOCATOR_DATA_INDEX, (unsigned int)(i + 1));
        Vector4 position;
        int kind;
        bool passage;

        if (!first || !second)
            break;
        kind = x1_Get_LocaterType_Angle(first->locator.w);
        if (kind < EVENT_LOCATOR_LINE_BUTTON || kind > EVENT_LOCATOR_SQUARE_TOUCH)
            continue;
        passage = x1_debug_world_has_exit(1, i / 2);
        if (!passage && (kind == EVENT_LOCATOR_LINE_TOUCH || kind == EVENT_LOCATOR_SQUARE_TOUCH))
            continue;

        position = first->locator;
        if (kind == EVENT_LOCATOR_LINE_BUTTON || kind == EVENT_LOCATOR_LINE_TOUCH) {
            position.x = (position.x + second->locator.x) * 0.5f;
            position.z = (position.z + second->locator.z) * 0.5f;
        }
        add_marker(view, position, passage ? 1.2f : 0.85f, passage ? 0.3f : 0.0f, passage ? MARK_PASSAGE : MARK_ACTION);
    }
}

typedef struct FloorExitSearch {
    bool has_exit[INTERACTION_EXIT_AREAS];
    ExitCandidate best[INTERACTION_EXIT_AREAS];
    const Vector4 *player;
} FloorExitSearch;

static void visit_floor(void *user, const UnduDebugTriangle *triangle) {
    FloorExitSearch *search = user;
    const unsigned int floor = (unsigned int)triangle->attribute;
    const int id = (int)((floor >> 8) & 31) - 1;
    Vector4 centre;
    float distance;
    if ((floor & 0xE000) || id < 0 || !search->has_exit[id])
        return;

    centre = (Vector4){(triangle->corner[0][0] + triangle->corner[1][0] + triangle->corner[2][0]) / 3.0f,
                       (triangle->corner[0][1] + triangle->corner[1][1] + triangle->corner[2][1]) / 3.0f,
                       (triangle->corner[0][2] + triangle->corner[1][2] + triangle->corner[2][2]) / 3.0f, 1.0f};
    distance = distance_xz(&centre, search->player);
    if (distance < search->best[id].distance && fabsf(centre.y - search->player->y) <= INTERACTION_FLOOR_TOLERANCE)
        search->best[id] = (ExitCandidate){distance, centre};
}

static void mark_floor_exits(MarkerView *view, const LayoutHeader *mesh) {
    FloorExitSearch search = {.player = view->player};
    bool any = false;
    for (int i = 0; i < INTERACTION_EXIT_AREAS; i++) {
        search.has_exit[i] = x1_debug_world_has_exit(0, i);
        any |= search.has_exit[i];
        search.best[i].distance = INTERACTION_RADIUS * INTERACTION_RADIUS;
    }
    if (!any)
        return;

    x1_UnduDebugMesh(mesh, visit_floor, &search);
    for (int i = 0; i < INTERACTION_EXIT_AREAS; i++) {
        if (search.best[i].distance < INTERACTION_RADIUS * INTERACTION_RADIUS)
            add_marker(view, search.best[i].position, 1.0f, 0.0f, MARK_PASSAGE);
    }
}

typedef struct GlyphVertex {
    signed char x, y;
} GlyphVertex;

static void emit_glyph(Zr2dVertex **out, const InteractionMarker *marker, const GlyphVertex *shape, int count,
                       uint32_t color) {
    const int z = marker->screen.z + 128;
    for (int i = 0; i < count; i++) {
        x1_screen_vertex((*out)++, marker->screen.x + (int)shape[i].x * 16, marker->screen.y + (int)shape[i].y * 16,
                         (uint32_t)z, color, 0.0f, 0.0f);
    }
}

static void draw_markers(void *user) {
    /* Clipped corners and a pale trim echo the field HUD. */
    static const GlyphVertex border[] = {{-6, -12}, {-10, -8}, {10, -8}, {-6, -12}, {10, -8}, {6, -12},
                                         {-10, -8}, {-10, 8},  {10, 8},  {-10, -8}, {10, 8},  {10, -8},
                                         {-10, 8},  {-6, 12},  {6, 12},  {-10, 8},  {6, 12},  {10, 8}};
    static const GlyphVertex panel[] = {{-5, -11}, {-9, -7}, {9, -7}, {-5, -11}, {9, -7}, {5, -11},
                                        {-9, -7},  {-9, 7},  {9, 7},  {-9, -7},  {9, 7},  {9, -7},
                                        {-9, 7},   {-5, 11}, {5, 11}, {-9, 7},   {5, 11}, {9, 7}};
    static const GlyphVertex passage[] = {{0, -7}, {-7, 0}, {7, 0}, {-2, 0}, {-2, 6}, {2, 6}, {-2, 0}, {2, 6}, {2, 0}};
    static const GlyphVertex action[] = {{-2, -7}, {-1, 2}, {1, 2}, {-2, -7}, {1, 2}, {2, -7},
                                         {-2, 4},  {-2, 7}, {2, 7}, {-2, 4},  {2, 7}, {2, 4}};
    const MarkerFrame *markers = user;
    ZrFrame *frame = x1_screen_frame();
    Zr2dVertex vertices[INTERACTION_MARKER_LIMIT * 48];
    Zr2dVertex *next = vertices;
    ZrState state;

    if (!frame)
        return;
    zr_state_default(&state);
    state.blend = ZR_BLEND_NORMAL;
    state.depth_test = ZR_DEPTH_GEQUAL;
    state.depth_write = 0;
    x1_frame_layer_begin(ZR_LAYER_INTERFACE);
    zr_2d_set_state(frame, &state);
    for (int i = 0; i < markers->count; i++) {
        const InteractionMarker *marker = &markers->markers[i];
        emit_glyph(&next, marker, border, 18, x1_screen_rgba(123, 164, 181, 112));
        emit_glyph(&next, marker, panel, 18, x1_screen_rgba(13, 33, 47, 123));
        if (marker->kind == MARK_PASSAGE)
            emit_glyph(&next, marker, passage, 9, x1_screen_rgba(181, 232, 247, 128));
        else
            emit_glyph(&next, marker, action, 12, x1_screen_rgba(255, 191, 112, 128));
    }
    zr_2d_triangles(frame, vertices, (int)(next - vertices));
    x1_frame_layer_end();
}

void x1_interaction_markers_queue(void) {
    const Actor *player = x1_GameLoopState.controlled_actor;
    const StudioCamera *camera = NULL;
    const LayoutHeader *floor;
    MarkerFrame *frame;
    MarkerView view;

    if (!enabled || !player || x1_autosave_wait_reason() || (x1_GameLoopState.flags & (GAME_FLAG_NO_TALK | GAME_FLAG_TALKING)))
        return;
    floor = player->data_header;
    if (!floor)
        floor = x1_UnduDataGetHeader(0, UNDU_HEADER_DIRECT);
    if (!floor)
        return;

    for (int i = 0; i < STUDIO_CAMERA_COUNT; i++) {
        const StudioCamera *candidate = x1_xglStudioGetCamera2(i);
        if (candidate && candidate->active == 1) {
            camera = candidate;
            break;
        }
    }
    if (!camera)
        return;

    frame = x1_nml_frame_alloc(sizeof(*frame));
    if (!frame)
        return;
    frame->count = 0;
    view = (MarkerView){camera, &player->position, x1_frame_picture_width() / 2, frame};
    mark_units(&view);
    if (player->args.locator_flags & SCRIPT_FLAG_EVENT_LOCATOR)
        mark_locators(&view);
    mark_floor_exits(&view, floor);
    mark_actors(&view, player);
    if (frame->count)
        x1_nmlModelDirectDraw(INTERACTION_MARKER_MODE, draw_markers, frame);
}
