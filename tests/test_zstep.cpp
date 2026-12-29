/* The step service: the pieces of rendered frames at rates above the logic rate. */
#include "zohar/zstep.h"
#include "ztest.h"

#include <cmath>

namespace {

/* Runs frames until ticks logic frames began and returns the time advanced, in logic frames. */
double run(int ticks, int *frames, int *split) {
    double time = 0;
    *frames = *split = 0;
    for (;;) {
        ZstepPiece pieces[2];
        const int n = zstep_frame_begin(pieces);
        if (pieces[n - 1].tick && static_cast<int>(zstep_ticks()) > ticks)
            return time;
        (*frames)++;
        *split += n == 2;
        for (int i = 0; i < n; i++) {
            /* Only the last piece of a frame may start a logic frame, and it starts on one. */
            ZTEST_CHECK(i == n - 1 || !pieces[i].tick);
            if (pieces[i].tick)
                ZTEST_CHECK(std::fabs(time - std::round(time)) < 1e-4);
            time += pieces[i].dt;
        }
    }
}

} // namespace

int main() {
    ZstepPiece pieces[2];
    int frames = 0, split = 0;

    /* Equal rates: every frame is one whole logic frame, with dt exactly 1. */
    zstep_set_rates(29970, 29970);
    ZTEST_CHECK(!zstep_active());
    for (int i = 0; i < 5; i++) {
        ZTEST_CHECK_EQ(zstep_frame_begin(pieces), 1);
        ZTEST_CHECK(pieces[0].dt == 1.0f && pieces[0].tick == 1);
    }
    ZTEST_CHECK_EQ(static_cast<int>(zstep_ticks()), 5);
    /* A picture rate below the logic rate is the logic rate. */
    zstep_set_rates(30000, 20000);
    ZTEST_CHECK(!zstep_active());

    /* Logic frames of three fields where the logic rate counts two: at 60 a logic frame holds three
     * frames, each a third of it, and the counts go on. At 20 they are whole again. */
    zstep_set_rates(30000, 60000);
    const uint64_t ticks_before = zstep_ticks();
    zstep_set_logic_length(3, 2);
    ZTEST_CHECK(zstep_active());
    ZTEST_CHECK_EQ(zstep_frame_millionths(), 333333u);
    for (int i = 0; i < 6; i++) {
        ZTEST_CHECK_EQ(zstep_frame_begin(pieces), 1);
        ZTEST_CHECK(std::fabs(pieces[0].dt - 1.0f / 3.0f) < 1e-6f && pieces[0].tick == (i % 3 == 0));
    }
    ZTEST_CHECK_EQ(static_cast<int>(zstep_ticks() - ticks_before), 2);
    zstep_set_rates(30000, 20000);
    ZTEST_CHECK(!zstep_active());
    zstep_set_logic_length(1, 1);
    ZTEST_CHECK_EQ(zstep_frame_millionths(), 1000000u);

    /* Twice the logic rate: halves, a tick on every second frame, never a split. */
    zstep_set_rates(30000, 60000);
    ZTEST_CHECK(zstep_active());
    ZTEST_CHECK(std::fabs(run(100, &frames, &split) - 100.0) < 1e-3);
    ZTEST_CHECK_EQ(frames, 200);
    ZTEST_CHECK_EQ(split, 0);

    /* 144 against 30: 24 frames per 5 logic frames, split where a boundary falls inside. */
    zstep_set_rates(30000, 144000);
    ZTEST_CHECK(std::fabs(run(500, &frames, &split) - 500.0) < 1e-2);
    ZTEST_CHECK_EQ(frames, 2400);
    ZTEST_CHECK_EQ(split, 400); /* 4 of every 5 boundaries fall inside a frame */
    ZstepSpan span = zstep_frame_span();
    ZTEST_CHECK(span.num == 30000 && span.den == 144000);

    /* A whole frame returns the phase to a boundary. */
    zstep_set_rates(30000, 144000);
    zstep_frame_begin(pieces);
    zstep_frame_begin(pieces);
    zstep_frame_whole();
    span = zstep_frame_span();
    ZTEST_CHECK(span.num == span.den && span.ticks == 1);
    ZTEST_CHECK_EQ(zstep_frame_begin(pieces), 1);
    ZTEST_CHECK(pieces[0].tick == 1);

    /* Measured frames: any length, the boundaries still exact. */
    zstep_set_rates(30000, 60000);
    zstep_set_measured(1);
    ZTEST_CHECK(zstep_measured() && zstep_active());
    ZTEST_CHECK_EQ(zstep_frame_begin_measured(300000, pieces), 1); /* 0.0 to 0.3 */
    ZTEST_CHECK(pieces[0].tick == 1);
    ZTEST_CHECK_EQ(zstep_frame_begin_measured(600000, pieces), 1); /* to 0.9 */
    ZTEST_CHECK(pieces[0].tick == 0);
    ZTEST_CHECK_EQ(zstep_frame_begin_measured(250000, pieces), 2); /* to 1.15 */
    ZTEST_CHECK(std::fabs(pieces[0].dt - 0.1f) < 1e-6f && pieces[0].tick == 0);
    ZTEST_CHECK(std::fabs(pieces[1].dt - 0.15f) < 1e-6f && pieces[1].tick == 1);
    ZTEST_CHECK_EQ(zstep_frame_begin_measured(5000000, pieces), 2); /* taken as one logic frame */
    zstep_set_measured(0);

    /* Switching from a non-zero measured phase to fixed-rate stepping preserves the exact phase
     * without rounding error, never collapsing to zero and never drifting across beat cycles. */
    const uint32_t dens[] = {2u, 3u, 4u, 8u};
    for (uint32_t den : dens) {
        zstep_set_rates(1, den);
        ZTEST_CHECK_EQ(zstep_frame_begin_measured(1000, pieces), 1);
        ZTEST_CHECK_EQ(pieces[0].tick, 1);
        ZTEST_CHECK_EQ(zstep_next_ticks(), 0);
        ZTEST_CHECK_EQ(zstep_frame_begin(pieces), 1);
        ZTEST_CHECK_EQ(pieces[0].tick, 0);

        zstep_set_rates(1, den);
        ZTEST_CHECK_EQ(zstep_frame_begin_measured(999000, pieces), 1);
        ZTEST_CHECK_EQ(pieces[0].tick, 1);
        /* Advancing by 1/den from 0.999 crosses the logic-frame boundary into a split frame. */
        ZTEST_CHECK_EQ(zstep_next_ticks(), 1);
        ZTEST_CHECK_EQ(zstep_frame_begin(pieces), 2);
        ZTEST_CHECK_EQ(pieces[0].tick, 0);
        ZTEST_CHECK_EQ(pieces[1].tick, 1);
        ZTEST_CHECK(std::fabs(pieces[0].dt - 0.001f) < 1e-6f);
    }

    /* Repeated late-to-normal transitions (such as 120 FPS beating against a 144 Hz VSync display,
     * or 90 FPS with a non-terminating 1/3 step) must accumulate zero cumulative phase drift. */
    const struct {
        uint32_t picture;
        uint32_t late_step;
    } beat_cases[] = {
        {120000u, 290626u}, /* 120 FPS on 144 Hz (used to drift -4 s per 100 s) */
        {120000u, 380000u}, /* 120 FPS rounding up (used to drift +22 s per 100 s) */
        {90000u, 416667u},  /* 90 FPS with 1/3 remainder carry */
    };
    for (const auto &bc : beat_cases) {
        zstep_set_rates(30000, bc.picture);
        double expected_logic = 0.0;
        double actual_logic = 0.0;
        for (int i = 0; i < 12000; i++) {
            const int n = (i % 4 == 1) ? zstep_frame_begin_measured(bc.late_step, pieces) : zstep_frame_begin(pieces);
            expected_logic += (i % 4 == 1) ? static_cast<double>(bc.late_step) / 1000000.0
                                           : 30000.0 / static_cast<double>(bc.picture);
            for (int p = 0; p < n; p++)
                actual_logic += static_cast<double>(pieces[p].dt);
        }
        ZTEST_CHECK(std::fabs(actual_logic - expected_logic) < 1e-3);
        ZTEST_CHECK(std::fabs(static_cast<double>(zstep_ticks()) - expected_logic) < 1.5);
    }

    /* Live logic-length changes preserve monotonic frames and ticks, and large denominators reduce. */
    zstep_set_rates(30000, 120000);
    zstep_frame_begin(pieces);
    const uint64_t live_frames = zstep_frames();
    const uint64_t live_ticks = zstep_ticks();
    zstep_set_logic_length(60000, 1);
    ZTEST_CHECK(zstep_active());
    ZTEST_CHECK_EQ(zstep_frames(), live_frames);
    ZTEST_CHECK_EQ(zstep_ticks(), live_ticks);
    zstep_frame_begin(pieces);
    ZTEST_CHECK_EQ(zstep_frames(), live_frames + 1);
    ZTEST_CHECK_EQ(zstep_ticks(), live_ticks + 1);
    zstep_set_logic_length(1, 1);
    ZTEST_CHECK_EQ(zstep_frames(), live_frames + 1);
    ZTEST_CHECK_EQ(zstep_ticks(), live_ticks + 1);

    /* The helpers return the original constants at dt 1 and compose over parts. */
    ZTEST_CHECK(zstep_blend(0.25f, 1.0f) == 0.25f);
    ZTEST_CHECK(zstep_decay(0.9f, 1.0f) == 0.9f);
    ZTEST_CHECK(zstep_fall(2.0f, -0.05f, 1.0f) == 2.0f + -0.05f);
    float x = 0.0f, v = 1.0f;
    for (int i = 0; i < 2; i++) {
        x += (10.0f - x) * zstep_blend(0.25f, 0.5f);
        v *= zstep_decay(0.9f, 0.5f);
    }
    ZTEST_CHECK(std::fabs(x - 2.5f) < 1e-4f);
    ZTEST_CHECK(std::fabs(v - 0.9f) < 1e-5f);
    /* Two half steps of a fall land where the original's whole step lands. */
    float p = 0.0f, speed = 2.0f;
    for (int i = 0; i < 2; i++) {
        p += zstep_fall(speed, -0.05f, 0.5f);
        speed += -0.05f * 0.5f;
    }
    ZTEST_CHECK(std::fabs(p - (2.0f - 0.05f)) < 1e-5f);
    ZTEST_CHECK(std::fabs(speed - 1.95f) < 1e-5f);
    ZTEST_END();
}
