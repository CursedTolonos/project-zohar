/*
 * OV12 original TU 8: 0x00a0d178..0x00a0db58 (5 functions)
 */
#include "common.h"
#include "shared.h"
#include "rg_robot_spec.h"
#include "ov12/rg_text_info.h"
#include "ov12/assert_prog.h"
#include "ov12/rg_error.h"
#include "ov12/xrg_v_log.h"
#include "x1_text.h"

extern const char x1_robotSpecAssertSpecNotNil[]; /* "pSpec != NIL" */
extern const char x1_robotSpecSourcePath[];       /* "../rg_robot_spec.euc.c" */
/*
 * Strings used by the auto-homing reader and its asserts: the auto-homing index
 * assert expression ("nID < sizeof(pSpec->m_aAutoHoming) / ..."), the four flag
 * keywords "see-target", "lock-on", "shot", "in-scrn" and the unknown-keyword message.
 */
extern const char x1_robotSpecAssertAutoHomingIdInRange[];
extern const char x1_robotSpecAutoHomingSeeTargetKeyword[];
extern const char x1_robotSpecAutoHomingLockOnKeyword[];
extern const char x1_robotSpecAutoHomingShotKeyword[];
extern const char x1_robotSpecAutoHomingInScreenKeyword[];
extern const char x1_robotSpecUnknownAutoHomingKeywordFormat[];
extern const char x1_robotSpecEnginePowerKey[];        /* "engine-power" */
extern const char x1_robotSpecEngineImpulseKey[];      /* "engine-impulse" */
extern const char x1_robotSpecMoveSpeedMaxKey[];       /* "move-spd-max" */
extern const char x1_robotSpecDashSpeedMaxKey[];       /* "dash-spd-max" */
extern const char x1_robotSpecRotSpeedBottomRateKey[]; /* "rot-spd-bottom-rate" */
extern const char x1_robotSpecWeightKey[];             /* "weight" */
extern const char x1_robotSpecMoveResistKey[];         /* "move-resist" */
extern const char x1_robotSpecRotResistKey[];          /* "rot-resist" */
extern const char x1_robotSpecDashTimeKey[];           /* "dash-time" */
extern const char x1_robotSpecDashPowerKey[];          /* "dash-power" */
extern const char x1_robotSpecDashCooldownKey[];       /* "dash-cooldown" */
extern const char x1_robotSpecLifeKey[];               /* "life" */
extern const char x1_robotSpecDamageStiffTimeKey[];    /* "damage-stiff-time" */
extern const char x1_robotSpecBodyAttackDamageKey[];   /* "body-attack-damage" */
extern const char x1_robotSpecJetEffectKey[];          /* "jet-eff" */
extern const char x1_robotSpecDashEffectKey[];         /* "dash-eff" */
extern const char x1_robotSpecBareHandKey[];           /* "sude" */
extern const char x1_robotSpecRollPowerKey[];          /* "roll-power" */
extern const char x1_robotSpecAutoHomingKey[];         /* "auto-homing" */
extern const char x1_robotSpecRotSpeedMaxKey[];        /* "rot-spd-max" */
extern const char x1_robotSpecDashModeKey[];           /* "dash-mode" */
extern const char x1_robotSpecDashModeNormalKeyword[]; /* "normal" */
extern const char x1_robotSpecDashModeVrKeyword[];     /* "vr" */
extern const char x1_robotSpecDashModeNeoKeyword[];    /* "neo" */
extern const char x1_robotSpecDashModeNeo2Keyword[];   /* "neo2" */
extern const char x1_robotSpecDashModeNeo3Keyword[];   /* "neo3" */
/* Dump labels: one "%f" line per tuning value; the two auto-homing lines
 * also print the flag word with "%x". */
