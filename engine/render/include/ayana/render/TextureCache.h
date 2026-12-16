#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Import.h"
#include "ayana/render/BackgroundImports.h"
#include "ayana/render/Sprite.h"
#include "ayana/rhi/Device.h"

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ayana::render {

struct CachedTexture {
    rhi::TextureHandle texture; // RGBA8 sRGB, for rendering
    rhi::TextureHandle preview; // RGBA8 UNORM, nearest-upscaled, for editor thumbnails (null in the player)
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
    // `previews`: make CachedTexture::preview too (the editor).
    void init(rhi::Device& device, const assets::AssetDatabase& database, bool previews = false);
    void shutdown();

    // Loads on demand. Returns nullptr if `path` is not a texture asset.
    const CachedTexture* get(std::string_view path);

    // Starts loading it on a worker thread, unless it's here or on its way (D-206). get() waits for it if it's needed
    // before it's ready.
    void preload(const std::string& path, JobSystem& jobs);
    bool loading(const std::string& path) const { return m_imports.pending(path); }
    // Once a frame: uploads what finished loading, about 8 MB at most (at least one texture).
    void update();

    // A 1 x 1 white texture, for things drawn in a plain color (particles without a texture).
    const CachedTexture* white();

    // Reloads modified textures and drops removed ones (call after AssetDatabase::refresh()).
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    using Imports = BackgroundImports<assets::ImportedTexture>;
    void load(const std::string& path, CachedTexture& out);
    void finish(const std::string& path, CachedTexture& out, Imports::Result result);
    assets::TextureImport settingsOf(std::string_view path) const;
    void release(CachedTexture& t);

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, CachedTexture> m_textures;
    CachedTexture m_white;
    Imports m_imports;
    bool m_previews = false;
};

} // namespace ayana::render
