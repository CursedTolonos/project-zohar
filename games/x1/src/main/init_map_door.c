#include "common.h"
#include "shared.h"
#include "init_map_door.h"
#include "main/field_step.h"
#include "main/karakama_test.h"
#include "main/near_dir.h"
#include "main/outer_product.h"
#include "main/xgl_dma.h"
#include "main/xgl_thread.h"

/* UwamonoWork.doorMotion */
enum DoorMotion {
    DOOR_MOTION_NONE = 0,
    DOOR_MOTION_SLIDE_FORWARD = 1, /* slides along the model direction */
    DOOR_MOTION_SLIDE_BACK = 2,
    DOOR_MOTION_RISE = 3,
    DOOR_MOTION_SINK = 4
};

#define DOOR_FLAG_INITIALIZED 0x80000000U
#define DOOR_FAR_DISTANCE 65535.0f    /* CheckDoorDist result when the player is on another floor */
#define DOOR_FLOOR_TOLERANCE 2.0f     /* largest height difference that still counts as near */
#define DOOR_SWITCH_ANGLE 1.04719758f /* facing cone (60 degrees) of the door switch */
#define DOOR_AUTO_HOLD_FRAMES 0x10    /* frames an auto door stays open after the player leaves */
#define DOOR_HALF_AUTO_HOLD_FRAMES 0xC

extern MapUnitRecord x1_MapUnit[MAP_UNIT_COUNT];

float x1_CheckDoorDist(MapUnitRecord *door);
int x1_CheckDoorSwitch(MapUnitRecord *door);
void x1_DoorCommonFunc(MapUnitRecord *door);
void x1_DoorOpenStanbyFunc(MapUnitRecord *door);
void x1_EventDoorStanbyFunc(MapUnitRecord *door);
void x1_EventDoorOpenOpeFunc(MapUnitRecord *door);
void x1_EventDoorOpenNowFunc(MapUnitRecord *door);
void x1_AutoDoorOpenOpeFunc(MapUnitRecord *door);
void x1_AutoDoorOpenNowFunc(MapUnitRecord *door);
void x1_HalfAutoDoorOpenNowFunc(MapUnitRecord *door);
void x1_MjDoorStanbyFunc(MapUnitRecord *door);
void x1_AutoDoorStanbyFunc(MapUnitRecord *door);
void x1_AutoDoorCloseOpeFunc(MapUnitRecord *door);
void x1_EventDoorCloseOpeFunc(MapUnitRecord *door);
void x1_MAP_updateUnitDoor(MapUnitRecord *door);
void x1_AutoDoorFunc(MapUnitRecord *door);
void x1_EventDoorFunc(MapUnitRecord *door);
void x1_HalfAutoDoorFunc(MapUnitRecord *door);
void x1_MjDoorFunc(MapUnitRecord *door);
void x1_DoubleDoorFunc(MapUnitRecord *door);

/*
 * A door is a part of the map model. Its unit's basis is the part's matrix in the model:
 * the first row is the direction the door slides in, the last row its translation, which
 * the door moves. The door keeps its closed place in doorPosition, its size in dimensions,
 * its phase in actionSub, its open frame in sequenceNo and the frames it stays open in
 * sequenceSub. The script gives the parameters in the work area (UwamonoWork).
 */
static float *DoorModelPosition(MapUnitRecord *door) {
    return door->basis[3];
}

static const float *DoorModelDirection(const MapUnitRecord *door) {
    return door->basis[0];
}

/*
 * The door unit's position is its logical place whenever its update starts (the field step has
 * given it back), and the update leaves the part's translation equal to it. Takes the part's
 * translation back to that place after the picture wrote the shown one.
 */
static void DoorPartPlace(MapUnitRecord *door) {
    if (door->basis == 0) {
        return;
    }
    DoorModelPosition(door)[0] = door->position.x;
    DoorModelPosition(door)[1] = door->position.y;
    DoorModelPosition(door)[2] = door->position.z;
}

const char x1_doorInfoFormat[56] = "InitMapDoor id=%d kind=%d doorType=%d doorRange=%f\n";

const char x1_doorPositionFormat[32] = "doorpos[X]=%f Y=%f Z=%f\n";

const char x1_doorHitSizeFormat[32] = "hitsize[X]=%f Y=%f Z=%f\n";

const char x1_doorRangeFormat[40] = "range=%f scope=%f spd=%d\n";

