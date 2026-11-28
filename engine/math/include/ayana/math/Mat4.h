#pragma once

#include "ayana/math/Vec.h"

namespace ayana::math {

struct quat;

// Column-major 4x4 matrix (cols[c][r]), matching GPU shader-side float4x4
// conventions used by our Slang shaders (column vectors: v' = M * v).
struct alignas(16) mat4 {
    vec4 cols[4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    constexpr mat4() = default;
    constexpr mat4(vec4 c0, vec4 c1, vec4 c2, vec4 c3) : cols{c0, c1, c2, c3} {}

    static constexpr mat4 identity() { return {}; }

    constexpr vec4& operator[](int c) { return cols[c]; }
    constexpr const vec4& operator[](int c) const { return cols[c]; }
    constexpr float at(int row, int col) const { return cols[col][row]; }
    const float* data() const { return &cols[0].x; }
};

static_assert(sizeof(mat4) == 64);

constexpr vec4 operator*(const mat4& m, vec4 v) {
    return m.cols[0] * v.x + m.cols[1] * v.y + m.cols[2] * v.z + m.cols[3] * v.w;
}

constexpr mat4 operator*(const mat4& a, const mat4& b) {
    return {a * b.cols[0], a * b.cols[1], a * b.cols[2], a * b.cols[3]};
}

constexpr vec3 transformPoint(const mat4& m, vec3 p) { return (m * vec4(p, 1.0f)).xyz(); }
constexpr vec3 transformDir(const mat4& m, vec3 d) { return (m * vec4(d, 0.0f)).xyz(); }

constexpr mat4 transpose(const mat4& m) {
    mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) r.cols[c][rr] = m.cols[rr][c];
    return r;
}

bool nearlyEqual(const mat4& a, const mat4& b, float eps = 1e-5f);

// General 4x4 inverse. Returns identity if the matrix is singular.
mat4 inverse(const mat4& m);

constexpr mat4 translation(vec3 t) {
    return {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {t.x, t.y, t.z, 1}};
}
constexpr mat4 scaling(vec3 s) {
    return {{s.x, 0, 0, 0}, {0, s.y, 0, 0}, {0, 0, s.z, 0}, {0, 0, 0, 1}};
}
mat4 rotation(const quat& q);

// Translation * Rotation * Scale.
mat4 trs(vec3 t, const quat& r, vec3 s);

// Right-handed view matrix (camera looks down -Z).
mat4 lookAt(vec3 eye, vec3 target, vec3 up);

// Right-handed perspective projection with reverse-Z: depth 1 at the near
// plane and 0 at the far plane, clip-space z in [0, 1] (Metal, D3D12,
// Vulkan, WebGPU). Use a GREATER depth test and clear depth to 0.
mat4 perspectiveReverseZ(float fovYRadians, float aspect, float zNear, float zFar);

// Orthographic projection of the box [left, right] x [bottom, top] x [-zFar, -zNear]
// (right-handed, camera looks down -Z) with reverse-Z: depth 1 at zNear, 0 at zFar.
mat4 orthographicReverseZ(float left, float right, float bottom, float top, float zNear, float zFar);

} // namespace ayana::math
