#include "common.h"
#include "quadword.h"
#include "vu0_macro.h"
#include "main/sound_driver.h"
#include "main/sef_light_set.h"
#include "main/xgl_light.h"
#include "main/yajima_test.h"
#include "main/get_ladder.h"
#include "main/runtime_camera.h"
#include "main/runtime_math.h"
#include "main/game_camera.h"
#include "main/pad.h"
#include "main/sef.h"
#include "main/xgl_font.h"
#include "main/xenoActor.h"
#include "main/text_window.h"
#include "ov01/mons_slot_run.h"
#include "ov01/data_file_load.h"
#include "ov01/data_unit_org_get.h"
#include "ov01/unit_cmd.h"
#include "ov01/unit_tbl.h"
#include "ov01/mons_slot.h"
#include "ov01/battle_init.h"
#include "ov01/calc.h"
#include "ov01/choice_menu.h"
#include "ov01/scene.h"
#include "ov01/scene_load.h"
#include "ov01/data_record_get.h"
#include "ov01/think_dispatch.h"
#include "ov01/sb_vm.h"
#include "ov01/sb_natives.h"
#include "ov01/sb_natives_unit.h"
#include "ov01/menu.h"
#include "ov01/deco_flags.h"
#include "ov01/snd_play.h"
#include "x2_sb_ref.h"
#include "ov01/cmd_exec.h"

/* Passes the low halfword of vmArgGet(call, 1) to dataVPadSet; without an argument it requests the
 * SB_JUMP_ARGUMENTS jump and returns 0. */
int x2_VPadSet(SbThread *call) {
    int padBits;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    padBits = x2_vmArgGet(call, 1);
    x2_dataVPadSet(padBits & 0xFFFF);
    return 1;
}

#include "shared.h"
#include "main/nml_model_set.h"

int x2_msgPut(SbThread *call) {
    int index;
    int slot;
    char *text;
    int posX;
    int posY;
    int size;
    int yIsDefault;
    int sizeIsGiven;

    if (x2_VM_PLUGIN_CNT_GET(call) < 3) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    posX = 0x3C;
    if (x2_vmArgTagIsZero(call, 4) == 0) {
        posX = x2_vmArgGet(call, 4);
    }
    yIsDefault = x2_vmArgTagIsZero(call, 5);
    posY = 0x1AC;
    if (yIsDefault == 0) {
        posY = x2_vmArgGet(call, 5);
    }
    sizeIsGiven = x2_vmArgTagIsZero(call, 6) == 0;
    size = 0x28;
    if (sizeIsGiven) {
        size = x2_vmArgGet(call, 6);
    }
    text = x2_vmKeyedEntryGet(call, x2_vmArgGet(call, 3));
    index = x2_vmArgGet(call, 1);
    slot = x2_vmArgGet(call, 2);
    x2_msgPutObject(index, slot, text, posX, posY, size);
    return 1;
}

/* Sets *waiting to 1 when battleMsgEndChk returns 0; always returns 1. */
int x2_msgPutWait(int unused, int *waiting) {
    if (x2_battleMsgEndChk() == 0) {
        *waiting = 1;
    }
    return 1;
}

void x2_unitBodySetFog(DoublewordVector4 *pos, DoublewordVector4 *dir);
void x2_unitTblBodySetFog(DoublewordVector4 *pos, DoublewordVector4 *dir);
/* The runtime position and direction; unit_cmd.c copies them whole into every battle actor's color and colorBlock. */
static DoublewordVector4 runtimePos;
static DoublewordVector4 runtimeDir;

/* Script values in hundredths. */
#define VM_FIXED_SCALE 100.0f

/* Script command: fills the runtime position and direction vectors from arguments 2 to 8, then copies them to units as
 * flags ask. */