extern const char x1_robotSpecDumpEnginePowerFormat[];        /* "engine-power         %f\n" */
extern const char x1_robotSpecDumpRollPowerFormat[];          /* "roll-power           %f\n" */
extern const char x1_robotSpecDumpMoveSpeedMaxFormat[];       /* "move-spd-max         %f\n" */
extern const char x1_robotSpecDumpRotSpeedMaxFormat[];        /* "rot-spd-max          %f\n" */
extern const char x1_robotSpecDumpRotSpeedBottomRateFormat[]; /* "rot-spd-bottom-rate  %f\n" */
extern const char x1_robotSpecDumpWeightFormat[];             /* "weight               %f\n" */
extern const char x1_robotSpecDumpMoveResistFormat[];         /* "move-resist          %f\n" */
extern const char x1_robotSpecDumpRotResistFormat[];          /* "rot-resist           %f\n" */
extern const char x1_robotSpecDumpDashTimeFormat[];           /* "dash-time            %f\n" */
extern const char x1_robotSpecDumpDashPowerFormat[];          /* "dash-power           %f\n" */
extern const char x1_robotSpecDumpDashCooldownFormat[];       /* "dash-cooldown        %f\n" */
extern const char x1_robotSpecDumpAutoHoming0Format[];        /* "auto-homing 0        %f (%x)\n" */
extern const char x1_robotSpecDumpAutoHoming1Format[];        /* "auto-homing 1        %f (%x)\n" */
extern const char x1_robotSpecDumpLifeFormat[];               /* "life                 %f\n" */
extern const char x1_robotSpecDumpDamageStiffTimeFormat[];    /* "damage-stiff-time    %f\n" */

static int s_nAnaAutoHomingID = 0;

/*
 * Default spec: no character, the built-in tuning values and the
 * "UNARMED" sude.
 */
void x1_InitRgRobotSpec(RgRobotSpec *pSpec) {
    if (pSpec == 0) {
        x1_assert_prog(x1_robotSpecAssertSpecNotNil, x1_robotSpecSourcePath, 22);
    }
    pSpec->charID = -1;
    pSpec->type = RG_DASH_MODE_NORMAL;
    pSpec->moveSpeedMax = 20.0f;
    pSpec->dashSpeedMax = 40.0f;
    pSpec->turnRate = 0.35298797f;
    pSpec->rotSpeedBottomRate = 0.1f;
    pSpec->weight = 1000.0f;
    pSpec->enginePower = 60000.0f;
    pSpec->rotateForce = 62831.855f;
    pSpec->moveResist = 2.8f;
    pSpec->rotResist = 9.0f;
    pSpec->dashTime = 0.3f;
    pSpec->dashPower = 3.0f;
    pSpec->dashCooldown = 0.2f;
    pSpec->m_aAutoHoming[0].value = 0.03f;
    pSpec->m_aAutoHoming[0].flags = RG_AUTO_HOMING_SEE_TARGET | RG_AUTO_HOMING_LOCK_ON;
    pSpec->m_aAutoHoming[1].value = 0.34f;
    pSpec->m_aAutoHoming[1].flags = RG_AUTO_HOMING_LOCK_ON | RG_AUTO_HOMING_SHOT;
    pSpec->life = 100.0f;
    pSpec->damageStiffTime = 0.04f;
    pSpec->bodyAttackDamage = 10.0f;
    pSpec->jetEffect[0] = 0;
    pSpec->dashEffect[0] = 0;
    snprintf(pSpec->sude, sizeof(pSpec->sude), "%s", x1_text(X1_TEXT_OV12_RG_ROBOT_SPEC_UNARMED));
}

static void _ResetAnaAutoHoming(void) {
    s_nAnaAutoHomingID = -1;
}

/*
 * RgRobotSpecReadFromText's "auto-homing" callback: the first token
 * (index 0) opens the next m_aAutoHoming entry with its value in units of
 * pi, every further token ORs one flag keyword into that entry.
 */
