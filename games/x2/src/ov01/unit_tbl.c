#include "common.h"
#include "shared.h"
#include "main/game_camera.h"
#include "ov01/unit_cmd.h"
#include "ov01/unit_tbl.h"
#include "ov01/calc.h"

/* The original tested BattleUnit.flags through a doubleword read at object +8: flag bit 0x1 set and bit 0x4 clear. */
#define UNIT_CALLBACK_FLAG1_ONLY 0x1
#define UNIT_CALLBACK_FLAG1_FLAG4_MASK 0x5

/* Slot layout of unitTbl: players use slots 0 to UNIT_PL_SLOTS - 1, enemies the next UNIT_EN_SLOTS of UNIT_TBL_SLOTS.
 */
#define UNIT_PL_SLOTS 3
#define UNIT_EN_SLOTS 5
#define UNIT_TBL_SLOTS 8

/* The unit objects of the battle: players first, then enemies. */
extern BattleUnit *x2_unitTbl[UNIT_TBL_SLOTS];
extern int x2_unitPlNum;
extern int x2_unitEnNum;

int x2_unitTblGet(int side, BattleUnit ***table) {
    if (side == UNIT_SIDE_PLAYER) {
        *table = x2_unitTbl;
        return UNIT_PL_SLOTS;
    }
    if (side == UNIT_SIDE_ENEMY) {
        *table = &x2_unitTbl[UNIT_PL_SLOTS];
        return UNIT_EN_SLOTS;
    }
    *table = x2_unitTbl;
    return UNIT_TBL_SLOTS;
}

/*
 * Stores object in the first empty slot of the side's range: side 0 uses
 * slots 0..2 (player units), side 1 uses slots 3..7 (enemy units). Other
 * sides are rejected. Returns 1 when a slot was filled, 0 otherwise.
 */
int x2_unitTblSet(int side, BattleUnit *object) {
    int first;
    int end;
    int i;

    if (side == UNIT_SIDE_PLAYER) {
        first = 0;
        end = UNIT_PL_SLOTS;
    } else if (side == UNIT_SIDE_ENEMY) {
        first = UNIT_PL_SLOTS;
        end = UNIT_TBL_SLOTS;
    } else {
        return 0;
    }
    for (i = first; i < end; i++) {
        if (x2_unitTbl[i] == 0) {
            x2_unitTbl[i] = object;
            if (i < UNIT_PL_SLOTS) {
                x2_unitPlNum++;
            } else {
                x2_unitEnNum++;
            }
            return 1;
        }
    }
    return 0;
}

int x2_unitTblRemove(BattleUnit *object) {
    BattleUnit **units = x2_unitTbl;
    int i;

    for (i = 0; i < UNIT_TBL_SLOTS; i++) {
        if (units[i] == object) {
            units[i] = 0;
            if (i < UNIT_PL_SLOTS) {
                x2_unitPlNum--;
            } else {
                x2_unitEnNum--;
            }
            return 1;
        }
    }
    return 0;
}

int x2_unitNumGet(int side) {
    int count;

    if (side == UNIT_SIDE_PLAYER) {
        count = x2_unitPlNum;
    } else if (side == UNIT_SIDE_ENEMY) {
        count = x2_unitEnNum;
    } else {
        count = x2_unitPlNum + x2_unitEnNum;
    }
    return count;
}

/* Counts the non-null units of side whose flags word has bit 0x4 clear. */
int x2_unitLiveNumGet(int side) {
    BattleUnit **records;
    BattleUnit **cursor;
    int count;
    int remaining;
    int flagClearCount;

    count = x2_unitTblGet(side, &records);
    flagClearCount = 0;
    if (count > 0) {
        cursor = records;
        remaining = count;
        do {
            BattleUnit *record = *cursor;

            cursor++;
            if (record != 0 && !(record->flags & 4)) {
                flagClearCount++;
            }
            remaining--;
        } while (remaining != 0);
    }
    return flagClearCount;
}

/* Counts the units of side with bit 0x4 clear that calcStatGet accepts (returns 0) for (2, 1). */
int x2_unitLiveNumGet2(int side) {
    BattleUnit **records;
    int count;
    int i;
    int acceptedCount;

    acceptedCount = 0;
    i = 0;
    count = x2_unitTblGet(side, &records);
    if (count > 0) {
        do {
            BattleUnit *record = records[i];

            i++;
            if (record != 0 && !(record->flags & 4)) {
                if (x2_calcStatGet(record, 2, 1) == 0) {
                    acceptedCount++;
                }
            }
        } while (i < count);
    }
    return acceptedCount;
}

/* Counts the non-null units of side whose flags word has bit 0x4 set. */
int x2_unitDownNumGet(int side) {
    BattleUnit **records;
    BattleUnit **cursor;
    int count;
    int remaining;
    int flagSetCount;

    count = x2_unitTblGet(side, &records);
    flagSetCount = 0;
    if (count > 0) {
        cursor = records;
        remaining = count;
        do {
            BattleUnit *record = *cursor;

            cursor++;
            if (record != 0 && (record->flags & 4)) {
                flagSetCount++;
            }
            remaining--;
        } while (remaining != 0);
    }
    return flagSetCount;
}

/*
 * Counts the non-null units of side whose flags word has bit 0x1 set and
 * bit 0x4 clear.
 */
int x2_busyUnitChk(int side) {
    BattleUnit **records;
    BattleUnit **cursor;
    int count;
    int remaining;
    int flag1ClearCount;

    count = x2_unitTblGet(side, &records);
    flag1ClearCount = 0;
    if (count > 0) {
        cursor = records;
        remaining = count;
        do {
            BattleUnit *record = *cursor;

            cursor++;
            if (record != 0 &&
                (record->flags & UNIT_CALLBACK_FLAG1_FLAG4_MASK) == UNIT_CALLBACK_FLAG1_ONLY) {
                flag1ClearCount++;
            }
            remaining--;
        } while (remaining != 0);
    }
    return flag1ClearCount;
}

/*
 * Counts the non-null units of side whose command queue is not empty, plus
 * the ones whose move effect has not finished.
 */
int x2_unitNumBusyGet(int side) {
    BattleUnit **records;
    int keyHigh;
    int keyLow;
    int count;
    int i;
    int busyCount;

    count = x2_unitTblGet(side, &records);
    busyCount = 0;
    for (i = 0; i < count; i++) {
        if (records[i] != 0) {
            x2_unitMoveKey(records[i], &keyHigh, &keyLow);
            if (x2_unitQueueIsEmpty(records[i]) == 0 || x2_unitEffectKeyFree(records[i], keyHigh, keyLow) == 0) {
                busyCount++;
            }
        }
    }
    return busyCount;
}

/* Index of target in the combined unit table (side 2), or -1 when absent. */
int x2_unitNoGet(BattleUnit *target) {
    BattleUnit **records;
    BattleUnit **cursor;
    int count;
    int i;

    count = x2_unitTblGet(UNIT_SIDE_ALL, &records);
    i = 0;
    if (count > 0) {
        cursor = records;
        do {
            BattleUnit *record = *cursor;

            cursor++;
            if (record != 0 && record == target) {
                return i;
            }
            i++;
        } while (i < count);
    }
    return -1;
}

/* Entry index of the combined unit table (side 2), or 0 when out of range. */
BattleUnit *x2_unitPtrGet(int index) {
    BattleUnit **records;
    int count;

    count = x2_unitTblGet(UNIT_SIDE_ALL, &records);
    if (count <= index || index < 0) {
        return 0;
    }
    return records[index];
}
