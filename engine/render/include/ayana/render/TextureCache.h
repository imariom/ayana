#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/render/Sprite.h"
#include "ayana/rhi/Device.h"

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ayana::render {

struct CachedTexture {
    rhi::TextureHandle texture; // RGBA8 sRGB, for rendering
    rhi::TextureHandle preview; // RGBA8 UNORM, nearest-upscaled, for editor thumbnails
    u32 width = 0;              // of the file, which world sizes follow; the texture may be smaller (max size)
    u32 height = 0;
    SpriteFilter filter = SpriteFilter::Nearest; // how sprites and tiles sample it (import settings, D-205)
    u64 revision = 0;           // bumps when the file is reloaded
    bool failed = false;
};

// GPU textures for the project's image assets, loaded on first use and
// reloaded when the asset database reports a change.
class TextureCache {
public:
    void init(rhi::Device& device, const assets::AssetDatabase& database);
    void shutdown();

    // Loads on demand. Returns nullptr if `path` is not a texture asset.
    const CachedTexture* get(std::string_view path);

    // A 1 x 1 white texture, for things drawn in a plain color (particles without a texture).
    const CachedTexture* white();

    // Reloads modified textures and drops removed ones (call after AssetDatabase::refresh()).
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    void load(const std::string& path, CachedTexture& out);
    void release(CachedTexture& t);

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, CachedTexture> m_textures;
    CachedTexture m_white;
};

} // namespace ayana::render