static void _AnaAutoHoming(void *destination, char *pszString, int index) {
    /* The parse slot passes the record the table describes, here the robot spec. */
    RgRobotSpec *pSpec = destination;
    unsigned int nID;

    if (index == 0) {
        nID = ++s_nAnaAutoHomingID;
        if (nID >= RG_AUTO_HOMING_ENTRY_NUM) {
            x1_assert_prog(x1_robotSpecAssertAutoHomingIdInRange, x1_robotSpecSourcePath, 77);
        }
        pSpec->m_aAutoHoming[nID].value = ZGS_DOUBLE_TO_FLOAT(atof(pszString) * 3.1415927f);
        pSpec->m_aAutoHoming[nID].flags = 0;
        return;
    }
    nID = s_nAnaAutoHomingID;
    if (nID >= RG_AUTO_HOMING_ENTRY_NUM) {
        x1_assert_prog(x1_robotSpecAssertAutoHomingIdInRange, x1_robotSpecSourcePath, 83);
    }
    if (strcmp(pszString, x1_robotSpecAutoHomingSeeTargetKeyword) == 0) {
        pSpec->m_aAutoHoming[nID].flags |= RG_AUTO_HOMING_SEE_TARGET;
    } else if (strcmp(pszString, x1_robotSpecAutoHomingLockOnKeyword) == 0) {
        pSpec->m_aAutoHoming[nID].flags |= RG_AUTO_HOMING_LOCK_ON;
    } else if (strcmp(pszString, x1_robotSpecAutoHomingShotKeyword) == 0) {
        pSpec->m_aAutoHoming[nID].flags |= RG_AUTO_HOMING_SHOT;
    } else if (strcmp(pszString, x1_robotSpecAutoHomingInScreenKeyword) == 0) {
        pSpec->m_aAutoHoming[nID].flags |= RG_AUTO_HOMING_IN_SCRN;
    } else {
        x1_RgError(x1_robotSpecUnknownAutoHomingKeywordFormat, x1_robotSpecSourcePath, 95, pszString);
    }
}

/*
 * Reads a robot spec from the text reader through the parameter table, derives
 * rotateForce and turnRate from the roll and rotation values, and sets the dash mode
 * from its keyword.
 */
void x1_RgRobotSpecReadFromText(RgRobotSpec *pSpec, struct RgReadText *pReader) {
    float rotSpdMax;
    float vec[3];
    char szMode[64];
    struct RgTextInfoEntry paraList[] = {{.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecEnginePowerKey,
                                          .offset = offsetof(RgRobotSpec, enginePower),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecEngineImpulseKey,
                                          .offset = offsetof(RgRobotSpec, enginePower),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecMoveSpeedMaxKey,
                                          .offset = offsetof(RgRobotSpec, moveSpeedMax),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecDashSpeedMaxKey,
                                          .offset = offsetof(RgRobotSpec, dashSpeedMax),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecRotSpeedBottomRateKey,
                                          .offset = offsetof(RgRobotSpec, rotSpeedBottomRate),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecWeightKey,
                                          .offset = offsetof(RgRobotSpec, weight),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecMoveResistKey,
                                          .offset = offsetof(RgRobotSpec, moveResist),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecRotResistKey,
                                          .offset = offsetof(RgRobotSpec, rotResist),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecDashTimeKey,
                                          .offset = offsetof(RgRobotSpec, dashTime),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecDashPowerKey,
                                          .offset = offsetof(RgRobotSpec, dashPower),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecDashCooldownKey,
                                          .offset = offsetof(RgRobotSpec, dashCooldown),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecLifeKey,
                                          .offset = offsetof(RgRobotSpec, life),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecDamageStiffTimeKey,
                                          .offset = offsetof(RgRobotSpec, damageStiffTime),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_OFFSET,
                                          .pszName = x1_robotSpecBodyAttackDamageKey,
                                          .offset = offsetof(RgRobotSpec, bodyAttackDamage),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_STRING_OFFSET,
                                          .pszName = x1_robotSpecJetEffectKey,
                                          .offset = offsetof(RgRobotSpec, jetEffect),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_STRING_OFFSET,
                                          .pszName = x1_robotSpecDashEffectKey,
                                          .offset = offsetof(RgRobotSpec, dashEffect),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_STRING_OFFSET,
                                          .pszName = x1_robotSpecBareHandKey,
                                          .offset = offsetof(RgRobotSpec, sude),
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_FLOAT_ARRAY_ADDRESS,
                                          .pszName = x1_robotSpecRollPowerKey,
                                          .destination = vec,
                                          .count = 3},
                                         {.type = RG_TEXT_INFO_CALLBACK_ADDRESS,
                                          .pszName = x1_robotSpecAutoHomingKey,
                                          .destination = pSpec,
                                          .parse = _AnaAutoHoming},
                                         {.type = RG_TEXT_INFO_FLOAT_ADDRESS,
                                          .pszName = x1_robotSpecRotSpeedMaxKey,
                                          .destination = &rotSpdMax,
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_STRING_ADDRESS,
                                          .pszName = x1_robotSpecDashModeKey,
                                          .destination = szMode,
                                          .count = 0},
                                         {.type = RG_TEXT_INFO_END}};

    szMode[0] = 0;
    _ResetAnaAutoHoming();
    x1_RgTextInfoRead(pReader, paraList, (char *)pSpec);

    pSpec->rotateForce = zgs_console_div(vec[0] * 6.2831855f * vec[1], vec[2]);
    pSpec->turnRate = zgs_console_div(6.2831855f, rotSpdMax);

    /* An unknown dash-mode keyword leaves the type unchanged. */
    if (strcasecmp(szMode, x1_robotSpecDashModeNormalKeyword) == 0) {
        pSpec->type = RG_DASH_MODE_NORMAL;
    } else if (strcasecmp(szMode, x1_robotSpecDashModeVrKeyword) == 0) {
        pSpec->type = RG_DASH_MODE_VR;
    } else if (strcasecmp(szMode, x1_robotSpecDashModeNeoKeyword) == 0) {
        pSpec->type = RG_DASH_MODE_NEO;
    } else if (strcasecmp(szMode, x1_robotSpecDashModeNeo2Keyword) == 0) {
        pSpec->type = RG_DASH_MODE_NEO2;
    } else if (strcasecmp(szMode, x1_robotSpecDashModeNeo3Keyword) == 0) {
        pSpec->type = RG_DASH_MODE_NEO3;
    }
}