int x2_batSetFog(SbThread *call) {
    int flags;

    if (x2_VM_PLUGIN_CNT_GET(call) < 8) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    flags = x2_vmArgGet(call, 1);
    runtimePos.vector.x = (float)x2_vmArgGet(call, 2) / VM_FIXED_SCALE;
    runtimePos.vector.y = (float)x2_vmArgGet(call, 3) / VM_FIXED_SCALE;
    runtimePos.vector.z = (float)x2_vmArgGet(call, 4) / VM_FIXED_SCALE;
    runtimePos.vector.w = (float)x2_vmArgGet(call, 5) / VM_FIXED_SCALE;
    runtimeDir.vector.x = (float)x2_vmArgGet(call, 6);
    runtimeDir.vector.y = (float)x2_vmArgGet(call, 7);
    runtimeDir.vector.z = (float)x2_vmArgGet(call, 8);
    x2_sefSetFogOverride(&runtimePos.vector, &runtimeDir.vector);
    if (flags & 1) {
        x2_unitBodySetFog(&runtimePos, &runtimeDir);
    }
    if (flags & 2) {
        x2_unitTblBodySetFog(&runtimePos, &runtimeDir);
    }
    return 1;
}

/* Copies pos and dir into the runtime vectors of the first active monster slot's actor and sets its
 * ACTOR_STATE_UNBOUND bit. The reads through the union keep the pos loads after the flag store. */
void x2_unitBodySetFog(DoublewordVector4 *pos, DoublewordVector4 *dir) {
    struct MonsSlot **slots;
    struct XenoActor *actor;

    x2_monsActiveSlotsGet(&slots);
    if (slots == 0 || slots[0] == 0 || slots[0]->actor == 0) {
        return;
    }
    actor = slots[0]->actor;
    actor->drawFlags |= ACTOR_STATE_UNBOUND;
    actor->fogDist.x = pos->vector.x;
    actor->fogDist.y = pos->vector.y;
    actor->fogDist.z = pos->vector.z;
    actor->fogDist.w = pos->vector.w;
    actor->fogColor.x = dir->vector.x;
    actor->fogColor.y = dir->vector.y;
    actor->fogColor.z = dir->vector.z;
}

/* Copies pos and dir into the runtime vectors of the actor of every unit that unitTblGet(2) returns. */
void x2_unitTblBodySetFog(DoublewordVector4 *pos, DoublewordVector4 *dir) {
    BattleUnit **units;
    BattleUnit *unit;
    struct XenoActor *actor;
    int count;
    int i;

    count = x2_unitTblGet(2, &units);
    for (i = 0; i < count; i++) {
        unit = units[i];
        if (unit != 0 && unit->unit != 0) {
            actor = unit->unit;
            actor->fogDist.x = pos->vector.x;
            actor->fogDist.y = pos->vector.y;
            actor->fogDist.z = pos->vector.z;
            actor->fogDist.w = pos->vector.w;
            actor->fogColor.x = dir->vector.x;
            actor->fogColor.y = dir->vector.y;
            actor->fogColor.z = dir->vector.z;
        }
    }
}

/* Hands out the addresses of the runtime position and direction vectors through its out-pointers. */
void x2_runtimeFogPtrGet(DoublewordVector4 **pos, DoublewordVector4 **dir) {
    *pos = &runtimePos;
    *dir = &runtimeDir;
}

int x2_setMoveCmd(SbThread *call) {
    struct BattleState *block;
    int moveCmd;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    block = x2_manWorkGet();
    moveCmd = x2_vmArgGet(call, 1);
    block->moveCmd = moveCmd;
    return 1;
}

/* Native initLight: makes the light block the default light set of xgl, the pxy models and sef_light_set.c. The block
 * is the 0x180-byte light set the battle actors copy as XenoLight (unitCreateSide, unitTblBodySetLight). */
int x2_initLight(void) {
    XglLightSet *lightSet;

    lightSet = (XglLightSet *)x2_lightBlockGet();
    x2_xglLightSetDefault(lightSet);
    x2_pxySetDefaultLight(lightSet);
    x2_sefLightSetsApply(lightSet);
    return 1;
}

static XenoLight lightBlock;

/* Returns the light block that initLight and bat.setLight start from. */
XenoLight *x2_lightBlockGet(void) {
    return &lightBlock;
}