/*
 * Initializes one door unit: places its parts, copies its parameters to the
 * linked door (if any), sets the starting open phase and marks it initialized.
 * Prints the setup when printflg is set.
 */
void x1_InitMapDoor(MapUnitRecord *door) {
    UwamonoWork *params = &door->uwamono;
    int linked_index;
    signed char door_type;

    x1_GetPartsPos(door);
    door->doorPosition = door->position;
    x1_GetPartsSize(door);
    if (params->travelDistance == 0.0f) {
        params->travelDistance = door->dimensions.x + door->dimensions.x;
    }
    door->update = x1_MAP_updateUnitDoor;
    if (door->actionSub != DOOR_PHASE_LINKED) {
        door->actionSub = DOOR_PHASE_CLOSED;
    }
    linked_index = params->linkUnit;
    /* The original took any index but -1. No door of the disc has another one: the scripts
     * set the link to 0, to -1 (Unit_CreateUwamono) or to a unit slot (Uwamono.SetItem and
     * SetSymbol through Unit.getSerial), so the test only keeps a damaged record in range. */
    if (linked_index >= 0 && linked_index < MAP_UNIT_COUNT) {
        UwamonoWork *linked_params = &x1_MapUnit[linked_index].uwamono;
        linked_params->doorOpenFrames = params->doorOpenFrames;
        linked_params->size[0] = params->size[0];
        linked_params->size[1] = params->size[1];
        linked_params->size[2] = params->size[2];
        linked_params->sizeOffset[0] = params->sizeOffset[0];
        linked_params->sizeOffset[1] = params->sizeOffset[1];
        linked_params->sizeOffset[2] = params->sizeOffset[2];
        linked_params->travelDistance = params->travelDistance;
        linked_params->triggerDistance = params->triggerDistance;
        x1_MapUnit[linked_index].actionSub = DOOR_PHASE_LINKED;
        x1_GetPartsPos(&x1_MapUnit[linked_index]);
        x1_MapUnit[linked_index].doorPosition = x1_MapUnit[linked_index].position;
    }
    door_type = params->doorType;
    if (door_type == DOOR_TYPE_AUTO && x1_CheckDoorDist(door) < params->triggerDistance) {
        params->signal = door_type;
        door->actionSub = DOOR_PHASE_OPEN;
    }
    if (params->signal == 1) {
        door->actionSub = DOOR_PHASE_OPEN;
    }
    params->aimMask = 0;
    door->flags |= DOOR_FLAG_INITIALIZED;
    if (!x1_printflg) {
        return;
    }
    printf(x1_doorInfoFormat, door->serial, params->kind, params->doorType, params->travelDistance);
    printf(x1_doorPositionFormat, door->doorPosition.x, door->doorPosition.y, door->doorPosition.z);
    printf(x1_doorHitSizeFormat, door->dimensions.x, door->dimensions.y, door->dimensions.z);
    printf(x1_doorRangeFormat, params->travelDistance, params->triggerDistance, params->doorOpenFrames);
}

/*
 * Per-frame update of a door unit: runs the phase function for its door type,
 * copies the model position back, and moves the linked door with it.
 */
void x1_MAP_updateUnitDoor(MapUnitRecord *door) {
    UwamonoWork *params = &door->uwamono;
    int linked_index = params->linkUnit;
    int linked_valid = linked_index >= 0 && linked_index < MAP_UNIT_COUNT;

    if (x1_Step.dt < 1.0f) {
        /* Between logic frames the picture has written the shown place into the part's matrix:
         * the logic goes on from the place the door was left at. The linked door moves with this
         * one, so its step is begun here, whichever of the two the unit list updates first. */
        DoorPartPlace(door);
        if (linked_valid) {
            DoorPartPlace(&x1_MapUnit[linked_index]);
            x1_UnitStepBegin(&x1_MapUnit[linked_index]);
        }
    }
    /* Case 5 is written before case 4: the original emitted the HalfAutoDoorFunc block first. */
    switch (params->doorType) {
    case DOOR_TYPE_AUTO: x1_AutoDoorFunc(door); break;
    case DOOR_TYPE_EVENT: x1_EventDoorFunc(door); break;
    case DOOR_TYPE_DOUBLE: x1_DoubleDoorFunc(door); break;
    case DOOR_TYPE_HALF_AUTO: x1_HalfAutoDoorFunc(door); break;
    case DOOR_TYPE_MJ: x1_MjDoorFunc(door); break;
    }
    door->position.x = DoorModelPosition(door)[0];
    door->position.y = DoorModelPosition(door)[1];
    door->position.z = DoorModelPosition(door)[2];
    if (params->linkUnit >= 0 && params->linkUnit < MAP_UNIT_COUNT) {
        int index = params->linkUnit;

        MapUnitRecord *linked = &x1_MapUnit[index];

        linked->sequenceNo = door->sequenceNo;
        x1_DoorCommonFunc(linked);
        linked->position.x = DoorModelPosition(linked)[0];
        linked->position.y = DoorModelPosition(linked)[1];
        linked->position.z = DoorModelPosition(linked)[2];
        x1_UnitStepMark(linked);
    }
}

