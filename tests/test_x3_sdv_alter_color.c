/*
 * Episode III: SDV alter ribbon drawing (such as E.S. Dinah's Laser attack) passes integer RGB
 * channels stored in a Vector4 union through x3_MMathClampVectorXYZ(..., 0.0f, 255.0f). Under the
 * console float mode (DAZ/FTZ), VU0 VMAX/VMIN (zgs_vec_max/zgs_vec_min) must compare 32-bit
 * sign-magnitude patterns without flushing denormals so RGB values survive instead of collapsing
 * to black (0, 0, 0).
 */
#include "common.h"
#include "main/m_math.h"
#include "main/sdv.h"
#include "main/sefGeometry.h"
#include "main/seft.h"
#include "x3_effect.h"
#include "zohar/zrt.h"
#include "ztest.h"

#include <stdint.h>
#include <string.h>

extern SefEffectRecord *x3_sefGetScheduler(void);
extern int x3_svEffectSceneFlag;
extern unsigned long long x3_gSbStudioBlock[];
extern SefKeyframeStepBlock x3_sefKeyframeStepBlock;

static int stub_step;
static int draw_calls;
static int drawn_vertices;
static uint32_t first_rgba;
static uint32_t max_alpha_rgba;
static int saw_rgb_mismatch;
static uint32_t expected_rgb_mask;

void x3_svLoadDrawViewMatrix(void) {}
void x3_svBuildDrawStatePacket(void) {}
void x3_sefPacketFlush(void) {}

void x3_sefGetPosition(Vector4 *resultPoint, const Vector4 *sourcePoint, int pointKind) {
    (void)sourcePoint;
    /* Two parallel edges moving in Y across steps so the alter produces a visible ribbon. */
    resultPoint->x = (pointKind == 257) ? -0.25f : 0.25f;
    resultPoint->y = -0.25f + 0.25f * (float)stub_step;
    resultPoint->z = 0.0f;
    resultPoint->w = 1.0f;
}

int x3_effect_state(ZrState *state, uint64_t tex0, uint64_t test, uint64_t alpha, unsigned int clamp,
                    float st_scale[2]) {
    (void)tex0;
    (void)test;
    (void)alpha;
    (void)clamp;
    memset(state, 0, sizeof(*state));
    st_scale[0] = 1.0f;
    st_scale[1] = 1.0f;
    return 1;
}

void x3_effect_draw(const ZrState *state, int kind, const Zr2dVertex *vertices, int count) {
    int i;

    (void)state;
    (void)kind;
    draw_calls++;
    drawn_vertices += count;
    for (i = 0; i < count; i++) {
        uint32_t rgba = vertices[i].rgba;

        if (draw_calls == 1 && i == 0)
            first_rgba = rgba;
        if ((rgba >> 24) >= (max_alpha_rgba >> 24))
            max_alpha_rgba = rgba;
        if ((rgba & 0x00FFFFFFu) != expected_rgb_mask)
            saw_rgb_mismatch = 1;
    }
}

static void setup_identity_view(void) {
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
    };
    static const float scale[4] = {256.0f, 224.0f, 1000.0f, 0.0f};
    static const float offset[4] = {2048.0f, 2048.0f, 2000.0f, 0.0f};

    x3_effect_view_set_clip(identity);
    x3_effect_view_set_screen(scale, offset, 2048.0f - 256.0f, 2048.0f - 224.0f, 0);
}

static void run_alter_draw_case(float r_scale, float g_scale, float b_scale, uint32_t want_rgb) {
    SefEffectRecord *rec = x3_sefGetScheduler();
    SdvAlterRequest req;
    struct XenoActor *actors[6] = {0};

    memset(rec, 0, sizeof(*rec));
    rec->recordIndex = 0;
    rec->gate = 1;
    rec->speed = 1.0f;
    rec->color.x = r_scale;
    rec->color.y = g_scale;
    rec->color.z = b_scale;
    rec->color.w = 1.0f;

    x3_svEffectSceneFlag = 0;
    x3_gSbStudioBlock[0] = 0;
    x3_sefKeyframeStepBlock.frameStep = 1.0f;
    x3_sefKeyframeStepBlock.recordStep = 1.0f;
    x3_sdvInitAlters();

    memset(&req, 0, sizeof(req));
    req.actors = actors;
    req.rgba[0] = 40;
    req.rgba[1] = 40;
    req.rgba[2] = 128;
    req.rgba[3] = 128;
    req.anchor.point = -1;
    req.length = 1.0f;
    req.life = 10.0f;
    req.parts[0] = 257;
    req.parts[1] = 258;
    req.maxSamples = 20;
    req.blend = 1;
    req.imageCount = 0;
    req.mode = 1;
    req.layer = 6;
    req.owner = 0;

    ZTEST_CHECK(x3_sdvAllocAlter(&req, 0, 0) >= 0);

    stub_step = 0;
    x3_sdvExecAlters();
    stub_step = 1;
    x3_sdvExecAlters();
    stub_step = 2;
    x3_sdvExecAlters();

    draw_calls = 0;
    drawn_vertices = 0;
    first_rgba = 0;
    max_alpha_rgba = 0;
    saw_rgb_mismatch = 0;
    expected_rgb_mask = want_rgb;

    x3_sdvAlterDrawOwned(0);

    ZTEST_CHECK(draw_calls > 0);
    ZTEST_CHECK(drawn_vertices > 0);
    ZTEST_CHECK_EQ(saw_rgb_mismatch, 0);
    ZTEST_CHECK_EQ(max_alpha_rgba & 0x00FFFFFFu, want_rgb);
    ZTEST_CHECK((max_alpha_rgba >> 24) > 0);
}

int main(void) {
    uint32_t saved = zrt_float_mode_suspend();

    zrt_float_mode_enter();
    setup_identity_view();

    /* Direct x3_MMathClampVectorXYZ check with E.S. Dinah's Laser integer RGB bits (40, 40, 128). */
    {
        union {
            Vector4 vec;
            uint32_t u[4];
        } color;

        color.u[0] = 40u;
        color.u[1] = 40u;
        color.u[2] = 128u;
        color.u[3] = 0u;
        x3_MMathClampVectorXYZ(&color.vec, &color.vec, 0.0f, 255.0f);
        ZTEST_CHECK_EQ(color.u[0], 40u);
        ZTEST_CHECK_EQ(color.u[1], 40u);
        ZTEST_CHECK_EQ(color.u[2], 128u);
        ZTEST_CHECK_EQ(color.u[3], 0u);
    }

    /* Full x3_sdvAlterDraw path: unit record colour -> RGB (40, 40, 128). */
    run_alter_draw_case(1.0f, 1.0f, 1.0f, 40u | (40u << 8) | (128u << 16));

    /* Scaled record colour -> RGB (20, 40, 64). */
    run_alter_draw_case(0.5f, 1.0f, 0.5f, 20u | (40u << 8) | (64u << 16));

    zrt_float_mode_resume(saved);
    ZTEST_END();
}
