/*
 * OV12 original TU 44: 0x00a26a00..0x00a26c78 (3 functions)
 */
#include "common.h"
#include "rg_disp.h"
#include "ov12/rg_weapon.h"
#include "ov12/rg_robot.h"
#include "ov12/rg_geom_point.h"
#include "ov12/xrg_rand_int.h"
#include "engine/zgs_vec.h"
#include "x1_text.h"

#define RG_WPN_PIC_COUNT 36

/*
 * One entry of the weapon picture table: a weapon-name pointer
 * RgDispWpnDat_GetNameUVWH matches with strcasecmp, followed by a 16-byte,
 * 16-byte-aligned block it copies whole with a COP2 quadword transfer.
 */
typedef struct {
    const char *name;
    unsigned char unmodeled_04[12];
    unsigned int uvwh[4];
} RgWpnPicEntry;

/* Writes the remaining shots of a weapon into buffer as a count, a fraction or a percentage, by its rest unit. */
void x1_RgDispWpnDat_CreateRestNumStr(RgWeapon *weapon, char *buffer, size_t buffer_size) {
    RgWeaponEssence *ess;
    unsigned int restUnit;
    float shotNum;
    float capacity;

    if (buffer == 0 || buffer_size == 0) {
        return;
    }
    ess = x1_RgWeaponGetEss(weapon);
    restUnit = x1_RgWeaponGetRestUnit(weapon);
    shotNum = x1_RgWeaponGetShotNum(weapon);
    capacity = ess->capacity;
    switch (restUnit) {
    case RG_WEAPON_REST_UNIT_COUNT:
        snprintf(buffer, buffer_size, x1_text(X1_TEXT_OV12_DISP_WPN_DAT_REST_NUM_FRACTION_FORMAT), (int)shotNum,
                 (int)capacity);
        break;
    case RG_WEAPON_REST_UNIT_PERCENT:
        snprintf(buffer, buffer_size, x1_text(X1_TEXT_OV12_DISP_WPN_DAT_REST_NUM_PERCENT_FORMAT),
                 (int)(zgs_console_div(shotNum, capacity) * 100.0f));
        break;
    case RG_WEAPON_REST_UNIT_NONE: *buffer = 0; break;
    }
}

static RgWpnPicEntry s_aWepPicTbl_0[RG_WPN_PIC_COUNT] = {
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SWD21AG), {0}, {0, 0, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LG24VX), {0}, {0, 16, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HG45VX), {0}, {0, 32, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LG10AG), {0}, {0, 48, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SMG99AG), {0}, {0, 64, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_GRD20AG), {0}, {0, 80, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HMP33AG), {0}, {64, 0, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_PB55AG), {0}, {64, 16, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SHD02AG), {0}, {64, 32, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SHD12VX), {0}, {64, 48, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LG100VX), {0}, {64, 64, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SWD34AG), {0}, {64, 80, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HMR55AG), {0}, {64, 96, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_CB85VX), {0}, {64, 112, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_ECM1_VX), {0}, {64, 128, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_ER_VX), {0}, {64, 144, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BMP45VX), {0}, {128, 0, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HG75VX), {0}, {128, 16, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_GLG76AG), {0}, {128, 32, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_FLM64AG), {0}, {128, 48, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_DLC02AG4), {0}, {128, 64, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SHB67AG), {0}, {128, 80, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BSW13AG), {0}, {128, 96, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BL24AG), {0}, {128, 112, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_AXE11AG), {0}, {128, 128, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SMP53AG), {0}, {128, 144, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SMG32VX), {0}, {128, 160, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_ECM2_VX), {0}, {128, 176, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LM11VX), {0}, {192, 0, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BA15VX), {0}, {192, 16, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_AIRD_AG2), {0}, {192, 32, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BMP_AG5), {0}, {192, 48, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HMP_AG5), {0}, {192, 64, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HGG_AG5), {0}, {192, 80, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LC_AG6), {0}, {192, 96, 64, 16}},
    {X1_TEXT_CELL(X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LW_VX4), {0}, {192, 112, 64, 16}},
};

/* Copies the picture UVWH block of the weapon named name into uvwh. Returns 1 when found, else 0. */
int x1_RgDispWpnDat_GetNameUVWH(const char *name, u64 *uvwh) {
    unsigned int i;

    for (i = 0; i < RG_WPN_PIC_COUNT; i++) {
        if (strcasecmp(s_aWepPicTbl_0[i].name, name) == 0) {
            zgs_vec_store(uvwh, zgs_vec_load(s_aWepPicTbl_0[i].uvwh));
            return 1;
        }
    }
    return 0;
}

/* Writes the horizontal speed of a robot into buffer, with a small random offset when it moves; empties buffer for a
 * null robot. */
void x1_RgDispWpnDat_CreateSpeedStr(RgStatus *robot, char *buffer, size_t buffer_size) {
    RgVector velocity;
    int speed;

    if (buffer == 0 || buffer_size == 0) {
        return;
    }
    if (robot == 0) {
        *buffer = 0;
        return;
    }
    x1_RgGeomPointGetVel(x1_RgRobotGetGeom(robot), velocity);
    velocity[1] = 0.0f;
    speed = (int)((float)(int)x1_XrgLengthVector(velocity) * 6.0f * 6.0f / 10.0f);
    if (speed > 0) {
        speed = speed + (x1_XrgRandInt() & 3) - 1;
    }
    snprintf(buffer, buffer_size, x1_text(X1_TEXT_OV12_DISP_WPN_DAT_SPEED_FORMAT), speed);
}

/* TEXT: cells of the tables of this file that x1_text_mount fills. */
static const X1TextCell x1_text_cells[] = {
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[0].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SWD21AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[1].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LG24VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[2].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HG45VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[3].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LG10AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[4].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SMG99AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[5].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_GRD20AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[6].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HMP33AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[7].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_PB55AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[8].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SHD02AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[9].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SHD12VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[10].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LG100VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[11].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SWD34AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[12].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HMR55AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[13].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_CB85VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[14].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_ECM1_VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[15].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_ER_VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[16].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BMP45VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[17].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HG75VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[18].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_GLG76AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[19].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_FLM64AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[20].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_DLC02AG4),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[21].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SHB67AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[22].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BSW13AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[23].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BL24AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[24].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_AXE11AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[25].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SMP53AG),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[26].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_SMG32VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[27].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_ECM2_VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[28].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LM11VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[29].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BA15VX),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[30].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_AIRD_AG2),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[31].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_BMP_AG5),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[32].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HMP_AG5),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[33].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_HGG_AG5),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[34].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LC_AG6),
    X1_TEXT_POINTER_CELL(s_aWepPicTbl_0[35].name, X1_TEXT_OV12_RG_DISP_S_A_WEP_PIC_TBL_0_LW_VX4),
};
X1_TEXT_CELLS(x1_text_cells)
