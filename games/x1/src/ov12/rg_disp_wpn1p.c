/*
 * OV12 original TU 41: 0x00a245d8..0x00a251a8 (13 functions)
 */
#include "common.h"
#include "x1_frame.h"
#include "zohar/zr.h"
#include "shared.h"
#include "ov12/assert_prog.h"
#include "ov12/rg_get_frame_time.h"
#include "ov12/rg_battle_common_data.h"
#include "ov12/rg_disp_wpn1p.h"
#include "ov12/rg_gauge_disp.h"
#include "ov12/rg_heap.h"
#include "ov12/rg_weapon_db.h"
#include "ov12/rg_robot.h"
#include "ov12/rg_bxx.h"
#include "ov12/rg_disp.h"
#include "ov12/rg_font.h"
#include "x1_text.h"

/* Screen layout of the HUD. */
#define RG_DISP_WPN1P_BOARD_Y 0x160
#define RG_DISP_WPN1P_PAINT_PRIO 4

static void _InitDisp(RgDispWpn1P *pDisp);
static void _DestructDisp(RgDispWpn1P *pDisp);
static void _SetWepDisp(WepDisp *pWepDisp, RgWeapon *weapon, unsigned int index);
static void _UpdateWepDisp(WepDisp *pWepDisp, RgStatus *pRobot);
static void _DispWepDisp(WepDisp *pWepDisp, XrgPaint2D *paint, RgFont *bulletFont, RgFont *weaponFont);

/* Assert messages and the source path for the assert_prog calls in this file. */
const char x1_dispWpn1pAssertDispNotNil[] = "pDisp != NIL";
const char x1_dispWpn1pSourcePath[] = "../rg_disp_wpn1p.euc.c";
const char x1_dispWpn1pAssertBxxNotNil[] = "pBxx != NIL";

static void _InitWepDisp(WepDisp *pWepDisp, RgBxx *pBxx) {
    if (pWepDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 41);
    }
    if (pBxx == 0) {
        x1_assert_prog(x1_dispWpn1pAssertBxxNotNil, x1_dispWpn1pSourcePath, 42);
    }
    pWepDisp->gauge = x1_CreateRgGauge();
    pWepDisp->bxx = pBxx;
}

static void _DestructWepDisp(WepDisp *pWepDisp) {
    x1_DisposeRgGauge(pWepDisp->gauge);
}

const char x1_dispWpn1pBarDisabledPictureName[] = "bar_wepd.bmp";
const char x1_dispWpn1pBarLeftPictureName[] = "bar_wepl.bmp";
const char x1_dispWpn1pAssertBarTexNotNil[] = "pBarTex != NIL";
const char x1_dispWpn1pBarRightPictureName[] = "bar_wepr.bmp";
const char x1_dispWpn1pBarBothPictureName[] = "bar_wepb.bmp";

/*
 * Binds a weapon to a weapon display slot and sets the gauge's bar picture, position
 * and activity for it. A null weapon clears the slot and deactivates its gauge.
 */
