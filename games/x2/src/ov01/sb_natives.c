#include "common.h"
#include "unaligned.h"
#include "main/sef.h"
#include "ov01/mons_slot_show.h"
#include "ov01/battle_init.h"
#include "ov01/unit_tbl.h"
#include "ov01/calc.h"
#include "ov01/effect_pos.h"
#include "ov01/data_record_get.h"
#include "ov01/think_dispatch.h"
#include "ov01/sb_vm.h"
#include "ov01/sb_natives.h"
#include "ov01/handle_state.h"
#include "x2_release.h"
#include "x2_sb_ref.h"
#include "ov01/cmd_exec.h"

/*
 * A native receives the running thread. Its operand stack holds 4-byte words: sp words are in use,
 * and the word just below the top is the current frame's argument count. Each argument owns an
 * 8-byte slot that ends below that count word, its low word first.
 */

/* The argument count of the current call: the word below the stack top. */
int x2_VM_PLUGIN_CNT_GET(SbThread *thread) {
    return thread->stack[thread->sp - 1];
}

#include "shared.h"
#include "ov01/choice_menu.h"

/*
 * Argument slots step by 8 bytes below the count word. The tag of argument k
 * is the low byte of its high word (the tag word of its slot), which lies VM_ARG_TAG_BASE bytes
 * below the stack top for the newest argument.
 */
enum { VM_ARG_SLOT_BYTES = 8, VM_ARG_TAG_BASE = -8 };

/* Returns the low word of argument argIndex (1-based) of the current call. */
int x2_vmArgGet(SbThread *thread, int argIndex) {
    int *frameTop;
    int argCount;

    frameTop = thread->stack + thread->sp;
    argCount = frameTop[-1];
    if (argCount < argIndex || argIndex == 0) {
        x2_sbFatal(thread);
    }
    return frameTop[-3 - 2 * (argCount - argIndex)];
}

/* Returns the high word of argument argIndex (1-based) of the current call. */
int x2_vmArgGetHigh(SbThread *thread, int argIndex) {
    int *frameTop;
    int argCount;

    frameTop = thread->stack + thread->sp;
    argCount = frameTop[-1];
    if (argCount < argIndex || argIndex == 0) {
        x2_sbFatal(thread);
    }
    return frameTop[-2 - 2 * (argCount - argIndex)];
}

/*
 * Reports whether argument argIndex has a zero tag byte: the first byte of
 * its slot's high word. An index past the frame's argument count returns 1.
 */
int x2_vmArgTagIsZero(SbThread *thread, int argIndex) {
    int *frameTop;
    int argCount;

    frameTop = thread->stack + thread->sp;
    if (argIndex == 0) {
        x2_sbFatal(thread);
    }
    argCount = frameTop[-1];
    if (!(argCount >= argIndex)) {
        return 1;
    }
    return ((unsigned char *)frameTop)[VM_ARG_TAG_BASE - (argCount - argIndex) * VM_ARG_SLOT_BYTES] == 0;
}

/* Script values tagged VM_KEY_TAG_ENTRY in bits 20..23 are keys of the keyed table. */
#define VM_KEY_TAG_MASK 0xF00000
#define VM_KEY_TAG_ENTRY 0x200000

/* Address of the keyed-table entry a tagged key names, or 0 for an untagged
 * value or a key past the table. */
char *x2_vmKeyedEntryGet(SbThread *thread, int key) {
    if (x2_release_is_japanese()) {
        /* In the Japanese release, script strings lie inline after global_offset inside the SB image. */
        return (char *)thread->image + thread->image->global_offset + key;
    }
    /* The keyed table is the SBL library image: entry counts its entries, code_offset locates the index array of
     * offsets and global_offset the data they point into (both offsets from the image start). */
    struct SbImageHeader *table = x2_sb_deref(thread->image->keys);
    int index;

    if ((key & VM_KEY_TAG_MASK) != VM_KEY_TAG_ENTRY || table == 0) {
        return 0;
    }
    index = key & ~VM_KEY_TAG_MASK;
    if (index < 0 || !(index < table->entry)) {
        return 0;
    }
    return (char *)table + table->global_offset + ((int *)((char *)table + table->code_offset))[index];
}