/* bat.setLight kinds: 0-2 the directional lights (sDir/sCol 0-2), 3 the view light (sDir 6, sCol 6), 4 the
 * lower ambient colour (sCol 7), 5-7 the shadow directions (sSha 0-2). */
#define LIGHT_KIND_VIEW 3
#define LIGHT_KIND_AMBIENT_LOWER 4
#define LIGHT_KIND_SHADOW 5
/* Colour arguments are 0..255 per channel, direction arguments hundredths. */
#define LIGHT_COLOR_SCALE (1.0f / 255.0f)
#define LIGHT_DIRECTION_SCALE 0.01f

void x2_unitTblBodySetLight(XenoLight *light);

/* One quadword copy. An inline function, not the macro directly: its asm keeps one source line for every caller,
 * so jump2 can cross-jump the three identical bodies of kinds 0-2 after register allocation. */
static inline void lightCopy(Vector4 *destination, AlignedVector4 *source) {
    QuadwordCopyT0(destination, source);
}

/* Native bat.setLight(kind, red, green, blue, x, y, z): writes a colour and a direction into light KIND of the
 * light block (grey and +z without arguments) and makes the block the default light set again. */
int x2_batSetLight(SbThread *call) {
    XglLightSet *lights;
    AlignedVector4 color;
    AlignedVector4 direction;
    AlignedVector4 *dir;
    int kind;
    int index;

    lights = (XglLightSet *)x2_lightBlockGet();
    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    Vu0SetOrigin(&color);
    Vu0SetOrigin(&direction);
    kind = x2_vmArgGet(call, 1);
    color.x = x2_vmArgGet(call, 2) * LIGHT_COLOR_SCALE;
    color.y = x2_vmArgGet(call, 3) * LIGHT_COLOR_SCALE;
    color.z = x2_vmArgGet(call, 4) * LIGHT_COLOR_SCALE;
    direction.x = x2_vmArgGet(call, 5) * LIGHT_DIRECTION_SCALE;
    direction.y = x2_vmArgGet(call, 6) * LIGHT_DIRECTION_SCALE;
    direction.z = x2_vmArgGet(call, 7) * LIGHT_DIRECTION_SCALE;
    /* The copies below go through this pointer: the &direction of Vu0SetOrigin then stays a block-local pseudo
     * in $16 and dir takes $16 by copy preference after call, lights and kind got $17-$19 (original order). */
    dir = &direction;
    if (x2_vmArgTagIsZero(call, 2)) {
        color.x = 0.5f;
        color.y = 0.5f;
        color.z = 0.5f;
    }
    if (x2_vmArgTagIsZero(call, 5)) {
        direction.x = 0.0f;
        direction.y = 0.0f;
        direction.z = 1.0f;
    }
    /* Kinds 0-2 as three identical bodies (merged by jump2): their extra uses raise the priority of dir. */
    switch (kind) {
    case 0:
        lightCopy((Vector4 *)lights->directions[kind], dir);
        lightCopy((Vector4 *)lights->colors[kind], &color);
        break;
    case 1:
        lightCopy((Vector4 *)lights->directions[kind], dir);
        lightCopy((Vector4 *)lights->colors[kind], &color);
        break;
    case 2:
        lightCopy((Vector4 *)lights->directions[kind], dir);
        lightCopy((Vector4 *)lights->colors[kind], &color);
        break;
    case LIGHT_KIND_VIEW:
        lightCopy(&lights->viewDirection, dir);
        lightCopy(&lights->ambientColor, &color);
        break;
    case LIGHT_KIND_AMBIENT_LOWER: lightCopy(&lights->ambientColorLower, &color); break;
    case LIGHT_KIND_SHADOW:
    case LIGHT_KIND_SHADOW + 1:
    case LIGHT_KIND_SHADOW + 2:
        index = kind - LIGHT_KIND_SHADOW;
        lightCopy(&lights->shadows[index], dir);
        if (x2_vmArgTagIsZero(call, 2) || x2_vmArgTagIsZero(call, 5)) {
            lights->shadows[index].w = 0.0f;
        }
        break;
    }
    x2_pxySetDefaultLight(lights);
    x2_sefLightSetsApply(lights);
    x2_unitTblBodySetLight((XenoLight *)lights);
    return 1;
}

