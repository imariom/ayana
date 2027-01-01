#include "ayana/assets/Planting.h"

#include <algorithm>
#include <cmath>

namespace ayana::assets {

using namespace math;

namespace {
// Numbers from 0 to 1 that only depend on where they're asked for (SplitMix64).
struct Chance {
    u64 state;
    float next() {
        u64 z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return static_cast<float>((z ^ (z >> 31)) >> 40) / 16777216.0f;
    }
};

// Between the four points around a place: `of` gives a point's.
template <typename F>
float between(const TerrainData& t, vec2 place, F of) {
    const float most = static_cast<float>(t.points() - 1), x = std::clamp(place.x, 0.0f, 1.0f) * most, z = std::clamp(place.y, 0.0f, 1.0f) * most;
    const u32 i = std::min(static_cast<u32>(x), t.points() - 2), j = std::min(static_cast<u32>(z), t.points() - 2);
    const float u = x - static_cast<float>(i), v = z - static_cast<float>(j);
    return std::lerp(std::lerp(of(t.at(i, j)), of(t.at(i + 1, j)), u), std::lerp(of(t.at(i, j + 1)), of(t.at(i + 1, j + 1)), u), v);
}
} // namespace

u64 mostPlants(vec3 size, std::span<const PlantRule> rules) {
    double sum = 0.0;
    for (const PlantRule& r : rules) sum += static_cast<double>(std::max(r.density, 0.0f)) * size.x * size.z;
    return static_cast<u64>(std::min(sum, 1e15));
}

std::vector<Plant> growPlants(const TerrainData& t, vec3 size, float lowest, std::span<const PlantRule> rules, u32 seed, u32 cx, u32 cz) {
    std::vector<Plant> out;
    if (!(size.x > 0.0f) || !(size.z > 0.0f) || cx >= t.chunks || cz >= t.chunks) return out;
    const float chunks = static_cast<float>(t.chunks), width = size.x / chunks, depth = size.z / chunks, step = 0.5f / static_cast<float>(t.points() - 1);
    for (usize k = 0; k < std::min(rules.size(), kPlantKinds); ++k) {
        const PlantRule& r = rules[k];
        if (!(r.density > 0.0f) || !std::isfinite(r.density)) continue;
        // One try in each cell of a grid, somewhere in it: no two in one place, and no rows either.
        const float a = std::sqrt(std::min(r.density, 400.0f));
        const auto across = static_cast<u32>(std::ceil(width * a)), down = static_cast<u32>(std::ceil(depth * a));
        const float often = std::min(r.density * width * depth / (static_cast<float>(across) * static_cast<float>(down)), 1.0f);
        const float flattest = std::cos(radians(std::clamp(r.steepest, 0.0f, 90.0f)));
        for (u32 z = 0; z < down; ++z)
            for (u32 x = 0; x < across; ++x) {
                Chance chance{(u64{seed} << 40) ^ (u64{k} << 36) ^ (u64{cz} << 30) ^ (u64{cx} << 24) ^ (u64{z} << 12) ^ x};
                chance.next();
                const vec2 place{(static_cast<float>(cx) + (static_cast<float>(x) + chance.next()) / static_cast<float>(across)) / chunks,
                                 (static_cast<float>(cz) + (static_cast<float>(z) + chance.next()) / static_cast<float>(down)) / chunks};
                const float luck = chance.next(), big = chance.next(), turn = chance.next(), shade = chance.next(), when = chance.next();
                const float grows = r.layer < 0 ? 0.0f : between(t, place, [&](usize i) { return static_cast<float>(t.layers[i][static_cast<usize>(r.layer) % TerrainData::kLayers]) / 255.0f; });
                float amount = grows;
                if (!t.plants.empty()) { // below the middle the brush took some away, above it put more there
                    const float painted = between(t, place, [&](usize i) { return static_cast<float>(t.plants[i][k]); });
                    amount = painted <= 128.0f ? grows * painted / 128.0f : std::lerp(grows, 1.0f, (painted - 128.0f) / 127.0f);
                }
                if (luck >= amount * often || t.openAt(place)) continue;
                const float east = (t.heightAt({place.x + step, place.y}) - t.heightAt({place.x - step, place.y})) * size.y / (2.0f * step * size.x);
                const float south = (t.heightAt({place.x, place.y + step}) - t.heightAt({place.x, place.y - step})) * size.y / (2.0f * step * size.z);
                const vec3 up = normalize(vec3{-east, 1.0f, -south});
                if (up.y < flattest) continue;
                out.push_back({.at = {(place.x - 0.5f) * size.x, lowest + t.heightAt(place) * size.y, (place.y - 0.5f) * size.z},
                               .size = std::max(std::lerp(r.smallest, r.largest, big), 0.001f),
                               .turn = turn * kTwoPi,
                               .slope = {up.x, up.z},
                               .kind = static_cast<u32>(k) | static_cast<u32>(shade * 255.0f) << 8 | static_cast<u32>(when * 65535.0f) << 16});
            }
    }
    return out;
}

} // namespace ayana::assets