/* Address of global index of the thread's image (the table sbGlobalGet reads); what lies there depends on the
 * caller (a message for sbOpSend, an attack table for atkTbl). */
void *x2_vmEntryGet(SbThread *thread, int index) {
    return (int *)((char *)thread->image + thread->image->global_offset) + index;
}

/*
 * Entry `index` holds word offsets from the entry array; returns the entry
 * that word `subIndex` of it points to.
 */
int *x2_vmSubEntryGet(SbThread *thread, int index, int subIndex) {
    int *base = (int *)((char *)thread->image + thread->image->global_offset);
    int *entry = base + index;

    return base + entry[subIndex];
}

/* Empty in this build: sbFatal passes the thread and its pc, as for a debug report. */
void x2_sbFatalReport(SbThread *thread, int pc) {}

/*
 * Copies the 32-bit word at source to destination; either may sit at a halfword position of the code stream
 * (UnalignedWordCopy, see unaligned.h).
 */
void x2_wordCopyUnaligned(void *destination, void *source) {
    UnalignedWordCopy(destination, source);
}

/* Entry chosen by posDataSet; posDataGet returns it. */
static int *posDataEntry;

int x2_posDataSet(SbThread *thread) {
    int entryIndex;

    if (x2_VM_PLUGIN_CNT_GET(thread) <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    entryIndex = x2_vmArgGet(thread, 1);
    posDataEntry = x2_vmSubEntryGet(thread, entryIndex, 0);
    return 1;
}

/* Returns the entry posDataSet stored: the effect position table (effectPosTableSet). */
struct EffectPosRecord *x2_posDataGet(void) {
    return (struct EffectPosRecord *)posDataEntry;
}

/* The monster table entry monsTblSet selected (the enemy list, an array of spawn records); monsTblGet returns it.
 * While monsTblSet works it is its cursor over the candidate list, entries {table, value}. */
static int *monsTblEntry;

/* At most this many candidates in a monster table list (the list ends at an entry whose table word is 0). */
#define MONS_TBL_CANDIDATES_MAX 1000

/*
 * Native monsTblSet(list, choice): counts the candidates of global list `list` (entries {table, value}, ended by a
 * zero table word), takes candidate `choice` (0 when out of range), passes its value to monsTblMapNoSet and selects
 * the first entry of its table. Jumps to SB_JUMP_ARGUMENTS without two arguments or candidates.
 */
int x2_monsTblSet(SbThread *thread) {
    int count;
    int choice;
    int *entry; /* the chosen entry goes through a local before monsTblEntry, as in the original's register use */

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    for (count = 0; count < MONS_TBL_CANDIDATES_MAX; count++) {
        monsTblEntry = x2_vmSubEntryGet(thread, x2_vmArgGet(thread, 1), count);
        if (monsTblEntry[0] == 0) {
            break;
        }
    }
    if (count <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    choice = x2_vmArgGet(thread, 2);
    if (choice >= count) {
        choice = 0;
    }
    entry = x2_vmSubEntryGet(thread, x2_vmArgGet(thread, 1), choice);
    monsTblEntry = entry;
    x2_monsTblMapNoSet(entry[1]);
    monsTblEntry = x2_vmSubEntryGet(thread, monsTblEntry[0], 0);
    return 1;
}

/* Returns the monster table entry monsTblSet selected. */
void *x2_monsTblGet(void) {
    return monsTblEntry;
}

int x2_monsSetNoGet(void) {
    return x2_cfMonsSetNoGet();
}

/* First argument of the last cameraSet call, stored as given. */
static int cameraSetting;

int x2_cameraSet(SbThread *thread) {
    if (x2_VM_PLUGIN_CNT_GET(thread) <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    cameraSetting = x2_vmArgGet(thread, 1);
    return 1;
}

/* Returns the value cameraSet stored. */
int x2_cameraSettingGet(void) {
    return cameraSetting;
}

int x2_thinkSet(SbThread *thread) {
    BattleUnit *unitOne;
    BattleUnit *unitFour;
    int argTwo;
    int argThree;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 4) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitOne = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unitOne == 0 || unitOne->stats == 0) {
        return 0;
    }
    unitFour = x2_unitPtrGet(x2_vmArgGet(thread, 4));
    argTwo = x2_vmArgGet(thread, 2);
    argThree = x2_vmArgGet(thread, 3);
    x2_thinkDispatch(unitOne, argTwo, argThree, unitFour);
    x2_thinkSendEnd(unitOne);
    return 1;
}

int x2_thinkSet2(SbThread *thread) {
    BattleUnit *unitOne;
    BattleUnit *unitFour;
    int argTwo;
    int argThree;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 4) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unitOne = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unitOne == 0 || unitOne->stats == 0) {
        return 0;
    }
    unitFour = x2_unitPtrGet(x2_vmArgGet(thread, 4));
    argTwo = x2_vmArgGet(thread, 2);
    argThree = x2_vmArgGet(thread, 3);
    x2_thinkDispatch(unitOne, argTwo, argThree, unitFour);
    return 1;
}

