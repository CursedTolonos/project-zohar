#include "common.h"
#include "shared.h"
#include "main/xgl_thread.h"
#include "xgl_thread.h"
#include "main/xgl_studio.h"
#include "zohar/zrt.h"

extern void x1_xglRenderEntry(void *argument);
extern void x1_xglCdControlThread(void *argument);
extern void x1_ControlEntry(void *argument);

/* The four system threads: the renderer, the file service thread, the studio
 * and the main control thread. xglSleep() hands control from one to the next
 * in this order. The original built them on kernel threads with a semaphore
 * and gave each a priority and a stack carved from main memory. Here they are
 * the runtime's cooperative threads, which run one at a time in the same order. */
#define XGL_THREAD_COUNT 4

static void render_thread(void) {
    x1_xglRenderEntry(0);
}

static void file_thread(void) {
    x1_xglCdControlThread(0);
}

static void studio_thread(void) {
    x1_xglStudioEntry(0);
}

static void control_thread(void) {
    x1_ControlEntry(0);
}

static ZrtCoop *sThreads;
static int sExitReason;

/* The session's turn on the thread that runs the others: window events, input, the overlay.
 * A program without a session (a test) does not define it. */
extern void x1_session_main_turn(void *user) __attribute__((weak));

/*
 * Runs the system threads, the first one first, until the game asks to exit.
 * The original looped here forever: it woke the current thread, waited for the
 * rotate signal and advanced to the next thread.
 */
void x1_xglThreadRotate(void) {
    sExitReason = zrt_coop_run(sThreads);
}

/* The reason the threads stopped with, for the session that started them. */
int x1_xglThreadExitReason(void) {
    return sExitReason;
}

ZstepPiece x1_Step = {1.0f, 1};
int x1_StepDrawTick = 1;
int x1_StepUndrawn = 0;
float x1_StepPhase = 0.0f;
float x1_StepSince = 1.0f;
float x1_StepFrameDt = 1.0f;

/* The control thread's last sleep ended a whole logic frame: the next frame is taken as one too. */
static int sWholeLoop = 1;
/* The frame of this round, decided by the render thread. */
static ZstepPiece sPieces[2] = {{1.0f, 1}, {0.0f, 0}};
static int sPieceCount = 1;

void x1_xglSleep(void) {
    sWholeLoop = 1;
    x1_Step.dt = 1.0f;
    x1_Step.tick = 1;
    x1_StepDrawTick = 1;
    x1_StepUndrawn = 0;
    x1_StepPhase = 0.0f;
    x1_StepSince = 1.0f;
    x1_StepFrameDt = 1.0f;
    zrt_coop_yield();
}

void x1_xglSleepFrame(void) {
    sWholeLoop = 0;
    zrt_coop_yield();
    /* Until the loop takes its pieces, code runs as on a logic frame boundary. */
    x1_Step.dt = 1.0f;
    x1_Step.tick = 1;
    x1_StepDrawTick = 1;
    x1_StepUndrawn = 0;
}

void x1_xglYield(void) {
    zrt_coop_yield();
}

/* The frame decided last, and the one decided before it: the render thread hands that one over
 * during the round of the last. sDrawLogic keeps the logic frame of that handed frame before
 * x1_xglStepRound advances zstep_ticks() for the next round. */
static ZstepSpan sSpan = {1, 1, 1}, sHandedSpan = {1, 1, 1};
static uint64_t sDrawLogic = 0;
static unsigned int sElapsedMillionths = 0;
/* The time that late frames of a fixed rate lasted beyond their share, in millionths of a logic
 * frame, which the next frames take on top of theirs (x1_xglStepLate). */
static unsigned int sLateMillionths = 0;

void x1_xglStepElapsed(unsigned int millionths) {
    sElapsedMillionths = millionths;
}

void x1_xglStepLate(unsigned int millionths) {
    /* More than a logic frame behind, the game slows down rather than catch up all at once. */
    sLateMillionths = sLateMillionths + millionths > 1000000u ? 1000000u : sLateMillionths + millionths;
}

ZstepSpan x1_xglStepHandedSpan(void) {
    return sHandedSpan;
}

void x1_xglStepRound(void) {
    const unsigned int elapsed_millionths = sElapsedMillionths;

    sHandedSpan = sSpan;
    sDrawLogic = zstep_ticks();
    if (sWholeLoop || !zstep_active()) {
        zstep_frame_whole();
        sPieces[0].dt = 1.0f;
        sPieces[0].tick = 1;
        sPieceCount = 1;
        sElapsedMillionths = 0;
        sLateMillionths = 0;
    } else if (zstep_measured()) {
        /* A rate that nothing fixes: the frame lasts what the one before it took. */
        sPieceCount = zstep_frame_begin_measured(elapsed_millionths, sPieces);
        sElapsedMillionths = 0;
    } else if (sLateMillionths != 0) {
        /* Frames of a fixed rate that came late: the next frames take the time they lost on top of
         * their share, so that the game keeps pace with the clock and with the sound. */
        const unsigned int share = zstep_frame_millionths();
        const unsigned int length = share + sLateMillionths > 1000000u ? 1000000u : share + sLateMillionths;

        sLateMillionths -= length - share;
        sPieceCount = zstep_frame_begin_measured(length, sPieces);
    } else {
        sPieceCount = zstep_frame_begin(sPieces);
    }
    sSpan = zstep_frame_span();
}

int x1_xglStepRoundTick(void) {
    return sPieces[sPieceCount - 1].tick;
}

uint64_t x1_xglStepLogicFrame(void) {
    /* The logic frames are counted when a frame begins: a piece without a tick in a frame that
     * holds a tick comes before that tick, in the logic frame before it. */
    if (!x1_Step.tick && x1_StepDrawTick)
        return zstep_ticks() - 1;
    return zstep_ticks();
}

uint64_t x1_xglStepDrawLogicFrame(void) {
    return sDrawLogic;
}

int x1_xglStepPieces(ZstepPiece pieces[2]) {
    int i;

    x1_StepFrameDt = 0.0f;
    for (i = 0; i < sPieceCount; i++) {
        pieces[i] = sPieces[i];
        x1_StepFrameDt += sPieces[i].dt;
    }
    if (sPieceCount == 1 && sPieces[0].dt == 1.0f)
        x1_StepFrameDt = 1.0f;
    x1_StepDrawTick = sPieces[sPieceCount - 1].tick;
    x1_StepUndrawn = 0;
    return sPieceCount;
}

/* Creates the system threads. They start in x1_xglThreadRotate. */
void x1_xglThreadInitial(void) {
    static void (*const entries[XGL_THREAD_COUNT])(void) = {render_thread, file_thread, studio_thread, control_thread};

    sThreads = zrt_coop_create(XGL_THREAD_COUNT, entries, 0);
    if (x1_session_main_turn)
        zrt_coop_set_main_turn(sThreads, x1_session_main_turn, 0);
}
