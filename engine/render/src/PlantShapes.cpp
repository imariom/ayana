#include "ayana/render/PlantShapes.h"

#include <algorithm>
#include <cmath>

namespace ayana::render {

using namespace math;

namespace {
float random(u32 i, u32 what) { // 0 to 1
    u32 h = i * 374761393u + what * 668265263u + 97u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
}

struct Blade {
    float turn, away;   // where it stands
    float high, wide, lean;
    u32 steps;          // pairs of points under its tip
};

// Both of its sides as triangles of their own, with the same points: so both are lit as their normals say, which lean towards the sky as a whole meadow's surface does.
void add(MeshData& to, std::vector<u16>& indices, const Blade& b) {
    const vec3 out{std::cos(b.turn), 0.0f, std::sin(b.turn)}, side{-out.z, 0.0f, out.x};
    const vec3 foot = out * b.away;
    const auto first = static_cast<u16>(to.vertices.size());
    const vec3 normal = normalize(vec3{0, 1, 0} + out * 0.45f);
    for (u32 i = 0; i < b.steps; ++i) {
        const float up = static_cast<float>(i) / static_cast<float>(b.steps), half = b.wide * 0.5f * (1.0f - up * up * 0.6f);
        const vec3 at = foot + vec3{0, up * b.high, 0} + out * (b.lean * up * up);
        to.vertices.push_back({at - side * half, normal, {0.0f, 1.0f - up}});
        to.vertices.push_back({at + side * half, normal, {1.0f, 1.0f - up}});
    }
    to.vertices.push_back({foot + vec3{0, b.high, 0} + out * b.lean, normal, {0.5f, 0.0f}});
    const auto both = [&](u32 x, u32 y, u32 z) {
        for (const u32 k : {x, y, z, x, z, y}) indices.push_back(static_cast<u16>(first + k));
    };
    for (u32 i = 0; i + 1 < b.steps; ++i) both(i * 2, i * 2 + 1, i * 2 + 3), both(i * 2, i * 2 + 3, i * 2 + 2);
    const u32 last = (b.steps - 1) * 2;
    both(last, last + 1, last + 2);
}

// A tuft: fewer and wider blades with each level, so that a meadow stays as full.
void tuft(MeshData& to, u32 blades, float high, float wide, float spread, float lean) {
    struct Level {
        u32 blades, steps;
        float wide, error;
    };
    const Level levels[] = {{blades, 3, wide, 0.0f}, {std::max(blades * 5 / 9, 2u), 2, wide * 1.7f, 0.012f}, {std::max(blades / 3, 1u), 1, wide * 2.8f, 0.04f}};
    for (const Level& l : levels) {
        std::vector<u16> indices;
        for (u32 i = 0; i < l.blades; ++i) {
            const float turn = (static_cast<float>(i) + random(i, 1) * 0.8f) / static_cast<float>(l.blades) * kTwoPi;
            const float tall = i == 0 ? 1.0f : std::lerp(0.55f, 1.0f, random(i, 2)); // one reaches the top
            add(to, indices, {turn, spread * random(i, 3), high * tall, l.wide * std::lerp(0.8f, 1.2f, random(i, 4)), lean * std::lerp(0.5f, 1.2f, random(i, 5)), l.steps});
        }
        if (l.error == 0.0f) to.indices = std::move(indices);
        else to.levels.push_back({.indices = std::vector<u32>(indices.begin(), indices.end()), .error = l.error});
    }
}

// Petals around a middle, as a shallow bowl.
void head(MeshData& to) {
    const vec3 middle{0.0f, 0.93f, 0.0f};
    for (const u32 petals : {8u, 5u, 3u}) {
        std::vector<u16> indices;
        const auto first = static_cast<u16>(to.vertices.size());
        to.vertices.push_back({middle, {0, 1, 0}, {0.5f, 0.5f}});
        for (u32 i = 0; i < petals * 2; ++i) {
            const float a = static_cast<float>(i) / static_cast<float>(petals * 2) * kTwoPi, r = i % 2 ? 0.105f : 0.17f;
            const vec3 d{std::cos(a), 0.0f, std::sin(a)};
            to.vertices.push_back({middle + d * r + vec3{0, i % 2 ? 0.015f : 0.05f, 0}, normalize(vec3{0, 1, 0} + d * 0.4f), {0.5f + d.x * 0.5f, 0.5f + d.z * 0.5f}});
        }
        for (u32 i = 0; i < petals * 2; ++i) {
            const u32 a = 1 + i, b = 1 + (i + 1) % (petals * 2);
            for (const u32 k : {0u, b, a, 0u, a, b}) indices.push_back(static_cast<u16>(first + k));
        }
        if (petals == 8) to.indices = std::move(indices);
        else to.levels.push_back({.indices = std::vector<u32>(indices.begin(), indices.end()), .error = petals == 5 ? 0.012f : 0.04f});
    }
}
} // namespace

std::vector<MeshData> plantShape(PlantShape shape) {
    std::vector<MeshData> parts(shape == PlantShape::Flower ? 2 : 1);
    if (shape == PlantShape::Grass) {
        tuft(parts[0], 13, 1.0f, 0.075f, 0.34f, 0.42f);
        return parts;
    }
    tuft(parts[0], 5, 0.45f, 0.09f, 0.05f, 0.3f);
    // The stem, in every level.
    std::vector<u16> stem;
    add(parts[0], stem, {0.7f, 0.0f, 0.95f, 0.035f, 0.0f, 2});
    parts[0].indices.insert(parts[0].indices.end(), stem.begin(), stem.end());
    for (assets::ModelLevel& l : parts[0].levels) l.indices.insert(l.indices.end(), stem.begin(), stem.end());
    head(parts[1]);
    return parts;
}

} // namespace ayana::render
