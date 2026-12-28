/* Vector and matrix arithmetic of the game in plain C.
 *
 * The original computed these on the vector coprocessor of the console. Every function here
 * gives the same single-precision result as the coprocessor code it replaces: the same
 * operations in the same order, each product rounded before it is added, and the few rules
 * in which that unit differs from IEEE arithmetic (a division by zero, the square root of a
 * negative number, the conversion to fixed point) written out as functions of their own.
 *
 * Conventions:
 *
 *   A vector is the game's Vector4 (x, y, z, w). Functions named _xyz compute lanes x, y and
 *   z and copy lane w from their first operand, as the coprocessor code did when it wrote
 *   only those three lanes of a register it had loaded from that operand.
 *
 *   A matrix is the game's Matrix4: four rows of four floats. Applying a matrix m to a vector
 *   v gives m[0] * v.x + m[1] * v.y + m[2] * v.z + m[3] * v.w, summed lane by lane in that
 *   order. A product of matrices a and b has the rows a applied to the rows of b.
 *
 *   A sum that the coprocessor accumulated is written here as the same sum, left to right.
 *   "0.0f + x" is kept where the original added the zero lane of its constant register: it
 *   turns -0 into +0 and so is not the same as x.
 */
#ifndef ZGS_VEC_H
#define ZGS_VEC_H

/* A multiply followed by an add stays two operations with two roundings, as on the console. */
#pragma STDC FP_CONTRACT OFF

#include <float.h>
#include <stdint.h>

#include "engine/zgs_types.h"
#include "engine/zgs_console_float.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Scalars ---- */

/* The bits of a float and back. */
static inline uint32_t zgs_vec_float_bits(float value) {
    uint32_t bits;
    __builtin_memcpy(&bits, &value, 4);
    return bits;
}

static inline float zgs_vec_bits_float(uint32_t bits) {
    float value;
    __builtin_memcpy(&value, &bits, 4);
    return value;
}

/* dividend / divisor. A zero divisor gives the largest finite value with the sign of the
 * quotient, as the coprocessor's division did. */
static inline float zgs_vec_quotient(float dividend, float divisor) {
    if (divisor == 0.0f) {
        uint32_t sign = (zgs_vec_float_bits(dividend) ^ zgs_vec_float_bits(divisor)) & 0x80000000u;
        return sign ? -FLT_MAX : FLT_MAX;
    }
    return dividend / divisor;
}

/* The square root of the magnitude of value. */
static inline float zgs_vec_root(float value) {
    return __builtin_sqrtf(zgs_vec_bits_float(zgs_vec_float_bits(value) & 0x7FFFFFFFu));
}

/* dividend / the square root of the magnitude of value. A zero value gives the largest finite
 * value with the sign of the dividend. */
static inline float zgs_vec_quotient_root(float dividend, float value) {
    float magnitude = zgs_vec_bits_float(zgs_vec_float_bits(value) & 0x7FFFFFFFu);
    if (magnitude == 0.0f)
        return (zgs_vec_float_bits(dividend) & 0x80000000u) ? -FLT_MAX : FLT_MAX;
    {
        float root = __builtin_sqrtf(magnitude);
        return dividend / root;
    }
}

/* The float times 2 to the power of fraction_bits, truncated toward zero to a signed 32-bit
 * integer. A value out of range gives the nearest end of the range and a value that is not a
 * number gives the end of its sign. */
static inline int32_t zgs_vec_to_fixed(float value, int fraction_bits) {
    float scaled = value * (float)(1 << fraction_bits);
    if (scaled >= 2147483648.0f)
        return INT32_MAX;
    if (scaled <= -2147483648.0f)
        return INT32_MIN;
    if (scaled != scaled)
        return (zgs_vec_float_bits(value) & 0x80000000u) ? INT32_MIN : INT32_MAX;
    return (int32_t)scaled;
}

/* The integer as a float divided by 2 to the power of fraction_bits (exact for a power of two). */
static inline float zgs_vec_from_fixed(int32_t value, int fraction_bits) {
    float converted = (float)value;
    return converted / (float)(1 << fraction_bits);
}

/* The integer bits of a float lane that holds a fixed point value, and the reverse. */
static inline int32_t zgs_vec_lane_int(float lane) {
    int32_t value;
    __builtin_memcpy(&value, &lane, 4);
    return value;
}