/* Copies the light blocks into the actor of every unit of unitTblGet(2). */
void x2_unitTblBodySetLight(XenoLight *light) {
    BattleUnit **units;
    int count;
    int i;

    count = x2_unitTblGet(2, &units);
    for (i = 0; i < count; i++) {
        if (units[i] != 0 && units[i]->unit != 0) {
            units[i]->unit->light = *light;
        }
    }
}

/*
 * Native pari(unit, count, state, velocity, value [, angle [, value3]]): sets the move parameters of the unit's
 * actor: moveVelocity, shadowValue (default 1), moveAngle (default 0) and shadowValue3 (default 1) from
 * hundredths, shadowCount and moveState as given. Jumps to SB_JUMP_ARGUMENTS with fewer than four arguments.
 */
int x2_pari(SbThread *thread) {
    BattleUnit *unit;
    struct XenoActor *actor;
    float velocity;
    float value;
    float angle;
    float value3;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 4) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    actor = unit->unit;
    velocity = x2_vmArgGet(thread, 4) / VM_FIXED_SCALE;
    /* if/else (not a default before a plain if): the scale constant is then shared by the first two
     * divisions only, as in the original. */
    if (x2_vmArgTagIsZero(thread, 5)) {
        value = 1.0f;
    } else {
        value = x2_vmArgGet(thread, 5) / VM_FIXED_SCALE;
    }
    if (x2_vmArgTagIsZero(thread, 6)) {
        angle = 0.0f;
    } else {
        angle = x2_vmArgGet(thread, 6) / VM_FIXED_SCALE;
    }
    if (x2_vmArgTagIsZero(thread, 7)) {
        value3 = 1.0f;
    } else {
        value3 = x2_vmArgGet(thread, 7) / VM_FIXED_SCALE;
    }
    actor->sweepPhase = angle;
    actor->clipPlaneValue = value;
    actor->sweepSpeed = velocity;
    actor->clipPlaneCount = x2_vmArgGet(thread, 2);
    actor->clipPlaneValue3 = value3;
    actor->moveState = x2_vmArgGet(thread, 3);
    return 1;
}

int x2_partyDataGet(SbThread *call) {
    int partyIndex;
    int slot;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    partyIndex = x2_vmArgGet(call, 1);
    slot = x2_vmArgGet(call, 2);
    return x2_boostGaugeGetSlot(partyIndex, slot);
}

int x2_partyDataSet(SbThread *call) {
    int partyIndex;
    int slot;
    int value;

    if (x2_VM_PLUGIN_CNT_GET(call) < 3) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    partyIndex = x2_vmArgGet(call, 1);
    slot = x2_vmArgGet(call, 2);
    value = x2_vmArgGet(call, 3);
    x2_boostGaugeSetSlot(partyIndex, slot, value);
    return 1;
}

int x2_plPosInit(SbThread *call) {
    int entryIndex;
    TgtSlot *entries;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    entryIndex = x2_vmArgGet(call, 1);
    if (entryIndex < 0 || entryIndex >= 3) {
        return 1;
    }
    entries = x2_ov01PartyListGet();
    entries[entryIndex].position = x2_vmArgGet(call, 2);
    return 1;
}

/* Native plDirInit: sets the direction of party entry argument 1 to argument 2,
 * brought into 0..360 degrees. */
int x2_plDirInit(SbThread *call) {
    int entryIndex;
    TgtSlot *entries;
    int direction;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    entryIndex = x2_vmArgGet(call, 1);
    if (entryIndex < 0 || entryIndex >= 3) {
        return 1;
    }
    entries = x2_ov01PartyListGet();
    direction = x2_vmArgGet(call, 2);
    while (direction < 0) {
        direction += 360;
    }
    if (direction > 360) {
        direction %= 360;
    }
    entries[entryIndex].direction = direction;
    return 1;
}

