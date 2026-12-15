// GameState.h: what lasts from level to level (the score, the lives and the level), and a little vector maths.
// Lua keeps the state in game.state; C++ keeps it in globals, which carry on across scene loads in the module. The
// same as GameState.cs in C#.
#pragma once

#include <ayana/module/Module.h>

#include <cmath>
#include <string>

namespace game_state {
inline int score = 0;
inline int lives = 3;
inline int level = 1;
} // namespace game_state

inline ayana::module::Vec3 operator+(ayana::module::Vec3 a, ayana::module::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline ayana::module::Vec3 operator-(ayana::module::Vec3 a, ayana::module::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline ayana::module::Vec3 operator*(ayana::module::Vec3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
inline ayana::module::Vec3 normalized(ayana::module::Vec3 v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length > 0.0f ? v * (1.0f / length) : v;
}
inline std::string str(bool b) { return b ? "true" : "false"; }
