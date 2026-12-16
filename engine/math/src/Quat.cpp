#include "ayana/math/Quat.h"

#include <cmath>

namespace ayana::math {

quat quat::fromAxisAngle(vec3 axis, float radians) {
    const vec3 n = math::normalize(axis);
    const float h = radians * 0.5f;
    const float s = std::sin(h);
    return {n.x * s, n.y * s, n.z * s, std::cos(h)};
}

quat quat::fromEuler(vec3 euler) {
    const quat yaw = fromAxisAngle({0, 1, 0}, euler.y);
    const quat pitch = fromAxisAngle({1, 0, 0}, euler.x);
    const quat roll = fromAxisAngle({0, 0, 1}, euler.z);
    return yaw * pitch * roll;
}

quat quat::fromBasis(vec3 x, vec3 y, vec3 z) {
    // Shepperd's method on the rotation matrix [x y z] (columns).
    const float trace = x.x + y.y + z.z;
    quat q;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25f * s};
    } else if (x.x > y.y && x.x > z.z) {
        const float s = std::sqrt(1.0f + x.x - y.y - z.z) * 2.0f;
        q = {0.25f * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
    } else if (y.y > z.z) {
        const float s = std::sqrt(1.0f + y.y - x.x - z.z) * 2.0f;
        q = {(y.x + x.y) / s, 0.25f * s, (z.y + y.z) / s, (z.x - x.z) / s};
    } else {
        const float s = std::sqrt(1.0f + z.z - x.x - y.y) * 2.0f;
        q = {(z.x + x.z) / s, (z.y + y.z) / s, 0.25f * s, (x.y - y.x) / s};
    }
    return normalize(q);
}

quat normalize(quat q) {
    const float l = std::sqrt(dot(q, q));
    if (l <= kEpsilon) return quat::identity();
    return {q.x / l, q.y / l, q.z / l, q.w / l};
}

vec3 rotate(quat q, vec3 v) {
    // v' = v + 2w(u x v) + 2(u x (u x v)), u = q.xyz
    const vec3 u{q.x, q.y, q.z};
    const vec3 t = 2.0f * cross(u, v);
    return v + q.w * t + cross(u, t);
}

quat slerp(quat a, quat b, float t) {
    float c = dot(a, b);
    if (c < 0.0f) { // take the short path
        b = {-b.x, -b.y, -b.z, -b.w};
        c = -c;
    }
    if (c > 0.9995f) { // nearly parallel: normalized lerp
        return normalize(quat{lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), lerp(a.w, b.w, t)});
    }
    const float theta = std::acos(c);
    const float s = std::sin(theta);
    const float wa = std::sin((1.0f - t) * theta) / s;
    const float wb = std::sin(t * theta) / s;
    return {a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
}

vec3 toEuler(quat q) {
    // Inverse of R = Ry(yaw) * Rx(pitch) * Rz(roll).
    const float sinPitch = clamp(2.0f * (q.w * q.x - q.y * q.z), -1.0f, 1.0f);
    // From both the sine and the cosine: the arc sine alone is off by up to 0.03 degrees near 90.
    const float cosPitch = std::hypot(2.0f * (q.x * q.z + q.w * q.y), 1.0f - 2.0f * (q.x * q.x + q.y * q.y));
    const float pitch = std::atan2(sinPitch, cosPitch);
    float yaw, roll;
    if (cosPitch > 1e-3f) {
        yaw = std::atan2(2.0f * (q.x * q.z + q.w * q.y), 1.0f - 2.0f * (q.x * q.x + q.y * q.y));
        roll = std::atan2(2.0f * (q.x * q.y + q.w * q.z), 1.0f - 2.0f * (q.x * q.x + q.z * q.z));
    } else { // gimbal lock: fold yaw into roll, so setting the roll to a value always gives the same rotation
        const float turn = std::atan2(-2.0f * (q.x * q.z - q.w * q.y), 1.0f - 2.0f * (q.y * q.y + q.z * q.z));
        yaw = 0.0f;
        roll = sinPitch > 0.0f ? -turn : turn;
    }
    return {pitch, yaw, roll};
}

bool nearlyEqualRotation(quat a, quat b, float eps) {
    // q and -q represent the same rotation.
    return std::fabs(std::fabs(dot(normalize(a), normalize(b))) - 1.0f) <= eps;
}

} // namespace ayana::math
