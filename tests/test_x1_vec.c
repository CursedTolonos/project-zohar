/* Checks the plain vector and matrix arithmetic of zgs_vec.h and the routines of zgs_vec.c
 * against values computed here with scalar arithmetic, one rounding per operation. A
 * standalone program: it returns non-zero when a check fails. */
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "engine/zgs_vec.h"
#include "zohar/zrt.h"

/* The game's port header, which the build puts in front of this file, sends printf to the
 * game log. This program prints to the standard output. */
#undef printf

/* zgs_vec.h turns contraction off for the whole file, so the expected values below are
 * computed with one rounding per operation too. */

static int checks;
static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(condition)) {                                                                                            \
            failures++;                                                                                                \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                                \
        }                                                                                                              \
    } while (0)

typedef float Mat[4][4] __attribute__((aligned(16)));

typedef struct IntVec {
    int32_t x, y, z, w;
} IntVec;

static int same_bits(const void *left, const void *right, size_t size) {
    return memcmp(left, right, size) == 0;
}

static int vec_is(Vector4 v, float x, float y, float z, float w) {
    Vector4 expected = {x, y, z, w};
    return same_bits(&v, &expected, sizeof(expected));
}

static uint32_t bits_of(float value) {
    uint32_t bits;
    memcpy(&bits, &value, 4);
    return bits;
}

/* Values whose sums and products are not exact, so that a wrong order or a fused multiply
 * and add would show. */
static const Vector4 A = {1.1f, -2.3f, 3.7f, 4.9f};
static const Vector4 B = {0.3f, 5.7f, -1.9f, 8.1f};
static const Mat M = {
    {0.9f, 0.1f, -0.3f, 0.7f},
    {-0.2f, 1.3f, 0.4f, -0.6f},
    {0.5f, -0.7f, 1.1f, 0.2f},
    {10.3f, -20.7f, 30.1f, 1.9f},
};
static const Mat N = {
    {1.7f, -0.4f, 0.3f, 0.11f},
    {0.6f, 0.8f, -1.3f, 0.13f},
    {-0.9f, 0.2f, 0.7f, 0.17f},
    {-3.3f, 4.1f, 5.9f, 0.19f},
};

/* row0 * x + row1 * y + row2 * z + row3 * w, accumulated in that order, for one lane. */
static float transform_lane(const Mat m, int lane, float x, float y, float z, float w) {
    float acc = m[0][lane] * x;
    float p1 = m[1][lane] * y;
    acc = acc + p1;
    float p2 = m[2][lane] * z;
    acc = acc + p2;
    float p3 = m[3][lane] * w;
    acc = acc + p3;
    return acc;
}

