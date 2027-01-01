#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Import.h"
#include "ayana/render/Atlas.h"
#include "ayana/render/BackgroundImports.h"
#include "ayana/render/MadePicture.h"
#include "ayana/render/Sprite.h"
#include "ayana/rhi/Device.h"

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::render {

struct CachedTexture {
    rhi::TextureHandle texture; // RGBA8 sRGB, for rendering. May change from one frame to the next: don't keep it
    math::vec4 region{0, 0, 1, 1}; // where the image is in `texture`, which small images share (D-211)
    rhi::TextureHandle preview; // RGBA8 UNORM, nearest-upscaled, for editor thumbnails (null in the player)
    u32 width = 0;              // of the file, which world sizes follow; the texture may be smaller (max size)
    u32 height = 0;
    SpriteFilter filter = SpriteFilter::Nearest; // how sprites and tiles sample it (import settings, D-205)
    std::vector<assets::SpriteFrame> frames; // its sprites (import settings, D-210), inside the image; often none
    u64 revision = 0;           // bumps when the file is reloaded
    bool failed = false;

    // A rectangle of the image (u0, v0, u1, v1) as `texture` has it. `preview` holds the image alone and doesn't need this.
    math::vec4 inTexture(const math::vec4& uv) const {
        const float w = region.z - region.x, h = region.w - region.y;
        return {region.x + uv.x * w, region.y + uv.y * h, region.x + uv.z * w, region.y + uv.w * h};
    }
};

// One frame of a texture: a cell of a columns x rows grid, with its pivot in the middle; or, with a 1 x 1 grid, one of
// the texture's own frames; or the whole image when it has none (D-210).
struct FrameView {
    math::vec4 uv{0, 0, 1, 1}; // u0, v0, u1, v1 (v down)
    math::vec2 size;           // in the file's pixels
    math::vec2 pivot{0.5f, 0.5f};
    const assets::SpriteFrame* frame = nullptr; // the texture's own, when it's one of those
};
i32 frameCount(const CachedTexture& texture, i32 columns, i32 rows); // at least 1
FrameView frameView(const CachedTexture& texture, i32 columns, i32 rows, i32 frame); // the nearest frame there is

// GPU textures for the project's image assets, loaded on first use and
// reloaded when the asset database reports a change.
class TextureCache {
public:
    // `previews`: make CachedTexture::preview too (the editor). Without previews (a game), small textures packed when
    // the game was built (D-274) come from their pages, found through the index in the database's import folder.
    void init(rhi::Device& device, const assets::AssetDatabase& database, bool previews = false);
    bool builtAtlas() const { return !m_built.entries.empty(); }
    void shutdown();

    // Loads on demand. Returns nullptr if `path` is not a texture asset.
    const CachedTexture* get(std::string_view path);

    // Starts loading it on a worker thread, unless it's here or on its way (D-206). get() waits for it if it's needed
    // before it's ready.
    void preload(const std::string& path, JobSystem& jobs);
    bool loading(const std::string& path) const;
    // Once a frame, before anything is drawn: uploads what finished loading, about 8 MB at most (at least one texture),
    // and, once loading has been quiet for a while, packs the small textures it brought into a shared one.
    void update();

    // A 1 x 1 white texture, for things drawn in a plain color (particles without a texture).
    const CachedTexture* white();

    // The pictures that scripts draw (D-375), which get() finds by name: uploads those that changed, and drops those that are gone.
    void setMade(const MadePictures& pictures);

    // A picture that a camera draws into (D-451), at this size: a new texture when it was another. Whether it is.
    bool sizePicture(const std::string& path, u32 width, u32 height);

    // Reloads modified textures and drops removed ones (call after AssetDatabase::refresh()).
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    using Imports = BackgroundImports<assets::ImportedTexture>;
    void load(const std::string& path, CachedTexture& out);
    void finish(const std::string& path, CachedTexture& out, Imports::Result result);
    assets::TextureImport settingsOf(std::string_view path) const;
    void release(CachedTexture& t);
    void releaseTexture(rhi::TextureHandle texture); // a shared one goes with the last image in it
    void packSmall();
    // A texture packed when the game was built (D-274): its page, loaded once and shared.
    const BuiltAtlas::Entry* builtEntry(std::string_view path) const;
    void useBuiltPage(const BuiltAtlas::Entry& entry, const std::string& path, CachedTexture& out);
    void makeBuiltPage(const std::string& page, Imports::Result result);
    void makePreview(const std::string& path, CachedTexture& out, const assets::ImageData& image);

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, CachedTexture> m_textures;
    CachedTexture m_white;
    std::map<std::string, std::pair<u64, CachedTexture>, std::less<>> m_made; // with the version it shows
    Imports m_imports;
    std::unordered_map<std::string, assets::ImageData> m_small; // loaded, waiting to be packed
    std::vector<std::pair<rhi::TextureHandle, u32>> m_pages;    // the shared textures and how many images use each
    u32 m_quietFrames = 0;
    BuiltAtlas m_built;                                               // packed when the game was built (D-274)
    struct BuiltPage {
        rhi::TextureHandle texture; // null: it couldn't be read
        u32 width = 0, height = 0;
    };
    std::unordered_map<std::string, BuiltPage> m_builtPages; // by page file, while an image uses it
    bool m_previews = false;
};

} // namespace ayana::render