/*
 * Shows the doors between logic frames. The units' positions are placed for the piece by the
 * field step, and the map draw reads the part matrix, so the part's translation takes the
 * shown position. The door's own logic keeps its logical place: DoorPartPlace gives it back.
 */
void x1_MapDoorPartsShow(void) {
    int i;

    for (i = 0; i < MAP_UNIT_COUNT; i++) {
        MapUnitRecord *door = &x1_MapUnit[i];

        if (door->serial < 0 || door->update != x1_MAP_updateUnitDoor || door->basis == 0) {
            continue;
        }
        DoorModelPosition(door)[0] = door->position.x;
        DoorModelPosition(door)[1] = door->position.y;
        DoorModelPosition(door)[2] = door->position.z;
    }
}

/* Runs the auto door phase function for the door's phase. */
void x1_AutoDoorFunc(MapUnitRecord *door) {
    switch (door->actionSub) {
    case DOOR_PHASE_CLOSED: x1_AutoDoorStanbyFunc(door); return;
    case DOOR_PHASE_OPENING: x1_AutoDoorOpenOpeFunc(door); return;
    case DOOR_PHASE_OPEN: x1_AutoDoorOpenNowFunc(door); return;
    case DOOR_PHASE_CLOSING: x1_AutoDoorCloseOpeFunc(door); break;
    case DOOR_PHASE_LINKED: break;
    default: return;
    }
}

/* Runs the event door phase function for the door's phase. */
void x1_EventDoorFunc(MapUnitRecord *door) {
    switch (door->actionSub) {
    case DOOR_PHASE_CLOSED: x1_EventDoorStanbyFunc(door); return;
    case DOOR_PHASE_OPENING: x1_EventDoorOpenOpeFunc(door); return;
    case DOOR_PHASE_OPEN: x1_EventDoorOpenNowFunc(door); return;
    case DOOR_PHASE_CLOSING:
        x1_EventDoorCloseOpeFunc(door);
        /* fall through */
    case DOOR_PHASE_LINKED: return;
    default: return;
    }
}

/* Runs the half-auto door phase function for the door's phase. */
void x1_HalfAutoDoorFunc(MapUnitRecord *door) {
    switch (door->actionSub) {
    case DOOR_PHASE_CLOSED: x1_EventDoorStanbyFunc(door); return;
    case DOOR_PHASE_OPENING: x1_AutoDoorOpenOpeFunc(door); return;
    case DOOR_PHASE_OPEN: x1_HalfAutoDoorOpenNowFunc(door); return;
    case DOOR_PHASE_CLOSING:
        x1_AutoDoorCloseOpeFunc(door);
        /* fall through */
    case DOOR_PHASE_LINKED: return;
    default: return;
    }
}

/* Runs the Mj door phase function for the door's phase. */
void x1_MjDoorFunc(MapUnitRecord *door) {
    switch (door->actionSub) {
    case DOOR_PHASE_CLOSED: x1_MjDoorStanbyFunc(door); return;
    case DOOR_PHASE_OPENING: x1_AutoDoorOpenOpeFunc(door); return;
    case DOOR_PHASE_OPEN: x1_AutoDoorOpenNowFunc(door); return;
    case DOOR_PHASE_CLOSING:
        x1_AutoDoorCloseOpeFunc(door);
        /* fall through */
    case DOOR_PHASE_LINKED: return;
    default: return;
    }
}

void x1_DoubleDoorFunc(MapUnitRecord *door) {
    (void)door;
}

