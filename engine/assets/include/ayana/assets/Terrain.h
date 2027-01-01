#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A landscape's ground (TODO 5.16, D-367): a .terrain file. A square of points, each with a height and how much of each of eight layers lies there; holes in it, and caves
// dug into it (TODO 9.16, D-468).
namespace ayana::assets {

struct TerrainData {
    static constexpr u32 kChunk = 64;  // squares along a side of a chunk, which is drawn, simplified and left out as one
    static constexpr u32 kMost = 32;   // chunks along a side
    static constexpr usize kLayers = 8, kPlants = 4;
    using Weights = std::array<u8, kLayers>; // they add up to 255
    using Grown = std::array<u8, kPlants>;

    u32 chunks = 4;              // along a side
    std::vector<u16> heights;    // 0 the lowest, 65535 the highest; row by row, x along a row and z from row to row
    std::vector<Weights> layers; // as many
    // What the brush did to each of four kinds of plants (D-368): 128 nothing, so that they grow as their rules say; 0 none grow, 255 as many as can be. Empty: 128 everywhere.
    std::vector<Grown> plants;
    // Points that there's no ground at: the squares around one are open. Empty: none.
    std::vector<u8> holes;
    // Caves: how far from being dug out each place is, at the points of a grid as fine as the ground's, `levels` steps high. Kept in blocks; where there's none, nothing was dug.
    struct Caves {
        static constexpr u32 kBlock = 16;
        static constexpr u32 kMostLevels = 4096;
        static constexpr float kReach = 2.0f; // steps: further than this from a cave is as far as can be
        using Block = std::array<u8, kBlock * kBlock * kBlock>; // 128 on a wall, more in the rock; x, then z, then up
        u32 levels = 0;
        std::map<std::array<u16, 3>, Block> blocks; // by x, up, z
        bool empty() const { return blocks.empty(); }
        float at(i32 x, i32 up, i32 z) const; // in steps: less than 0 in a cave
        float between(math::vec3 steps) const; // at any place
        bool operator==(const Caves&) const = default;
    } caves;

    static TerrainData flat(u32 chunks, float height); // `height`: 0 to 1
    u32 points() const { return chunks * kChunk + 1; }
    usize at(u32 x, u32 z) const { return static_cast<usize>(z) * points() + x; }
    float height(u32 x, u32 z) const { return static_cast<float>(heights[at(x, z)]) / 65535.0f; }
    // At any place, 0 to 1 along each side, as its triangles are drawn; outside: at its edge.
    float heightAt(math::vec2 place) const;
    // Whether there's no ground there: a hole, or a cave that comes out.
    bool openAt(math::vec2 place) const;
    // Whether a place is rock or earth, `up` from 0, the lowest, to 1.
    bool solidAt(math::vec2 place, float up) const;
    // The layer there's most of.
    u32 layerAt(math::vec2 place) const;
};

// A rectangle of points that changed: from..to, `to` left out.
struct TerrainArea {
    u32 x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    bool empty() const { return x0 >= x1 || z0 >= z1; }
    void add(const TerrainArea& other);
};

// One dab of a brush. Sizes and places are parts of a side: 0 to 1.
struct TerrainBrush {
    enum class Kind : u8 { Raise, Lower, Smooth, Flatten, Paint, Plant, Clear, Hole, Close } kind = Kind::Raise;
    math::vec2 place{};
    float radius = 0.05f;
    float stretch = 1.0f;  // its radius from row to row, times this: round on a ground that isn't square
    float soft = 0.7f;     // how much of the radius its edge takes
    float amount = 0.01f;  // Raise and Lower: of the whole height; the others: how far to the goal, 0 to 1
    float goal = 0.0f;     // Flatten: the height
    u32 layer = 0;         // Paint; and which kind of plant: Plant, Clear
};
TerrainArea dab(TerrainData& t, const TerrainBrush& brush);

inline u8 caveByte(float steps) { return static_cast<u8>(std::lround(std::clamp(128.0f + steps * (127.0f / TerrainData::Caves::kReach), 0.0f, 255.0f))); } // as its grid keeps it

// Digs a ball out of the ground, or fills it with rock again.
struct TerrainDig {
    math::vec3 place{};      // 0 to 1 along each side, and up from the lowest
    float radius = 3.0f;     // in squares
    float rough = 0.25f;     // how uneven its walls are
    bool fill = false;
};
// `aspect`: how high the ground can go for each unit of a side; it says how fine the first cave's grid is upwards.
TerrainArea dig(TerrainData& t, const TerrainDig& ball, float aspect);

// What the squares of a ground are, where it isn't only hills.
enum class TerrainSquare : u8 { Ground, Cut, Open, Left, Right }; // Cut: a cave comes near or through, and its ground is in caveMesh(). Open: none. Left,
                                                                  // Right: only that triangle, the one with the point (0, 1) or the one with (1, 0)
// Those of a chunk, row by row; empty: all are Ground.
std::vector<TerrainSquare> squaresOf(const TerrainData& t, u32 cx, u32 cz);
// Which points of a whole ground have a square around them that isn't Ground, row by row; empty: none. Jolt's height fields leave out the triangles with one of them, as
// squaresOf() says for holes.
std::vector<u8> pointsLeftOut(const TerrainData& t);

// A chunk's cave walls, and its ground in the squares that are Cut, which fits that of the others exactly.
struct CaveMesh {
    struct Corner {
        math::vec3 position, normal; // from the object
        math::vec2 uv;               // of the ground, 0 to 1; of a wall: 2 to 3, the darker the deeper, and 0
    };
    std::vector<Corner> corners;
    std::vector<u32> indices;
};
CaveMesh caveMesh(const TerrainData& t, math::vec3 size, float lowest, u32 cx, u32 cz);

// Hills and valleys all over it, `rough` 0 to 1, with layers by steepness and height: 0 on the flat, 1 on slopes, 2 on the heights, 3 low down.
struct TerrainHills {
    u32 seed = 1;
    float size = 0.35f;   // of the largest, as a part of a side
    float height = 0.6f;  // from the lowest to the highest
    float floor = 0.1f;   // the lowest
    float rough = 0.5f;
    float ridges = 0.4f;  // 0 round hills, 1 sharp mountains
};
void makeHills(TerrainData& t, const TerrainHills& hills);
// The layers alone, by how steep and high it is. `aspect`: how high it can go for each unit of a side.
void layersByShape(TerrainData& t, float aspect);
// Heights from a grey picture's rows of numbers from 0 to 1, stretched over it.
void heightsFrom(TerrainData& t, std::span<const float> grey, u32 width, u32 height);

// And from a picture file, PNG with 16 bits a color best: with 8 the slopes have steps. False if it can't be read.
bool heightsFromPicture(TerrainData& t, std::string_view file);
// The same ground with more points, or fewer.
TerrainData resized(const TerrainData& t, u32 chunks);

std::string writeTerrain(const TerrainData& t);
std::optional<TerrainData> readTerrain(std::string_view file, std::string& error);

} // namespace ayana::assets
