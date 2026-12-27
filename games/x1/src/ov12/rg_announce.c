/*
 * OV12 original TU 77: 0x00a434b8..0x00a44f08 (35 functions)
 */
#include "common.h"
#include "x1_frame.h"
#include "zohar/zr.h"
#include "shared.h"
#include "ov12/rg_get_frame_time.h"
#include "ov12/assert_prog.h"
#include "ov12/rg_battle_common_data.h"
#include "ov12/rg_bxx.h"
#include "ov12/rg_font.h"
#include "ov12/rg_heap.h"
#include "ov12/xrg_paint2d.h"
#include "rg_announce.h"
#include "x1_text.h"

/*
 * The 16-byte fixed color the total line copies before drawing, as two
 * doublewords so the copy is an aligned ld/sd pair.
 */
typedef union RgAnnounceColorHalves {
    long long halves[2];
    XrgPaint2DRGBA rgba;
} RgAnnounceColorHalves;

/*
 * The stack copy _time_disp_title and _damage_disp_title hand to _paint_uvwh.
 * Both titles move their rectangle a word pair at a time: uvOffset is the
 * u/v pair _paint_uvwh feeds to XrgPaint2DSetUVOffset, uvSize the w/h pair it
 * feeds to XrgPaint2DSetUVSize and to the draw call's own width/height.
 */
typedef struct RgAnnounceUvRectHalves {
    long long uvOffset;
    long long uvSize;
} RgAnnounceUvRectHalves;

/* Strings used by _InitAnn: texture names, assert expressions and the
 * asset file name. They are defined in the original .rodata. */
extern const char x1_announceIdHeaderPath[];

extern const char x1_announceRound1PicName[];
extern const char x1_announceAssertRound1PicNotNil[];
extern const char x1_announceRound2PicName[];
extern const char x1_announceAssertRound2PicNotNil[];
extern const char x1_announceRound3PicName[];
extern const char x1_announceAssertRound3PicNotNil[];
extern const char x1_announceReadyPicName[];
extern const char x1_announceAssertReadyPicNotNil[];
extern const char x1_announceFightPicName[];
extern const char x1_announceAssertFightPicNotNil[];
extern const char x1_announceYouWinPicName[];
extern const char x1_announceAssertYouWinPicNotNil[];
extern const char x1_announceYouLosePicName[];
extern const char x1_announceAssertYouLosePicNotNil[];
extern const char x1_announceDrawPicName[];
extern const char x1_announceAssertDrawPicNotNil[];
extern const char x1_announceTimeOverPicName[];
extern const char x1_announceAssertTimeOverPicNotNil[];
extern const char x1_announceGameOverPicName[];
extern const char x1_announceAssertGameOverPicNotNil[];
extern const char x1_announceStageClearPicName[];
extern const char x1_announceAssertStageClearPicNotNil[];
extern const char x1_announceGameClearPicName[];
extern const char x1_announceAssertGameClearPicNotNil[];
extern const char x1_announceContinuePicName[];
extern const char x1_announceAssertContinuePicNotNil[];
extern const char x1_announceCount0PicName[];
extern const char x1_announceAssertCount0PicNotNil[];
extern const char x1_announceCount1PicName[];
extern const char x1_announceAssertCount1PicNotNil[];
extern const char x1_announceCount2PicName[];
extern const char x1_announceAssertCount2PicNotNil[];
extern const char x1_announceCount3PicName[];
extern const char x1_announceAssertCount3PicNotNil[];
extern const char x1_announceCount4PicName[];
extern const char x1_announceAssertCount4PicNotNil[];
extern const char x1_announceCount5PicName[];
extern const char x1_announceAssertCount5PicNotNil[];
extern const char x1_announceCount6PicName[];
extern const char x1_announceAssertCount6PicNotNil[];
extern const char x1_announceCount7PicName[];
extern const char x1_announceAssertCount7PicNotNil[];
extern const char x1_announceCount8PicName[];
extern const char x1_announceAssertCount8PicNotNil[];
extern const char x1_announceCount9PicName[];
extern const char x1_announceAssertCount9PicNotNil[];
extern const char x1_announceTotalLabelPicName[];
extern const char x1_announceAssertTotalLabelPicNotNil[];
extern const char x1_announceTotalValueAPicName[];
extern const char x1_announceAssertTotalValueAPicNotNil[];
extern const char x1_announceTotalValueBPicName[];
extern const char x1_announceAssertTotalValueBPicNotNil[];
extern const char x1_announceTimePointPicName[];
extern const char x1_announceAssertTimePointPicNotNil[];
extern const char x1_announceYouWinSubPicName[];
extern const char x1_announceAssertYouWinSubPicNotNil[];
extern const char x1_announceCount0SubPicName[];
extern const char x1_announceAssertCount0SubPicNotNil[];
extern const char x1_announceCount1SubPicName[];
extern const char x1_announceAssertCount1SubPicNotNil[];
extern const char x1_announceCount2SubPicName[];
extern const char x1_announceAssertCount2SubPicNotNil[];
extern const char x1_announceCount3SubPicName[];
extern const char x1_announceAssertCount3SubPicNotNil[];
extern const char x1_announceCount4SubPicName[];
extern const char x1_announceAssertCount4SubPicNotNil[];
extern const char x1_announceCount5SubPicName[];
extern const char x1_announceAssertCount5SubPicNotNil[];
extern const char x1_announceCount6SubPicName[];
extern const char x1_announceAssertCount6SubPicNotNil[];
extern const char x1_announceCount7SubPicName[];
extern const char x1_announceAssertCount7SubPicNotNil[];
extern const char x1_announcePicNameCount82[];
extern const char x1_announceAssertPicCount82NotNil[];
extern const char x1_announcePicNameCount92[];
extern const char x1_announceAssertPicCount92NotNil[];
extern const char x1_announcePicNameDraw2[];
extern const char x1_announceAssertPicDraw2NotNil[];
extern const char x1_announcePicNameFight2[];
extern const char x1_announceAssertPicFight2NotNil[];
extern const char x1_announcePicNameGmcler2[];
extern const char x1_announceAssertPicGmcler2NotNil[];
extern const char x1_announcePicNameGmover2[];
extern const char x1_announceAssertPicGmover2NotNil[];
extern const char x1_announcePicNameReady2[];
extern const char x1_announceAssertPicReady2NotNil[];
extern const char x1_announcePicNameRound12[];
extern const char x1_announceAssertPicRound12NotNil[];
extern const char x1_announcePicNameRound22[];
extern const char x1_announceAssertPicRound22NotNil[];
extern const char x1_announcePicNameRound32[];
extern const char x1_announceAssertPicRound32NotNil[];
extern const char x1_announcePicNameStcler2[];
extern const char x1_announceAssertPicStcler2NotNil[];
extern const char x1_announcePicNameTmover2[];
extern const char x1_announceAssertPicTmover2NotNil[];
extern const char x1_announcePicNameYoulos2[];
extern const char x1_announceAssertPicYoulos2NotNil[];
extern const char x1_announcePicNameCntinu2[];
extern const char x1_announceAssertPicCntinu2NotNil[];

