#include "ayana/scene/Terrain3D.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

using math::mat4;
using math::vec2;
using math::vec3;

namespace {
float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); } // as Scene.cpp
} // namespace

render::TerrainShape terrainShape(const Terrain3D& t) {
    const float up = std::max(t.height, 0.0f), down = std::max(t.depth, 0.0f);
    return {.size = {std::max(t.size.x, 0.1f), std::max(up + down, 0.01f), std::max(t.size.y, 0.1f)}, .lowest = -down};
}

u32 wallsOf(const Terrain3D& t) {
    const auto it = std::ranges::find(t.layers, t.caveWalls, &TerrainLayer::name);
    const auto i = static_cast<usize>(it - t.layers.begin());
    return !t.caveWalls.empty() && i < std::min(t.layers.size(), assets::TerrainData::kLayers) ? static_cast<u32>(i) : 1;
}

render::TerrainLook terrainLook(const Terrain3D& t) {
    render::TerrainLook out;
    for (usize i = 0; i < std::min(t.layers.size(), out.layers.size()); ++i) {
        const TerrainLayer& l = t.layers[i];
        out.layers[i] = {.color = l.texture, .normal = l.normalMap, .tint = {srgbToLinear(l.color.x), srgbToLinear(l.color.y), srgbToLinear(l.color.z)},
                         .size = std::max(l.size, 0.01f), .roughness = std::clamp(l.roughness, 0.0f, 1.0f), .bump = std::max(l.bump, 0.0f)};
    }
    out.walls = wallsOf(t);
    out.soft = std::clamp(t.blend, 0.0f, 1.0f);
    out.uneven = std::clamp(t.variation, 0.0f, 1.0f);
    return out;
}

std::vector<assets::PlantRule> plantRules(const Foliage& f, const Terrain3D& t) {
    std::vector<assets::PlantRule> out;
    for (usize i = 0; i < std::min(f.kinds.size(), assets::kPlantKinds); ++i) {
        const PlantKind& k = f.kinds[i];
        assets::PlantRule r{.density = std::clamp(k.density, 0.0f, 100.0f), .steepest = k.maxSlope};
        for (usize l = 0; l < std::min(t.layers.size(), assets::TerrainData::kLayers) && r.layer < 0; ++l)
            if (!k.growsOn.empty() && t.layers[l].name == k.growsOn) r.layer = static_cast<i32>(l);
        const float size = std::max(k.size, 0.001f), by = std::clamp(k.variation, 0.0f, 1.0f);
        r.smallest = size * (1.0f - by * 0.7f), r.largest = size * (1.0f + by * 0.7f);
        out.push_back(r);
    }
    return out;
}

void Grounds::init(const assets::AssetDatabase* database) {
    m_database = database;
    m_entries.clear();
}

const assets::TerrainData* Grounds::get(const std::string& path) {
    const assets::AssetInfo* a = m_database && !path.empty() ? m_database->find(path) : nullptr;
    if (!a || a->type != assets::AssetType::Terrain) return nullptr;
    const auto [it, isNew] = m_entries.try_emplace(path);
    Entry& e = it->second;
    if (isNew || e.revision != a->revision) {
        e.revision = a->revision;
        std::string error;
        e.data = assets::readTerrain(readTextFile(m_database->absolutePath(a->path)).value_or(std::string()), error);
        if (!e.data) log::error("Terrain {}: {}", path, error);
    }
    return e.data ? &*e.data : nullptr;
}

std::optional<vec2> placeOn(const mat4& world, const Terrain3D& t, vec3 point) {
    const vec3 p = math::transformPoint(math::inverse(world), point), size = terrainShape(t).size;
    const vec2 place{p.x / size.x + 0.5f, p.z / size.z + 0.5f};
    if (!(place.x >= 0.0f && place.x <= 1.0f && place.y >= 0.0f && place.y <= 1.0f)) return std::nullopt;
    return place;
}

