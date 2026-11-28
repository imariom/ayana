#pragma once

#include "ayana/assets/AssetDatabase.h"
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
        Material material;
    };
    std::vector<Part> parts;    // one per material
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
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    void load(const std::string& path, CachedModel& out);
    void release(CachedModel& m);

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, CachedModel> m_models;
};

} // namespace ayana::render
