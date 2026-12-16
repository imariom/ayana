#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Import.h"
#include "ayana/render/BackgroundImports.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::render {

struct CachedModel {
    struct Part {
        GpuMesh mesh;
        Material material;      // the factors alone
        u32 index = 0;          // into `materials`
    };
    std::vector<Part> parts;    // one per material
    std::vector<assets::ModelMaterial> materials; // the file's: MaterialCache::ofModel() makes them
    math::vec3 boundsMin{}, boundsMax{};
    usize triangles = 0;
    u64 revision = 0;           // bumps when the file is reloaded
    bool failed = false;
};

// GPU meshes for the project's model assets (glTF / GLB), loaded on first use
// and reloaded when the asset database reports a change.
class ModelCache {
public:
    void init(rhi::Device& device, const assets::AssetDatabase& database);
    void shutdown();

    // Loads on demand. Returns nullptr if `path` is not a model asset.
    const CachedModel* get(std::string_view path);
    // As TextureCache's (D-206); update() uploads one model a frame.
    void preload(const std::string& path, JobSystem& jobs);
    // Only if it's there already: never loads.
    const CachedModel* loaded(const std::string& path) const {
        const auto it = m_models.find(path);
        return it == m_models.end() ? nullptr : &it->second;
    }
    bool loading(const std::string& path) const { return m_imports.pending(path); }
    void update();
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    using Imports = BackgroundImports<assets::ModelData>;
    void load(const std::string& path, CachedModel& out);
    void finish(const std::string& path, CachedModel& out, Imports::Result result);
    assets::ModelImport settingsOf(std::string_view path) const;
    void release(CachedModel& m);

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, CachedModel> m_models;
    Imports m_imports;
};

} // namespace ayana::render
