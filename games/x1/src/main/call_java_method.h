/*
 * TU-local declarations of main/tu198 (src/main/call_java_method.c).
 */

#ifndef SRC_MAIN_CALL_JAVA_METHOD_H
#define SRC_MAIN_CALL_JAVA_METHOD_H

#include "main/Undulate.h"

#include "main/act_1.h"
#include "main/enemy_1.h"
#include "main/enemy_2.h"

#include "script.h"

#include "main/field_interactions.h"

extern EnemyWorkEntry x1_enepc[16];

extern float x1_LocaterAngle[16];

extern short x1_EventID;
extern signed char x1_FlagExEvent;
extern const char callJavaMethodStringBase[];

/* from src/math/main/correction13-main-002d6668-allocation-2125441c2df4/form-4/candidate.c (unit math-correction13-4,
 * function Get_LocaterType @ 0x002d6668) */
char x1_Get_LocaterType(short locator_index);

#endif /* SRC_MAIN_CALL_JAVA_METHOD_H */