static void test_vectors(void) {
    float s = 0.37f;

    CHECK(vec_is(zgs_vec_add_xyz(A, B), A.x + B.x, A.y + B.y, A.z + B.z, A.w));
    CHECK(vec_is(zgs_vec_sub_xyz(A, B), A.x - B.x, A.y - B.y, A.z - B.z, A.w));
    CHECK(vec_is(zgs_vec_mul_xyz(A, B), A.x * B.x, A.y * B.y, A.z * B.z, A.w));
    CHECK(vec_is(zgs_vec_sub(A, B), A.x - B.x, A.y - B.y, A.z - B.z, A.w - B.w));
    CHECK(vec_is(zgs_vec_add(A, B), A.x + B.x, A.y + B.y, A.z + B.z, A.w + B.w));
    CHECK(vec_is(zgs_vec_mul(A, B), A.x * B.x, A.y * B.y, A.z * B.z, A.w * B.w));
    CHECK(vec_is(zgs_vec_scale_xyz(A, s), A.x * s, A.y * s, A.z * s, A.w));
    CHECK(vec_is(zgs_vec_scale(B, s), B.x * s, B.y * s, B.z * s, B.w * s));
    CHECK(vec_is(zgs_vec_origin(), 0.0f, 0.0f, 0.0f, 1.0f));

    /* Through memory of another type, at any alignment. */
    float array[5] = {9, 1, 2, 3, 4};
    zgs_vec_store(&array[1], zgs_vec_add_xyz(zgs_vec_load(&array[1]), B));
    CHECK(array[0] == 9 && array[1] == 1 + B.x && array[2] == 2 + B.y && array[3] == 3 + B.z && array[4] == 4);

    /* The dot product as (x + y) + z, the length and the normal. */
    float xx = A.x * B.x, yy = A.y * B.y, zz = A.z * B.z;
    float dot = xx + yy;
    dot = dot + zz;
    CHECK(bits_of(zgs_vec_dot_xyz(A, B)) == bits_of(dot));
    float aa = A.x * A.x + A.y * A.y + A.z * A.z;
    CHECK(bits_of(zgs_vec_length_xyz(A)) == bits_of(sqrtf(aa)));
    float reciprocal = 1.0f / sqrtf(aa);
    CHECK(vec_is(zgs_vec_normalize_xyz(A), A.x * reciprocal, A.y * reciprocal, A.z * reciprocal, A.w));
    /* A zero vector stays zero: the reciprocal of a zero length is the largest finite value. */
    CHECK(vec_is(zgs_vec_normalize_xyz(zgs_vec_make(0.0f, 0.0f, 0.0f, 2.0f)), 0.0f, 0.0f, 0.0f, 2.0f));

    /* The cross product, one product minus another per lane. */
    CHECK(vec_is(zgs_vec_cross_xyz(A, B, 1.0f), A.y * B.z - A.z * B.y, A.z * B.x - A.x * B.z, A.x * B.y - A.y * B.x,
                 1.0f));

    /* The squared distance of the nml library, summed as (x + z) + y. */
    float dx = B.x - A.x, dy = B.y - A.y, dz = B.z - A.z;
    float sum = dx * dx + dz * dz;
    sum = sum + dy * dy;
    CHECK(bits_of(zgs_vec_distance_squared_xyz(A, B)) == bits_of(sum));
    CHECK(zgs_vec_distance_squared_xyz(A, A) == 0.0f);
}

