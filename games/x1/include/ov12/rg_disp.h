#ifndef INCLUDE_OV12_RG_DISP_H
#define INCLUDE_OV12_RG_DISP_H

#include <stddef.h>

#include "shared.h"
#include "ov12/rg_weapon_db.h"

/* Functions and data used by other translation units. */
void x1_RgDispWpnDat_CreateRestNumStr(RgWeapon *weapon, char *buffer, size_t buffer_size);
void x1_RgDispWpnDat_CreateSpeedStr(RgStatus *robot, char *buffer, size_t buffer_size);

#endif /* INCLUDE_OV12_RG_DISP_H */