/* The fixed colour the total line copies before drawing. */
extern const RgAnnounceColorHalves x1_announceClearPanelColor;

static void _InitAnn(RgAnnounce *pAnn);
static void _time_disp_title(RgAnnounce *pAnn, int x, int y);
static void _time_disp(RgAnnounce *pAnn, int x, int y, unsigned int time);
static void _damage_disp_title(RgAnnounce *pAnn, int x, int y);
static void _damage_disp(RgAnnounce *pAnn, int x, int y, float damage);
static void _paint_flush(RgAnnounce *pAnn);
static void _paint_uvwh(RgAnnounce *pAnn, int index, int x, int y, const RgAnnounceUvRect *rect);
static void _paint_add(RgAnnounce *pAnn, int index, int x, int y);
static void _paint_sub(RgAnnounce *pAnn, int index, int x, int y);

const char x1_announceAssertAnnNotNil[] = "pAnn != NIL";

const char x1_announceSourcePath[] = "../rg_announce.euc.c";

/*
 * Loads the announcement textures from the add and sub common data, creates
 * the paint object and sets the default state. Asserts when a texture is missing.
 */
static void _InitAnn(RgAnnounce *pAnn) {
    RgBattleCommonDataEnv *common;
    RgBxx *addedCommon;
    RgBxx *subCommon;

    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 76);
    }
    common = x1_InstanceOfRgBattleCommonData();
    addedCommon = x1_RgBattleCommonDataAnnounceAdd(common);
    subCommon = x1_RgBattleCommonDataAnnounceSub(common);

    pAnn->textures[0] = x1_RgBxxGetPic(addedCommon, x1_announceRound1PicName);
    if (pAnn->textures[0] == 0) {
        x1_assert_prog(x1_announceAssertRound1PicNotNil, x1_announceIdHeaderPath, 1);
    }
    pAnn->textures[1] = x1_RgBxxGetPic(addedCommon, x1_announceRound2PicName);
    if (pAnn->textures[1] == 0) {
        x1_assert_prog(x1_announceAssertRound2PicNotNil, x1_announceIdHeaderPath, 2);
    }
    pAnn->textures[2] = x1_RgBxxGetPic(addedCommon, x1_announceRound3PicName);
    if (pAnn->textures[2] == 0) {
        x1_assert_prog(x1_announceAssertRound3PicNotNil, x1_announceIdHeaderPath, 3);
    }
    pAnn->textures[3] = x1_RgBxxGetPic(addedCommon, x1_announceReadyPicName);
    if (pAnn->textures[3] == 0) {
        x1_assert_prog(x1_announceAssertReadyPicNotNil, x1_announceIdHeaderPath, 4);
    }
    pAnn->textures[4] = x1_RgBxxGetPic(addedCommon, x1_announceFightPicName);
    if (pAnn->textures[4] == 0) {
        x1_assert_prog(x1_announceAssertFightPicNotNil, x1_announceIdHeaderPath, 5);
    }
    pAnn->textures[5] = x1_RgBxxGetPic(addedCommon, x1_announceYouWinPicName);
    if (pAnn->textures[5] == 0) {
        x1_assert_prog(x1_announceAssertYouWinPicNotNil, x1_announceIdHeaderPath, 6);
    }
    pAnn->textures[6] = x1_RgBxxGetPic(addedCommon, x1_announceYouLosePicName);
    if (pAnn->textures[6] == 0) {
        x1_assert_prog(x1_announceAssertYouLosePicNotNil, x1_announceIdHeaderPath, 7);
    }
    pAnn->textures[7] = x1_RgBxxGetPic(addedCommon, x1_announceDrawPicName);
    if (pAnn->textures[7] == 0) {
        x1_assert_prog(x1_announceAssertDrawPicNotNil, x1_announceIdHeaderPath, 8);
    }
    pAnn->textures[8] = x1_RgBxxGetPic(addedCommon, x1_announceTimeOverPicName);
    if (pAnn->textures[8] == 0) {
        x1_assert_prog(x1_announceAssertTimeOverPicNotNil, x1_announceIdHeaderPath, 9);
    }
    pAnn->textures[9] = x1_RgBxxGetPic(addedCommon, x1_announceGameOverPicName);
    if (pAnn->textures[9] == 0) {
        x1_assert_prog(x1_announceAssertGameOverPicNotNil, x1_announceIdHeaderPath, 10);
    }
    pAnn->textures[10] = x1_RgBxxGetPic(addedCommon, x1_announceStageClearPicName);
    if (pAnn->textures[10] == 0) {
        x1_assert_prog(x1_announceAssertStageClearPicNotNil, x1_announceIdHeaderPath, 11);
    }
    pAnn->textures[11] = x1_RgBxxGetPic(addedCommon, x1_announceGameClearPicName);
    if (pAnn->textures[11] == 0) {
        x1_assert_prog(x1_announceAssertGameClearPicNotNil, x1_announceIdHeaderPath, 12);
    }
    pAnn->textures[12] = x1_RgBxxGetPic(addedCommon, x1_announceContinuePicName);
    if (pAnn->textures[12] == 0) {
        x1_assert_prog(x1_announceAssertContinuePicNotNil, x1_announceIdHeaderPath, 13);
    }
    pAnn->textures[13] = x1_RgBxxGetPic(addedCommon, x1_announceCount0PicName);
    if (pAnn->textures[13] == 0) {
        x1_assert_prog(x1_announceAssertCount0PicNotNil, x1_announceIdHeaderPath, 14);
    }
    pAnn->textures[14] = x1_RgBxxGetPic(addedCommon, x1_announceCount1PicName);
    if (pAnn->textures[14] == 0) {
        x1_assert_prog(x1_announceAssertCount1PicNotNil, x1_announceIdHeaderPath, 15);
    }
    pAnn->textures[15] = x1_RgBxxGetPic(addedCommon, x1_announceCount2PicName);
    if (pAnn->textures[15] == 0) {
        x1_assert_prog(x1_announceAssertCount2PicNotNil, x1_announceIdHeaderPath, 16);
    }
    pAnn->textures[16] = x1_RgBxxGetPic(addedCommon, x1_announceCount3PicName);
    if (pAnn->textures[16] == 0) {
        x1_assert_prog(x1_announceAssertCount3PicNotNil, x1_announceIdHeaderPath, 17);
    }
    pAnn->textures[17] = x1_RgBxxGetPic(addedCommon, x1_announceCount4PicName);
    if (pAnn->textures[17] == 0) {
        x1_assert_prog(x1_announceAssertCount4PicNotNil, x1_announceIdHeaderPath, 18);
    }
    pAnn->textures[18] = x1_RgBxxGetPic(addedCommon, x1_announceCount5PicName);
    if (pAnn->textures[18] == 0) {
        x1_assert_prog(x1_announceAssertCount5PicNotNil, x1_announceIdHeaderPath, 19);
    }
    pAnn->textures[19] = x1_RgBxxGetPic(addedCommon, x1_announceCount6PicName);
    if (pAnn->textures[19] == 0) {
        x1_assert_prog(x1_announceAssertCount6PicNotNil, x1_announceIdHeaderPath, 20);
    }
    pAnn->textures[20] = x1_RgBxxGetPic(addedCommon, x1_announceCount7PicName);
    if (pAnn->textures[20] == 0) {
        x1_assert_prog(x1_announceAssertCount7PicNotNil, x1_announceIdHeaderPath, 21);
    }
    pAnn->textures[21] = x1_RgBxxGetPic(addedCommon, x1_announceCount8PicName);
    if (pAnn->textures[21] == 0) {
        x1_assert_prog(x1_announceAssertCount8PicNotNil, x1_announceIdHeaderPath, 22);
    }
    pAnn->textures[22] = x1_RgBxxGetPic(addedCommon, x1_announceCount9PicName);
    if (pAnn->textures[22] == 0) {
        x1_assert_prog(x1_announceAssertCount9PicNotNil, x1_announceIdHeaderPath, 23);
    }
    pAnn->textures[23] = x1_RgBxxGetPic(addedCommon, x1_announceTotalLabelPicName);
    if (pAnn->textures[23] == 0) {
        x1_assert_prog(x1_announceAssertTotalLabelPicNotNil, x1_announceIdHeaderPath, 24);
    }
    pAnn->textures[24] = x1_RgBxxGetPic(addedCommon, x1_announceTotalValueAPicName);
    if (pAnn->textures[24] == 0) {
        x1_assert_prog(x1_announceAssertTotalValueAPicNotNil, x1_announceIdHeaderPath, 25);
    }
    pAnn->textures[25] = x1_RgBxxGetPic(addedCommon, x1_announceTotalValueBPicName);
    if (pAnn->textures[25] == 0) {
        x1_assert_prog(x1_announceAssertTotalValueBPicNotNil, x1_announceIdHeaderPath, 26);
    }
    pAnn->textures[26] = x1_RgBxxGetPic(addedCommon, x1_announceTimePointPicName);
    if (pAnn->textures[26] == 0) {
        x1_assert_prog(x1_announceAssertTimePointPicNotNil, x1_announceIdHeaderPath, 27);
    }

    /* Textures 27 to 49 come from the sub common data. */
    pAnn->textures[27] = x1_RgBxxGetPic(subCommon, x1_announceYouWinSubPicName);
    if (pAnn->textures[27] == 0) {
        x1_assert_prog(x1_announceAssertYouWinSubPicNotNil, x1_announceIdHeaderPath, 29);
    }
    pAnn->textures[28] = x1_RgBxxGetPic(subCommon, x1_announceCount0SubPicName);
    if (pAnn->textures[28] == 0) {
        x1_assert_prog(x1_announceAssertCount0SubPicNotNil, x1_announceIdHeaderPath, 30);
    }
    pAnn->textures[29] = x1_RgBxxGetPic(subCommon, x1_announceCount1SubPicName);
    if (pAnn->textures[29] == 0) {
        x1_assert_prog(x1_announceAssertCount1SubPicNotNil, x1_announceIdHeaderPath, 31);
    }
    pAnn->textures[30] = x1_RgBxxGetPic(subCommon, x1_announceCount2SubPicName);
    if (pAnn->textures[30] == 0) {
        x1_assert_prog(x1_announceAssertCount2SubPicNotNil, x1_announceIdHeaderPath, 32);
    }
    pAnn->textures[31] = x1_RgBxxGetPic(subCommon, x1_announceCount3SubPicName);
    if (pAnn->textures[31] == 0) {
        x1_assert_prog(x1_announceAssertCount3SubPicNotNil, x1_announceIdHeaderPath, 33);
    }
    pAnn->textures[32] = x1_RgBxxGetPic(subCommon, x1_announceCount4SubPicName);
    if (pAnn->textures[32] == 0) {
        x1_assert_prog(x1_announceAssertCount4SubPicNotNil, x1_announceIdHeaderPath, 34);
    }
    pAnn->textures[33] = x1_RgBxxGetPic(subCommon, x1_announceCount5SubPicName);
    if (pAnn->textures[33] == 0) {
        x1_assert_prog(x1_announceAssertCount5SubPicNotNil, x1_announceIdHeaderPath, 35);
    }
    pAnn->textures[34] = x1_RgBxxGetPic(subCommon, x1_announceCount6SubPicName);
    if (pAnn->textures[34] == 0) {
        x1_assert_prog(x1_announceAssertCount6SubPicNotNil, x1_announceIdHeaderPath, 36);
    }
    pAnn->textures[35] = x1_RgBxxGetPic(subCommon, x1_announceCount7SubPicName);
    if (pAnn->textures[35] == 0) {
        x1_assert_prog(x1_announceAssertCount7SubPicNotNil, x1_announceIdHeaderPath, 37);
    }
    pAnn->textures[36] = x1_RgBxxGetPic(subCommon, x1_announcePicNameCount82);
    if (pAnn->textures[36] == 0) {
        x1_assert_prog(x1_announceAssertPicCount82NotNil, x1_announceIdHeaderPath, 38);
    }
    pAnn->textures[37] = x1_RgBxxGetPic(subCommon, x1_announcePicNameCount92);
    if (pAnn->textures[37] == 0) {
        x1_assert_prog(x1_announceAssertPicCount92NotNil, x1_announceIdHeaderPath, 39);
    }
    pAnn->textures[38] = x1_RgBxxGetPic(subCommon, x1_announcePicNameDraw2);
    if (pAnn->textures[38] == 0) {
        x1_assert_prog(x1_announceAssertPicDraw2NotNil, x1_announceIdHeaderPath, 40);
    }
    pAnn->textures[39] = x1_RgBxxGetPic(subCommon, x1_announcePicNameFight2);
    if (pAnn->textures[39] == 0) {
        x1_assert_prog(x1_announceAssertPicFight2NotNil, x1_announceIdHeaderPath, 41);
    }
    pAnn->textures[40] = x1_RgBxxGetPic(subCommon, x1_announcePicNameGmcler2);
    if (pAnn->textures[40] == 0) {
        x1_assert_prog(x1_announceAssertPicGmcler2NotNil, x1_announceIdHeaderPath, 42);
    }
    pAnn->textures[41] = x1_RgBxxGetPic(subCommon, x1_announcePicNameGmover2);
    if (pAnn->textures[41] == 0) {
        x1_assert_prog(x1_announceAssertPicGmover2NotNil, x1_announceIdHeaderPath, 43);
    }
    pAnn->textures[42] = x1_RgBxxGetPic(subCommon, x1_announcePicNameReady2);
    if (pAnn->textures[42] == 0) {
        x1_assert_prog(x1_announceAssertPicReady2NotNil, x1_announceIdHeaderPath, 44);
    }
    pAnn->textures[43] = x1_RgBxxGetPic(subCommon, x1_announcePicNameRound12);
    if (pAnn->textures[43] == 0) {
        x1_assert_prog(x1_announceAssertPicRound12NotNil, x1_announceIdHeaderPath, 45);
    }
    pAnn->textures[44] = x1_RgBxxGetPic(subCommon, x1_announcePicNameRound22);
    if (pAnn->textures[44] == 0) {
        x1_assert_prog(x1_announceAssertPicRound22NotNil, x1_announceIdHeaderPath, 46);
    }
    pAnn->textures[45] = x1_RgBxxGetPic(subCommon, x1_announcePicNameRound32);
    if (pAnn->textures[45] == 0) {
        x1_assert_prog(x1_announceAssertPicRound32NotNil, x1_announceIdHeaderPath, 47);
    }
    pAnn->textures[46] = x1_RgBxxGetPic(subCommon, x1_announcePicNameStcler2);
    if (pAnn->textures[46] == 0) {
        x1_assert_prog(x1_announceAssertPicStcler2NotNil, x1_announceIdHeaderPath, 48);
    }
    pAnn->textures[47] = x1_RgBxxGetPic(subCommon, x1_announcePicNameTmover2);
    if (pAnn->textures[47] == 0) {
        x1_assert_prog(x1_announceAssertPicTmover2NotNil, x1_announceIdHeaderPath, 49);
    }
    pAnn->textures[48] = x1_RgBxxGetPic(subCommon, x1_announcePicNameYoulos2);
    if (pAnn->textures[48] == 0) {
        x1_assert_prog(x1_announceAssertPicYoulos2NotNil, x1_announceIdHeaderPath, 50);
    }
    pAnn->textures[49] = x1_RgBxxGetPic(subCommon, x1_announcePicNameCntinu2);
    if (pAnn->textures[49] == 0) {
        x1_assert_prog(x1_announceAssertPicCntinu2NotNil, x1_announceIdHeaderPath, 51);
    }

    pAnn->timer = RG_ANNOUNCE_TIMER_INFINITE;
    pAnn->paint = x1_CreateXrgPaint2D_sub(x1_announceSourcePath, 91);
    x1_XrgPaint2DSetDrawPrio(pAnn->paint, 5);
    pAnn->drawFunc = 0;
    pAnn->pendingDispY = RG_ANNOUNCE_DISP_Y_DEFAULT;
    pAnn->dispY = RG_ANNOUNCE_DISP_Y_DEFAULT;
    pAnn->stageClearActive = 0;
    pAnn->gameClearActive = 0;
}