int x2_thinkSetEnd(SbThread *thread) {
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(thread) <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0) {
        return 0;
    }
    x2_thinkSendEnd(unit);
    return 1;
}

int x2_atkTbl(SbThread *thread) {
    BattleUnit *unit;
    int value;
    int entryIndex;
    AtkTbl *table;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    value = 0xA;
    if (x2_vmArgTagIsZero(thread, 3) == 0) {
        value = x2_vmArgGet(thread, 3);
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    entryIndex = x2_vmArgGet(thread, 2);
    table = x2_vmEntryGet(thread, entryIndex);
    if (unit == 0 || unit->stats == 0) {
        table->count = 0;
        return 0;
    }
    return x2_atkTblBuild(unit, table, value);
}

int x2_atkTblGet(SbThread *thread) {
    int argOne;
    int entryIndex;
    AtkTbl *table;
    int argThree;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 3) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    entryIndex = x2_vmArgGet(thread, 2);
    table = x2_vmEntryGet(thread, entryIndex);
    argOne = x2_vmArgGet(thread, 1);
    argThree = x2_vmArgGet(thread, 3);
    return x2_atkTblFieldGet(argOne, table, argThree);
}

/* Returns the actor of unit argument 1 as a script value: its reference number (x2_sb_ref.h). */
int x2_actorGet(SbThread *thread) {
    BattleUnit *unit;

    if (x2_VM_PLUGIN_CNT_GET(thread) <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->unit == 0) {
        return 0;
    }
    return x2_sb_ref(unit->unit);
}

int x2_unitParaGet(SbThread *thread) {
    BattleUnit *unit;
    int argTwo;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->stats == 0) {
        return 0;
    }
    argTwo = x2_vmArgGet(thread, 2);
    return x2_unitParaFieldGet(unit, argTwo);
}

int x2_unitParaSet(SbThread *thread) {
    BattleUnit *unit;
    int argTwo;
    int argThree;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 3) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->stats == 0) {
        return 0;
    }
    argTwo = x2_vmArgGet(thread, 2);
    argThree = x2_vmArgGet(thread, 3);
    x2_unitParaFieldSet(unit, argTwo, argThree);
    return 1;
}

/* The effect key packs the group above bit 12 and the effect index below it. */
int x2_loadEffect(SbThread *thread) {
    int effectGroup;
    int effectIndex;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    effectGroup = x2_vmArgGet(thread, 1);
    effectIndex = x2_vmArgGet(thread, 2);
    x2_sefLoadEffect((effectGroup << 0xC) | effectIndex, effectGroup);
    return 1;
}

