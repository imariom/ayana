#pragma once

#include "ayana/math/Common.h"

#include <cmath>

// Small vector types. vec4 is 16-byte aligned so arrays of vec4/mat4 map
// directly onto SIMD registers and GPU constant buffers. vec2/vec3 stay
// tightly packed for vertex data.

namespace ayana::math {

struct vec2 {
    float x = 0.0f, y = 0.0f;

    constexpr vec2() = default;
    constexpr vec2(float x_, float y_) : x(x_), y(y_) {}
    constexpr explicit vec2(float s) : x(s), y(s) {}

    constexpr float& operator[](int i) { return (&x)[i]; }
    constexpr float operator[](int i) const { return (&x)[i]; }
};

struct vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    constexpr vec3() = default;
    constexpr vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    constexpr explicit vec3(float s) : x(s), y(s), z(s) {}

    constexpr float& operator[](int i) { return (&x)[i]; }
    constexpr float operator[](int i) const { return (&x)[i]; }
};

struct alignas(16) vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;

    constexpr vec4() = default;
    constexpr vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr vec4(const vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    constexpr explicit vec4(float s) : x(s), y(s), z(s), w(s) {}

    constexpr vec3 xyz() const { return {x, y, z}; }
    constexpr float& operator[](int i) { return (&x)[i]; }
    constexpr float operator[](int i) const { return (&x)[i]; }
};

static_assert(sizeof(vec2) == 8);
static_assert(sizeof(vec3) == 12);
static_assert(sizeof(vec4) == 16 && alignof(vec4) == 16);

// --- Component-wise operators, generated for each vector type --------------
#define AYANA_VEC_OPS(V, N)                                                                              \
    constexpr V operator+(V a, V b) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] + b[i]; return r; }  \
    constexpr V operator-(V a, V b) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] - b[i]; return r; }  \
    constexpr V operator*(V a, V b) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] * b[i]; return r; }  \
    constexpr V operator/(V a, V b) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] / b[i]; return r; }  \
    constexpr V operator*(V a, float s) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] * s; return r; } \
    constexpr V operator*(float s, V a) { return a * s; }                                                \
    constexpr V operator/(V a, float s) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] / s; return r; } \
    constexpr V operator-(V a) { V r; for (int i = 0; i < N; ++i) r[i] = -a[i]; return r; }             \
    constexpr V& operator+=(V& a, V b) { a = a + b; return a; }                                          \
    constexpr V& operator-=(V& a, V b) { a = a - b; return a; }                                          \
    constexpr V& operator*=(V& a, float s) { a = a * s; return a; }                                      \
    constexpr V& operator/=(V& a, float s) { a = a / s; return a; }                                      \
    constexpr bool operator==(V a, V b) { for (int i = 0; i < N; ++i) if (a[i] != b[i]) return false; return true; } \
    constexpr float dot(V a, V b) { float s = 0.0f; for (int i = 0; i < N; ++i) s += a[i] * b[i]; return s; }       \
    inline float length(V a) { return std::sqrt(dot(a, a)); }                                            \
    constexpr float lengthSq(V a) { return dot(a, a); }                                                  \
    inline V normalize(V a) { float l = length(a); return l > kEpsilon ? a / l : V{}; }                  \
    constexpr V lerp(V a, V b, float t) { return a + (b - a) * t; }                                      \
    constexpr V min(V a, V b) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] < b[i] ? a[i] : b[i]; return r; } \
    constexpr V max(V a, V b) { V r; for (int i = 0; i < N; ++i) r[i] = a[i] > b[i] ? a[i] : b[i]; return r; } \
    inline bool nearlyEqual(V a, V b, float eps = 1e-5f) { for (int i = 0; i < N; ++i) if (std::fabs(a[i] - b[i]) > eps) return false; return true; }

AYANA_VEC_OPS(vec2, 2)
AYANA_VEC_OPS(vec3, 3)
AYANA_VEC_OPS(vec4, 4)
#undef AYANA_VEC_OPS

constexpr vec3 cross(vec3 a, vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

} // namespace ayana::math
