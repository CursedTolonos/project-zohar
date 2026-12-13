#ifndef X1_FIELD_INTERACTIONS_H
#define X1_FIELD_INTERACTIONS_H

#include "main/exm_2.h"

/* Kinds dispatched by Check_Locater. */
enum {
    EVENT_LOCATOR_LINE_BUTTON = 1,
    EVENT_LOCATOR_LINE_TOUCH = 2,
    EVENT_LOCATOR_CIRCLE_BUTTON = 3,
    EVENT_LOCATOR_SQUARE_BUTTON_CENTER = 4,
    EVENT_LOCATOR_SQUARE_BUTTON = 5,
    EVENT_LOCATOR_SQUARE_TOUCH = 6
};
#define EVENT_LOCATOR_DATA_INDEX 0x207
#define EVENT_LOCATOR_HEADER_LIMIT 100

/* UwamonoWork.doorType */
enum DoorType {
    DOOR_TYPE_AUTO = 1,
    DOOR_TYPE_EVENT = 2,
    DOOR_TYPE_DOUBLE = 3,
    DOOR_TYPE_MJ = 4,
    DOOR_TYPE_HALF_AUTO = 5
};

/* MapUnitRecord.actionSub of a door: its phase */
enum DoorPhase {
    DOOR_PHASE_CLOSED = 0,
    DOOR_PHASE_OPENING = 1,
    DOOR_PHASE_OPEN = 2,
    DOOR_PHASE_CLOSING = 3,
    DOOR_PHASE_LINKED = 4
};

char x1_Get_LocaterType_Angle(float angle);
void x1_CheckDoorPos(MapUnitRecord *door, Vector4 *position);

#endif