std::optional<vec3> groundAt(const mat4& world, const Terrain3D& t, const assets::TerrainData& data, vec3 point) {
    const std::optional<vec2> place = placeOn(world, t, point);
    if (!place) return std::nullopt;
    const render::TerrainShape shape = terrainShape(t);
    float up = data.heightAt(*place);
    if (!data.caves.empty() || !data.holes.empty()) { // in a cave, its floor
        const float step = 0.5f / static_cast<float>(std::max(data.caves.levels, 1u));
        float from = (math::transformPoint(math::inverse(world), point).y - shape.lowest) / shape.size.y + step;
        if (from < up && !data.solidAt(*place, from)) up = from;
        if (data.openAt(*place) || up == from) {
            if (data.caves.empty()) return std::nullopt; // a hole
            while (up > 0.0f && !data.solidAt(*place, up)) up -= step;
            if (up <= 0.0f) return std::nullopt;
            float above = up + step; // between the last two
            for (int i = 0; i < 10; ++i) (data.solidAt(*place, (up + above) * 0.5f) ? up : above) = (up + above) * 0.5f;
        }
    }
    return math::transformPoint(world, {(place->x - 0.5f) * shape.size.x, shape.lowest + up * shape.size.y, (place->y - 0.5f) * shape.size.z});
}

std::optional<float> hitGround(const mat4& world, const Terrain3D& t, const assets::TerrainData& data, vec3 origin, vec3 dir, vec3* normal) {
    // In the ground's own space, where the direction keeps its length, so distances are the world's.
    const mat4 inv = math::inverse(world);
    const vec3 o = math::transformPoint(inv, origin), d = math::transformDir(inv, dir);
    const render::TerrainShape shape = terrainShape(t);
    float from = 0.0f, to = 1e9f;
    const auto within = [&](float at, float along, float low, float high) {
        if (std::abs(along) < 1e-12f) return at >= low && at <= high;
        const float a = (low - at) / along, b = (high - at) / along;
        from = std::max(from, std::min(a, b)), to = std::min(to, std::max(a, b));
        return from <= to;
    };
    if (!within(o.x, d.x, -shape.size.x * 0.5f, shape.size.x * 0.5f) || !within(o.z, d.z, -shape.size.z * 0.5f, shape.size.z * 0.5f) ||
        !within(o.y, d.y, shape.lowest - 0.01f, shape.lowest + shape.size.y + 0.01f))
        return std::nullopt;
    const auto height = [&](float x, float z) { return shape.lowest + data.heightAt({x / shape.size.x + 0.5f, z / shape.size.z + 0.5f}) * shape.size.y; };
    const bool whole = data.caves.empty() && data.holes.empty();
    const auto above = [&](float s) { // less than 0 in the ground
        const vec3 p = o + d * s;
        const float over = p.y - height(p.x, p.z);
        if (whole || over > 0.0f) return over;
        return data.solidAt({p.x / shape.size.x + 0.5f, p.z / shape.size.z + 0.5f}, (p.y - shape.lowest) / shape.size.y) ? std::min(over, -1e-4f) : 1e-4f;
    };
    // Steps of half a square, and then closer between the two that it went through the ground.
    const float square = std::min(shape.size.x, shape.size.z) / static_cast<float>(data.points() - 1), flat = std::sqrt(d.x * d.x + d.z * d.z);
    const float along = whole ? flat : math::length(d); // straight down there may be a cave too
    const float step = std::max(along > 1e-9f ? square * 0.5f / along : to - from, (to - from) / 20000.0f);
    const float start = above(from);
    float before = from, last = start;
    for (float s = from; before < to; before = s) {
        s = std::min(s + step, to);
        const float now = above(s);
        if ((now <= 0.0f) != (start <= 0.0f) || (step >= to - from && last * now <= 0.0f)) {
            float a = before, b = s;
            for (int i = 0; i < 24; ++i) {
                const float mid = (a + b) * 0.5f;
                ((above(mid) <= 0.0f) != (start <= 0.0f) ? b : a) = mid;
            }
            if (normal) {
                const float x = o.x + d.x * b, z = o.z + d.z * b, e = square * 0.5f;
                const vec3 n = math::normalize(vec3{height(x - e, z) - height(x + e, z), 2.0f * e, height(x, z - e) - height(x, z + e)});
                *normal = math::normalize(vec3{math::dot(inv.cols[0].xyz(), n), math::dot(inv.cols[1].xyz(), n), math::dot(inv.cols[2].xyz(), n)});
            }
            return b;
        }
        last = now;
        if (s >= to) break;
    }
    return std::nullopt;
}

} // namespace ayana::scene
