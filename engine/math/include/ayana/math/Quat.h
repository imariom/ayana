#pragma once

#include "ayana/math/Vec.h"

namespace ayana::math {

// Unit quaternion (x, y, z = vector part, w = scalar part). 16 bytes.
struct alignas(16) quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;

    constexpr quat() = default;
    constexpr quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}

    static constexpr quat identity() { return {}; }
    static quat fromAxisAngle(vec3 axis, float radians);
    // Intrinsic rotations applied in Y (yaw), X (pitch), Z (roll) order.
    // Angles in radians; euler = (pitch, yaw, roll).
    static quat fromEuler(vec3 euler);
    // Rotation whose columns are the given orthonormal axes (right-handed).
    static quat fromBasis(vec3 xAxis, vec3 yAxis, vec3 zAxis);

    constexpr bool operator==(const quat&) const = default; // the same numbers; see nearlyEqualRotation
};

constexpr quat operator*(quat a, quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

constexpr float dot(quat a, quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
constexpr quat conjugate(quat q) { return {-q.x, -q.y, -q.z, q.w}; }
quat normalize(quat q);
vec3 rotate(quat q, vec3 v);
quat slerp(quat a, quat b, float t);
// Returns (pitch, yaw, roll) in radians, inverse of quat::fromEuler. Pitch is -90 to 90 degrees. Straight up or down,
// yaw and roll turn around the same axis: it's all given as roll, and yaw is 0.
vec3 toEuler(quat q);
bool nearlyEqualRotation(quat a, quat b, float eps = 1e-5f);

} // namespace ayana::math