/* Logs the tuning values of a robot spec, one XrgLog line per value. */
void x1_RgRobotSpecDump(RgRobotSpec *pSpec) {
    if (pSpec == 0) {
        x1_assert_prog(x1_robotSpecAssertSpecNotNil, x1_robotSpecSourcePath, 158);
    }
    x1_XrgLog(x1_robotSpecDumpEnginePowerFormat, x1_robotSpecSourcePath, 160, pSpec->enginePower);
    x1_XrgLog(x1_robotSpecDumpRollPowerFormat, x1_robotSpecSourcePath, 161, pSpec->rotateForce);
    x1_XrgLog(x1_robotSpecDumpMoveSpeedMaxFormat, x1_robotSpecSourcePath, 162, pSpec->moveSpeedMax);
    x1_XrgLog(x1_robotSpecDumpRotSpeedMaxFormat, x1_robotSpecSourcePath, 163, pSpec->turnRate);
    x1_XrgLog(x1_robotSpecDumpRotSpeedBottomRateFormat, x1_robotSpecSourcePath, 164, pSpec->rotSpeedBottomRate);
    x1_XrgLog(x1_robotSpecDumpWeightFormat, x1_robotSpecSourcePath, 165, pSpec->weight);
    x1_XrgLog(x1_robotSpecDumpMoveResistFormat, x1_robotSpecSourcePath, 166, pSpec->moveResist);
    x1_XrgLog(x1_robotSpecDumpRotResistFormat, x1_robotSpecSourcePath, 167, pSpec->rotResist);
    x1_XrgLog(x1_robotSpecDumpDashTimeFormat, x1_robotSpecSourcePath, 168, pSpec->dashTime);
    x1_XrgLog(x1_robotSpecDumpDashPowerFormat, x1_robotSpecSourcePath, 169, pSpec->dashPower);
    x1_XrgLog(x1_robotSpecDumpDashCooldownFormat, x1_robotSpecSourcePath, 170, pSpec->dashCooldown);
    x1_XrgLog(x1_robotSpecDumpAutoHoming0Format, x1_robotSpecSourcePath, 172, pSpec->m_aAutoHoming[0].value,
           pSpec->m_aAutoHoming[0].flags);
    x1_XrgLog(x1_robotSpecDumpAutoHoming1Format, x1_robotSpecSourcePath, 173, pSpec->m_aAutoHoming[1].value,
           pSpec->m_aAutoHoming[1].flags);
    x1_XrgLog(x1_robotSpecDumpLifeFormat, x1_robotSpecSourcePath, 174, pSpec->life);
    x1_XrgLog(x1_robotSpecDumpDamageStiffTimeFormat, x1_robotSpecSourcePath, 175, pSpec->damageStiffTime);
}

const char x1_robotSpecAssertSpecNotNil[16] = "pSpec != NIL";