/* Native unitCreate: creates enemy unit argument 1, loads snapshot argument 2,
 * turns it to argument 3 degrees and stores arguments 4 and 5 in its stat block
 * (spawnArgC, spawnArgD); returns the unit, or 0 when it could not be created. */
int x2_unitCreate(SbThread *call) {
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(call) < 5) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitEnCreate(x2_vmArgGet(call, 1));
    if (unit == 0) {
        return 0;
    }
    x2_unitLoadSnapshot(unit, x2_vmArgGet(call, 2));
    x2_unitSetAngleDegrees(unit, x2_vmArgGet(call, 3));
    unit->stats->spawnArgC = x2_vmArgGet(call, 4);
    unit->stats->spawnArgD = x2_vmArgGet(call, 5);
    /* The script keeps the unit as its reference number (x2_sb_ref.h). */
    return x2_sb_ref(unit);
}

int x2_unitLoad(SbThread *call) {
    int unitIndex;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    x2_dataUnitFileLoad(unitIndex);
    x2_unitEffectFilesSetup(unitIndex);
    return 1;
}

/* Sets *waiting to 1 when dataCdSync or sefCheckLoad is nonzero or ov01LoadIsDone is zero; always returns 1. */
int x2_unitLoadWait(int unused, int *waiting) {
    if ((x2_dataCdSync() != 0) || (x2_sefCheckLoad() != 0) || (x2_ov01LoadIsDone() == 0)) {
        *waiting = 1;
    }
    return 1;
}

/* Native unitBind: binds unit (argument 2) to the data slot of argument 1, fades it
 * in and starts the slot's load; 0 when the slot is not found. */
int x2_unitBind(SbThread *call) {
    struct DataSlot *slot;
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    slot = x2_dataSlotFind(x2_vmArgGet(call, 1));
    if (slot == 0) {
        return 0;
    }
    /* Script argument 2 is the unit's reference number. */
    unit = (BattleUnit *)x2_sb_deref(x2_vmArgGet(call, 2));
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    x2_unitBindActors(unit, slot);
    x2_unitFadeIn(unit);
    x2_statEffOn(unit);
    x2_ov01LoadRequest(slot);
    return 1;
}

/* Native unitBind2: unitBind with unitUnbind in place of the fade-in. */
int x2_unitBind2(SbThread *call) {
    struct DataSlot *slot;
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    slot = x2_dataSlotFind(x2_vmArgGet(call, 1));
    if (slot == 0) {
        return 0;
    }
    /* Script argument 2 is the unit's reference number. */
    unit = (BattleUnit *)x2_sb_deref(x2_vmArgGet(call, 2));
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    x2_unitBindActors(unit, slot);
    x2_unitUnbind(unit);
    x2_statEffOn(unit);
    x2_ov01LoadRequest(slot);
    return 1;
}

int x2_arrowOn(SbThread *call) {
    int index;
    int slot;
    int value;

    if (x2_VM_PLUGIN_CNT_GET(call) < 3) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    index = x2_vmArgGet(call, 1);
    slot = x2_vmArgGet(call, 2);
    value = x2_vmArgGet(call, 3);
    x2_arrowCreate(index, slot, value);
    return 1;
}

int x2_arrowOff(void) {
    x2_arrowRemove();
    return 1;
}

static int bgmIndex;

int x2_bgmPlay(SbThread *call) {
    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    bgmIndex = x2_vmArgGet(call, 1);
    return 1;
}

/* Returns the background music index that bgmPlay stored. */
int x2_bgmIndexGet(void) {
    return bgmIndex;
}

int x2_bgmStop(void) {
    x2_streamSlotStop(0);
    return 1;
}

/* Bit i set for each occupied entry i of the side-2 unit table. */
int x2_unitTblBitGet(void) {
    BattleUnit **units;
    int count;
    int bits;
    int i;

    count = x2_unitTblGet(2, &units);
    bits = 0;
    for (i = 0; i < count; i++) {
        if (units[i] != 0) {
            bits |= 1 << i;
        }
    }
    return bits;
}

int x2_frameCntGet(void) {
    return x2_ov01SceneFrameCount();
}

