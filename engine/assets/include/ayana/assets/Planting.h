#pragma once

#include "ayana/assets/Terrain.h"

#include <span>
#include <vector>

// Where a landscape's plants stand (TODO 5.17, D-368): worked out from the ground, what's painted on it and a seed, the same each time.
namespace ayana::assets {

// Mirrors Plant in shaders/foliage.slangh.
struct Plant {
    math::vec3 at{};     // from the middle of the ground
    float size = 1.0f;
    float turn = 0.0f;   // around its stem, in radians
    math::vec2 slope{};  // the x and z of the ground's normal there
    u32 kind = 0;        // the lowest 8 bits; then 8 for its shade, and 16 for when it sways
    bool operator==(const Plant&) const = default;
};
static_assert(sizeof(Plant) == 32);

struct PlantRule {
    i32 layer = -1;          // of the ground, that it grows on by itself; -1: only where it's painted
    float density = 1.0f;    // to a square unit, where there's most
    float smallest = 0.8f, largest = 1.2f;
    float steepest = 40.0f;  // degrees
    bool operator==(const PlantRule&) const = default;
};

inline constexpr usize kPlantKinds = TerrainData::kLayers; // as many as a ground has places to paint them

// Those of one chunk. `size`: the ground's, y from its lowest to its highest, which is `lowest` from the object.
std::vector<Plant> growPlants(const TerrainData& t, math::vec3 size, float lowest, std::span<const PlantRule> rules, u32 seed, u32 cx, u32 cz);
// About how many there would be on all of it.
u64 mostPlants(math::vec3 size, std::span<const PlantRule> rules);

} // namespace ayana::assets
