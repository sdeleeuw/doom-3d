/* Ported unchanged from .claude/skills/xbx-a01-plus/reference/ (tested on the XBX A01+).
 * Small mat4 library (column-major, like OpenGL). */
#pragma once
#include <math.h>
#include <stdbool.h>

typedef struct { float m[16]; } mat4;

static inline mat4 mat4_identity(void) {
    mat4 r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

static inline mat4 mat4_mul(mat4 a, mat4 b) {
    mat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0.0f;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

static inline mat4 mat4_translate(float x, float y, float z) {
    mat4 r = mat4_identity();
    r.m[12] = x; r.m[13] = y; r.m[14] = z;
    return r;
}

static inline mat4 mat4_scale(float s) {
    mat4 r = mat4_identity();
    r.m[0] = r.m[5] = r.m[10] = s;
    return r;
}

static inline mat4 mat4_rot_x(float a) {
    mat4 r = mat4_identity();
    float c = cosf(a), s = sinf(a);
    r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c;
    return r;
}

static inline mat4 mat4_rot_y(float a) {
    mat4 r = mat4_identity();
    float c = cosf(a), s = sinf(a);
    r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c;
    return r;
}

/* Rotation matrix from quaternion {w,x,y,z}; transpose=true gives the inverse rotation. */
static inline mat4 mat4_from_quat(const float q[4], bool transpose) {
    float w = q[0], x = q[1], y = q[2], z = q[3];
    float r[9] = {
        1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y),
        2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
        2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y),
    }; /* row-major */
    mat4 m = mat4_identity();
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++)
            m.m[col * 4 + row] = transpose ? r[col * 3 + row] : r[row * 3 + col];
    return m;
}

static inline mat4 mat4_frustum(float l, float r, float b, float t, float n, float f) {
    mat4 m = {{0}};
    m.m[0] = 2.0f * n / (r - l);
    m.m[5] = 2.0f * n / (t - b);
    m.m[8] = (r + l) / (r - l);
    m.m[9] = (t + b) / (t - b);
    m.m[10] = -(f + n) / (f - n);
    m.m[11] = -1.0f;
    m.m[14] = -2.0f * f * n / (f - n);
    return m;
}