static void test_scalar_rules(void) {
    /* A division by zero gives the largest finite value with the sign of the quotient. */
    CHECK(zgs_vec_quotient(1.0f, 0.0f) == FLT_MAX);
    CHECK(zgs_vec_quotient(1.0f, -0.0f) == -FLT_MAX);
    CHECK(zgs_vec_quotient(-2.0f, 0.0f) == -FLT_MAX);
    CHECK(zgs_vec_quotient(0.0f, 0.0f) == FLT_MAX);
    CHECK(zgs_vec_quotient(3.0f, 4.0f) == 0.75f);
    /* The square root takes the magnitude. */
    CHECK(zgs_vec_root(-4.0f) == 2.0f && zgs_vec_root(9.0f) == 3.0f);
    CHECK(zgs_vec_quotient_root(1.0f, -4.0f) == 0.5f);
    CHECK(zgs_vec_quotient_root(-1.0f, 0.0f) == -FLT_MAX && zgs_vec_quotient_root(1.0f, -0.0f) == FLT_MAX);
    CHECK(zgs_vec_max(1.0f, 2.0f) == 2.0f && zgs_vec_max(3.0f, 2.0f) == 3.0f);
    CHECK(zgs_vec_min(1.0f, 2.0f) == 1.0f && zgs_vec_min(3.0f, 2.0f) == 2.0f);
    CHECK(zgs_vec_max(-3.0f, -1.0f) == -1.0f && zgs_vec_min(-3.0f, -1.0f) == -3.0f);

    /* VU0 VMAX/VMIN compare raw 32-bit sign-magnitude patterns without flushing denormals to zero,
     * even while the console float mode (DAZ/FTZ) is active. */
    {
        uint32_t saved = zrt_float_mode_suspend();
        zrt_float_mode_enter();
        CHECK(zgs_vec_float_bits(zgs_vec_max(zgs_vec_bits_float(0x00000028u), 0.0f)) == 0x00000028u);
        CHECK(zgs_vec_float_bits(zgs_vec_min(zgs_vec_bits_float(0x00000028u), 255.0f)) == 0x00000028u);
        CHECK(zgs_vec_float_bits(zgs_vec_max(zgs_vec_bits_float(0x00000080u), 0.0f)) == 0x00000080u);
        CHECK(zgs_vec_float_bits(zgs_vec_min(zgs_vec_bits_float(0x00000080u), 255.0f)) == 0x00000080u);
        CHECK(zgs_vec_float_bits(zgs_vec_max(zgs_vec_bits_float(0x80000028u), 0.0f)) == 0x00000000u);
        CHECK(zgs_vec_float_bits(zgs_vec_max(zgs_vec_bits_float(0x80000000u), 0.0f)) == 0x80000000u);
        CHECK(zgs_vec_float_bits(zgs_vec_min(zgs_vec_bits_float(0x80000000u), 0.0f)) == 0x80000000u);
        CHECK(zgs_vec_float_bits(zgs_vec_max(zgs_vec_bits_float(0x7FFFFFFFu), FLT_MAX)) == 0x7FFFFFFFu);
        CHECK(zgs_vec_float_bits(zgs_vec_min(zgs_vec_bits_float(0x7FFFFFFFu), FLT_MAX)) == zgs_vec_float_bits(FLT_MAX));
        CHECK(zgs_vec_float_bits(zgs_vec_max(zgs_vec_bits_float(0xFFFFFFFFu), -FLT_MAX)) ==
              zgs_vec_float_bits(-FLT_MAX));
        CHECK(zgs_vec_float_bits(zgs_vec_min(zgs_vec_bits_float(0xFFFFFFFFu), -FLT_MAX)) == 0xFFFFFFFFu);
        zrt_float_mode_resume(saved);
    }

    /* Fixed point. */
    CHECK(zgs_vec_to_fixed(1.9f, 0) == 1);
    CHECK(zgs_vec_to_fixed(-1.9f, 0) == -1);
    CHECK(zgs_vec_to_fixed(1.96875f, 4) == 31);
    CHECK(zgs_vec_to_fixed(-1.96875f, 4) == -31);
    CHECK(zgs_vec_to_fixed(0.999f, 4) == 15);
    CHECK(zgs_vec_to_fixed(-0.03f, 4) == 0);
    CHECK(zgs_vec_to_fixed(1.0f, 12) == 4096);
    CHECK(zgs_vec_to_fixed(-0.5f, 15) == -16384);
    CHECK(zgs_vec_to_fixed(2147483648.0f, 0) == INT32_MAX);
    CHECK(zgs_vec_to_fixed(-2147483648.0f, 0) == INT32_MIN);
    CHECK(zgs_vec_to_fixed(2147483520.0f, 0) == 2147483520);
    CHECK(zgs_vec_to_fixed(134217728.0f, 4) == INT32_MAX);
    CHECK(zgs_vec_to_fixed(-134217728.0f, 4) == INT32_MIN);
    CHECK(zgs_vec_to_fixed(FLT_MAX, 15) == INT32_MAX);
    CHECK(zgs_vec_to_fixed(-FLT_MAX, 15) == INT32_MIN);
    CHECK(zgs_vec_to_fixed(zgs_vec_bits_float(0x7FC00000u), 0) == INT32_MAX);
    CHECK(zgs_vec_to_fixed(zgs_vec_bits_float(0xFFC00000u), 4) == INT32_MIN);
    CHECK(zgs_vec_from_fixed(5, 0) == 5.0f);
    CHECK(zgs_vec_from_fixed(-24, 4) == -1.5f);
    CHECK(zgs_vec_from_fixed(4096, 12) == 1.0f);
    CHECK(zgs_vec_from_fixed(-16384, 15) == -0.5f);
    CHECK(zgs_vec_lane_int(zgs_vec_int_lane(-123456)) == -123456);
}

