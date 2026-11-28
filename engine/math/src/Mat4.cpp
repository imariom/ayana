#include "ayana/math/Mat4.h"

#include "ayana/math/Quat.h"

#include <cmath>

namespace ayana::math {

bool nearlyEqual(const mat4& a, const mat4& b, float eps) {
    for (int c = 0; c < 4; ++c)
        if (!nearlyEqual(a.cols[c], b.cols[c], eps)) return false;
    return true;
}

mat4 inverse(const mat4& m) {
    // Cofactor expansion (adapted from the classic MESA gluInvertMatrix),
    // operating on the flat column-major array.
    const float* a = m.data();
    float inv[16];
    inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] +
             a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] -
             a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] +
             a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] -
              a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] -
             a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] +
             a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] -
             a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] +
              a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
    inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] +
             a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] -
             a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] +
              a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] -
              a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] -
             a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] +
             a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] -
              a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] +
              a[8] * a[1] * a[6] - a[8] * a[2] * a[5];

    const float det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    if (std::fabs(det) < 1e-12f) return mat4::identity();
    const float invDet = 1.0f / det;

    mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) r.cols[c][rr] = inv[c * 4 + rr] * invDet;
    return r;
}

mat4 rotation(const quat& q) {
    const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return {{1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy), 0},
            {2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 0},
            {2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy), 0},
            {0, 0, 0, 1}};
}

mat4 trs(vec3 t, const quat& r, vec3 s) {
    mat4 m = rotation(r);
    m.cols[0] *= s.x;
    m.cols[1] *= s.y;
    m.cols[2] *= s.z;
    m.cols[3] = vec4(t, 1.0f);
    return m;
}

mat4 lookAt(vec3 eye, vec3 target, vec3 up) {
    const vec3 f = normalize(target - eye);
    const vec3 s = normalize(cross(f, up));
    const vec3 u = cross(s, f);
    return {{s.x, u.x, -f.x, 0},
            {s.y, u.y, -f.y, 0},
            {s.z, u.z, -f.z, 0},
            {-dot(s, eye), -dot(u, eye), dot(f, eye), 1}};
}

mat4 perspectiveReverseZ(float fovYRadians, float aspect, float zNear, float zFar) {
    const float f = 1.0f / std::tan(fovYRadians * 0.5f);
    // Maps view z=-near -> ndc 1, z=-far -> ndc 0.
    const float a = zNear / (zFar - zNear);
    const float b = zFar * zNear / (zFar - zNear);
    return {{f / aspect, 0, 0, 0}, {0, f, 0, 0}, {0, 0, a, -1}, {0, 0, b, 0}};
}

mat4 orthographicReverseZ(float left, float right, float bottom, float top, float zNear, float zFar) {
    const float rl = right - left, tb = top - bottom, fn = zFar - zNear;
    // z_ndc = (z_view + zFar) / (zFar - zNear): -zNear -> 1, -zFar -> 0.
    return {{2.0f / rl, 0, 0, 0},
            {0, 2.0f / tb, 0, 0},
            {0, 0, 1.0f / fn, 0},
            {-(right + left) / rl, -(top + bottom) / tb, zFar / fn, 1}};
}

} // namespace ayana::math
