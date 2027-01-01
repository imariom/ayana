#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Planting.h"
#include "ayana/assets/Terrain.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/Mesh.h"

#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Landscapes to draw (TODO 5.16, D-367): a .terrain file's chunks as meshes, and what's painted on them as a material.
namespace ayana::render {

struct TerrainShape {
    math::vec3 size{256, 60, 256}; // y: from the lowest it can be to the highest
    float lowest = -10.0f;         // where that is, from the object
    bool operator==(const TerrainShape&) const = default;
};
struct TerrainLook {
    struct Layer {
        std::string color, normal; // textures
        math::vec3 tint{1, 1, 1};  // linear
        float size = 4.0f;         // of a picture, in units
        float roughness = 0.9f, bump = 1.0f;
        bool operator==(const Layer&) const = default;
    };
    std::array<Layer, assets::TerrainData::kLayers> layers;
    float soft = 0.5f, uneven = 0.12f;
    u32 walls = 1; // the layer that caves show
    bool operator==(const TerrainLook&) const = default;
};

// One chunk's mesh, with its simpler versions. Skirts hang from its sides, so that no gap shows beside a simpler neighbor. Without the squares
// that are open or belong to a cave (D-468), and then without simpler versions.
MeshData terrainChunk(const assets::TerrainData& t, const TerrainShape& shape, u32 cx, u32 cz);
// And its caves: in as many pieces as 16-bit numbers need. None without caves.
std::vector<MeshData> terrainCaves(const assets::TerrainData& t, const TerrainShape& shape, u32 cx, u32 cz);

// What grows on a landscape (D-368).
struct GrownPlants {
    std::shared_ptr<const std::vector<assets::Plant>> all;
    u64 revision = 0;
    // To grow them again where the ground changed:
    std::shared_ptr<assets::TerrainData> data;
    TerrainShape shape;
    std::vector<assets::PlantRule> rules;
    u32 seed = 0;
    std::vector<std::vector<assets::Plant>> chunks;
    std::vector<bool> stale;
    u64 used = 0;
};

struct CachedTerrain {
    struct Chunk {
        MeshData mesh;
        u64 key = 0;      // DrawItem::shapeKey
        u32 revision = 0; // and its shapeRevision
    };
    std::shared_ptr<assets::TerrainData> data;
    TerrainShape shape;
    TerrainLook look;
    std::vector<Chunk> chunks; // row by row
    std::vector<std::vector<Chunk>> caves; // of each chunk
    GpuMaterial material;
    rhi::TextureHandle layers;
    bool eight = false;   // more than four of its layers were painted, or its caves show one of the last four
    bool painted = false; // its layers' texture is as they are
    u64 used = 0;
};

class TerrainCache {
public:
    void init(rhi::Device* device, const assets::AssetDatabase& database, MaterialCache& materials);
    void shutdown();

    // The ground itself, or null: it isn't there, or can't be read, which is said once.
    std::shared_ptr<assets::TerrainData> data(std::string_view path);
    // Ready to draw. `who` tells apart objects that show the same file.
    const CachedTerrain* get(u64 who, std::string_view path, const TerrainShape& shape, const TerrainLook& look);
    // The plants on it, by these rules; null without the ground. More than kMostPlants: thinner, which is said once.
    const GrownPlants* plants(u64 who, std::string_view path, const TerrainShape& shape, std::span<const assets::PlantRule> rules, u32 seed);
    static constexpr u64 kMostPlants = 1'000'000;
    // After data() was changed (the editor's brushes): only the chunks it touches are made again.
    enum class What : u8 { Heights, Layers, Plants };
    void changed(std::string_view path, const assets::TerrainArea& area, What what);
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    void forget(CachedTerrain& t);
    void make(CachedTerrain& t, usize chunk);
    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    MaterialCache* m_materials = nullptr;
    std::map<std::string, std::shared_ptr<assets::TerrainData>, std::less<>> m_data; // null: it can't be used
    std::map<std::pair<u64, std::string>, CachedTerrain> m_terrains;
    std::map<std::pair<u64, std::string>, GrownPlants> m_plants;
    u64 m_nextKey = 1, m_nextRevision = 1;
    bool m_saidMany = false;
};

} // namespace ayana::render