static void test_matrices(void) {
    Vector4 d = {9, 9, 9, 9};
    Vector4 e;

    zgs_vec_apply_matrix_xyz(&d, M, &A);
    e.x = transform_lane(M, 0, A.x, A.y, A.z, 1.0f);
    e.y = transform_lane(M, 1, A.x, A.y, A.z, 1.0f);
    e.z = transform_lane(M, 2, A.x, A.y, A.z, 1.0f);
    CHECK(vec_is(d, e.x, e.y, e.z, A.w));
    d = A;
    zgs_vec_apply_matrix_xyz(&d, &M, &d);
    CHECK(vec_is(d, e.x, e.y, e.z, A.w));
    CHECK(vec_is(zgs_vec_apply_point(M, A), e.x, e.y, e.z, transform_lane(M, 3, A.x, A.y, A.z, 1.0f)));
    CHECK(vec_is(zgs_vec_apply(M, A), transform_lane(M, 0, A.x, A.y, A.z, A.w), transform_lane(M, 1, A.x, A.y, A.z, A.w),
                 transform_lane(M, 2, A.x, A.y, A.z, A.w), transform_lane(M, 3, A.x, A.y, A.z, A.w)));

    /* The 3x3 part only. */
    float e33[3];
    for (int lane = 0; lane < 3; lane++) {
        float acc = M[0][lane] * A.x;
        float p1 = M[1][lane] * A.y;
        acc = acc + p1;
        float p2 = M[2][lane] * A.z;
        e33[lane] = acc + p2;
    }
    d = (Vector4){9, 9, 9, 9};
    zgs_vec_apply_matrix33_xyz(&d, M, &A);
    CHECK(vec_is(d, e33[0], e33[1], e33[2], A.w));
    d = A;
    zgs_vec_apply_matrix33_xyz(&d, M, &d);
    CHECK(vec_is(d, e33[0], e33[1], e33[2], A.w));

    /* Two matrices in a row. */
    Vector4 e2;
    e2.x = transform_lane(N, 0, e.x, e.y, e.z, 1.0f);
    e2.y = transform_lane(N, 1, e.x, e.y, e.z, 1.0f);
    e2.z = transform_lane(N, 2, e.x, e.y, e.z, 1.0f);
    d = (Vector4){9, 9, 9, 9};
    zgs_vec_apply_matrix2_xyz(&d, M, N, &A);
    CHECK(vec_is(d, e2.x, e2.y, e2.z, A.w));
    d = A;
    zgs_vec_apply_matrix2_xyz(&d, M, N, &d);
    CHECK(vec_is(d, e2.x, e2.y, e2.z, A.w));

    /* The product: row i is M applied to row i of N, all of both read first. */
    Mat product, aliased;
    zgs_vec_mul_matrix(product, M, N);
    for (int row = 0; row < 4; row++)
        for (int lane = 0; lane < 4; lane++)
            CHECK(bits_of(product[row][lane]) ==
                  bits_of(transform_lane(M, lane, N[row][0], N[row][1], N[row][2], N[row][3])));
    memcpy(aliased, N, sizeof(Mat));
    zgs_vec_mul_matrix(aliased, M, aliased);
    CHECK(same_bits(aliased, product, sizeof(Mat)));

    Mat unit;
    memset(unit, 0xAA, sizeof(unit));
    zgs_vec_identity(unit);
    for (int row = 0; row < 4; row++)
        for (int column = 0; column < 4; column++)
            CHECK(bits_of(unit[row][column]) == bits_of(row == column ? 1.0f : 0.0f));
}

/* The expected screen point of zgs_vec_matrix_project, lane by lane. */
static void expected_projection(const Mat m, Vector4 scale, Vector4 offset, Vector4 v, IntVec *out, float *w) {
    float p[4];
    for (int lane = 0; lane < 4; lane++)
        p[lane] = transform_lane(m, lane, v.x, v.y, v.z, v.w);
    float q;
    if (p[3] == 0.0f)
        q = (bits_of(p[3]) & 0x80000000u) ? -FLT_MAX : FLT_MAX;
    else
        q = 1.0f / p[3];
    const float *s = &scale.x;
    const float *t = &offset.x;
    int32_t fixed[3];
    for (int lane = 0; lane < 3; lane++) {
        float projected = p[lane] * q;
        float product = projected * s[lane];
        float screen = product + t[lane];
        float scaled = lane == 2 ? screen : screen * 16.0f;
        if (scaled != scaled)
            fixed[lane] = (bits_of(screen) & 0x80000000u) ? INT32_MIN : INT32_MAX;
        else if (scaled >= 2147483648.0f)
            fixed[lane] = INT32_MAX;
        else if (scaled <= -2147483648.0f)
            fixed[lane] = INT32_MIN;
        else
            fixed[lane] = (int32_t)scaled;
    }
    out->x = fixed[0];
    out->y = fixed[1];
    out->z = fixed[2];
    *w = q;
}

