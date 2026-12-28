#pragma once

// Levels made by rules (TODO 6.7, D-380): a grid of marks, one character each, that rooms, caves, noise and rules write into, and that is
// then laid onto a Tilemap. The same seed gives the same plan on every platform: there's no floating-point arithmetic in what decides.

#include "ayana/core/Types.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::scene {

// Numbers that are the same everywhere for a seed.
class PlanRandom {
public:
    explicit PlanRandom(u64 seed = 0);
    u64 next();
    i32 whole(i32 lowest, i32 highest);              // both included, in any order
    bool chance(float of) { return part() < of; }    // 1: always, 0: never
    float part() { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); } // from 0 to just under 1

private:
    u64 m_state;
};

// Smooth noise from 0 to 1 at a point, 0.5 on average. `size`: how far apart its hills are; `detail`: layers, each twice as fine and half as strong.
float planNoise(double x, double y, i32 seed, float size, i32 detail);

struct PlanRoom {
    i32 x = 0, y = 0, width = 0, height = 0; // its first cell is the bottom left one
};
using PlanCell = std::pair<i32, i32>;

class LevelPlan {
public:
    static constexpr char kSolid = '#', kFloor = '.', kCorridor = ',';
    static constexpr i32 kMostCells = 1 << 20;

    LevelPlan() = default;
    LevelPlan(i32 width, i32 height, i32 seed, char fill = kSolid);

    i32 width() const { return m_width; }
    i32 height() const { return m_height; }
    bool inside(i32 x, i32 y) const { return x >= 0 && y >= 0 && x < m_width && y < m_height; }
    char get(i32 x, i32 y) const { return inside(x, y) ? m_cells[at(x, y)] : kSolid; } // y up, as on a Tilemap
    void set(i32 x, i32 y, char mark) {
        if (inside(x, y)) m_cells[at(x, y)] = mark;
    }
    PlanRandom& random() { return m_random; }
    const std::vector<PlanRoom>& rooms() const { return m_rooms; }

    // Rooms that don't touch, each `smallest` to `largest` cells wide and high, with corridors to the ones near them. Every room can be reached.
    // `loops`: how many corridors more, for ways around; a part of the rooms. How many rooms fitted.
    i32 makeRooms(i32 most, i32 smallest, i32 largest, i32 corridor, float loops);
    // Caves: `open` of the cells at random, then `smooth` rounds in which each cell becomes what most of those around it are.
    void makeCaves(float open, i32 smooth);
    // `mark` where the noise is at least `above`; with `over`, only on cells that have that mark.
    void makeNoise(char mark, float above, float size, i32 detail, std::optional<char> over);
    // Joins the parts that no way goes between, by short ways through what's solid. Parts of fewer than `smallest` cells are filled up
    // instead. How many ways it dug.
    i32 connect(char mark, i32 smallest);

    // Rules as small pictures, "/" or a new line between their rows, the top one first. Wherever `find` is, turned any way with `turn`, it
    // becomes `put`: `chance` of them, and at most `most` (0: all). '?' in `find` is any mark, and in `put` leaves what's there. A cell is changed
    // once in a call. How many were changed; nothing and an `error` for pictures of different sizes.
    i32 replace(std::string_view find, std::string_view put, float chance, i32 most, bool turn, std::string* error = nullptr);
    // A picture put with its bottom left at a cell; '?' leaves what's there.
    void write(i32 x, i32 y, std::string_view picture);
    std::string text() const; // all of it, the top row first

    i32 count(char mark) const;
    std::optional<PlanCell> pick(char mark);                          // a cell with it, by chance
    std::optional<PlanCell> farthest(i32 x, i32 y, char mark) const;  // the one with it that's the longest walk away

    static bool solid(char mark) { return mark == kSolid || mark == ' '; } // what no way goes through

private:
    usize at(i32 x, i32 y) const { return static_cast<usize>(y) * static_cast<usize>(m_width) + static_cast<usize>(x); }
    void carve(i32 x, i32 y, i32 wide, char mark);
    std::vector<i32> steps(const std::vector<PlanCell>& from) const; // to each cell, from side to side; -1: no way

    i32 m_width = 0, m_height = 0;
    std::vector<char> m_cells; // row by row from the bottom
    std::vector<PlanRoom> m_rooms;
    PlanRandom m_random;
};

} // namespace ayana::scene