int x2_ETGet(void) {
    return x2_actStepCounterValue();
}

int x2_unitDirChk(SbThread *call) {
    BattleUnit *unit;
    BattleUnit *target;
    int unitIndex;
    int targetIndex;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    targetIndex = x2_vmArgGet(call, 2);
    target = x2_unitPtrGet(targetIndex);
    if (unit == 0 || target == 0 || target->stats == 0) {
        return 0;
    }
    return x2_unitIsInFacingArc(unit, target);
}

static int runEffFirst;
static int runEffSecond;

int x2_runEffSet(SbThread *call) {
    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    runEffFirst = 0x140;
    runEffSecond = x2_vmArgGet(call, 1);
    return 1;
}

/* Reads back the two words runEffSet stores. */
void x2_runEffGet(int *first, int *second) {
    *first = runEffFirst;
    *second = runEffSecond;
}

int x2_decoDisp(SbThread *call) {
    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    if (x2_vmArgGet(call, 1) == 0) {
        x2_decoFlagsSetAll();
    } else {
        x2_decoFlagsClearAll();
    }
    return 1;
}

int x2_decoDisp2(SbThread *call) {
    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    if (x2_vmArgGet(call, 1) == 0) {
        x2_decoFlagsSetFirst();
    } else {
        x2_decoFlagsClearFirst();
    }
    return 1;
}

/* The text window of main/text_window.c (its definition types the text as unsigned char *). */

int x2_namePut(SbThread *call) {
    int index;
    int slot;
    int pos;
    char *key;
    int mode;
    int raw;

    if (x2_VM_PLUGIN_CNT_GET(call) < 5) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    raw = x2_vmArgGet(call, 4);
    key = x2_vmKeyedEntryGet(call, raw);
    index = x2_vmArgGet(call, 1);
    slot = x2_vmArgGet(call, 2);
    pos = x2_vmArgGet(call, 3);
    mode = x2_vmArgGet(call, 5);
    x2_textWindowShow(index, slot, pos, key, mode);
    return 1;
}

/*
 * The vector at XenoActor +0x90 as objx writes it: one float per component. Stored as
 * actor->vector90.x/y/z the function is two instructions shorter than the original; written
 * through this union view, each store reloads the actor pointer as the original does.
 */

/* Native bat.scale: sets the scale of unit argument 1 to argument 2 percent on all three axes. */
int x2_batScale(SbThread *call) {
    BattleUnit *unit;
    float scale;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(call, 1));
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    scale = x2_vmArgGet(call, 2) / 100.0f;
    ((Vector4Elements *)&unit->unit->scale)->component[0] = scale;
    ((Vector4Elements *)&unit->unit->scale)->component[1] = scale;
    ((Vector4Elements *)&unit->unit->scale)->component[2] = scale;
    return 1;
}

int x2_streamPlay(SbThread *call) {
    int streamId;
    const char *streamHandle;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    streamId = x2_vmArgGet(call, 1);
    streamHandle = x2_vmKeyedEntryGet(call, streamId);
    x2_soundSlotReopen(1);
    x2_streamSetLevel(1);
    x2_streamSlotSetFile(1, streamHandle);
    return 1;
}

int x2_unitDirGet(SbThread *call) {
    int unitIndex;
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    return x2_unitGetAngleDegrees(unit);
}

int x2_unitDefAreaGet(SbThread *call) {
    int unitIndex;
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    if (unit == 0) {
        return 0;
    }
    return (int)(x2_unitDefArea(unit) * 100.0f);
}

int x2_cfFlagSet(SbThread *call) {
    int flags;
    int bits;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    flags = x2_cfEventGet();
    bits = x2_vmArgGet(call, 1);
    x2_cfEventSet(flags | bits);
    return 1;
}

/* Script command: code 0x5A starts the BGM fade through bgmSlotLevelSet; any other code goes to soundSlotSetVolume with
 * its value. */