int x2_loadWaitEffect(int unused, int *flag) {
    if (x2_sefCheckLoad() != 0) {
        *flag = 1;
    }
    return 1;
}

/* Native createEffect: starts effect (argument 1, argument 2), on the actor of
 * the unit of argument 3 when that argument is given. */
int x2_createEffect(SbThread *thread) {
    BattleUnit *owner;
    int high;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    if (x2_vmArgTagIsZero(thread, 3) != 0) {
        owner = 0;
    } else {
        owner = x2_unitPtrGet(x2_vmArgGet(thread, 3));
    }
    high = x2_vmArgGet(thread, 1);
    x2_effectSendOwned(high, x2_vmArgGet(thread, 2), owner);
    return 1;
}

int x2_createEffectPos(SbThread *thread) {
    Vector4 position;
    float zRaw;
    int positionKey;
    int *pos;
    int argOne;
    int argTwo;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    positionKey = x2_vmArgGet(thread, 3);
    pos = x2_effectPosGet(positionKey);
    if (pos == 0) {
        return 0;
    }
    position.x = (float)pos[0] / 100.0f;
    position.y = (float)pos[1] / 100.0f;
    zRaw = (float)pos[2];
    position.w = 1.0f;
    position.z = zRaw / 100.0f;
    argOne = x2_vmArgGet(thread, 1);
    argTwo = x2_vmArgGet(thread, 2);
    x2_effectStartAtPosition(argOne, argTwo, &position);
    return 1;
}

int x2_tecParaGet(SbThread *thread) {
    int argOne;
    int argTwo;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 2) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    argOne = x2_vmArgGet(thread, 1);
    argTwo = x2_vmArgGet(thread, 2);
    return x2_tecParaFieldGet(argOne, argTwo);
}

int x2_unitStatGet(SbThread *thread) {
    BattleUnit *unit;
    int argTwo;
    int argThree;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 3) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->stats == 0) {
        return 0;
    }
    argTwo = x2_vmArgGet(thread, 2);
    argThree = x2_vmArgGet(thread, 3);
    return x2_calcStatGet(unit, argTwo, argThree);
}

int x2_unitStatSet(SbThread *thread) {
    BattleUnit *unit;
    int argTwo;
    int argThree;

    if (x2_VM_PLUGIN_CNT_GET(thread) < 3) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->stats == 0) {
        return 0;
    }
    argTwo = x2_vmArgGet(thread, 2);
    argThree = x2_vmArgGet(thread, 3);
    x2_calcStatSet(unit, argTwo, argThree);
    return 1;
}

int x2_counterBoost(SbThread *thread) {
    BattleUnit *unit;
    int applied;

    if (x2_VM_PLUGIN_CNT_GET(thread) <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->stats == 0) {
        return 0;
    }
    applied = x2_calcBoostChk(unit, 0);
    if (applied != 0) {
        x2_calcBoost(unit, 0);
        x2_unitEffectStart(unit, 0x140, 7);
        x2_seVoiceStartTagged(2, 1);
        applied = 1;
    }
    return applied;
}

int x2_boost(SbThread *thread) {
    BattleUnit *unit;
    int applied;

    if (x2_VM_PLUGIN_CNT_GET(thread) <= 0) {
        x2_sbSlotJumpRequest(thread, SB_JUMP_ARGUMENTS);
        return 0;
    }
    unit = x2_unitPtrGet(x2_vmArgGet(thread, 1));
    if (unit == 0 || unit->stats == 0) {
        return 0;
    }
    applied = x2_calcBoostChk(unit, 1);
    if (applied != 0) {
        x2_calcBoost(unit, 1);
        x2_unitEffectStart(unit, 0x140, 7);
        x2_seVoiceStartTagged(2, 1);
        applied = 1;
    }
    return applied;
}

int x2_VPadEnable(void) {
    x2_dataVPadModeSet(1);
    return 1;
}

int x2_VPadDisable(void) {
    x2_dataVPadModeSet(0);
    return 1;
}