/*
 * Waits while the door is closed. When the player comes within triggerDistance,
 * the door starts opening and plays its move sound.
 */
void x1_AutoDoorStanbyFunc(MapUnitRecord *door) {
    Vector4 position;
    UwamonoWork *params;

    params = &door->uwamono;
    DoorModelPosition(door)[0] = door->doorPosition.x;
    DoorModelPosition(door)[1] = door->doorPosition.y;
    DoorModelPosition(door)[2] = door->doorPosition.z;
    if (x1_CheckDoorDist(door) < params->triggerDistance) {
        door->actionSub = DOOR_PHASE_OPENING;
        if (x1_xglSoundEffectCheckID(params->soundId) != 0) {
            x1_xglSoundEffectStopID(params->soundId, door->slot + 1);
        }
        x1_CheckDoorPos(door, &position);
        x1_xglSoundEffectPosID(params->soundId, &position.x, 1, door->slot + 1);
    }
}

/* Runs the opening motion: open frame (sequenceNo) counts up each frame until it reaches doorOpenFrames, then the door is open. */
void x1_AutoDoorOpenOpeFunc(MapUnitRecord *door) {
    Vector4 position;
    UwamonoWork *params;

    params = &door->uwamono;
    door->sequenceNo = door->sequenceNo + 1;
    x1_CheckDoorPos(door, &position);
    x1_xglSoundEffectPosID(params->soundId, &position.x, 1, door->slot + 1);
    x1_DoorCommonFunc(door);
    if ((short)door->sequenceNo >= params->doorOpenFrames) {
        door->actionSub = DOOR_PHASE_OPEN;
    }
}

/* Steps the door model by its direction vector: forward for slide-forward doors, back for slide-back doors. */
void x1_AutoDoorOpenFuncSub(MapUnitRecord *door) {
    signed char direction;

    direction = door->uwamono.doorMotion;
    if (direction != DOOR_MOTION_SLIDE_BACK) {
        if (direction < DOOR_MOTION_RISE) {
            if (direction == DOOR_MOTION_SLIDE_FORWARD) {
                DoorModelPosition(door)[0] = DoorModelPosition(door)[0] + DoorModelDirection(door)[0];
                DoorModelPosition(door)[2] = DoorModelPosition(door)[2] + DoorModelDirection(door)[2];
            }
        }
    } else {
        DoorModelPosition(door)[0] = DoorModelPosition(door)[0] - DoorModelDirection(door)[0];
        DoorModelPosition(door)[2] = DoorModelPosition(door)[2] - DoorModelDirection(door)[2];
    }
}

/*
 * Holds an open auto door for DOOR_AUTO_HOLD_FRAMES frames, then starts closing
 * once the player is beyond triggerDistance.
 */
void x1_AutoDoorOpenNowFunc(MapUnitRecord *door) {
    Vector4 position;
    unsigned short next_sequenceSub;
    UwamonoWork *params;

    params = &door->uwamono;
    x1_DoorOpenStanbyFunc(door);
    door->sequenceNo = params->doorOpenFrames;
    /* separate load: the compiler reloads sequenceSub for the increment below instead of reusing the compare's value */
    next_sequenceSub = (unsigned short)door->sequenceSub;
    if (door->sequenceSub < DOOR_AUTO_HOLD_FRAMES) {
        door->sequenceSub = next_sequenceSub + 1;
        return;
    }
    if (params->triggerDistance < x1_CheckDoorDist(door)) {
        if (x1_xglSoundEffectCheckID(params->soundId) != 0) {
            x1_xglSoundEffectStopID(params->soundId, door->slot + 1);
        }
        x1_CheckDoorPos(door, &position);
        x1_xglSoundEffectPosID(params->closeSound, &position.x, 1, door->slot + 1);
        door->actionSub = DOOR_PHASE_CLOSING;
        door->sequenceSub = 0;
    }
}

/*
 * Runs the closing motion: open frame (sequenceNo) counts down each frame. The door reopens
 * when the player comes back within triggerDistance, or closes when open frame (sequenceNo) reaches 0.
 */
