#include "ayana/render/TerrainCache.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"

#include <algorithm>
#include <cmath>

namespace ayana::render {

using assets::TerrainArea;
using assets::TerrainData;
using math::vec3;

MeshData terrainChunk(const TerrainData& t, const TerrainShape& shape, u32 cx, u32 cz) {
    constexpr u32 kSide = TerrainData::kChunk + 1;
    const u32 n = t.points(), x0 = cx * TerrainData::kChunk, z0 = cz * TerrainData::kChunk;
    const float most = static_cast<float>(n - 1), dx = shape.size.x / most, dz = shape.size.z / most;
    const auto height = [&](u32 x, u32 z) { return shape.lowest + t.height(x, z) * shape.size.y; };
    MeshData out;
    out.vertices.reserve(kSide * kSide + kSide * 4);
    for (u32 z = z0; z < z0 + kSide; ++z)
        for (u32 x = x0; x < x0 + kSide; ++x) {
            const u32 l = x > 0 ? x - 1 : 0, r = std::min(x + 1, n - 1), b = z > 0 ? z - 1 : 0, f = std::min(z + 1, n - 1);
            const vec3 normal{(height(l, z) - height(r, z)) / (static_cast<float>(r - l) * dx), 1.0f, (height(x, b) - height(x, f)) / (static_cast<float>(f - b) * dz)};
            const float u = static_cast<float>(x) / most, v = static_cast<float>(z) / most;
            out.vertices.push_back({{(u - 0.5f) * shape.size.x, height(x, z), (v - 0.5f) * shape.size.z}, math::normalize(normal), {u, v}});
        }
    const auto at = [](u32 x, u32 z) { return static_cast<u16>(z * kSide + x); };
    const std::vector<assets::TerrainSquare> squares = assets::squaresOf(t, cx, cz);
    const auto surface = [&](u32 step, auto& to) {
        for (u32 z = 0; z < TerrainData::kChunk; z += step)
            for (u32 x = 0; x < TerrainData::kChunk; x += step) { // split as TerrainData::heightAt says
                using enum assets::TerrainSquare;
                const assets::TerrainSquare kind = squares.empty() ? Ground : squares[static_cast<usize>(z) * TerrainData::kChunk + x];
                const u16 a = at(x, z), b = at(x + step, z), c = at(x, z + step), d = at(x + step, z + step);
                if (kind == Ground || kind == Left)
                    for (const u16 i : {a, c, d}) to.push_back(i);
                if (kind == Ground || kind == Right)
                    for (const u16 i : {a, d, b}) to.push_back(i);
            }
    };
    // How far each simpler version is from the ground, at its points.
    std::vector<float> errors;
    float worst = 0.0f;
    for (u32 step = 2; step <= TerrainData::kChunk / 4; step *= 2) {
        const float part = 1.0f / static_cast<float>(step);
        for (u32 z = 0; z < TerrainData::kChunk; z += step)
            for (u32 x = 0; x < TerrainData::kChunk; x += step) {
                const float a = out.vertices[at(x, z)].position.y, b = out.vertices[at(x + step, z)].position.y, c = out.vertices[at(x, z + step)].position.y, d = out.vertices[at(x + step, z + step)].position.y;
                for (u32 j = 0; j <= step; ++j)
                    for (u32 i = 0; i <= step; ++i) {
                        const float u = static_cast<float>(i) * part, v = static_cast<float>(j) * part;
                        const float flat = u > v ? a + (b - a) * u + (d - b) * v : a + (d - c) * u + (c - a) * v;
                        worst = std::max(worst, std::abs(flat - out.vertices[at(x + i, z + j)].position.y));
                    }
            }
        errors.push_back(worst);
    }
    // The skirts: each side's points once more, lower by more than any version is off.
    const float drop = std::max(worst * 1.5f, std::max(dx, dz) * 0.25f);
    const u32 below = static_cast<u32>(out.vertices.size());
    constexpr u32 kEnd = TerrainData::kChunk;
    const auto along = [&](u32 side, u32 i) { return side == 0 ? at(i, 0) : side == 1 ? at(kEnd, i) : side == 2 ? at(kEnd - i, kEnd) : at(0, kEnd - i); };
    for (u32 side = 0; side < 4; ++side)
        for (u32 i = 0; i < kSide; ++i) {
            Vertex v = out.vertices[along(side, i)];
            float down = drop;
            if (!t.caves.empty()) { // not into a cave below (D-468)
                const u32 k = along(side, i), x = x0 + k % kSide, z = z0 + k / kSide;
                const float levels = static_cast<float>(t.caves.levels), step = shape.size.y / levels, top = t.height(x, z) * levels;
                down = 0.0f;
                for (i32 y = static_cast<i32>(std::floor(top)); down < drop && t.caves.at(static_cast<i32>(x), y, static_cast<i32>(z)) > 0.75f; --y) down = (top - static_cast<float>(y)) * step;
                down = std::min(down, drop);
            }
            v.position.y -= down;
            out.vertices.push_back(v);
        }
    const auto skirts = [&](u32 step, auto& to) {
        for (u32 side = 0; side < 4; ++side)
            for (u32 i = 0; i < kEnd; i += step) {
                if (!squares.empty()) { // where the ground is cut, its other side is as fine
                    const u32 k = std::min(i, kEnd - 1), x = side == 0 ? k : side == 1 ? kEnd - 1 : side == 2 ? kEnd - 1 - k : 0, z = side == 0 ? 0 : side == 1 ? k : side == 2 ? kEnd - 1 : kEnd - 1 - k;
                    if (squares[static_cast<usize>(z) * kEnd + x] != assets::TerrainSquare::Ground) continue;
                }
                const u16 a = along(side, i), b = along(side, i + step);
                const u16 c = static_cast<u16>(below + side * kSide + i), d = static_cast<u16>(below + side * kSide + i + step);
                for (const u16 k : {a, b, d, a, d, c}) to.push_back(k);
            }
    };
    surface(1, out.indices);
    skirts(1, out.indices);
    for (u32 step = 2, k = 0; squares.empty() && k < errors.size(); step *= 2, ++k) {
        assets::ModelLevel level{.indices = {}, .error = std::max(errors[k], 1e-4f)};
        surface(step, level.indices);
        skirts(step, level.indices);
        out.levels.push_back(std::move(level));
    }
    return out;
}

std::vector<MeshData> terrainCaves(const TerrainData& t, const TerrainShape& shape, u32 cx, u32 cz) {
    const assets::CaveMesh caves = assets::caveMesh(t, shape.size, shape.lowest, cx, cz);
    std::vector<MeshData> out;
    constexpr usize kMost = 65000;
    std::vector<u32> at(caves.corners.size(), ~0u); // in the last piece
    for (usize i = 0; i + 2 < caves.indices.size(); i += 3) {
        if (out.empty() || out.back().vertices.size() + 3 > kMost) {
            out.emplace_back();
            std::ranges::fill(at, ~0u);
        }
        MeshData& m = out.back();
        for (usize k = 0; k < 3; ++k) {
            const u32 from = caves.indices[i + k];
            if (at[from] == ~0u) {
                at[from] = static_cast<u32>(m.vertices.size());
                const assets::CaveMesh::Corner& c = caves.corners[from];
                m.vertices.push_back({c.position, c.normal, c.uv});
            }
            m.indices.push_back(static_cast<u16>(at[from]));
        }
    }
    return out;
}

void TerrainCache::make(CachedTerrain& t, usize i) {
    const u32 cx = static_cast<u32>(i) % t.data->chunks, cz = static_cast<u32>(i) / t.data->chunks;
    t.chunks[i].mesh = terrainChunk(*t.data, t.shape, cx, cz);
    ++t.chunks[i].revision;
    std::vector<MeshData> caves = terrainCaves(*t.data, t.shape, cx, cz);
    std::vector<CachedTerrain::Chunk>& there = t.caves[i];
    while (there.size() < caves.size()) there.push_back({.mesh = {}, .key = m_nextKey++ | 0x7E00000000000000ull});
    there.resize(caves.size());
    for (usize k = 0; k < caves.size(); ++k) there[k].mesh = std::move(caves[k]), ++there[k].revision;
}

void TerrainCache::init(rhi::Device* device, const assets::AssetDatabase& database, MaterialCache& materials) {
    m_device = device;
    m_database = &database;
    m_materials = &materials;
}

void TerrainCache::forget(CachedTerrain& t) {
    if (t.layers && m_device) m_device->destroy(t.layers);
    t.layers = {};
}

void TerrainCache::shutdown() {
    for (auto& [key, t] : m_terrains) forget(t);
    m_terrains.clear();
    m_plants.clear();
    m_data.clear();
    m_device = nullptr;
}

std::shared_ptr<TerrainData> TerrainCache::data(std::string_view path) {
    if (!m_database || path.empty()) return nullptr;
    if (const auto it = m_data.find(path); it != m_data.end()) return it->second;
    std::shared_ptr<TerrainData>& out = m_data[std::string(path)];
    std::string error = "it isn't in the project";
    if (const assets::AssetInfo* a = m_database->find(path); a && a->type == assets::AssetType::Terrain)
        if (std::optional<TerrainData> t = assets::readTerrain(readTextFile(m_database->absolutePath(a->path)).value_or(std::string()), error)) out = std::make_shared<TerrainData>(std::move(*t));
    if (!out) log::error("Terrain {}: {}", path, error);
    return out;
}

const CachedTerrain* TerrainCache::get(u64 who, std::string_view path, const TerrainShape& shape, const TerrainLook& look) {
    const std::shared_ptr<TerrainData> data = this->data(path);
    if (!data || !m_device) return nullptr;
    const u64 now = m_device->frameNumber();
    std::erase_if(m_terrains, [&](auto& entry) { // gone, or showing another file
        if (now - entry.second.used < 120 || entry.second.used > now) return false;
        forget(entry.second);
        return true;
    });
    auto [it, isNew] = m_terrains.try_emplace({who, std::string(path)});
    CachedTerrain& t = it->second;
    t.used = now;
    if (t.data != data || t.shape != shape || t.chunks.size() != static_cast<usize>(data->chunks) * data->chunks) {
        AYANA_PROFILE_SCOPE_IN(Render, "Make a terrain's meshes");
        const usize count = static_cast<usize>(data->chunks) * data->chunks;
        if (t.chunks.size() != count) {
            t.chunks.assign(count, {});
            t.caves.assign(count, {});
            for (CachedTerrain::Chunk& c : t.chunks) c.key = m_nextKey++ | 0x7E00000000000000ull; // apart from a broken object's
        }
        t.painted = t.painted && t.data == data;
        t.data = data;
        t.shape = shape;
        for (usize i = 0; i < count; ++i) make(t, i);
    }
    const bool last = look.walls >= 4 && !data->caves.empty(); // the caves show one of the last four
    if (!t.painted || (last && !t.eight)) {
        if (t.layers) m_device->destroy(t.layers);
        // Four to a picture; the other four, where any were painted, below the first.
        t.eight = std::ranges::any_of(data->layers, [](const TerrainData::Weights& w) { return (w[4] | w[5] | w[6] | w[7]) != 0; }) || last;
        std::vector<std::array<u8, 4>> pixels(data->layers.size() * (t.eight ? 2 : 1));
        for (usize i = 0; i < data->layers.size(); ++i) {
            const TerrainData::Weights& w = data->layers[i];
            pixels[i] = {w[0], w[1], w[2], w[3]};
            if (t.eight) pixels[data->layers.size() + i] = {w[4], w[5], w[6], w[7]};
        }
        t.layers = m_device->createTexture({.width = data->points(), .height = data->points() * (t.eight ? 2 : 1), .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled,
                                            .initialData = pixels.data(), .debugName = "Terrain layers"});
        t.painted = true;
        isNew = true;
    }
    t.look = look;
    m_materials->terrain(t);
    return &t;
}

const GrownPlants* TerrainCache::plants(u64 who, std::string_view path, const TerrainShape& shape, std::span<const assets::PlantRule> rules, u32 seed) {
    const std::shared_ptr<TerrainData> data = this->data(path);
    if (!data || !m_device) return nullptr;
    const u64 now = m_device->frameNumber();
    std::erase_if(m_plants, [&](const auto& entry) { return now - entry.second.used >= 120 && entry.second.used <= now; });
    GrownPlants& g = m_plants[{who, std::string(path)}];
    g.used = now;
    const usize count = static_cast<usize>(data->chunks) * data->chunks;
    if (g.data != data || g.shape != shape || g.seed != seed || g.chunks.size() != count || !std::ranges::equal(g.rules, rules)) {
        g.data = data;
        g.shape = shape;
        g.rules.assign(rules.begin(), rules.end());
        g.seed = seed;
        g.chunks.resize(count);
        g.stale.assign(count, true);
    }
    if (std::ranges::none_of(g.stale, [](bool s) { return s; })) return &g;
    AYANA_PROFILE_SCOPE_IN(Render, "Grow plants");
    std::vector<assets::PlantRule> use = g.rules;
    if (const u64 most = assets::mostPlants(shape.size, use); most > kMostPlants) {
        if (!std::exchange(m_saidMany, true)) log::warn("Foliage on {}: up to {} plants are too many. They're thinned out to {}", path, most, kMostPlants);
        for (assets::PlantRule& r : use) r.density *= static_cast<float>(static_cast<double>(kMostPlants) / static_cast<double>(most));
    }
    auto all = std::make_shared<std::vector<assets::Plant>>();
    for (usize i = 0; i < count; ++i) {
        if (g.stale[i]) g.chunks[i] = assets::growPlants(*data, shape.size, shape.lowest, use, seed, static_cast<u32>(i) % data->chunks, static_cast<u32>(i) / data->chunks);
        g.stale[i] = false;
        all->insert(all->end(), g.chunks[i].begin(), g.chunks[i].end());
    }
    if (all->size() > kMostPlants) all->resize(kMostPlants); // the shaders' numbers end near there
    g.all = std::move(all);
    g.revision = m_nextRevision++;
    return &g;
}

void TerrainCache::changed(std::string_view path, const TerrainArea& area, What what) {
    if (area.empty()) return;
    // Calls `f` with the numbers of the chunks it touches. A point further each way: the normals of those beside it change too.
    const auto touched = [&](const TerrainData& data, auto f) {
        const u32 most = data.chunks - 1;
        const auto first = [](u32 p) { return p > 1 ? (p - 2) / TerrainData::kChunk : 0u; }; // a point on a border belongs to both chunks
        for (u32 z = first(area.z0); z <= std::min(area.z1 / TerrainData::kChunk, most); ++z)
            for (u32 x = first(area.x0); x <= std::min(area.x1 / TerrainData::kChunk, most); ++x) f(x, z, static_cast<usize>(z) * data.chunks + x);
    };
    for (auto& [key, g] : m_plants) // any change may move them, or change where they grow
        if (key.second == path && g.data) touched(*g.data, [&](u32, u32, usize i) { g.stale[i] = true; });
    for (auto& [key, t] : m_terrains) {
        if (key.second != path || !t.data) continue;
        if (what == What::Layers) t.painted = false;
        if (what == What::Heights)
            touched(*t.data, [&](u32, u32, usize i) { make(t, i); });
    }
}

void TerrainCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        if (c.type != assets::AssetType::Terrain) continue;
        const std::string& was = c.kind == assets::AssetChange::Kind::Moved ? c.from : c.path;
        const auto it = m_data.find(was);
        if (it == m_data.end()) continue;
        std::string error;
        std::optional<TerrainData> now;
        if (c.kind == assets::AssetChange::Kind::Modified) now = assets::readTerrain(readTextFile(m_database->absolutePath(c.path)).value_or(std::string()), error);
        if (!now || !it->second || now->chunks != it->second->chunks) {
            m_data.erase(it); // read again when it's asked for
            continue;
        }
        // The same size: only what differs is made again. After a brush's stroke, which was shown already, that's nothing.
        TerrainArea heights, layers, plants;
        const std::vector<TerrainData::Grown> none(now->plants.size() != it->second->plants.size() ? now->heights.size() : 0, {128, 128, 128, 128});
        const u32 n = now->points();
        for (u32 z = 0; z < n; ++z) {
            const auto differs = [&](const auto& a, const auto& b, TerrainArea& area) {
                const auto row = static_cast<std::ptrdiff_t>(static_cast<usize>(z) * n), end = row + static_cast<std::ptrdiff_t>(n);
                const auto [first, other] = std::mismatch(a.begin() + row, a.begin() + end, b.begin() + row);
                if (first != a.begin() + end) area.add({0, z, n, z + 1});
            };
            differs(now->heights, it->second->heights, heights);
            differs(now->layers, it->second->layers, layers);
            const auto& a = now->plants.empty() ? none : now->plants;
            const auto& b = it->second->plants.empty() ? none : it->second->plants;
            if (!a.empty() && !b.empty()) differs(a, b, plants);
        }
        if (now->holes != it->second->holes || now->caves != it->second->caves) heights = {0, 0, n, n};
        *it->second = std::move(*now);
        changed(c.path, heights, What::Heights);
        changed(c.path, layers, What::Layers);
        changed(c.path, plants, What::Plants);
    }
}

} // namespace ayana::render