static void _SetWepDisp(WepDisp *pWepDisp, RgWeapon *weapon, unsigned int index) {
    RgBxx *archive;
    RgGaugeDisp *gaugeDisp;
    RgBxxPic *restPic;
    RgBxxPic *barPic;

    if (pWepDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 58);
    }
    if (weapon == 0) {
        pWepDisp->index = index;
        pWepDisp->weapon = 0;
        x1_RgGaugeSetActivity(pWepDisp->gauge, 0);
        return;
    }
    x1_RgWeaponGetEss(weapon);
    gaugeDisp = x1_RgGaugeGetDisp(pWepDisp->gauge);
    if (pWepDisp->weapon != weapon || pWepDisp->index != index || !x1_RgGaugeDispIsDrawable(gaugeDisp)) {
        pWepDisp->weapon = weapon;
        pWepDisp->index = index;
        archive = pWepDisp->bxx;
        if ((x1_RgWeaponGetControlFlag(weapon) & RG_WEAPON_CONTROL_KIND_MASK) != RG_WEAPON_CONTROL_KIND_UNARMED) {
            x1_RgGaugeSetActivity(pWepDisp->gauge, 1);
            x1_RgGaugeSetValue(pWepDisp->gauge, x1_RgWeaponGetShotNum(weapon));
        } else {
            x1_RgGaugeSetActivity(pWepDisp->gauge, 0);
        }
        restPic = x1_RgBxxGetPic(archive, x1_dispWpn1pBarDisabledPictureName);
        switch ((int)index) {
        case 0:
            barPic = x1_RgBxxGetPic(archive, x1_dispWpn1pBarLeftPictureName);
            x1_RgGaugeDispSetBarUVWH(gaugeDisp, 2, 15, 74, 11);
            x1_RgGaugeDispSetPos(gaugeDisp, 114, 383);
            if (barPic == 0) {
                x1_assert_prog(x1_dispWpn1pAssertBarTexNotNil, x1_dispWpn1pSourcePath, 105);
            }
            break;
        case 1:
            barPic = x1_RgBxxGetPic(archive, x1_dispWpn1pBarRightPictureName);
            x1_RgGaugeDispSetBarUVWH(gaugeDisp, 2, 6, 74, 11);
            x1_RgGaugeDispSetPos(gaugeDisp, 338, 374);
            if (barPic == 0) {
                x1_assert_prog(x1_dispWpn1pAssertBarTexNotNil, x1_dispWpn1pSourcePath, 111);
            }
            break;
        case 2:
            barPic = x1_RgBxxGetPic(archive, x1_dispWpn1pBarBothPictureName);
            x1_RgGaugeDispSetBarUVWH(gaugeDisp, 14, 11, 74, 11);
            x1_RgGaugeDispSetPos(gaugeDisp, 302, 395);
            if (barPic == 0) {
                x1_assert_prog(x1_dispWpn1pAssertBarTexNotNil, x1_dispWpn1pSourcePath, 117);
            }
            break;
        default: barPic = 0; break;
        }
        x1_RgGaugeDispSetTex(gaugeDisp, barPic, restPic);
        x1_RgGaugeDispSetRestUVWH(gaugeDisp, 0, 0, 0, 11);
        x1_RgGaugeDispSetAlpha(gaugeDisp, 0);
    }
}

/* Re-reads the weapon of this slot from the robot and rebinds the slot when it changed. */
static void _UpdateWepDisp(WepDisp *pWepDisp, RgStatus *pRobot) {
    RgWeapon *weapon;

    if (pWepDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 137);
    }
    if (pRobot == 0) {
        pWepDisp->weapon = 0;
        return;
    }
    weapon = x1_RgRobotGetWeapon(pRobot, pWepDisp->index);
    if (weapon != pWepDisp->weapon) {
        _SetWepDisp(pWepDisp, weapon, pWepDisp->index);
    }
}

static void _PassTimeWepDisp(WepDisp *pWepDisp, float deltaTime) {
    RgWeapon *weapon;

    weapon = pWepDisp->weapon;
    if (weapon != 0) {
        x1_RgGaugeSetValue(pWepDisp->gauge, x1_RgWeaponGetShotNum(weapon));
        x1_RgGaugePassTime(pWepDisp->gauge, deltaTime);
    }
}

typedef struct WepTextPositions {
    int xy[3][2];
} WepTextPositions;
const WepTextPositions x1_dispWpn1pTextPositionTable = {{{8, 365}, {452, 366}, {416, 401}}};

/* Draws the remaining shot count and the weapon name of a slot, or UNARMED when it has no weapon. */
static void _DispWepDisp(WepDisp *pWepDisp, XrgPaint2D *paint, RgFont *bulletFont, RgFont *weaponFont) {
    static int s_anTextPos[3][2] = {{183, 359}, {392, 351}, {243, 383}};
    static int s_abOrder[3] = {1, 1, 0};
    WepTextPositions textPositions = x1_dispWpn1pTextPositionTable;
    int index;
    char restNumber[64];
    RgWeaponEssence *essence;

    if (pWepDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 186);
    }
    index = pWepDisp->index;
    /* The left weapon's slot lies at the left edge of the picture, the other two at the right. */
    x1_frame_anchor_set(index == 0 ? ZR_ANCHOR_LEFT : ZR_ANCHOR_RIGHT);
    if (pWepDisp->weapon != 0) {
        x1_RgGaugeDraw(pWepDisp->gauge, paint);
        x1_RgDispWpnDat_CreateRestNumStr(pWepDisp->weapon, restNumber, sizeof(restNumber));
        x1_RgFontStr(paint, bulletFont, restNumber, s_anTextPos[index][0], s_anTextPos[index][1], s_abOrder[index]);
        if (weaponFont != 0) {
            essence = x1_RgWeaponGetEss(pWepDisp->weapon);
            if (essence != 0) {
                x1_RgFontStr(paint, weaponFont, essence->databaseName, textPositions.xy[index][0],
                          textPositions.xy[index][1], 0);
            }
        }
    } else if (weaponFont != 0) {
        x1_RgFontStr(paint, weaponFont, x1_text(X1_TEXT_OV12_DISP_WPN1P_UNARMED_TEXT), textPositions.xy[index][0],
                     textPositions.xy[index][1], 0);
    }    x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
}