void x1_AutoDoorCloseOpeFunc(MapUnitRecord *door) {
    Vector4 closing_position;
    Vector4 opening_position;
    UwamonoWork *params;
    unsigned int timer;

    params = &door->uwamono;
    timer = door->sequenceNo;
    timer--;
    door->sequenceNo = timer;
    x1_DoorCommonFunc(door);
    if (x1_CheckDoorDist(door) < params->triggerDistance) {
        if (x1_xglSoundEffectCheckID(params->closeSound) != 0) {
            x1_xglSoundEffectStopID(params->closeSound, door->slot + 1);
        }
        x1_CheckDoorPos(door, &opening_position);
        x1_xglSoundEffectPosID(params->soundId, &opening_position.x, 1, door->slot + 1);
        door->actionSub = DOOR_PHASE_OPENING;
    } else {
        x1_CheckDoorPos(door, &closing_position);
        x1_xglSoundEffectPosID(params->closeSound, &closing_position.x, 1, door->slot + 1);
        if ((short)door->sequenceNo <= 0) {
            door->actionSub = DOOR_PHASE_CLOSED;
        }
    }
}

/* Defined here, not with the data above: in the original object it follows data that the functions above emit into the
 * same section. */
/* Defined here, after the tables of the functions above, to keep .rodata in original address order. */
const char x1_doorOpenFormat[16] = "id=%d DoorOpen\n";

const char x1_doorCloseFormat[24] = "id=%d DoorClose\n";

/* Starts opening an event door once its signal is 1, printing the open message when printflg is set. */
void x1_EventDoorStanbyFunc(MapUnitRecord *door) {
    Vector4 position;
    signed char signal;
    UwamonoWork *params;

    params = &door->uwamono;
    DoorModelPosition(door)[0] = door->doorPosition.x;
    DoorModelPosition(door)[1] = door->doorPosition.y;
    DoorModelPosition(door)[2] = door->doorPosition.z;
    signal = params->signal;
    if (signal == 1) {
        if (x1_printflg != 0) {
            printf(x1_doorOpenFormat, door->serial);
        }
        if (x1_xglSoundEffectCheckID(params->soundId) != 0) {
            x1_xglSoundEffectStopID(params->soundId, door->slot + 1);
        }
        x1_CheckDoorPos(door, &position);
        x1_xglSoundEffectPosID(params->soundId, &position.x, 1, door->slot + 1);
        door->actionSub = signal;
    }
}

/* Runs the opening motion of an event door: open frame (sequenceNo) counts up until it reaches doorOpenFrames. */
void x1_EventDoorOpenOpeFunc(MapUnitRecord *door) {
    Vector4 position;
    UwamonoWork *params;

    params = &door->uwamono;
    door->sequenceNo = door->sequenceNo + 1;
    x1_CheckDoorPos(door, &position);
    x1_xglSoundEffectPosID(params->soundId, &position.x, 1, door->slot + 1);
    x1_DoorCommonFunc(door);
    if ((short)door->sequenceNo >= params->doorOpenFrames) {
        door->actionSub = DOOR_PHASE_OPEN;
    }
}

/*
 * Holds an open event door until its signal drops to 0, then starts
 * closing and plays the close sound.
 */
void x1_EventDoorOpenNowFunc(MapUnitRecord *door) {
    Vector4 position;
    UwamonoWork *params;

    params = &door->uwamono;
    door->sequenceNo = params->doorOpenFrames;
    x1_DoorOpenStanbyFunc(door);
    if (params->signal == 0) {
        if (x1_printflg != 0) {
            printf(x1_doorCloseFormat, door->serial);
        }
        door->actionSub = DOOR_PHASE_CLOSING;
        door->sequenceNo = params->doorOpenFrames;
        if (x1_xglSoundEffectCheckID(params->soundId) != 0) {
            x1_xglSoundEffectStopID(params->soundId, door->slot + 1);
        }
        x1_CheckDoorPos(door, &position);
        x1_xglSoundEffectPosID(params->closeSound, &position.x, 1, door->slot + 1);
    }
}

/* Runs the closing motion of an event door: open frame (sequenceNo) counts down and the door is closed at 0. */
void x1_EventDoorCloseOpeFunc(MapUnitRecord *door) {
    Vector4 position;
    UwamonoWork *params = &door->uwamono;

    door->sequenceNo = (short)door->sequenceNo - 1;
    x1_CheckDoorPos(door, &position);
    x1_xglSoundEffectPosID(params->closeSound, &position.x, 1, door->slot + 1);
    x1_DoorCommonFunc(door);
    if ((short)door->sequenceNo <= 0) {
        door->actionSub = DOOR_PHASE_CLOSED;
    }
}

