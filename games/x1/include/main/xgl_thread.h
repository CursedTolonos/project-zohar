#ifndef INCLUDE_MAIN_XGL_THREAD_H
#define INCLUDE_MAIN_XGL_THREAD_H

#include "zohar/zstep.h"

/* Ends a whole logic frame of the calling loop and lets the next system thread run. Every loop
 * of the game that does not know the step service sleeps with this. */
extern void x1_xglSleep(void);
/* The same for a loop that advances by the pieces of x1_xglStepPieces: the frame it ends lasts
 * what those pieces add up to. */
void x1_xglSleepFrame(void);
/* Lets the next system thread run, for the service threads: says nothing about the frame. */
void x1_xglYield(void);

/* The piece of the frame that the game is advancing: its length in logic frames and whether a
 * logic frame begins with it. {1, 1} in a loop of whole frames. Continuous code multiplies by
 * dt, and code that runs once per logic frame tests tick. */
extern ZstepPiece x1_Step;
/* 1 while the frame being drawn holds the start of a logic frame. */
extern int x1_StepDrawTick;
/* 1 while advancing an undrawn piece of a multi-piece frame (piece < piece_count - 1). */
extern int x1_StepUndrawn;
/* The moment that the piece being advanced begins at, in logic frames since the logic frame's
 * start: 0 on the piece that starts one. What is read from the logic's state for a moment
 * inside a logic frame, such as a pose, is read at this phase. */
extern float x1_StepPhase;
/* How long ago the piece before this one began, in logic frames: the time between the poses
 * of two pieces in a row. What follows a pose with a delay, such as hair, advances by this. */
extern float x1_StepSince;
/* The length in logic frames of the frame being drawn: the sum of its pieces. What advances
 * once per drawn frame advances by this. */
extern float x1_StepFrameDt;
/* The pieces of the frame that begins, for a loop that advances by them. Returns their count. */
int x1_xglStepPieces(ZstepPiece pieces[2]);
/* The number of the logic frame that the piece being advanced belongs to. Code that keeps what
 * the piece starting a logic frame did, for the other pieces of that logic frame, checks with it
 * that its record is of the same logic frame. */
uint64_t x1_xglStepLogicFrame(void);
/* The number of the logic frame that the frame being drawn by the render thread belongs to:
 * captured before x1_xglStepRound advances zstep_ticks() for the next round. */
uint64_t x1_xglStepDrawLogicFrame(void);
/* Decides how long the frame of the next round lasts, at the program's turn that ends a round. */
void x1_xglStepRound(void);
/* What the render thread measured the last frame to last, in millionths of a logic frame, for a
 * rate that nothing fixes. */
void x1_xglStepElapsed(unsigned int millionths);
/* The time that a late frame of a fixed rate lasted beyond its share, in millionths of a logic
 * frame: added onto the next frames so the game keeps pace with the clock and with the sound. */
void x1_xglStepLate(unsigned int millionths);
/* The length of the frame that the render thread hands over in this round. */
ZstepSpan x1_xglStepHandedSpan(void);
/* 1 when the frame of this round holds the start of a logic frame: the service threads do their
 * per-frame work then. */
int x1_xglStepRoundTick(void);

/* Functions and data used by other translation units. */
void x1_xglThreadInitial(void);
void x1_xglThreadRotate(void);
int x1_xglThreadExitReason(void);

#endif /* INCLUDE_MAIN_XGL_THREAD_H */