static inline float zgs_vec_int_lane(int32_t value) {
    float lane;
    __builtin_memcpy(&lane, &value, 4);
    return lane;
}

/* Sign-magnitude ordering of a 32-bit lane as the vector coprocessor's VMAX/VMIN compares it:
 * positive and negative numbers (including denormals, wide exp=255 values, and raw integer bits
 * carried in a vector) are ordered strictly by sign and magnitude without flushing denormals to
 * zero, with -0 equal to +0. */
static inline int32_t zgs_vec_sign_magnitude(uint32_t bits) {
    int32_t mag = (int32_t)(bits & 0x7FFFFFFFu);
    return (bits & 0x80000000u) ? -mag : mag;
}

/* The larger and the smaller of value and bound, with the coprocessor's comparison: value
 * is kept unless it compares below (or, for the minimum, above) the bound. */
static inline float zgs_vec_max(float value, float bound) {
    uint32_t a = zgs_vec_float_bits(value);
    uint32_t b = zgs_vec_float_bits(bound);
    return zgs_vec_bits_float(zgs_vec_sign_magnitude(a) < zgs_vec_sign_magnitude(b) ? b : a);
}

static inline float zgs_vec_min(float value, float bound) {
    uint32_t a = zgs_vec_float_bits(value);
    uint32_t b = zgs_vec_float_bits(bound);
    return zgs_vec_bits_float(zgs_vec_sign_magnitude(b) < zgs_vec_sign_magnitude(a) ? b : a);
}

/* ---- Vectors ---- */

/* 16 bytes of memory as a vector, and back. The memory may have any alignment and type. */
static inline Vector4 zgs_vec_load(const void *address) {
    Vector4 value;
    __builtin_memcpy(&value, address, 16);
    return value;
}

static inline void zgs_vec_store(void *address, Vector4 value) {
    __builtin_memcpy(address, &value, 16);
}

static inline Vector4 zgs_vec_make(float x, float y, float z, float w) {
    Vector4 value;
    value.x = x;
    value.y = y;
    value.z = z;
    value.w = w;
    return value;
}

/* (0, 0, 0, 1), the constant register of the coprocessor and the origin point. */
static inline Vector4 zgs_vec_origin(void) {
    return zgs_vec_make(0.0f, 0.0f, 0.0f, 1.0f);
}

/* a + b, a - b and a * b on all four lanes. */
static inline Vector4 zgs_vec_add(Vector4 a, Vector4 b) {
    return zgs_vec_make(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w);
}

static inline Vector4 zgs_vec_sub(Vector4 a, Vector4 b) {
    return zgs_vec_make(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w);
}

static inline Vector4 zgs_vec_mul(Vector4 a, Vector4 b) {
    return zgs_vec_make(a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w);
}

/* The same on x, y and z, with w = a.w. */
static inline Vector4 zgs_vec_add_xyz(Vector4 a, Vector4 b) {
    return zgs_vec_make(a.x + b.x, a.y + b.y, a.z + b.z, a.w);
}

static inline Vector4 zgs_vec_sub_xyz(Vector4 a, Vector4 b) {
    return zgs_vec_make(a.x - b.x, a.y - b.y, a.z - b.z, a.w);
}

static inline Vector4 zgs_vec_mul_xyz(Vector4 a, Vector4 b) {
    return zgs_vec_make(a.x * b.x, a.y * b.y, a.z * b.z, a.w);
}

/* v * s on all four lanes, and on x, y and z with w = v.w. */
static inline Vector4 zgs_vec_scale(Vector4 v, float s) {
    return zgs_vec_make(v.x * s, v.y * s, v.z * s, v.w * s);
}

static inline Vector4 zgs_vec_scale_xyz(Vector4 v, float s) {
    return zgs_vec_make(v.x * s, v.y * s, v.z * s, v.w);
}

/* The dot product of x, y and z, summed as (x + y) + z. */
static inline float zgs_vec_dot_xyz(Vector4 a, Vector4 b) {
    float x = a.x * b.x;
    float y = a.y * b.y;
    float z = a.z * b.z;
    return x + y + z;
}

/* The length of x, y and z: the root of the dot product of v with itself. */
static inline float zgs_vec_length_xyz(Vector4 v) {
    return zgs_vec_root(zgs_vec_dot_xyz(v, v));
}