static void test_projection(void) {
    Vector4 scale = {320.3f, -224.7f, 8388607.5f, 1.0f};
    Vector4 offset = {2048.1f, 2048.9f, 8388608.0f, 0.5f};
    static const Mat P = {
        {1.3f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.7f, 0.0f, 0.0f},
        {0.0f, 0.0f, -1.01f, -1.0f},
        {0.1f, -0.2f, -0.3f, 0.0f},
    };
    static const Vector4 points[] = {
        {0.1f, 0.2f, -5.0f, 1.0f},   {9.0f, 0.2f, -5.0f, 1.0f},  {-9.0f, -8.0f, -5.0f, 1.0f},
        {0.1f, 7.5f, -5.0f, 0.5f},   {0.1f, 0.2f, 5.0f, 1.0f},   {0.1f, 0.2f, -0.01f, 1.0f},
        {0.1f, 0.2f, -100.0f, 1.0f}, {0.5f, 0.5f, 0.0f, 0.0f},   {-0.5f, 0.5f, 0.0f, 0.0f},
        {1.0e30f, -1.0e30f, -2.0f, 1.0f},
    };
    for (size_t i = 0; i < sizeof(points) / sizeof(points[0]); i++) {
        IntVec want;
        float want_w;
        expected_projection(P, scale, offset, points[i], &want, &want_w);
        ZgsVecScreenPoint got = zgs_vec_matrix_project(P, points[i], scale, offset);
        CHECK(got.x == want.x && got.y == want.y && got.z == want.z);
        CHECK(bits_of(got.w) == bits_of(want_w));
    }
}

/* The screen point and clip flags of zgs_vec_project_clip, lane by lane. */
static int expected_clip_point(const Mat m, Vector4 scale, Vector4 offset, Vector4 v, IntVec *out) {
    float p[4];
    for (int lane = 0; lane < 4; lane++)
        p[lane] = transform_lane(m, lane, v.x, v.y, v.z, 1.0f);
    float limit = p[3] < 0.0f ? -p[3] : p[3];
    int flags = 0;
    if (p[0] > limit)
        flags |= 1;
    if (p[0] < -limit)
        flags |= 2;
    if (p[1] > limit)
        flags |= 4;
    if (p[1] < -limit)
        flags |= 8;
    if (p[2] > limit)
        flags |= 16;
    if (p[2] < -limit)
        flags |= 32;
    float q;
    if (p[3] == 0.0f)
        q = (bits_of(p[3]) & 0x80000000u) ? -FLT_MAX : FLT_MAX;
    else
        q = 1.0f / p[3];
    const float *s = &scale.x;
    const float *t = &offset.x;
    int32_t fixed[3];
    for (int lane = 0; lane < 3; lane++) {
        float projected = p[lane] * q;
        float acc = t[lane] * 1.0f;
        float product = projected * s[lane];
        float screen = acc + product;
        float scaled = lane == 2 ? screen : screen * 16.0f;
        if (scaled != scaled)
            fixed[lane] = (bits_of(screen) & 0x80000000u) ? INT32_MIN : INT32_MAX;
        else if (scaled >= 2147483648.0f)
            fixed[lane] = INT32_MAX;
        else if (scaled <= -2147483648.0f)
            fixed[lane] = INT32_MIN;
        else
            fixed[lane] = (int32_t)scaled;
    }
    out->x = fixed[0];
    out->y = fixed[1];
    out->z = fixed[2];
    out->w = 0;
    return flags;
}

