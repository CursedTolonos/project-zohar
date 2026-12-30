/* The start of a battle and its loop (ov01) against the converted packs: the tutorial
 * battle of the opening chain entered the way the field loop enters a battle.
 *
 * The opening chain reaches the tutorial battle in scene ST9001 (the JumpBattle stage of
 * cf9001), whose resource script loads the field map MC_VOK21 (map id 36, think file
 * think001.bin through thinkMapTbl) and whose field enemy carries the monster sets 3, 3, 3,
 * 3 (Enepc.setGroup) and the battle flags 12 (Enepc.setBatEvent: 0x04 no A.G.W.S. and 0x08
 * boss battle). ST0210 sets the party before it: character 3 at attack position 1 and
 * character 2 at position 2 (Runtime.setPartyData). Monster set 3 of think001.bin names
 * stage 1 and the enemies 115 at position 13, 116 at 16 and 117 at 10.
 *
 * The test sets that state as the field would at the encounter (documentation/game/
 * battle.md, "How a battle starts" and "Encounter data"), runs entryFirstInit as Game()
 * does, then calls battleProc as GameModeCfMain does, on the cooperative threads of the
 * game with the real file layer, resource system, actor library and model library. The
 * other battle files are the ones of the overlay as they stand; the enemy's attack choice
 * (thinkUnitAtkExec) is a stand-in that ends the enemy's turn, so the units stand. With a
 * graphics device the render thread draws and one frame of the standing battle is written
 * to start.png in the folder battle-check of the test output.
 *
 * Checks:
 *   - every file the battle reads exists in the pack and its read succeeds
 *   - the model and texture set of every unit have twins (with a device)
 *   - the unit records of both sides carry the values of batdat.bin and the origin records
 *   - 300 frames of the standing battle: finite positions, advancing motion clocks, and a
 *     model entry each frame for every unit
 *   - a forced win ends battleProc through the result path with result 1, and the battle's
 *     actors and objects are released
 *
 * Exit code 77: the packs are missing. */
#include "shared.h"
#include "main/act_1.h"
#include "main/game.h"
#include "main/game_loop_state.h"
#include "main/nml_model_set.h"
#include "main/party.h"
#include "main/res_get_path.h"
#include "main/xgl_cd.h"
#include "main/xgl_thread.h"
#include "ov01/actor.h"
#include "ov01/battle_init.h"
#include "ov01/calc.h"
#include "ov01/cmd.h"
#include "ov01/data_unit_org_get.h"
#include "ov01/unit_cmd.h"
#include "x1_files.h"
#include "x1_frame.h"
#include "x1_nml.h"
#include "zohar/zfs.h"
#include "zohar/zlog.h"
#include "zohar/zmem.h"
#include "zohar/zr.h"
#include "zohar/zrt.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "x1_test_data.h"

#undef printf

#define MAIN_PACK X1_TEST_MAIN_PACK
#define RENDER_PACK X1_TEST_RENDER_PACK
#define PICTURE_FOLDER X1_TEST_OUTPUT("battle-check")

#define TUTORIAL_FIELD_MAP 36 /* MC_VOK21 */
#define TUTORIAL_MONSTER_SET 3
#define TUTORIAL_BATTLE_FLAGS 12
#define TUTORIAL_STAGE 1
#define STANDING_FRAMES 300
#define FRAME_LIMIT 3000
#define WORK_AREA_SIZE 0x1000000

static int failures;
static int checks;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(condition)) {                                                                                            \
            failures++;                                                                                                \
            if (failures < 60)                                                                                         \
                printf("FAILED line %d: %s\n", __LINE__, #condition);                                                 \
        }                                                                                                              \
    } while (0)