/* x, y and z of v divided by their length, w = v.w. A zero vector stays zero, because the
 * reciprocal of a zero length is the largest finite value. */
static inline Vector4 zgs_vec_normalize_xyz(Vector4 v) {
    float reciprocal = zgs_vec_quotient_root(1.0f, zgs_vec_dot_xyz(v, v));
    return zgs_vec_scale_xyz(v, reciprocal);
}

/* The cross product of x, y and z of a and b, with w = w. */
static inline Vector4 zgs_vec_cross_xyz(Vector4 a, Vector4 b, float w) {
    float x = a.y * b.z - a.z * b.y;
    float y = a.z * b.x - a.x * b.z;
    float z = a.x * b.y - a.y * b.x;
    return zgs_vec_make(x, y, z, w);
}

/* ---- Matrices ---- */

/* Row i of a matrix. */
static inline Vector4 zgs_vec_row(const Matrix4 m, int i) {
    return zgs_vec_load(m[i]);
}

static inline void zgs_vec_set_row(Matrix4 m, int i, Vector4 row) {
    zgs_vec_store(m[i], row);
}

/* m applied to v on all four lanes: m[0] * v.x + m[1] * v.y + m[2] * v.z + m[3] * v.w. */
static inline Vector4 zgs_vec_apply(const Matrix4 m, Vector4 v) {
    Vector4 r;
    r.x = m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z + m[3][0] * v.w;
    r.y = m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z + m[3][1] * v.w;
    r.z = m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z + m[3][2] * v.w;
    r.w = m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z + m[3][3] * v.w;
    return r;
}

/* zgs_vec_apply with the console's numbers (zgs_console_float.h), for a vector with a word that the host reads as an
 * infinity or a NaN and the console as a number beyond the host's range. The products are summed in the order of
 * zgs_vec_apply, each step clamped and rounded as the unit does, and a lane beyond the host's range is FLT_MAX with
 * its sign. */
static inline Vector4 zgs_vec_apply_console(const Matrix4 m, Vector4 v) {
    const float in[4] = {v.x, v.y, v.z, v.w};
    float out[4];

    for (int lane = 0; lane < 4; lane++) {
        double sum = zgs_console_wide_mul(zgs_console_value(m[0][lane]), zgs_console_value(in[0]));

        for (int row = 1; row < 4; row++)
            sum = zgs_console_wide_add(sum,
                                       zgs_console_wide_mul(zgs_console_value(m[row][lane]), zgs_console_value(in[row])));
        out[lane] = zgs_console_narrow(sum);
    }
    v.x = out[0];
    v.y = out[1];
    v.z = out[2];
    v.w = out[3];
    return v;
}

/* m applied to the point (v.x, v.y, v.z, 1) on all four lanes. */
static inline Vector4 zgs_vec_apply_point(const Matrix4 m, Vector4 v) {
    Vector4 r;
    r.x = m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z + m[3][0];
    r.y = m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z + m[3][1];
    r.z = m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z + m[3][2];
    r.w = m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z + m[3][3];
    return r;
}

/* Rows 0 to 2 of m applied to (v.x, v.y, v.z) on all four lanes. */
static inline Vector4 zgs_vec_apply3(const Matrix4 m, Vector4 v) {
    Vector4 r;
    r.x = m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z;
    r.y = m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z;
    r.z = m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z;
    r.w = m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z;
    return r;
}

/* x, y and z of a result with lane w taken from another vector. */
static inline Vector4 zgs_vec_with_w(Vector4 v, float w) {
    v.w = w;
    return v;
}

/* destination = the identity. */
static inline void zgs_vec_identity(Matrix4 destination) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            destination[i][j] = i == j ? 1.0f : 0.0f;
}

static inline void zgs_vec_copy_matrix(Matrix4 destination, const Matrix4 source) {
    __builtin_memmove(destination, source, sizeof(Matrix4));
}

/* destination = a applied to the rows of b: row i is a applied to row i of b. All of a and b
 * are read before destination is written, so destination may be either of them. */
static inline void zgs_vec_mul_matrix(Matrix4 destination, const Matrix4 a, const Matrix4 b) {
    Matrix4 product;
    for (int i = 0; i < 4; i++)
        zgs_vec_set_row(product, i, zgs_vec_apply(a, zgs_vec_row(b, i)));
    zgs_vec_copy_matrix(destination, product);
}