static void test_project_clip(void) {
    Vector4 scale = {320.3f, -224.7f, 8388607.5f, 1.0f};
    Vector4 offset = {2048.1f, 2048.9f, 8388608.0f, 0.5f};
    static const Mat P = {
        {1.3f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.7f, 0.0f, 0.0f},
        {0.0f, 0.0f, -1.01f, -1.0f},
        {0.1f, -0.2f, -0.3f, 0.0f},
    };
    static const Vector4 points[] = {
        {0.1f, 0.2f, -5.0f, 1.0f},  {9.0f, 0.2f, -5.0f, 1.0f},    {-9.0f, -8.0f, -5.0f, 1.0f},
        {0.1f, 7.5f, -5.0f, 77.0f}, {0.1f, 0.2f, 5.0f, 1.0f},     {0.1f, 0.2f, -0.01f, 1.0f},
        {0.1f, 0.2f, -100.0f, 1.0f}, {0.5f, 0.5f, 0.0f, 1.0f},   {-0.5f, 0.5f, 0.0f, 1.0f},
        {1.0e30f, -1.0e30f, -2.0f, 1.0f},
    };
    int seen_flags = 0;
    for (size_t i = 0; i < sizeof(points) / sizeof(points[0]); i++) {
        IntVec want;
        int32_t out[4] = {-1, -1, -1, -1};
        int want_flags = expected_clip_point(P, scale, offset, points[i], &want);
        int flags = zgs_vec_project_clip(out, P, scale, offset, points[i]);
        CHECK(flags == want_flags);
        CHECK(same_bits(out, &want, 16));
        seen_flags |= flags;
    }
    /* The points above reach every one of the six judgements. */
    CHECK(seen_flags == 0x3f);
    IntVec want;
    int32_t out[4];
    int want_flags = expected_clip_point(M, scale, offset, A, &want);
    CHECK(zgs_vec_project_clip(out, M, scale, offset, A) == want_flags && same_bits(out, &want, 16));

    /* The 24-bit flag keeps the newest judgement in the low 6 bits. */
    CHECK(zgs_vec_clip_push(0xFFFFFFu, 5u) == 0xFFFFC5u);
    CHECK(zgs_vec_clip_judgement(zgs_vec_make(1.5f, -2.0f, 0.25f, 0.0f), -1.0f) == (1u | 8u));
    CHECK(zgs_vec_clip_judgement(zgs_vec_make(0.5f, -0.5f, 0.25f, 0.0f), 1.0f) == 0);
}

static void test_quad_corners(void) {
    float w = 0.7f, h = 1.3f;
    Vector4 p = {10.1f, 20.2f, 30.3f, 40.4f};
    Vector4 c[4];

    zgs_vec_quad_corners(c, p, w, h, 0, 1);
    CHECK(vec_is(c[0], p.x - w, p.y + h, p.z, p.w) && vec_is(c[1], p.x + w, p.y + h, p.z, p.w));
    CHECK(vec_is(c[2], p.x - w, p.y - h, p.z, p.w) && vec_is(c[3], p.x + w, p.y - h, p.z, p.w));
    zgs_vec_quad_corners(c, p, w, h, 0, 2);
    CHECK(vec_is(c[0], p.x - w, p.y, p.z + h, p.w) && vec_is(c[1], p.x + w, p.y, p.z + h, p.w));
    CHECK(vec_is(c[2], p.x - w, p.y, p.z - h, p.w) && vec_is(c[3], p.x + w, p.y, p.z - h, p.w));
    zgs_vec_quad_corners(c, p, w, h, 1, 2);
    CHECK(vec_is(c[0], p.x, p.y - w, p.z + h, p.w) && vec_is(c[1], p.x, p.y + w, p.z + h, p.w));
    CHECK(vec_is(c[2], p.x, p.y - w, p.z - h, p.w) && vec_is(c[3], p.x, p.y + w, p.z - h, p.w));
}

static void test_sine(void) {
    /* The values of the routine's polynomial, within a few units in the last place of the
     * library's. */
    float result = zgs_vec_sin(0.75f);
    CHECK(result > 0.6816386f && result < 0.6816390f);
    result = zgs_vec_cos(-0.25f);
    CHECK(result > 0.9689122f && result < 0.9689126f);
    CHECK(result == zgs_vec_sin(-0.25f + 1.5707963268f));
    result = zgs_vec_sin(1.5f);
    CHECK(result > 0.9974948f && result < 0.9974952f);
    CHECK(zgs_vec_sin(0.0f) == 0.0f && zgs_vec_sin(-0.5f) == -zgs_vec_sin(0.5f));
}

