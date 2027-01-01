// GameState.h: what Garden and both Pips share, and a little vector maths. Lua keeps it in game.state. The same as
// GameState.cs in C#.
#pragma once

#include <ayana/module/Module.h>

#include <array>
#include <cmath>

namespace game_state {
inline bool playing = false, two = false; // is a round on, and has a second player joined
inline int winner = -1;                   // 0 or 1, and -1 for a draw
inline std::array<int, 2> carried{};      // berries on each one's head
inline std::array<bool, 2> bumping{};
} // namespace game_state

inline ayana::module::Vec3 operator+(ayana::module::Vec3 a, ayana::module::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline ayana::module::Vec3 operator-(ayana::module::Vec3 a, ayana::module::Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline ayana::module::Vec3 operator*(ayana::module::Vec3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
inline float length(ayana::module::Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
inline float flat(ayana::module::Vec3 a, ayana::module::Vec3 b) { return length({a.x - b.x, 0, a.z - b.z}); } // seen from above