static void _DestructAnn(RgAnnounce *pAnn) {
    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 102);
    }
    x1_DisposeXrgPaint2D_sub(pAnn->paint, x1_announceSourcePath, 103);
}

RgAnnounce *x1_CreateRgAnnounce(void) {
    RgAnnounce *pAnn;

    pAnn = x1_RgHeapAlloc(x1_InstanceOfRgHeap(), RG_ANNOUNCE_SIZE, x1_announceSourcePath, 110);
    _InitAnn(pAnn);
    return pAnn;
}

void x1_DisposeRgAnnounce(RgAnnounce *pAnn) {
    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 118);
    }
    _DestructAnn(pAnn);
    x1_RgHeapFree(x1_InstanceOfRgHeap(), pAnn, x1_announceSourcePath, 120);
}

/*
 * Counts the timer down by deltaTime and clears the draw function when it runs
 * out. An infinite timer does not count.
 */
void x1_RgAnnouncePassTime(RgAnnounce *pAnn, float deltaTime) {
    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 129);
    }
    if (pAnn->timer != RG_ANNOUNCE_TIMER_INFINITE) {
        pAnn->timer -= deltaTime;
        if (pAnn->timer < 0.0f) {
            pAnn->timer = 0.0f;
            pAnn->drawFunc = 0;
        }
    }
}

