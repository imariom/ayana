#pragma once

// Working with vectors in C++ gameplay code (D-426): a + b, v * 2, distance(a, b). Lua's and C#'s vectors have these already.
// It isn't part of Module.h, so that a module with operators of its own goes on compiling.

#include <ayana/module/Api.g.h>

#include <cmath>

namespace ayana::module {

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator-(Vec3 v) { return {-v.x, -v.y, -v.z}; }
inline Vec3 operator*(Vec3 v, float by) { return {v.x * by, v.y * by, v.z * by}; }
inline Vec3 operator*(float by, Vec3 v) { return v * by; }
inline Vec3 operator/(Vec3 v, float by) { return {v.x / by, v.y / by, v.z / by}; }
inline Vec3& operator+=(Vec3& a, Vec3 b) { return a = a + b; }
inline Vec3& operator-=(Vec3& a, Vec3 b) { return a = a - b; }
inline Vec3& operator*=(Vec3& v, float by) { return v = v * by; }
inline bool operator==(Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline float distance(Vec3 a, Vec3 b) { return length(b - a); }
// The same way, one unit long. Nothing stays nothing.
inline Vec3 unit(Vec3 v) {
    const float n = length(v);
    return n > 0.0f ? v / n : v;
}
// A step from a to b, and no further.
inline Vec3 toward(Vec3 a, Vec3 b, float step) {
    const float whole = distance(a, b);
    return whole <= step ? b : a + (b - a) * (step / whole);
}
// Between two and three numbers.
inline Vec2 to_vec2(Vec3 v) { return {v.x, v.y}; }
inline Vec3 to_vec3(Vec2 v) { return {v.x, v.y, 0.0f}; }

} // namespace ayana::module