/* The square of the distance of x, y and z, summed as (x + z) + y: the order of the nml
 * library's helper. The coprocessor reads every word as a number and clamps each step
 * (zgs_console_float.h), so a position the host holds as an infinity or a NaN still gives a
 * distance there, and the alpha sort that orders by it ends. For ordinary positions whose
 * distance fits a float the result is the plain one. */
static inline float zgs_vec_distance_squared_xyz(Vector4 a, Vector4 b) {
    Vector4 d = zgs_vec_sub_xyz(b, a);
    float x = d.x * d.x;
    float y = d.y * d.y;
    float z = d.z * d.z;
    float sum = x + z + y;

    if (!zgs_console_is_wide(sum) && !zgs_console_is_wide(a.x) && !zgs_console_is_wide(a.y) &&
        !zgs_console_is_wide(a.z) && !zgs_console_is_wide(b.x) && !zgs_console_is_wide(b.y) && !zgs_console_is_wide(b.z))
        return sum;
    {
        double dx = zgs_console_wide_sub(zgs_console_value(b.x), zgs_console_value(a.x));
        double dy = zgs_console_wide_sub(zgs_console_value(b.y), zgs_console_value(a.y));
        double dz = zgs_console_wide_sub(zgs_console_value(b.z), zgs_console_value(a.z));
        double total = zgs_console_wide_add(zgs_console_wide_mul(dx, dx), zgs_console_wide_mul(dz, dz));

        return zgs_console_narrow(zgs_console_wide_add(total, zgs_console_wide_mul(dy, dy)));
    }
}

/*
 * The matrix helpers of the original that took addresses. destination, matrix and vector may
 * be any memory of the right size, and destination may be the vector.
 *
 *   zgs_vec_apply_matrix_xyz    x, y and z of matrix applied to the point (v.xyz, 1), w = v.w
 *   zgs_vec_apply_matrix33_xyz  x, y and z of rows 0 to 2 applied to v.xyz, w = v.w
 *   zgs_vec_apply_matrix2_xyz   the first then the second matrix applied as a point, w = v.w
 */
static inline void zgs_vec_apply_matrix_xyz(void *destination, const void *matrix, const void *vector) {
    Vector4 v = zgs_vec_load(vector);
    zgs_vec_store(destination, zgs_vec_with_w(zgs_vec_apply_point((const float (*)[4])matrix, v), v.w));
}

static inline void zgs_vec_apply_matrix33_xyz(void *destination, const void *matrix, const void *vector) {
    Vector4 v = zgs_vec_load(vector);
    zgs_vec_store(destination, zgs_vec_with_w(zgs_vec_apply3((const float (*)[4])matrix, v), v.w));
}

static inline void zgs_vec_apply_matrix2_xyz(void *destination, const void *first, const void *second,
                                            const void *vector) {
    Vector4 v = zgs_vec_load(vector);
    Vector4 p = zgs_vec_apply_point((const float (*)[4])first, v);
    zgs_vec_store(destination, zgs_vec_with_w(zgs_vec_apply_point((const float (*)[4])second, p), v.w));
}

/*
 * The clip judgement of the coprocessor: x, y and z of p against the magnitude of limit.
 * Bit 2i is set when lane i is above |limit| and bit 2i + 1 when it is below -|limit|, for
 * x, y and z in turn. A lane that is not a number sets no bit. The 24-bit flag of the
 * coprocessor kept the last four judgements: zgs_vec_clip_push gives the flag after one more.
 */
static inline uint32_t zgs_vec_clip_judgement(Vector4 p, float limit) {
    float magnitude = zgs_vec_bits_float(zgs_vec_float_bits(limit) & 0x7FFFFFFFu);
    float negative = -magnitude;
    float lanes[3] = {p.x, p.y, p.z};
    uint32_t judgement = 0;
    for (int lane = 0; lane < 3; lane++) {
        if (lanes[lane] > magnitude)
            judgement |= 1u << (lane * 2);
        if (lanes[lane] < negative)
            judgement |= 2u << (lane * 2);
    }
    return judgement;
}

static inline uint32_t zgs_vec_clip_push(uint32_t flags, uint32_t judgement) {
    return ((flags << 6) | judgement) & 0x00FFFFFFu;
}

