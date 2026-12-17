#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Import.h"
#include "ayana/render/BackgroundImports.h"
#include "ayana/rhi/Device.h"

#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace ayana::render {

// A sky picture on the GPU (TODO 3.1, D-259). See assets::ImportedSky.
struct GpuSky {
    rhi::TextureHandle texture; // a cube, rougher with each mip level
    u32 mips = 1;
    std::array<math::vec3, 9> around{};
};

// The project's sky pictures, loaded on first use and again when a file changes. MaterialCache has one.
class SkyCache {
public:
    void init(rhi::Device& device, const assets::AssetDatabase& database);
    void shutdown();
    // Loads on demand. Nullptr if `path` is not a sky asset, or can't be used (which is said once).
    const GpuSky* get(std::string_view path);
    void preload(const std::string& path, JobSystem& jobs);
    bool loading(const std::string& path) const { return m_imports.pending(path); }
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    using Imports = BackgroundImports<assets::ImportedSky>;
    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::map<std::string, std::unique_ptr<GpuSky>, std::less<>> m_skies; // null: it can't be used
    Imports m_imports;
};

} // namespace ayana::render
