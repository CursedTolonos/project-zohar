#include "common.h"
#include "x2_sound.h"

#include "ov01/handle_table.h"

/* The handle table (handle_state.c reads and sets the state word of each record) and its bump cursor. */
HandleSlot x2_handleSlots[HANDLE_SLOT_COUNT];
static unsigned int handleBumpCursor;

/* Clears the handle table, runs x2_snd_bank_free for slot 0 and for each of the six handles, and resets the bump
 * cursor. */
void x2_handleTableInit(void) {
    int i;

    memset(x2_handleSlots, 0, sizeof(x2_handleSlots));
    x2_snd_bank_free(0);
    for (i = 0; i < HANDLE_SLOT_COUNT; i++) {
        x2_snd_bank_free(i + HANDLE_BASE);
    }
    handleBumpCursor = HANDLE_BUMP_START;
}

/* Allocates a slot: fromBump 0 takes a fixed-address slot, otherwise the slot gets `size` bytes from the bump cursor.
 */
int x2_handleAlloc(int fromBump, unsigned int size) {
    int i;
    int first;
    int end;
    unsigned int bumpEnd;
    unsigned int bumpStart;
    HandleSlot *slot;
    unsigned int *bumpCursor;

    if (fromBump == 0) {
        first = 0;
        end = HANDLE_FIXED_SLOT_COUNT;
    } else {
        first = HANDLE_FIXED_SLOT_COUNT;
        end = HANDLE_SLOT_COUNT;
    }
    i = first;
    if (i < end) {
        slot = &x2_handleSlots[i];
        for (; i < end; i++, slot++) {
            if (slot->inUse == 0) {
                slot->inUse = 1;
                if (fromBump == 0) {
                    slot->address = HANDLE_FIXED_BASE + (i - first) * HANDLE_FIXED_STRIDE;
                } else {
                    bumpCursor = &handleBumpCursor;
                    bumpStart = *bumpCursor;
                    bumpEnd = bumpStart + size;
                    if (bumpEnd > HANDLE_FIXED_BASE) {
                        return -1;
                    }
                    slot->address = bumpStart;
                    *bumpCursor = bumpEnd;
                }
                return i + HANDLE_BASE;
            }
        }
    }
    return -1;
}

/* Returns the sound memory address of an in-use handle, 0 when the handle is free. */
int x2_handleAddressGet(int handle) {
    int index;

    if (handle < HANDLE_BASE || handle >= HANDLE_BASE + HANDLE_SLOT_COUNT) {
        return 0;
    }
    index = handle - HANDLE_BASE;
    if (x2_handleSlots[index].inUse == 0) {
        return 0;
    }
    return x2_handleSlots[index].address;
}

/* Frees an in-use handle: clears its three words and calls x2_snd_bank_free. Returns 1, or 0 when it was free. */
int x2_handleFree(int handle) {
    int index;

    if (handle < HANDLE_BASE || handle >= HANDLE_BASE + HANDLE_SLOT_COUNT) {
        return 0;
    }
    index = handle - HANDLE_BASE;
    if (x2_handleSlots[index].inUse == 0) {
        return 0;
    }
    x2_handleSlots[index].inUse = 0;
    x2_handleSlots[index].address = 0;
    x2_handleSlots[index].state = 0;
    x2_snd_bank_free(handle);
    return 1;
}
