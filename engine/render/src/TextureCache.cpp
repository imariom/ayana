#include "ayana/render/TextureCache.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Log.h"

#include <algorithm>

namespace ayana::render {

void TextureCache::init(rhi::Device& device, const assets::AssetDatabase& database) {
    m_device = &device;
    m_database = &database;
}

void TextureCache::shutdown() {
    for (auto& [path, t] : m_textures) release(t);
    m_textures.clear();
    if (m_device) release(m_white);
    m_white = {};
    m_device = nullptr;
}

void TextureCache::release(CachedTexture& t) {
    if (t.texture) m_device->destroy(t.texture);
    if (t.preview) m_device->destroy(t.preview);
    t.texture = t.preview = {};
}

void TextureCache::load(const std::string& path, CachedTexture& out) {
    release(out);
    out.failed = true;
    const assets::AssetInfo* info = m_database->find(path);
    const assets::TextureImport settings = info ? assets::TextureImport::from(info->settings) : assets::TextureImport{};
    std::string error;
    const auto imported = assets::importTexture(m_database->absolutePath(path), settings, m_database->cacheFolder(), &error);
    if (!imported) {
        log::error("Texture {}: {}", path, error);
        return;
    }
    const assets::ImageData* image = &imported->image;
    out.width = imported->sourceWidth;
    out.height = imported->sourceHeight;
    out.filter = settings.smooth ? SpriteFilter::Linear : SpriteFilter::Nearest;
    out.texture = m_device->createTexture({.width = image->width,
                                           .height = image->height,
                                           .format = rhi::Format::RGBA8UnormSrgb,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = image->rgba.data(),
                                           .debugName = path});
    // Previews: small images are scaled up with nearest sampling so pixel art
    // stays crisp in UI thumbnails and the tile palette (Dear ImGui samples linearly).
    const u32 longest = std::max(image->width, image->height);
    const u32 factor = longest >= 512 ? 1u : std::clamp(512u / longest, 1u, 16u);
    const assets::ImageData big = assets::upscaleNearest(*image, factor);
    out.preview = m_device->createTexture({.width = big.width,
                                           .height = big.height,
                                           .format = rhi::Format::RGBA8Unorm,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = big.rgba.data(),
                                           .debugName = path});
    out.failed = !out.texture || !out.preview;
    ++out.revision;
}

const CachedTexture* TextureCache::get(std::string_view path) {
    if (!m_device || !m_database) return nullptr;
    const assets::AssetInfo* info = m_database->find(path);
    if (!info || info->type != assets::AssetType::Texture) return nullptr;
    auto it = m_textures.find(std::string(path));
    if (it == m_textures.end()) {
        it = m_textures.emplace(std::string(path), CachedTexture{}).first;
        load(it->first, it->second);
    }
    return &it->second;
}

const CachedTexture* TextureCache::white() {
    if (!m_device) return nullptr;
    if (!m_white.texture) {
        const u8 pixel[4] = {255, 255, 255, 255};
        m_white.texture = m_device->createTexture({.width = 1,
                                                   .height = 1,
                                                   .format = rhi::Format::RGBA8UnormSrgb,
                                                   .usage = rhi::TextureUsage::Sampled,
                                                   .initialData = pixel,
                                                   .debugName = "ParticleWhite"});
        m_white.width = m_white.height = 1;
        m_white.failed = !m_white.texture;
    }
    return &m_white;
}

void TextureCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        auto it = m_textures.find(c.path);
        if (it == m_textures.end()) continue;
        if (c.kind == assets::AssetChange::Kind::Removed) {
            release(it->second);
            m_textures.erase(it);
        } else if (c.kind == assets::AssetChange::Kind::Modified) {
            load(it->first, it->second);
            log::info("Reloaded texture {}", c.path);
        }
    }
}

} // namespace ayana::render