const char x1_dispWpn1pBoardSaPictureName[] = "board_sa.bmp";
const char x1_dispWpn1pBoardSbPictureName[] = "board_sb.bmp";
const char x1_dispWpn1pBoostPictureName[] = "boost.bmp";
const char x1_dispWpn1pMphPictureName[] = "mph1.bmp";
const char x1_dispWpn1pBarDashPictureName[] = "bar_dash.bmp";

/*
 * Creates the paint, fonts, pictures and dash gauge from the battle common data, then
 * initializes the four weapon slots.
 */
static void _InitDisp(RgDispWpn1P *pDisp) {
    RgBattleCommonDataEnv *env;
    RgBxx *dispTexArchive;
    RgGaugeDisp *gaugeDisp;
    RgBxxPic *barPic;
    unsigned int i;

    if (pDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 361);
    }
    env = x1_InstanceOfRgBattleCommonData();
    pDisp->robot = 0;
    pDisp->speedStr[0] = 0;
    pDisp->speedRobot = 0;
    pDisp->speedKnown = 0;
    pDisp->paint = x1_CreateXrgPaint2D_sub(x1_dispWpn1pSourcePath, 365);
    x1_XrgPaint2DSetDrawPrio(pDisp->paint, RG_DISP_WPN1P_PAINT_PRIO);

    dispTexArchive = x1_RgBattleCommonDataGetDispTex(env);
    pDisp->bulletFont = x1_RgBattleCommonDataBulletFont(env);
    pDisp->weaponFont = x1_RgBattleCommonDataDispWeaponFont(env);
    pDisp->timeFont = x1_RgBattleCommonDataTimeFont(env);
    pDisp->boardSaPic = x1_RgBxxGetPic(dispTexArchive, x1_dispWpn1pBoardSaPictureName);
    pDisp->boardSbPic = x1_RgBxxGetPic(dispTexArchive, x1_dispWpn1pBoardSbPictureName);
    pDisp->boostPic = x1_RgBxxGetPic(dispTexArchive, x1_dispWpn1pBoostPictureName);
    pDisp->mphPic = x1_RgBxxGetPic(dispTexArchive, x1_dispWpn1pMphPictureName);

    pDisp->gauge = x1_CreateRgGauge();
    gaugeDisp = x1_RgGaugeGetDisp(pDisp->gauge);
    barPic = x1_RgBxxGetPic(dispTexArchive, x1_dispWpn1pBarDashPictureName);
    x1_RgGaugeDispSetTex(gaugeDisp, barPic, 0);
    x1_RgGaugeDispSetBarUVWH(gaugeDisp, 14, 8, 183, 12);
    x1_RgGaugeDispSetAlpha(gaugeDisp, 1);
    x1_RgGaugeDispSetPos(gaugeDisp, 142, 424);

    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        _InitWepDisp(&pDisp->wep[i], dispTexArchive);
    }
}

static void _DestructDisp(RgDispWpn1P *pDisp) {
    unsigned int i;

    if (pDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 404);
    }
    x1_DisposeXrgPaint2D_sub(pDisp->paint, x1_dispWpn1pSourcePath, 406);
    x1_DisposeRgGauge(pDisp->gauge);
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        _DestructWepDisp(&pDisp->wep[i]);
    }
}

RgDispWpn1P *x1_CreateRgDispWpn1P(RgBxx *dispTex) {
    RgDispWpn1P *pDisp;

    pDisp = x1_RgHeapAlloc(x1_InstanceOfRgHeap(), sizeof(RgDispWpn1P), x1_dispWpn1pSourcePath, 417);
    _InitDisp(pDisp);
    return pDisp;
}

void x1_DisposeRgDispWpn1P(RgDispWpn1P *pDisp) {
    if (pDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 425);
    }
    _DestructDisp(pDisp);
    x1_RgHeapFree(x1_InstanceOfRgHeap(), pDisp, x1_dispWpn1pSourcePath, 427);
}