/*
 * Waits while the door is closed. It starts opening when the player is within
 * triggerDistance and CheckDoorSwitch reports the switch press.
 */
void x1_MjDoorStanbyFunc(MapUnitRecord *door) {
    Vector4 position;
    UwamonoWork *params;

    params = &door->uwamono;
    DoorModelPosition(door)[0] = door->doorPosition.x;
    DoorModelPosition(door)[1] = door->doorPosition.y;
    DoorModelPosition(door)[2] = door->doorPosition.z;
    if (x1_CheckDoorDist(door) < params->triggerDistance && x1_CheckDoorSwitch(door) != 0) {
        door->actionSub = DOOR_PHASE_OPENING;
        if (x1_xglSoundEffectCheckID(params->soundId) != 0) {
            x1_xglSoundEffectStopID(params->soundId, door->slot + 1);
        }
        x1_CheckDoorPos(door, &position);
        x1_xglSoundEffectPosID(params->soundId, &position.x, 1, door->slot + 1);
    }
}

/*
 * Holds an open half-auto door for DOOR_HALF_AUTO_HOLD_FRAMES frames, then starts
 * closing once the player is beyond triggerDistance and signal is 0.
 * An signal of 1 is cleared while the player is within triggerDistance.
 */
void x1_HalfAutoDoorOpenNowFunc(MapUnitRecord *door) {
    Vector4 position;
    float distance;
    float triggerDistance;
    unsigned short next_sequenceSub;
    UwamonoWork *params;

    params = &door->uwamono;
    x1_DoorOpenStanbyFunc(door);
    door->sequenceNo = params->doorOpenFrames;
    /* separate load: the compiler reloads sequenceSub for the increment below instead of reusing the compare's value */
    next_sequenceSub = (unsigned short)door->sequenceSub;
    if (door->sequenceSub < DOOR_HALF_AUTO_HOLD_FRAMES) {
        door->sequenceSub = next_sequenceSub + 1;
        return;
    }
    distance = x1_CheckDoorDist(door);
    triggerDistance = params->triggerDistance;
    if (params->signal == 1 && distance < triggerDistance) {
        params->signal = 0;
    }
    if (triggerDistance < distance && params->signal == 0) {
        door->sequenceSub = 0;
        door->actionSub = DOOR_PHASE_CLOSING;
        x1_CheckDoorPos(door, &position);
        x1_xglSoundEffectPosID(params->closeSound, &position.x, 1, door->slot + 1);
    }
}

/*
 * Moves the door model along its doorMotion in proportion to open frame (sequenceNo) and
 * doorOpenFrames, then copies the model position to the unit position.
 */
void x1_DoorCommonFunc(MapUnitRecord *door) {
    Vector4 resting = door->dimensions;
    UwamonoWork *params = &door->uwamono;
    short opening_frame;
    short closing_frame;
    float opening_x_distance;
    float closing_x_distance;
    float opening_progress;
    float closing_progress;
    float opening_limit;
    float closing_limit;

    switch (params->doorMotion) {
    case DOOR_MOTION_NONE: break;
    case DOOR_MOTION_SLIDE_FORWARD:
        opening_x_distance = DoorModelDirection(door)[0] * params->travelDistance;
        opening_frame = (short)door->sequenceNo;
        opening_progress = (float)opening_frame;
        opening_limit = (float)params->doorOpenFrames;
        DoorModelPosition(door)[0] =
            door->doorPosition.x + zgs_console_div(opening_x_distance * opening_progress, opening_limit);
        DoorModelPosition(door)[2] =
            door->doorPosition.z +
            zgs_console_div(DoorModelDirection(door)[2] * params->travelDistance * opening_progress, opening_limit);
        break;
    case DOOR_MOTION_SLIDE_BACK:
        closing_x_distance = DoorModelDirection(door)[0] * params->travelDistance;
        closing_frame = (short)door->sequenceNo;
        closing_progress = (float)closing_frame;
        closing_limit = (float)params->doorOpenFrames;
        DoorModelPosition(door)[0] =
            door->doorPosition.x - zgs_console_div(closing_x_distance * closing_progress, closing_limit);
        DoorModelPosition(door)[2] =
            door->doorPosition.z -
            zgs_console_div(DoorModelDirection(door)[2] * params->travelDistance * closing_progress, closing_limit);
        break;
    case DOOR_MOTION_RISE:
        DoorModelPosition(door)[1] = door->doorPosition.y + zgs_console_div(resting.y * (float)(short)door->sequenceNo,
                                                                            (float)params->doorOpenFrames);
        break;
    case DOOR_MOTION_SINK:
        DoorModelPosition(door)[1] = door->doorPosition.y - zgs_console_div(resting.y * (float)(short)door->sequenceNo,
                                                                            (float)params->doorOpenFrames);
        break;
    }
    door->position.x = DoorModelPosition(door)[0];
    door->position.y = DoorModelPosition(door)[1];
    door->position.z = DoorModelPosition(door)[2];
}