/*
 * Advances the fade-in counter of the clear panels by one per logic frame and returns the alpha it
 * gives. A picture between two logic frames shows the alpha on its way from the one before.
 */
static int _ClearFadeAlpha(RgAnnounce *pAnn) {
    int stageTick;

    if (x1_RgShownTick) {
        pAnn->stageClearTick++;
    }
    stageTick = pAnn->stageClearTick;
    return (int)x1_RgShownBetween((float)((stageTick - 1) * RG_ANNOUNCE_CLEAR_FADE_STEP),
                                  (float)(stageTick * RG_ANNOUNCE_CLEAR_FADE_STEP));
}

/*
 * Draws the announcement: its draw function, then the stage-clear or game-clear
 * panel when one is active, and flushes the paint object.
 */
void x1_RgAnnounceDisp(RgAnnounce *pAnn) {
    unsigned int totalTime;
    float totalDamage;
    unsigned int i;
    int y;

    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 154);
    }
    if (pAnn->drawFunc != 0) {
        pAnn->drawFunc(pAnn);
    }
    /* Stage clear: the panel fades in, then shows the stage time and damage. */
    if (pAnn->stageClearActive != 0) {
        XrgPaint2D *paint;
        XrgPaint2DRGBA color;
        int alpha;
        int fadeAlpha;

        paint = pAnn->paint;
        memset(&color, 0, sizeof(color));
        color.a = RG_ANNOUNCE_CLEAR_PANEL_ALPHA;
        alpha = 0;
        fadeAlpha = _ClearFadeAlpha(pAnn);
        if (fadeAlpha >= 0) {
            if (fadeAlpha <= color.a) {
                alpha = fadeAlpha;
            } else {
                alpha = color.a;
            }
        }
        color.a = alpha;
        x1_XrgPaint2DColor(paint, &color);
        x1_XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
        /* The dark band of plain colour crosses the whole picture. */
        x1_frame_anchor_set(ZR_ANCHOR_SPAN);
        x1_XrgPaint2DDrawXYWH(paint, 0, 0, 218, RG_ANNOUNCE_SCREEN_WIDTH, 128);
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        if (color.a >= RG_ANNOUNCE_CLEAR_PANEL_ALPHA) {
            _time_disp_title(pAnn, 0, 232);
            _time_disp(pAnn, 0, 263, pAnn->stageClearTime);
            _damage_disp_title(pAnn, 0, 289);
            _damage_disp(pAnn, 0, 313, pAnn->stageClearDamage);
        }
    }
    /* Game clear: the panel fades in, then lists the per-stage totals and their sum. */
    if (pAnn->gameClearActive != 0) {
        XrgPaint2D *paint;
        XrgPaint2DRGBA color;
        RgAnnounceColorHalves fixedColor;
        int alpha;
        int fadeAlpha;

        paint = pAnn->paint;
        memset(&color, 0, sizeof(color));
        color.a = RG_ANNOUNCE_CLEAR_PANEL_ALPHA;
        totalTime = 0;
        totalDamage = 0.0f;
        fadeAlpha = _ClearFadeAlpha(pAnn);
        alpha = 0;
        if (fadeAlpha >= 0) {
            if (fadeAlpha <= color.a) {
                alpha = fadeAlpha;
            } else {
                alpha = color.a;
            }
        }
        color.a = alpha;
        x1_XrgPaint2DColor(paint, &color);
        x1_XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
        x1_frame_anchor_set(ZR_ANCHOR_SPAN);
        x1_XrgPaint2DDrawXYWH(paint, 0, 0, 200, RG_ANNOUNCE_SCREEN_WIDTH, 150);
        x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
        if (color.a >= RG_ANNOUNCE_CLEAR_PANEL_ALPHA) {
            fixedColor = x1_announceClearPanelColor;
            i = 0;
            _time_disp_title(pAnn, -128, 202);
            _damage_disp_title(pAnn, 128, 206);
            if (pAnn->m_uStage != 0) {
                do {
                    y = 232 + i * 20;
                    _time_disp(pAnn, -128, y, pAnn->m_auTotalTime[i]);
                    _damage_disp(pAnn, 128, y, pAnn->m_afTotalDamage[i]);
                    totalTime += pAnn->m_auTotalTime[i];
                    totalDamage += pAnn->m_afTotalDamage[i];
                    i++;
                } while (i < pAnn->m_uStage);
            }
            x1_XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
            x1_XrgPaint2DColor(paint, &fixedColor.rgba);
            x1_frame_anchor_set(ZR_ANCHOR_SPAN);
            x1_XrgPaint2DDrawXYWH(paint, 0, 0, 316, RG_ANNOUNCE_SCREEN_WIDTH, 1);
            x1_frame_anchor_set(ZR_ANCHOR_CENTRE);
            _time_disp(pAnn, -128, 322, totalTime);
            _damage_disp(pAnn, 128, 322, totalDamage);
        }
    }
    _paint_flush(pAnn);
}