const char x1_robotSpecSourcePath[24] = "../rg_robot_spec.euc.c";

const char x1_robotSpecAssertAutoHomingIdInRange[72] =
    "nID < sizeof(pSpec->m_aAutoHoming) / sizeof(pSpec->m_aAutoHoming[0])";

const char x1_robotSpecAutoHomingSeeTargetKeyword[16] = "see-target";

const char x1_robotSpecAutoHomingLockOnKeyword[8] = "lock-on";

const char x1_robotSpecAutoHomingShotKeyword[8] = "shot";

const char x1_robotSpecAutoHomingInScreenKeyword[8] = "in-scrn";

const char x1_robotSpecUnknownAutoHomingKeywordFormat[32] = "unknown autohoming-keyword '%s'";

const char x1_robotSpecEnginePowerKey[16] = "engine-power";

const char x1_robotSpecEngineImpulseKey[16] = "engine-impulse";

const char x1_robotSpecMoveSpeedMaxKey[16] = "move-spd-max";

const char x1_robotSpecDashSpeedMaxKey[16] = "dash-spd-max";

const char x1_robotSpecRotSpeedBottomRateKey[24] = "rot-spd-bottom-rate";

const char x1_robotSpecWeightKey[8] = "weight";

const char x1_robotSpecMoveResistKey[16] = "move-resist";

const char x1_robotSpecRotResistKey[16] = "rot-resist";

const char x1_robotSpecDashTimeKey[16] = "dash-time";

const char x1_robotSpecDashPowerKey[16] = "dash-power";

const char x1_robotSpecDashCooldownKey[16] = "dash-cooldown";

const char x1_robotSpecLifeKey[8] = "life";

const char x1_robotSpecDamageStiffTimeKey[24] = "damage-stiff-time";

const char x1_robotSpecBodyAttackDamageKey[24] = "body-attack-damage";

const char x1_robotSpecJetEffectKey[8] = "jet-eff";

const char x1_robotSpecDashEffectKey[16] = "dash-eff";

const char x1_robotSpecBareHandKey[8] = "sude";

const char x1_robotSpecRollPowerKey[16] = "roll-power";

const char x1_robotSpecAutoHomingKey[16] = "auto-homing";

const char x1_robotSpecRotSpeedMaxKey[16] = "rot-spd-max";

const char x1_robotSpecDashModeKey[16] = "dash-mode";

const char x1_robotSpecDashModeNormalKeyword[8] = "normal";

const char x1_robotSpecDashModeVrKeyword[8] = "vr";

const char x1_robotSpecDashModeNeoKeyword[8] = "neo";

const char x1_robotSpecDashModeNeo2Keyword[8] = "neo2";

const char x1_robotSpecDashModeNeo3Keyword[8] = "neo3";

const char x1_robotSpecDumpEnginePowerFormat[32] = "engine-power         %f\n";

const char x1_robotSpecDumpRollPowerFormat[32] = "roll-power           %f\n";

const char x1_robotSpecDumpMoveSpeedMaxFormat[32] = "move-spd-max         %f\n";

const char x1_robotSpecDumpRotSpeedMaxFormat[32] = "rot-spd-max          %f\n";

const char x1_robotSpecDumpRotSpeedBottomRateFormat[32] = "rot-spd-bottom-rate  %f\n";

const char x1_robotSpecDumpWeightFormat[32] = "weight               %f\n";

const char x1_robotSpecDumpMoveResistFormat[32] = "move-resist          %f\n";

const char x1_robotSpecDumpRotResistFormat[32] = "rot-resist           %f\n";

const char x1_robotSpecDumpDashTimeFormat[32] = "dash-time            %f\n";

const char x1_robotSpecDumpDashPowerFormat[32] = "dash-power           %f\n";

const char x1_robotSpecDumpDashCooldownFormat[32] = "dash-cooldown        %f\n";

const char x1_robotSpecDumpAutoHoming0Format[32] = "auto-homing 0        %f (%x)\n";

const char x1_robotSpecDumpAutoHoming1Format[32] = "auto-homing 1        %f (%x)\n";

const char x1_robotSpecDumpLifeFormat[32] = "life                 %f\n";

const char x1_robotSpecDumpDamageStiffTimeFormat[32] = "damage-stiff-time    %f\n";