static void test_matrix_routines(void) {
    Mat m;

    zgs_vec_matrix_identity(m);
    CHECK(vec_is(zgs_vec_row(m, 0), 1, 0, 0, 0) && vec_is(zgs_vec_row(m, 3), 0, 0, 0, 1));
    /* Row i times lane i. A zero times a negative factor is a negative zero. */
    zgs_vec_matrix_scale(m, B);
    CHECK(vec_is(zgs_vec_row(m, 0), B.x, 0, 0, 0) && vec_is(zgs_vec_row(m, 1), 0, B.y, 0, 0));
    CHECK(vec_is(zgs_vec_row(m, 2), -0.0f, -0.0f, B.z, -0.0f) && vec_is(zgs_vec_row(m, 3), 0, 0, 0, B.w));

    /* About Z: row 0 = c row 0 + s row 1, row 1 = c row 1 - s row 0. */
    float sine = zgs_vec_sin(0.5f), cosine = zgs_vec_cos(0.5f);
    zgs_vec_matrix_identity(m);
    zgs_vec_matrix_rotate_z(m, 0.5f);
    CHECK(vec_is(zgs_vec_row(m, 0), cosine, sine, 0, 0) && vec_is(zgs_vec_row(m, 1), 0.0f - sine, cosine, 0, 0));
    CHECK(vec_is(zgs_vec_row(m, 2), 0, 0, 1, 0));

    /* The transpose moves some lanes through a sum with zero: a negative zero becomes positive
     * there and stays negative elsewhere. */
    Mat signs;
    for (int row = 0; row < 4; row++)
        for (int column = 0; column < 4; column++)
            signs[row][column] = -0.0f;
    zgs_vec_matrix_transpose(signs);
    CHECK(bits_of(signs[0][0]) == 0x80000000u && bits_of(signs[0][1]) == 0 && bits_of(signs[0][2]) == 0);
    CHECK(bits_of(signs[1][3]) == 0x80000000u && bits_of(signs[3][0]) == 0 && bits_of(signs[3][1]) == 0);

    /* A translation: row 3 = M applied to the point. */
    memcpy(m, M, sizeof(Mat));
    zgs_vec_matrix_translate(m, A);
    CHECK(same_bits(m, M, 48));
    CHECK(vec_is(zgs_vec_row(m, 3), transform_lane(M, 0, A.x, A.y, A.z, A.w), transform_lane(M, 1, A.x, A.y, A.z, A.w),
                 transform_lane(M, 2, A.x, A.y, A.z, A.w), transform_lane(M, 3, A.x, A.y, A.z, A.w)));

    /* The inverse of an affine matrix times the matrix is close to the identity. */
    Mat inverse, check;
    memcpy(inverse, M, sizeof(Mat));
    inverse[0][3] = inverse[1][3] = inverse[2][3] = 0.0f;
    inverse[3][3] = 1.0f;
    memcpy(check, inverse, sizeof(Mat));
    zgs_vec_matrix_invert(inverse);
    zgs_vec_matrix_compose(check, inverse);
    for (int row = 0; row < 4; row++)
        for (int column = 0; column < 4; column++)
            CHECK(fabsf(check[row][column] - (row == column ? 1.0f : 0.0f)) < 2e-5f);
}

static void test_lights(void) {
    Mat normal, color;
    Vector4 ambient = {0.25f, -0.0f, 0.5f, 7.0f};
    Vector4 colors[3] = {{0.8f, 0.7f, -0.0f, 9.0f}, {0.5f, 0.4f, 0.3f, 9.0f}, {0.1f, 0.2f, 0.3f, 9.0f}};
    Vector4 directions[3] = {{-0.0f, 0.6f, 0.8f, 9.0f}, {-0.0f, -0.0f, 1.0f, 9.0f}, {-0.0f, 1.0f, -0.0f, 9.0f}};

    zgs_vec_light_matrices(normal, color, ambient, colors, directions);
    CHECK(vec_is(zgs_vec_row(color, 0), 0.8f, 0.7f, 0.0f, 0.0f));
    CHECK(vec_is(zgs_vec_row(color, 3), 0.25f, 0.0f, 0.5f, 1.0f));
    /* normal[j] lane i = lane j of direction i: lane x of direction 0 is moved bit for bit, the
     * others of row 0 through a sum with zero. */
    CHECK(vec_is(zgs_vec_row(normal, 0), -0.0f, 0.0f, 0.0f, 0.0f));
    CHECK(vec_is(zgs_vec_row(normal, 1), 0.6f, -0.0f, 1.0f, 0.0f));
    CHECK(vec_is(zgs_vec_row(normal, 2), 0.8f, 1.0f, -0.0f, 0.0f));
    CHECK(vec_is(zgs_vec_row(normal, 3), 0.0f, 0.0f, 0.0f, 1.0f));
}

int main(void) {
    /* The float mode stays the default of the host here: the expected values are partly
     * computed by the compiler, which rounds to nearest. */
    test_vectors();
    test_scalar_rules();
    test_matrices();
    test_projection();
    test_project_clip();
    test_quad_corners();
    test_sine();
    test_matrix_routines();
    test_lights();

    printf("test_x1_vec: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