/* Sets the model position for the start of an opening move, by doorMotion. */
void x1_DoorOpenStanbyFunc(MapUnitRecord *door) {
    Vector4 resting = door->dimensions;
    UwamonoWork *params = &door->uwamono;

    switch (params->doorMotion) {
    case DOOR_MOTION_SLIDE_FORWARD:
        DoorModelPosition(door)[0] = door->doorPosition.x + DoorModelDirection(door)[0] * params->travelDistance;
        DoorModelPosition(door)[2] = door->doorPosition.z + DoorModelDirection(door)[2] * params->travelDistance;
        break;
    case DOOR_MOTION_SLIDE_BACK:
        DoorModelPosition(door)[0] = door->doorPosition.x - DoorModelDirection(door)[0] * params->travelDistance;
        DoorModelPosition(door)[2] = door->doorPosition.z - DoorModelDirection(door)[2] * params->travelDistance;
        break;
    case DOOR_MOTION_RISE:
        DoorModelPosition(door)[1] = door->doorPosition.y + resting.y;
        break;
    case DOOR_MOTION_SINK:
        DoorModelPosition(door)[1] = door->doorPosition.y - resting.y;
        break;
    }
}

/*
 * Returns the 2D distance from the player to the door position, or
 * DOOR_FAR_DISTANCE when the player is more than DOOR_FLOOR_TOLERANCE above or below the door.
 */
float x1_CheckDoorDist(MapUnitRecord *door) {
    Actor *player = x1_GameLoopState.controlled_actor;
    float distance = DOOR_FAR_DISTANCE;

    if (__builtin_fabsf(player->position.y - door->doorPosition.y) > DOOR_FLOOR_TOLERANCE) {
        return distance;
    }

    {
        Vector4 position;
        x1_CheckDoorPos(door, &position);
        return x1_CheckDist2D(&player->position, &position);
    }
}

/*
 * Returns 1 when the Circle bit of PadData.half_2a is set and the player faces
 * the door within DOOR_SWITCH_ANGLE, otherwise 0.
 */
int x1_CheckDoorSwitch(MapUnitRecord *door) {
    Vector4 position;
    Actor *player = x1_GameLoopState.controlled_actor;
    float angle;

    x1_CheckDoorPos(door, &position);
    if ((x1_PadData.half_2a & PAD_CIRCLE) != 0) {
        angle = atan2f(position.x - player->position.x, position.z - player->position.z);
        angle = x1_nearDir(angle, player->rotation.y);
        if (__builtin_fabsf(angle) < DOOR_SWITCH_ANGLE) {
            return 1;
        }
    }
    return 0;
}

/*
 * Writes the door position to position: its own position for an unlinked door,
 * or the midpoint between the door and its linked unit (y is the door's own).
 */
void x1_CheckDoorPos(MapUnitRecord *door, Vector4 *position) {
    signed char linked_index = door->uwamono.linkUnit;
    MapUnitRecord *target_unit;

    /* The original took any index but -1. No door of the disc has another one: the scripts
     * set the link to 0, to -1 (Unit_CreateUwamono) or to a unit slot (Uwamono.SetItem and
     * SetSymbol through Unit.getSerial), so the test only keeps a damaged record in range. */
    if (linked_index < 0 || linked_index >= MAP_UNIT_COUNT) {
        *position = door->doorPosition;
        return;
    }

    target_unit = &x1_MapUnit[linked_index];
    position->x = door->doorPosition.x - (door->doorPosition.x - target_unit->doorPosition.x) * 0.5f;
    position->y = door->doorPosition.y;
    position->z = door->doorPosition.z - (door->doorPosition.z - target_unit->doorPosition.z) * 0.5f;
}