/* Attaches the robot to the display and binds each of its weapons to a slot. */
void x1_RgDispWpn1PSetRobot(RgDispWpn1P *pDisp, RgStatus *pRobot) {
    unsigned int i;

    if (pDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 439);
    }
    pDisp->robot = pRobot;
    if (pRobot != 0) {
        for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
            _SetWepDisp(&pDisp->wep[i], x1_RgRobotGetWeapon(pRobot, i), i);
        }
    }
}

/* Advances the dash gauge and each weapon slot by deltaTime. */
void x1_RgDispWpn1PPassTime(RgDispWpn1P *pDisp, float deltaTime) {
    unsigned int i;

    if (pDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 459);
    }
    if (pDisp->robot != 0) {
        x1_RgGaugeSetValue(pDisp->gauge, x1_RgRobotGetDashTime(pDisp->robot));
        x1_RgGaugePassTime(pDisp->gauge, deltaTime);
    }
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        _UpdateWepDisp(&pDisp->wep[i], pDisp->robot);
        _PassTimeWepDisp(&pDisp->wep[i], deltaTime);
    }
}

/*
 * The parts of the board picture, which lies across the bottom of the original picture: the
 * left weapon's slot, the two slots of the right side, and the rest with the boost bar. Each is a
 * rectangle of the picture, and in a wider picture the slots lie at its edges and the rest in the
 * middle.
 */
static const XrgPaint2DPart s_aBoardParts[] = {
    {0, 352, 170, 405, ZR_ANCHOR_LEFT},     {170, 352, 210, 403, ZR_ANCHOR_LEFT},   {285, 352, 512, 414, ZR_ANCHOR_RIGHT},
    {350, 414, 512, 448, ZR_ANCHOR_RIGHT},  {210, 352, 285, 448, ZR_ANCHOR_CENTRE}, {0, 405, 170, 448, ZR_ANCHOR_CENTRE},
    {170, 403, 210, 448, ZR_ANCHOR_CENTRE}, {285, 414, 350, 448, ZR_ANCHOR_CENTRE},
};

/* Draws a board picture, whole in the original picture and by its parts in a wider one. */
static void _DispBoard(XrgPaint2D *paint, RgBxxPic *pic) {
    x1_XrgPaint2DDrawParts(paint, pic, 0, RG_DISP_WPN1P_BOARD_Y, XRG_PAINT2D_BLEND_LINEAR, s_aBoardParts,
                           sizeof(s_aBoardParts) / sizeof(s_aBoardParts[0]));
}

/*
 * Draws the HUD for the attached robot: the board pictures, the dash gauge, the speed
 * text and each weapon slot, then flushes the paint.
 */
void x1_RgDispWpn1PDisp(RgDispWpn1P *pDisp) {
    unsigned int i;
    XrgPaint2D *paint;
    WepDisp *wep;

    if (pDisp == 0) {
        x1_assert_prog(x1_dispWpn1pAssertDispNotNil, x1_dispWpn1pSourcePath, 483);
    }
    paint = pDisp->paint;
    if (pDisp->robot != 0) {
        if (pDisp->boardSbPic != 0) {
            _DispBoard(paint, pDisp->boardSbPic);
        }
        if (pDisp->boardSaPic != 0) {
            _DispBoard(paint, pDisp->boardSaPic);
        }
        if (pDisp->boostPic != 0) {
            x1_XrgPaint2DUseTexture(paint, pDisp->boostPic);
            x1_XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
            x1_XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_PIC_SIZE, 0xA0, 0x190, 0, 0);
        }
        x1_RgGaugeDraw(pDisp->gauge, paint);
        /* The text draws a random offset: it is made once per logic frame, not once per picture. */
        if (x1_RgShownTick || !pDisp->speedKnown || pDisp->speedRobot != pDisp->robot) {
            x1_RgDispWpnDat_CreateSpeedStr(pDisp->robot, pDisp->speedStr, sizeof(pDisp->speedStr));
            pDisp->speedRobot = pDisp->robot;
            pDisp->speedKnown = 1;
        }
        x1_RgFontStr(paint, pDisp->timeFont, pDisp->speedStr, 0x5C, 0x19F, 1);
        for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
            wep = &pDisp->wep[i];
            _UpdateWepDisp(wep, pDisp->robot);
            _DispWepDisp(wep, paint, pDisp->bulletFont, pDisp->weaponFont);
        }
        x1_XrgPaint2DFlush(paint);
    }
}