int x2_batBgmFade(SbThread *call) {
    int code;
    int value;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    code = x2_vmArgGet(call, 1);
    value = x2_vmArgGet(call, 2);
    if (code == 0x5A) {
        x2_bgmSlotLevelSet(0);
    } else {
        x2_soundSlotSetVolume(0, code, value);
    }
    return 1;
}

/* The second argument is the frame count passed to unitFadeTo (ov01/unit_fade.c). */
int x2_unitFade(SbThread *call) {
    BattleUnit *unit;
    int unitIndex;
    int frames;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    frames = x2_vmArgGet(call, 2);
    x2_unitFadeTo(unit, frames, x2_vmArgGet(call, 3));
    return 1;
}

/* Native stockGet: the key of the unit in action stock slot argument 1, or 0 for an empty or invalid slot. */
int x2_stockGet(SbThread *call) {
    s16 key;
    BattleUnit *owner;
    int slot;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    key = 0;
    slot = x2_vmArgGet(call, 1);
    if (slot >= 0 && slot < ACT_STOCK_SLOTS) {
        owner = x2_actStockGet()->stock[slot];
        if (owner != 0 && owner->stats != 0) {
            key = owner->stats->key;
        }
    }
    return key;
}

int x2_unitMotWait(SbThread *call, int *waiting) {
    BattleUnit *unit;
    int unitIndex;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    if (unit == 0 || unit->unit == 0) {
        return 1;
    }
    if (unit->flags & 0x10) {
        *waiting = 1;
    }
    if (x2_unitIsDone(unit) == 0) {
        *waiting = 1;
    }
    return 1;
}

int x2_partsHide(SbThread *call) {
    int unitIndex;
    BattleUnit *unit;
    struct XenoActor *actor;
    const char *partName;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    actor = unit->unit;
    partName = x2_vmKeyedEntryGet(call, x2_vmArgGet(call, 2));
    x2_XenoActorHidePart(actor, partName);
    return 1;
}

int x2_partsShow(SbThread *call) {
    int unitIndex;
    BattleUnit *unit;
    struct XenoActor *actor;
    const char *partName;

    if (x2_VM_PLUGIN_CNT_GET(call) < 2) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitIndex = x2_vmArgGet(call, 1);
    unit = x2_unitPtrGet(unitIndex);
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    actor = unit->unit;
    partName = x2_vmKeyedEntryGet(call, x2_vmArgGet(call, 2));
    x2_XenoActorShowPart(actor, partName);
    return 1;
}

int x2_debPut(void) {
    return 1;
}

/* Native sampPadRead: the d-pad bits of pad 0 - pressed (argument 1), repeated
 * (2) or held (any other value). */
int x2_sampPadRead(SbThread *call) {
    int value;

    if (x2_VM_PLUGIN_CNT_GET(call) <= 0) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    switch (x2_vmArgGet(call, 1)) {
    case 1: value = x2_PadData[0].directionPressed; break;
    case 2: value = x2_PadData[0].directionRepeated; break;
    default: value = x2_PadData[0].directionHeld; break;
    }
    return value;
}

int x2_sampFontPut(SbThread *call) {
    int index;
    int slot;
    int raw;
    char *key;

    if (x2_VM_PLUGIN_CNT_GET(call) < 3) {
        x2_sbSlotJumpRequest(call, SB_JUMP_ARGUMENTS);
        return 0;
    }
    index = x2_vmArgGet(call, 1);
    slot = x2_vmArgGet(call, 2);
    raw = x2_vmArgGet(call, 3);
    key = x2_vmKeyedEntryGet(call, raw);
    x2_xglFontPrint(index, slot, -1, key);
    return 1;
}

/* Native method tables of the samp, deb and bat owners registered at runtime start-up. */
SbNativeMethod x2_sampMethods[] = {
    {"fontPut", x2_sampFontPut},
    {"padRead", x2_sampPadRead},
    {0, 0},
};

SbNativeMethod x2_debMethods[] = {
    {"put", x2_debPut},
    {0, 0},
};