/*
 * The four corners of a sprite quad in the plane of two lanes of center: the width lane
 * takes center - half_width, + half_width, - half_width, + half_width and the height lane
 * center + half_height, + half_height, - half_height, - half_height for corners 0 to 3. The
 * other lanes are those of center. width_lane and height_lane are 0 to 3 for x to w.
 */
static inline void zgs_vec_quad_corners(Vector4 corners[4], Vector4 center, float half_width, float half_height,
                                       int width_lane, int height_lane) {
    for (int i = 0; i < 4; i++) {
        float lanes[4] = {center.x, center.y, center.z, center.w};
        lanes[width_lane] = (i & 1) ? lanes[width_lane] + half_width : lanes[width_lane] - half_width;
        lanes[height_lane] = (i & 2) ? lanes[height_lane] - half_height : lanes[height_lane] + half_height;
        corners[i] = zgs_vec_make(lanes[0], lanes[1], lanes[2], lanes[3]);
    }
}

/* ---- The routines of the coprocessor's resident program (zgs_vec.c) ---- */

/* The sine and the cosine of an angle in radians, by the program's polynomial. The cosine
 * is the sine of the angle plus a quarter turn. */
float zgs_vec_sin(float angle);
float zgs_vec_cos(float angle);

/* The random register of the coprocessor: a 23-bit shift register. A step shifts it left by one
 * and feeds in the exclusive or of its bits 4 and 22. Read as a float, the 23 bits are the
 * fraction of a number from 1.0 up to, but not including, 2.0. Seeding takes the fraction bits
 * of a float. The register is one for the whole program, as it was on the console. */
float zgs_vec_random_next(void);
void zgs_vec_random_seed(float seed);

/* The matrix routines. Each one changes the matrix m in place. */
void zgs_vec_matrix_identity(Matrix4 m);                     /* m = the identity */
void zgs_vec_matrix_compose(Matrix4 m, const Matrix4 a);     /* m = m applied to the rows of a */
void zgs_vec_matrix_transpose(Matrix4 m);                    /* all four rows and columns */
void zgs_vec_matrix_invert(Matrix4 m);                       /* 3x3 part with a translation */
void zgs_vec_matrix_scale(Matrix4 m, Vector4 scale);         /* row i times lane i of scale */
void zgs_vec_matrix_translate(Matrix4 m, Vector4 position);  /* row 3 = m applied to position */
void zgs_vec_matrix_rotate_axis(Matrix4 m, Vector4 axis, float angle);
void zgs_vec_matrix_rotate_x(Matrix4 m, float angle);
void zgs_vec_matrix_rotate_y(Matrix4 m, float angle);
void zgs_vec_matrix_rotate_z(Matrix4 m, float angle);
/* low = (left, bottom, near, 0), high = (right, top, far, 0). */
void zgs_vec_matrix_frustum(Matrix4 m, Vector4 low, Vector4 high);

/* The screen point of point through m: x and y as integers with 4 fraction bits, z as an
 * integer, w = 1 / (the w of m applied to point) as a float. */
typedef struct ZgsVecScreenPoint {
    int32_t x;
    int32_t y;
    int32_t z;
    float w;
} ZgsVecScreenPoint;

ZgsVecScreenPoint zgs_vec_matrix_project(const Matrix4 m, Vector4 point, Vector4 scale, Vector4 offset);

/*
 * The screen point of v through m with its clip judgement, as the original's helper of the
 * current matrix computed it: p = m applied to the point (v.xyz, 1), the judgement of p
 * against |p.w|, then p times 1 / p.w on all four lanes, and offset + p * scale. out
 * receives x and y as integers with 4 fraction bits, z as an integer and 0. Returns the
 * judgement (6 bits, see zgs_vec_clip_judgement).
 */
int zgs_vec_project_clip(int32_t out[4], const Matrix4 m, Vector4 scale, Vector4 offset, Vector4 v);

/* The two matrices of a light set: from the ambient colour, the colours of the three
 * parallel lights and their directions. normal[j] lane i = lane j of direction i (lane w 0,
 * normal[3] = (0, 0, 0, 1)), color[i] = colour i for i < 3 and color[3] = the ambient colour,
 * with lane w (0, 0, 0, 1). */
void zgs_vec_light_matrices(Matrix4 normal, Matrix4 color, Vector4 ambient, const Vector4 colors[3],
                           const Vector4 directions[3]);

#ifdef __cplusplus
}
#endif

#endif