/* UV rectangles of the time title and the damage title, read by their draw functions. */
const RgAnnounceUvRectHalves x1_announceTimeTitleUvRect = {0, 0x0000001800000200LL};

const RgAnnounceUvRectHalves x1_announceDamageTitleUvRect = {0x0000003800000000LL, 0x0000001200000200LL};

static void _time_disp_title(RgAnnounce *pAnn, int x, int y) {
    RgAnnounceUvRectHalves rect;

    rect.uvSize = x1_announceTimeTitleUvRect.uvSize;
    rect.uvOffset = x1_announceTimeTitleUvRect.uvOffset;
    x1_XrgPaint2DAlpha(pAnn->paint, XRG_PAINT2D_BLEND_ADD);
    _paint_uvwh(pAnn, RG_ANNOUNCE_TEX_TITLE_BAR, x, y, (const RgAnnounceUvRect *)&rect);
}

/* Draws a time in centiseconds as minutes, seconds and centiseconds at x, y, with its label. */
static void _time_disp(RgAnnounce *pAnn, int x, int y, unsigned int time) {
    XrgPaint2D *paint;
    RgFont *font;
    unsigned int minutes;
    unsigned int rest;
    unsigned int centiseconds;
    char text[16];

    paint = pAnn->paint;
    font = x1_RgBattleCommonDataAnnounceFont(x1_InstanceOfRgBattleCommonData());
    minutes = (time / 60000) % 10;
    text[0] = '0' + minutes;
    text[1] = '0' + (time / 6000) % 10;
    text[2] = '\0';
    x1_RgFontStr(paint, font, text, x + 227, y, 0);
    rest = time % 6000;
    text[0] = '0' + (rest / 1000u) % 10u;
    text[1] = '0' + (rest / 100u) % 10u;
    x1_RgFontStr(paint, font, text, x + 256, y, 0);
    centiseconds = rest % 100;
    text[0] = '0' + (centiseconds / 10) % 10;
    text[1] = '0' + centiseconds % 10;
    x1_RgFontStr(paint, font, text, x + 290, y, 0);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_TIME_LABEL, x, y - 8);
}