#define CHECK_INT(actual, expected)                                                                                    \
    do {                                                                                                               \
        long long actual_value = (actual);                                                                             \
        long long expected_value = (expected);                                                                         \
        checks++;                                                                                                      \
        if (actual_value != expected_value) {                                                                          \
            failures++;                                                                                                \
            if (failures < 60)                                                                                         \
                printf("FAILED line %d: %s is %lld, expected %lld\n", __LINE__, #actual, actual_value,                \
                       expected_value);                                                                                \
        }                                                                                                              \
    } while (0)

/* Functions of the overlay and of the main unit without a public prototype. */
void *x1_dataPosTblGet(int id);
void *x1_dataUnitOrgGet(int chrNo);
void *x1_objWorkGet(void);
void x1_battleProc(void);
void x1_xglFontInitial(void);
void x1_xglStudioInit(void);
void x1_xglStudioMainCameraInit(void);
void x1_nmlModelConstruct(void);
int x1_sefCheckLoad(void);
extern PadPrefix x1_PadData;

static ZfsSystem *files;
static ZrContext *context;
static int have_device;

/* ---- Stand-ins for files this test does not link ---- */
#define STAND_IN __attribute__((weak))

/* Debug switches and traces of the battle debug screen (ov01/debug_entry.c). */
STAND_IN int x1_plMutekiGet(void) { return 0; }
STAND_IN int x1_enMutekiGet(void) { return 0; }
STAND_IN int x1_plIchigekiGet(void) { return 0; }
STAND_IN void x1_debugCmdPrint(void) {}
STAND_IN void x1_debugThinkPrint(void) {}
/* The result screen (main/seisan_count_init1.c): ends at once. */
static int seisan_inits;
STAND_IN void x1_SeisanInit(void) { seisan_inits++; }
STAND_IN int x1_SeisanMain(void) { return 0; }
STAND_IN void x1_SeisanDisp(void) {}
STAND_IN int x1_SeisanDrawable(void) { return 0; }
STAND_IN void x1_SeisanDispReached(float reached) { (void)reached; }
STAND_IN void x1_SeisanDrawAgain(float reached) { (void)reached; }
/* The battle interface pictures of the port (x1_battle_ui.c, not in the library yet). */
STAND_IN void *x1_battle_ui_texture_at(void) { return 0; }
/* The first movie player (ov01/m_mv.c). */
STAND_IN void x1_MMvInit(void) {}
STAND_IN void x1_MMvExec(void) {}
STAND_IN void x1_MMvStop(void) {}
/* The M effect families (ov01/m_ef_create_*.c). */
STAND_IN int x1_MEfCreate_AMP02(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_BP00(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_DORA(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_EAD00(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_ECM01(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_ECM02(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_GAMERA(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_KOSBW02(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_MSP00(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_MSP02(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_SMP01(void *self) { (void)self; return 0; }
STAND_IN int x1_MEfCreate_SOLB(void *self) { (void)self; return 0; }
/* Debug tools and tables of the main unit that the libraries pull in. */
STAND_IN unsigned char x1_collflg[16], x1_dispflg[16], x1_lineflg[16], x1_printflg[16];
STAND_IN unsigned char UmnDataBaseStateData[0x1000], x1_EvtItemTbl[0x1000], x1_ItemBoxTbl[0x1000];
STAND_IN unsigned char x1_PauseMenuFieldObjectLabel[0x100];
STAND_IN void x1_drawBox2(void) {}
STAND_IN void x1_drawRect2(void) {}
STAND_IN void x1_HexToStr(void) {}
STAND_IN void x1_initCursor(void) {}
STAND_IN void x1_initLight2(void) {}
STAND_IN void x1_initLight3(void) {}
STAND_IN void x1_updateLight(void) {}
STAND_IN void x1_updateWind(void) {}

/* ---- The enemy's attack choice: end the turn (the units stand) ---- */
int x1_thinkUnitAtkExec(BattleUnit *unit) {
    int cmd[8];

    memset(cmd, 0, sizeof(cmd));
    cmd[0] = 8; /* CMD_END */
    x1_unitCmdListSet(unit, cmd);
    return 0;
}

/* ---- The reads of the battle ---- */
#define READ_MAX 128
typedef struct ReadRecord {
    char path[96];
    const void *buffer;
    int result;
    int exists;
} ReadRecord;
static ReadRecord reads[READ_MAX];
static int read_count;
static int recording_reads;

static void note_read(const char *name, const void *buffer, int result) {
    ZfsFile *file;

    if (!recording_reads || read_count >= READ_MAX)
        return;
    snprintf(reads[read_count].path, sizeof(reads[read_count].path), "%s", name);
    reads[read_count].buffer = buffer;
    reads[read_count].result = result;
    file = zfs_open(files, name[0] == '\\' ? name + 1 : name);
    reads[read_count].exists = file != 0;
    if (file)
        zfs_close(file);
    read_count++;
}

int __real_x1_xglCdReadFileCallback(const char *name, void *buffer, int mode, CdCompletionCallback *notify);
int __wrap_x1_xglCdReadFileCallback(const char *name, void *buffer, int mode, CdCompletionCallback *notify) {
    int result = __real_x1_xglCdReadFileCallback(name, buffer, mode, notify);

    note_read(name, buffer, result);
    return result;
}

int __real_x1_xglCdReadFile(const char *name, void *buffer, int mode, int notify);
int __wrap_x1_xglCdReadFile(const char *name, void *buffer, int mode, int notify) {
    int result = __real_x1_xglCdReadFile(name, buffer, mode, notify);

    note_read(name, buffer, result);
    return result;
}

/* ---- The model entries of a frame ---- */
#define ENTRY_MAX 256
static const void *entries[ENTRY_MAX];
static int entry_count;

void __real_x1_nmlModelEntry(void *model);
void __wrap_x1_nmlModelEntry(void *model) {
    if (entry_count < ENTRY_MAX)
        entries[entry_count++] = model;
    __real_x1_nmlModelEntry(model);
}

static int entered(const void *model) {
    int i;

    for (i = 0; i < entry_count; i++)
        if (entries[i] == model)
            return 1;
    return 0;
}

/* ---- The picture ---- */
static unsigned char pixels[ZR_GAME_WIDTH * ZR_GAME_HEIGHT * 4];

static void write_picture(const char *name) {
    static unsigned char rgb[ZR_GAME_WIDTH * ZR_GAME_HEIGHT * 3];
    char path[256];
    int i;

    for (i = 0; i < ZR_GAME_WIDTH * ZR_GAME_HEIGHT; i++) {
        rgb[i * 3 + 0] = pixels[i * 4 + 0];
        rgb[i * 3 + 1] = pixels[i * 4 + 1];
        rgb[i * 3 + 2] = pixels[i * 4 + 2];
    }
    mkdir(ZOHAR_TEST_OUTPUT_DIR, 0755);
    mkdir(PICTURE_FOLDER, 0755);
    snprintf(path, sizeof(path), "%s/%s", PICTURE_FOLDER, name);
    if (stbi_write_png(path, ZR_GAME_WIDTH, ZR_GAME_HEIGHT, 3, rgb, ZR_GAME_WIDTH * 3))
        printf("wrote %s\n", path);
}

/* ---- The battle frames ---- */
static int frames;
static int standing_frames;
static int units_checked;
static int forced;
static int frames_after_force;
static int entry_misses;
static int position_faults;
static int pictured;
static float first_clock[8];
static int first_motion_frame[8];
static int clock_advanced[8];
static BattleUnit *seen_units[8];
static Actor *seen_actors[8];
static void *seen_models[8];
static int seen_count;
static int twin_models;
static int twin_sets;

/* The documented record of a unit of batdat.bin: section 0 (unit initial data), 0x34 bytes
 * per unit, record id - 1 (documentation/formats/game-tables.md). */
static unsigned char batdat[0x10000];
static int batdat_size;

static unsigned short batdat_half(int offset) {
    return (unsigned short)(batdat[offset] | batdat[offset + 1] << 8);
}

static void check_unit_records(BattleUnit **table) {
    static const short party[2][2] = {{3, 1}, {2, 2}};
    static const short enemies[3][2] = {{115, 13}, {116, 16}, {117, 10}};
    int section0;
    int i;

    memcpy(&section0, batdat + 8, 4);
    printf("units:\n");
    for (i = 0; i < 8; i++) {
        BattleUnit *unit = table[i];
        CalcUnitParam *up;

        if (!unit)
            continue;
        up = x1_calcUPGet(unit);
        printf("  slot %d: chara %d pos %d hp %d/%d ep %d/%d flags %04x at (%.3f %.3f %.3f) model %p\n", i,
               up->charaId, up->posId, up->currentHp, up->maxHp, up->currentEp, up->maxEp, up->flags,
               unit->x1_actor->position.x, unit->x1_actor->position.y, unit->x1_actor->position.z,
               ACTOR_RESOURCES(unit->x1_actor)[0]);
    }
    for (i = 0; i < 2; i++) {
        BattleUnit *unit = table[i];
        CalcUnitParam *origin;

        CHECK(unit != 0);
        if (!unit)
            continue;
        origin = x1_dataUnitOrgGet(party[i][0]);
        CHECK_INT(x1_calcUPGet(unit)->charaId, party[i][0]);
        CHECK_INT(x1_calcUPGet(unit)->posId, party[i][1]);
        CHECK_INT(x1_calcUPGet(unit)->maxHp, origin->maxHp);
        CHECK_INT(x1_calcUPGet(unit)->currentHp, origin->currentHp);
        CHECK_INT(x1_calcUPGet(unit)->maxEp, origin->maxEp);
        CHECK(!(unit->work->flags & ACTOR_FLAG_ENEMY));
    }
    CHECK(table[2] == 0);
    for (i = 0; i < 3; i++) {
        BattleUnit *unit = table[3 + i];
        int record = section0 + (enemies[i][0] - 1) * 0x34;
        Vector4 *place;

        CHECK(unit != 0);
        if (!unit)
            continue;
        CHECK_INT(x1_calcUPGet(unit)->charaId, enemies[i][0]);
        CHECK_INT(x1_calcUPGet(unit)->posId, -enemies[i][1]);
        CHECK_INT((unsigned short)x1_calcUPGet(unit)->maxHp, batdat_half(record + 0));
        CHECK_INT((unsigned short)x1_calcUPGet(unit)->maxEp, batdat_half(record + 2));
        CHECK_INT((unsigned short)x1_calcUPGet(unit)->currentHp, batdat_half(record + 0));
        CHECK_INT((unsigned short)x1_calcUPGet(unit)->currentEp, batdat_half(record + 2));
        CHECK((unit->work->flags & (ACTOR_FLAG_ENEMY | 0x20)) == (ACTOR_FLAG_ENEMY | 0x20));
        /* The placement table gives the party's side; an enemy stands mirrored in x. */
        place = x1_dataPosTblGet(enemies[i][1]);
        CHECK(fabsf(unit->x1_actor->position.x + place->x) < 1e-4f);
        CHECK(fabsf(unit->x1_actor->position.z - place->z) < 1e-4f);
    }
}

static void check_files(void) {
    int i;
    int models = 0;
    int stage = 0;

    printf("files read by the battle:\n");
    for (i = 0; i < read_count; i++) {
        printf("  %-40s -> %p %s%s\n", reads[i].path, reads[i].buffer, reads[i].result < 0 ? "FAILED" : "ok",
               reads[i].exists ? "" : " (absent from the pack)");
        CHECK(reads[i].exists);
        CHECK(reads[i].result >= 0);
        if (strstr(reads[i].path, "\\pc\\") || strstr(reads[i].path, ".lex"))
            models++;
        if (strstr(reads[i].path, "map001.bin"))
            stage++;
    }
    CHECK(models >= 5);
    CHECK_INT(stage, 1);
}

static void check_twins(void) {
    int i;

    for (i = 0; i < seen_count; i++) {
        void *model = ACTOR_RESOURCES(seen_actors[i])[0];
        void *set = ACTOR_RESOURCES(seen_actors[i])[1];

        if (x1_nml_twin_get(model))
            twin_models++;
        if (x1_nml_twin_get(set))
            twin_sets++;
        printf("  unit %d: model twin %p, texture set twin %p\n", i, x1_nml_twin_get(model), x1_nml_twin_get(set));
    }
    if (have_device) {
        CHECK_INT(twin_models, seen_count);
        CHECK_INT(twin_sets, seen_count);
    }
}

static void force_win(BattleUnit **table) {
    int i;

    for (i = 3; i < 8; i++) {
        if (table[i]) {
            table[i]->work->flags |= ACTOR_FLAG_DEAD;
            x1_calcUPGet(table[i])->currentHp = 0;
        }
    }
    forced = 1;
}

extern LayoutStore x1_s_inLayout;
extern void x1_nmlModelSetGlobalFogCol(const Vector4 *color);

static int fog_leaks;

/* Called once per battle frame, after battleDisp (battleProc's GameSnapShotCheck). */
void __real_x1_GameSnapShotCheck(void);
void __wrap_x1_GameSnapShotCheck(void) {
    BattleUnit **table;
    int count;
    int live = 0;
    int i;

    __real_x1_GameSnapShotCheck();
    if (x1_s_inLayout.fields.render_status & NML_RENDER_GLOBAL_FOG)
        fog_leaks++;
    frames++;
    if (getenv("BATTLE_TRACE") && frames % 100 == 1)
        printf("frame %d: battle reads %d, effect loads %d, file layer busy %d\n", frames, x1_dataCdSync(),
               x1_sefCheckLoad(), x1_xglCdSync());
    count = x1_unitTblGet(2, &table);
    /* The units stand once all five exist, their files are in and none is hidden (an enemy
     * stays hidden until its entrance command shows it). */
    for (i = 0; i < count; i++)
        if (table[i] && !(table[i]->x1_actor->flags & ACTOR_FLAG_HIDDEN))
            live++;
    if (!forced && live == 5 && x1_dataCdSync() == 0) {
        if (standing_frames == 0) {
            seen_count = 0;
            for (i = 0; i < count; i++) {
                if (table[i]) {
                    seen_units[seen_count] = table[i];
                    seen_actors[seen_count] = table[i]->x1_actor;
                    seen_models[seen_count] = ACTOR_RESOURCES(table[i]->x1_actor)[0];
                    first_clock[seen_count] = table[i]->x1_actor->animation.slot.frame;
                    first_motion_frame[seen_count] = x1_actorBattle(table[i]->x1_actor)->motionFrame;
                    seen_count++;
                }
            }
            check_unit_records(table);
            units_checked = 1;
        } else {
            void *stage = (unsigned char *)x1_dataMapLoadAdrGet(TUTORIAL_STAGE) + 0;
            int entryOffset;

            memcpy(&entryOffset, (unsigned char *)stage + 8, 4);
            if (!entered((unsigned char *)stage + entryOffset)) {
                if (entry_misses++ < 10)
                    printf("  standing frame %d: the stage was not entered (%d entries)\n", standing_frames, entry_count);
            }
            for (i = 0; i < seen_count; i++) {
                Actor *actor = seen_actors[i];

                if (!entered(seen_models[i])) {
                    if (entry_misses++ < 10)
                        printf("  standing frame %d: unit %d was not entered (%d entries)\n", standing_frames, i,
                               entry_count);
                }
                if (!isfinite(actor->position.x) || !isfinite(actor->position.y) || !isfinite(actor->position.z))
                    position_faults++;
                if (actor->animation.slot.frame != first_clock[i])
                    clock_advanced[i] = 1;
            }
        }
        standing_frames++;
        if (standing_frames == 150 && have_device && !pictured) {
            /* The render step of the last turn of the threads drew the previous frame. */
            pictured = 1;
            CHECK(zr_target_read(context, 0, 0, ZR_GAME_WIDTH, ZR_GAME_HEIGHT, pixels) == 0);
            write_picture("start.png");
        }
        if (standing_frames == STANDING_FRAMES) {
            int j;

            for (j = 0; j < seen_count; j++) {
                printf("  unit %d: motion clock %.3f -> %.3f, motion frame %d -> %d\n", j, first_clock[j],
                       seen_actors[j]->animation.slot.frame, first_motion_frame[j],
                       x1_actorBattle(seen_actors[j])->motionFrame);
                CHECK(clock_advanced[j]);
                CHECK(x1_actorBattle(seen_actors[j])->motionFrame > first_motion_frame[j]);
            }
            check_twins();
            force_win(table);
        }
    } else if (forced) {
        frames_after_force++;
    }
    entry_count = 0;
    if (frames > FRAME_LIMIT) {
        /* The abort chord of battleProc: SELECT, L1 and R1 held and START pressed. */
        PadPrefix *pad = &x1_PadData;

        pad->half_30 = PAD_SELECT | PAD_L1 | PAD_R1;
        pad->half_2a = PAD_START;
    }
}

/* ---- The control thread: the field's state at the encounter, then the battle ---- */
void x1_overlay_load(int overlay);
void x1_entryFirstInit(void);
int x1_dataThinkDataSet(int thinkNo, const void *data);
static unsigned char think_file[0x4000];
static int run_ok;

static int read_pack_file(const char *name, void *buffer, int size) {
    ZfsFile *file = zfs_open(files, name);
    int length;

    if (!file)
        return -1;
    length = (int)zfs_size(file);
    if (length > size)
        length = size;
    if (zfs_read(file, 0, buffer, length) != 0)
        length = -1;
    zfs_close(file);
    return length;
}

void x1_ControlEntry(void *argument) {
    PartyDataPrefix *party;
    BattleUnit **table;
    int objects;
    int i;

    (void)argument;
    memset(&x1_GameLoopState, 0, sizeof(x1_GameLoopState));
    /* The boot's control thread loads the font (ControlEntry), Game() readies the studio
     * and the model library. */
    x1_xglFontInitial();
    x1_xglStudioInit();
    x1_xglStudioMainCameraInit();
    x1_nmlModelConstruct();
    x1_overlay_load(1);
    /* Game(): the battle overlay prepares its data once. */
    x1_entryFirstInit();
    batdat_size = read_pack_file("data\\yamamoto\\batdat.bin", batdat, sizeof(batdat));
    CHECK(batdat_size > 0x50);

    /* ST0210's party. */
    party = x1_PartyDataGet();
    party->attack_slots[0].party_id = 3;
    party->attack_slots[0].attack_position = 1;
    party->attack_slots[1].party_id = 2;
    party->attack_slots[1].attack_position = 2;
    party->attack_slots[2].party_id = 0;
    party->attack_slots[2].attack_position = 0;

    /* MapReset of MC_VOK21 installs its think data. */
    CHECK(read_pack_file("data\\yamamoto\\think\\think001.bin", think_file, sizeof(think_file)) > 0);
    CHECK_INT(x1_dataThinkDataSet(TUTORIAL_FIELD_MAP, think_file), 1);
    CHECK_INT(x1_thinkNoGet(), 1);

    /* Check_Encount fills the encounter record from the field enemy. */
    x1_GameLoopState.map_number = TUTORIAL_FIELD_MAP;
    x1_GameLoopState.encount.monster_set_number = TUTORIAL_MONSTER_SET;
    x1_GameLoopState.encount.event_flags = TUTORIAL_BATTLE_FLAGS;
    x1_GameLoopState.encount.trigger_flags = 0;
    x1_GameLoopState.kind = GAME_MODE_BATTLE;

    /* Simulate ST0210's white field fog still active on entry (issue #162): the battle must
     * clear global fog rather than leaking the field's fog into the battle stage. */
    {
        const Vector4 field_fog_color = {255.0f, 255.0f, 255.0f, 255.0f};
        x1_nmlModelSetGlobalFogDist(12.0f, 18.0f, 0.0f, 0.5f);
        x1_nmlModelSetGlobalFogCol(&field_fog_color);
        CHECK((x1_s_inLayout.fields.render_status & NML_RENDER_GLOBAL_FOG) != 0);
    }

    recording_reads = 1;
    x1_battleProc();
    recording_reads = 0;

    printf("battle frames: %d, standing frames: %d, frames after the forced win: %d\n", frames, standing_frames,
           frames_after_force);
    CHECK(units_checked);
    CHECK(standing_frames >= STANDING_FRAMES);
    CHECK(forced);
    CHECK(frames <= FRAME_LIMIT);
    CHECK_INT(fog_leaks, 0);
    CHECK_INT(entry_misses, 0);
    CHECK_INT(position_faults, 0);
    CHECK_INT(x1_mapNoGet(), TUTORIAL_STAGE);
    CHECK_INT(x1_battleRetCodeGet(), 1);
    check_files();

    /* What the battle allocated is released: its actors and its objects. */
    for (i = 0; i < seen_count; i++)
        CHECK_INT(x1_ACT_getInUseId(seen_actors[i]), 0);
    x1_unitTblGet(2, &table);
    objects = 0;
    while (x1_objWorkGet() != 0)
        objects++;
    printf("free object work slots after the battle: %d of 60\n", objects);
    run_ok = 1;
    zrt_coop_request_exit(0);
}

/* The studio thread has nothing to do without a picture. */
void __real_x1_xglRenderEntry(void *argument);
void __wrap_x1_xglRenderEntry(void *argument) {
    if (have_device)
        __real_x1_xglRenderEntry(argument);
    for (;;)
        x1_xglSleep();
}

static int file_exists(const char *path) {
    FILE *probe = fopen(path, "rb");

    if (probe)
        fclose(probe);
    return probe != 0;
}

void x1_overlay_init(void);

int main(void) {
    ZrContextDesc desc;
    ZGameRunArgs args;
    ZmemScope *scope;

    zrt_float_mode_enter();
    if (getenv("BATTLE_LOG"))
        zlog_add_console_sink();
    if (!file_exists(MAIN_PACK) || !file_exists(RENDER_PACK)) {
        printf("skipped: %s or %s does not exist\n", MAIN_PACK, RENDER_PACK);
        return 77;
    }
    memset(&desc, 0, sizeof(desc));
    context = getenv("BATTLE_NO_DEVICE") ? 0 : zr_context_create(&desc);
    have_device = context != 0;
    if (!have_device)
        printf("no graphics device: no twins and no picture\n");
    if (zmem_reserve(ZMEM_DEFAULT_RANGE) != 0) {
        printf("cannot reserve the game memory\n");
        return 1;
    }
    files = zfs_create(2);
    if (!files || zfs_mount_pack(files, MAIN_PACK, 0, 0) != 0 || zfs_mount_pack(files, RENDER_PACK, 0, 0) != 0) {
        printf("cannot mount the packs\n");
        return 1;
    }
    memset(&args, 0, sizeof(args));
    args.render = context;
    args.files = files;
    x1_frame_session_set(&args);
    x1_files_set_system(files);
    zrt_clock_set_mode(ZRT_CLOCK_STEP);
    scope = zmem_scope_open(ZMEM_SESSION, "test work area");
    x1_WorkEnd = zmem_alloc(scope, WORK_AREA_SIZE, 64, "work area");
    x1_overlay_init();
    x1_xglCdInitial();
    x1_xglThreadInitial();
    x1_xglThreadRotate();
    printf("%d checks, %d failures\n", checks, failures);
    if (!run_ok)
        return 1;
    return failures ? 1 : 0;
}
