#include "common.h"
#include "ov01/handle_table.h"
#include "ov01/handle_state.h"
#include "main/se_bank_load.h"

/*
 * Partial layout of one HandleSlot record (handle_table.c's table): the state word is its
 * first word (HandleSlot.inUse, typed int here); the other 8 bytes are not used by these functions.
 */
struct HandleSlotState {
    int state;
    unsigned char unmodeled_04[8];
};


/* Sets the state word of handle to 1 and returns the byte offset of its record. */
int x2_handleStateSet(int handle) {
    int handleIndex;
    int slotOffset;

    if (handle < HANDLE_BASE || handle >= HANDLE_BASE + HANDLE_SLOT_COUNT) {
        return 0;
    }
    handleIndex = handle - HANDLE_BASE;
    slotOffset = handleIndex * HANDLE_RECORD_SIZE;
    x2_handleSlots[handleIndex].state = 1;
    return slotOffset;
}

/* Returns the state word of handle. */
int x2_handleStateGet(unsigned int handle) {
    unsigned int handleIndex;

    if (handle < (unsigned int)HANDLE_BASE || handle >= (unsigned int)(HANDLE_BASE + HANDLE_SLOT_COUNT)) {
        return 0;
    }
    handleIndex = handle - HANDLE_BASE;
    return x2_handleSlots[handleIndex].state;
}

/* Starts the SE voice `code` tagged with voiceTag (the owner's handle, in the top byte). */
void x2_seVoiceStartTagged(int voiceTag, int code) {
    x2_seVoiceStartDefault((voiceTag << SE_VOICE_TAG_SHIFT) + code);
}