static void _damage_disp_title(RgAnnounce *pAnn, int x, int y) {
    RgAnnounceUvRectHalves rect;

    rect.uvSize = x1_announceDamageTitleUvRect.uvSize;
    rect.uvOffset = x1_announceDamageTitleUvRect.uvOffset;
    x1_XrgPaint2DAlpha(pAnn->paint, XRG_PAINT2D_BLEND_ADD);
    _paint_uvwh(pAnn, RG_ANNOUNCE_TEX_TITLE_BAR, x, y, (const RgAnnounceUvRect *)&rect);
}

/* Draws the damage, rounded down, at x, y, with its label. */
static void _damage_disp(RgAnnounce *pAnn, int x, int y, float damage) {
    XrgPaint2D *paint;
    RgFont *font;
    unsigned int damageValue;
    char damageText[64];

    paint = pAnn->paint;
    font = x1_RgBattleCommonDataAnnounceFont(x1_InstanceOfRgBattleCommonData());
    damageValue = (unsigned int)zgs_console_to_uint(floorf(damage));
    snprintf(damageText, sizeof(damageText), x1_text(X1_TEXT_OV12_ANNOUNCE_DAMAGE_FORMAT), damageValue);
    x1_RgFontStr(paint, font, damageText, x + 0x11F, y, 1);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_DAMAGE_LABEL, x, y - 0x10);
}

static void _round1(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_ROUND1_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_ROUND1_ADD, 0, pAnn->dispY);
}

static void _round2(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_ROUND2_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_ROUND2_ADD, 0, pAnn->dispY);
}

static void _round3(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_ROUND3_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_ROUND3_ADD, 0, pAnn->dispY);
}

static void _ready(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_READY_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_READY_ADD, 0, pAnn->dispY);
}

static void _fight(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_FIGHT_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_FIGHT_ADD, 0, pAnn->dispY);
}

static void _youwin(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_YOU_WIN_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_YOU_WIN_ADD, 0, pAnn->dispY);
}

static void _youlose(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_YOU_LOSE_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_YOU_LOSE_ADD, 0, pAnn->dispY);
}

static void _draw(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_DRAW_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_DRAW_ADD, 0, pAnn->dispY);
}

static void _gameover(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_GAME_OVER_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_GAME_OVER_ADD, 0, pAnn->dispY);
}

static void _timeover(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_TIME_OVER_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_TIME_OVER_ADD, 0, pAnn->dispY);
}

static void _stageclear(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_STAGE_CLEAR_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_STAGE_CLEAR_ADD, 0, pAnn->dispY);
}

static void _gameclear(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_GAME_CLEAR_SUB, 0, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_GAME_CLEAR_ADD, 0, pAnn->dispY);
}

static void _you_win_you_lose(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_YOU_WIN_SUB, -RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_YOU_WIN_ADD, -RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_YOU_LOSE_SUB, RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_YOU_LOSE_ADD, RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
}

static void _you_lose_you_win(RgAnnounce *pAnn) {
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_YOU_WIN_SUB, RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_YOU_WIN_ADD, RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
    _paint_sub(pAnn, RG_ANNOUNCE_TEX_YOU_LOSE_SUB, -RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
    _paint_add(pAnn, RG_ANNOUNCE_TEX_YOU_LOSE_ADD, -RG_ANNOUNCE_COMBO_X_OFFSET, pAnn->dispY);
}

/* Draws texture at x, y with the given blend mode, if it is not null. */
static void _paint(XrgPaint2D *paint, struct RgBxxPic *texture, int blend, int x, int y) {
    if (texture != 0) {
        x1_XrgPaint2DUseTexture(paint, texture);
        x1_XrgPaint2DAlpha(paint, blend);
        x1_XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_USE_PIC_SIZE, x, y, 0, 0);
    }
}

/* Draws the texture at index at x, y, using the UV offset and size from rect. */
static void _paint_uvwh(RgAnnounce *pAnn, int index, int x, int y, const RgAnnounceUvRect *rect) {
    XrgPaint2D *paint = pAnn->paint;

    x1_XrgPaint2DUseTexture(paint, pAnn->textures[index]);
    x1_XrgPaint2DSetUVOffset(paint, rect->u, rect->v);
    x1_XrgPaint2DSetUVSize(paint, rect->w, rect->h);
    x1_XrgPaint2DDrawXYWH(paint, 0, x, y, rect->w, rect->h);
}

static void _paint_lin(RgAnnounce *pAnn, int index, int x, int y) {
    _paint(pAnn->paint, pAnn->textures[index], XRG_PAINT2D_BLEND_LINEAR, x, y);
}

static void _paint_add(RgAnnounce *pAnn, int index, int x, int y) {
    _paint(pAnn->paint, pAnn->textures[index], XRG_PAINT2D_BLEND_ADD, x, y);
}

static void _paint_sub(RgAnnounce *pAnn, int index, int x, int y) {
    _paint(pAnn->paint, pAnn->textures[index], XRG_PAINT2D_BLEND_SUB, x, y);
}

static void _paint_flush(RgAnnounce *pAnn) {
    x1_XrgPaint2DFlush(pAnn->paint);
}

/*
 * Selects the announcement drawn for kind; an out-of-range kind draws nothing.
 * The pending vertical position becomes the current one.
 */