SbNativeMethod x2_batMethods[] = {
    {"posDataSet", x2_posDataSet},
    {"monsTblSet", x2_monsTblSet},
    {"monsSetNoGet", x2_monsSetNoGet},
    {"thinkSet", x2_thinkSet},
    {"thinkSet2", x2_thinkSet2},
    {"thinkSetEnd", x2_thinkSetEnd},
    {"atkTbl", x2_atkTbl},
    {"atkTblGet", x2_atkTblGet},
    {"cameraSet", x2_cameraSet},
    {"actorGet", x2_actorGet},
    {"unitParaGet", x2_unitParaGet},
    {"unitParaSet", x2_unitParaSet},
    {"createEffect", x2_createEffect},
    {"createEffectPos", x2_createEffectPos},
    {"loadEffect", x2_loadEffect},
    {"loadWaitEffect", x2_loadWaitEffect},
    {"tecParaGet", x2_tecParaGet},
    {"unitStatGet", x2_unitStatGet},
    {"unitStatSet", x2_unitStatSet},
    {"counterBoost", x2_counterBoost},
    {"boost", x2_boost},
    {"VPadEnable", x2_VPadEnable},
    {"VPadDisable", x2_VPadDisable},
    {"VPadSet", x2_VPadSet},
    {"msgPut", x2_msgPut},
    {"msgPutWait", x2_msgPutWait},
    {"setFog", x2_batSetFog},
    {"setMoveCmd", x2_setMoveCmd},
    {"initLight", x2_initLight},
    {"setLight", x2_batSetLight},
    {"pari", x2_pari},
    {"partyDataGet", x2_partyDataGet},
    {"partyDataSet", x2_partyDataSet},
    {"plPosInit", x2_plPosInit},
    {"plDirInit", x2_plDirInit},
    {"unitCreate", x2_unitCreate},
    {"unitLoad", x2_unitLoad},
    {"unitLoadWait", x2_unitLoadWait},
    {"unitBind", x2_unitBind},
    {"unitBind2", x2_unitBind2},
    {"arrowOn", x2_arrowOn},
    {"arrowOff", x2_arrowOff},
    {"bgmPlay", x2_bgmPlay},
    {"bgmStop", x2_bgmStop},
    {"unitTblBitGet", x2_unitTblBitGet},
    {"frameCntGet", x2_frameCntGet},
    {"ETGet", x2_ETGet},
    {"unitDirChk", x2_unitDirChk},
    {"runEffSet", x2_runEffSet},
    {"decoDisp", x2_decoDisp},
    {"decoDisp2", x2_decoDisp2},
    {"namePut", x2_namePut},
    {"scale", x2_batScale},
    {"streamPlay", x2_streamPlay},
    {"unitDirGet", x2_unitDirGet},
    {"unitDefAreaGet", x2_unitDefAreaGet},
    {"cfFlagSet", x2_cfFlagSet},
    {"bgmFade", x2_batBgmFade},
    {"unitFade", x2_unitFade},
    {"stockGet", x2_stockGet},
    {"unitMotWait", x2_unitMotWait},
    {"partsHide", x2_partsHide},
    {"partsShow", x2_partsShow},
    {0, 0},
};


/* Registers two command tables with sbNativeOwnerAdd, then clears the state the runtime commands write: the two words
 * of runEffSet, the BGM index, the light block and both vectors. */
void x2_runtimeInitState(void) {
    x2_sbNativeOwnerAdd("samp", x2_sampMethods);
    x2_sbNativeOwnerAdd("deb", x2_debMethods);
    runEffFirst = 0;
    runEffSecond = 0;
    bgmIndex = 0;
    memset(&lightBlock, 0, sizeof(XenoLight));
    memset(&runtimePos, 0, sizeof(DoublewordVector4));
    memset(&runtimeDir, 0, sizeof(DoublewordVector4));
}

/* Runtime start-up: resets the native counts and the state, registers the bat command table, then runs the math
 * and camera registration calls. */
void x2_runtimeInit(void) {
    x2_sbResetNativeCounts();
    x2_runtimeInitState();
    x2_sbNativeOwnerAdd("bat", x2_batMethods);
    x2_mathRegisterNatives();
    x2_cameraRegisterNatives();
}