void x1_RgAnnounceDispInit(RgAnnounce *pAnn, int kind) {
    static RgAnnounceDrawFunc s_apFuncs[RG_ANNOUNCE_DRAW_KIND_COUNT] = {
        _round1, _round2,   _round3,   _ready,      _fight,     _youwin,           _youlose,
        _draw,   _gameover, _timeover, _stageclear, _gameclear, _you_win_you_lose, _you_lose_you_win};
    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 466);
    }
    if ((unsigned int)kind < RG_ANNOUNCE_DRAW_KIND_COUNT) {
        pAnn->timer = RG_ANNOUNCE_TIMER_INFINITE;
        pAnn->drawFunc = s_apFuncs[kind];
    } else {
        pAnn->drawFunc = 0;
    }
    pAnn->dispY = pAnn->pendingDispY;
    pAnn->pendingDispY = RG_ANNOUNCE_DISP_Y_DEFAULT;
}

/* Selects the announcement as RgAnnounceDispInit does, and sets its timer to duration when one was chosen. */
void x1_RgAnnounceDispInitTime(RgAnnounce *pAnn, int kind, float duration) {
    x1_RgAnnounceDispInit(pAnn, kind);
    if (pAnn->drawFunc != 0) {
        pAnn->timer = duration;
    }
}

void x1_RgAnnounceDispOff(RgAnnounce *pAnn) {
    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 493);
    }
    pAnn->drawFunc = 0;
    pAnn->stageClearActive = 0;
}

/* Starts the stage-clear panel with the stage time and damage, and clears the game-clear panel. */
void x1_RgAnnounceSetStageClear(RgAnnounce *pAnn, int time, float damage) {
    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 505);
    }
    pAnn->stageClearTime = time;
    pAnn->stageClearDamage = damage;
    pAnn->gameClearActive = 0;
    pAnn->stageClearActive = 1;
    pAnn->stageClearTick = 0;
}

const char x1_announceAssertStageInTotalTimeRange[72] =
    "uStage < sizeof(pAnn->m_auTotalTime) / sizeof(pAnn->m_auTotalTime[0])";

/*
 * Copies the times and damages of the first uStage stages and starts the
 * game-clear panel.
 */
void x1_RgAnnounceSetGameClear(RgAnnounce *pAnn, const unsigned int *auTime, const float *afDamage, unsigned int uStage) {
    unsigned int i;

    if (pAnn == 0) {
        x1_assert_prog(x1_announceAssertAnnNotNil, x1_announceSourcePath, 521);
    }
    if (uStage >= RG_ANNOUNCE_GAMECLEAR_MAX) {
        x1_assert_prog(x1_announceAssertStageInTotalTimeRange, x1_announceSourcePath, 522);
    }
    for (i = 0; i < uStage; i++) {
        pAnn->m_auTotalTime[i] = auTime[i];
        pAnn->m_afTotalDamage[i] = afDamage[i];
    }
    pAnn->m_uStage = uStage;
    pAnn->gameClearActive = 1;
    pAnn->stageClearActive = 0;
    pAnn->stageClearTick = 0;
}

const char x1_announceRound1PicName[16] = "round1_1";

const char x1_announceAssertRound1PicNotNil[40] = "pAnn->m_apPics[ID_round1_1] != NIL";

const char x1_announceIdHeaderPath[24] = "../rg_announce_id.h";

const char x1_announceRound2PicName[16] = "round2_1";

const char x1_announceAssertRound2PicNotNil[40] = "pAnn->m_apPics[ID_round2_1] != NIL";

const char x1_announceRound3PicName[16] = "round3_1";

const char x1_announceAssertRound3PicNotNil[40] = "pAnn->m_apPics[ID_round3_1] != NIL";

const char x1_announceReadyPicName[8] = "ready_1";

const char x1_announceAssertReadyPicNotNil[40] = "pAnn->m_apPics[ID_ready_1] != NIL";

const char x1_announceFightPicName[8] = "fight_1";

const char x1_announceAssertFightPicNotNil[40] = "pAnn->m_apPics[ID_fight_1] != NIL";

const char x1_announceYouWinPicName[16] = "youwin_1";

const char x1_announceAssertYouWinPicNotNil[40] = "pAnn->m_apPics[ID_youwin_1] != NIL";

const char x1_announceYouLosePicName[16] = "youlos_1";

const char x1_announceAssertYouLosePicNotNil[40] = "pAnn->m_apPics[ID_youlos_1] != NIL";

const char x1_announceDrawPicName[8] = "draw_1";

const char x1_announceAssertDrawPicNotNil[40] = "pAnn->m_apPics[ID_draw_1] != NIL";

const char x1_announceTimeOverPicName[16] = "tmover_1";

const char x1_announceAssertTimeOverPicNotNil[40] = "pAnn->m_apPics[ID_tmover_1] != NIL";

const char x1_announceGameOverPicName[16] = "gmover_1";

const char x1_announceAssertGameOverPicNotNil[40] = "pAnn->m_apPics[ID_gmover_1] != NIL";

const char x1_announceStageClearPicName[16] = "stcler_1";

const char x1_announceAssertStageClearPicNotNil[40] = "pAnn->m_apPics[ID_stcler_1] != NIL";

const char x1_announceGameClearPicName[16] = "gmcler_1";

const char x1_announceAssertGameClearPicNotNil[40] = "pAnn->m_apPics[ID_gmcler_1] != NIL";

const char x1_announceContinuePicName[16] = "cntinu_1";

const char x1_announceAssertContinuePicNotNil[40] = "pAnn->m_apPics[ID_cntinu_1] != NIL";

const char x1_announceCount0PicName[16] = "count0_1";

const char x1_announceAssertCount0PicNotNil[40] = "pAnn->m_apPics[ID_count0_1] != NIL";

const char x1_announceCount1PicName[16] = "count1_1";

const char x1_announceAssertCount1PicNotNil[40] = "pAnn->m_apPics[ID_count1_1] != NIL";

const char x1_announceCount2PicName[16] = "count2_1";

const char x1_announceAssertCount2PicNotNil[40] = "pAnn->m_apPics[ID_count2_1] != NIL";

const char x1_announceCount3PicName[16] = "count3_1";

const char x1_announceAssertCount3PicNotNil[40] = "pAnn->m_apPics[ID_count3_1] != NIL";

const char x1_announceCount4PicName[16] = "count4_1";

const char x1_announceAssertCount4PicNotNil[40] = "pAnn->m_apPics[ID_count4_1] != NIL";

const char x1_announceCount5PicName[16] = "count5_1";

const char x1_announceAssertCount5PicNotNil[40] = "pAnn->m_apPics[ID_count5_1] != NIL";

const char x1_announceCount6PicName[16] = "count6_1";

const char x1_announceAssertCount6PicNotNil[40] = "pAnn->m_apPics[ID_count6_1] != NIL";

const char x1_announceCount7PicName[16] = "count7_1";

const char x1_announceAssertCount7PicNotNil[40] = "pAnn->m_apPics[ID_count7_1] != NIL";

const char x1_announceCount8PicName[16] = "count8_1";

const char x1_announceAssertCount8PicNotNil[40] = "pAnn->m_apPics[ID_count8_1] != NIL";

const char x1_announceCount9PicName[16] = "count9_1";

const char x1_announceAssertCount9PicNotNil[40] = "pAnn->m_apPics[ID_count9_1] != NIL";

const char x1_announceTotalLabelPicName[8] = "total_1";

const char x1_announceAssertTotalLabelPicNotNil[40] = "pAnn->m_apPics[ID_total_1] != NIL";

const char x1_announceTotalValueAPicName[16] = "total_2a";

const char x1_announceAssertTotalValueAPicNotNil[40] = "pAnn->m_apPics[ID_total_2a] != NIL";

const char x1_announceTotalValueBPicName[16] = "total_2b";

const char x1_announceAssertTotalValueBPicNotNil[40] = "pAnn->m_apPics[ID_total_2b] != NIL";

const char x1_announceTimePointPicName[8] = "time_pt";

const char x1_announceAssertTimePointPicNotNil[40] = "pAnn->m_apPics[ID_time_pt] != NIL";

const char x1_announceYouWinSubPicName[16] = "youwin_2";

const char x1_announceAssertYouWinSubPicNotNil[40] = "pAnn->m_apPics[ID_youwin_2] != NIL";

const char x1_announceCount0SubPicName[16] = "count0_2";

const char x1_announceAssertCount0SubPicNotNil[40] = "pAnn->m_apPics[ID_count0_2] != NIL";

const char x1_announceCount1SubPicName[16] = "count1_2";

const char x1_announceAssertCount1SubPicNotNil[40] = "pAnn->m_apPics[ID_count1_2] != NIL";

const char x1_announceCount2SubPicName[16] = "count2_2";

const char x1_announceAssertCount2SubPicNotNil[40] = "pAnn->m_apPics[ID_count2_2] != NIL";

const char x1_announceCount3SubPicName[16] = "count3_2";

const char x1_announceAssertCount3SubPicNotNil[40] = "pAnn->m_apPics[ID_count3_2] != NIL";

const char x1_announceCount4SubPicName[16] = "count4_2";

const char x1_announceAssertCount4SubPicNotNil[40] = "pAnn->m_apPics[ID_count4_2] != NIL";

const char x1_announceCount5SubPicName[16] = "count5_2";

const char x1_announceAssertCount5SubPicNotNil[40] = "pAnn->m_apPics[ID_count5_2] != NIL";

const char x1_announceCount6SubPicName[16] = "count6_2";

const char x1_announceAssertCount6SubPicNotNil[40] = "pAnn->m_apPics[ID_count6_2] != NIL";

const char x1_announceCount7SubPicName[16] = "count7_2";

const char x1_announceAssertCount7SubPicNotNil[40] = "pAnn->m_apPics[ID_count7_2] != NIL";

const char x1_announcePicNameCount82[16] = "count8_2";

const char x1_announceAssertPicCount82NotNil[40] = "pAnn->m_apPics[ID_count8_2] != NIL";

const char x1_announcePicNameCount92[16] = "count9_2";

const char x1_announceAssertPicCount92NotNil[40] = "pAnn->m_apPics[ID_count9_2] != NIL";

const char x1_announcePicNameDraw2[8] = "draw_2";

const char x1_announceAssertPicDraw2NotNil[40] = "pAnn->m_apPics[ID_draw_2] != NIL";

const char x1_announcePicNameFight2[8] = "fight_2";

const char x1_announceAssertPicFight2NotNil[40] = "pAnn->m_apPics[ID_fight_2] != NIL";

const char x1_announcePicNameGmcler2[16] = "gmcler_2";

const char x1_announceAssertPicGmcler2NotNil[40] = "pAnn->m_apPics[ID_gmcler_2] != NIL";

const char x1_announcePicNameGmover2[16] = "gmover_2";

const char x1_announceAssertPicGmover2NotNil[40] = "pAnn->m_apPics[ID_gmover_2] != NIL";

const char x1_announcePicNameReady2[8] = "ready_2";

const char x1_announceAssertPicReady2NotNil[40] = "pAnn->m_apPics[ID_ready_2] != NIL";

const char x1_announcePicNameRound12[16] = "round1_2";

const char x1_announceAssertPicRound12NotNil[40] = "pAnn->m_apPics[ID_round1_2] != NIL";

const char x1_announcePicNameRound22[16] = "round2_2";

const char x1_announceAssertPicRound22NotNil[40] = "pAnn->m_apPics[ID_round2_2] != NIL";

const char x1_announcePicNameRound32[16] = "round3_2";

const char x1_announceAssertPicRound32NotNil[40] = "pAnn->m_apPics[ID_round3_2] != NIL";

const char x1_announcePicNameStcler2[16] = "stcler_2";

const char x1_announceAssertPicStcler2NotNil[40] = "pAnn->m_apPics[ID_stcler_2] != NIL";

const char x1_announcePicNameTmover2[16] = "tmover_2";

const char x1_announceAssertPicTmover2NotNil[40] = "pAnn->m_apPics[ID_tmover_2] != NIL";

const char x1_announcePicNameYoulos2[16] = "youlos_2";

const char x1_announceAssertPicYoulos2NotNil[40] = "pAnn->m_apPics[ID_youlos_2] != NIL";

const char x1_announcePicNameCntinu2[16] = "cntinu_2";

const char x1_announceAssertPicCntinu2NotNil[40] = "pAnn->m_apPics[ID_cntinu_2] != NIL";

const RgAnnounceColorHalves x1_announceClearPanelColor = {.halves = {549755814016LL, 545460846720LL}};
