#include "ayana/render/TextureCache.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Log.h"

#include <algorithm>

namespace ayana::render {

void TextureCache::init(rhi::Device& device, const assets::AssetDatabase& database, bool previews) {
    m_previews = previews;
    m_device = &device;
    m_database = &database;
}

void TextureCache::shutdown() {
    m_imports.clear();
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

assets::TextureImport TextureCache::settingsOf(std::string_view path) const {
    const assets::AssetInfo* info = m_database->find(path);
    return info ? assets::TextureImport::from(info->settings) : assets::TextureImport{};
}

void TextureCache::load(const std::string& path, CachedTexture& out) {
    Imports::Result r;
    r.value = assets::importTexture(m_database->absolutePath(path), settingsOf(path), m_database->cacheFolder(), &r.error);
    finish(path, out, std::move(r));
}

void TextureCache::preload(const std::string& path, JobSystem& jobs) {
    if (!m_device || !m_database || m_textures.contains(path)) return;
    m_imports.start(path, jobs,
                    [source = m_database->absolutePath(path), settings = settingsOf(path),
                     cache = m_database->cacheFolder()](std::string& error) {
                        return assets::importTexture(source, settings, cache, &error);
                    });
}

void TextureCache::update() {
    usize uploaded = 0;
    for (const std::string& path : m_imports.finished()) {
        if (uploaded >= usize{8} * 1024 * 1024) return; // the rest next frame
        Imports::Result r = m_imports.take(path);
        if (r.value) uploaded += r.value->image.rgba.size();
        finish(path, m_textures[path], std::move(r));
    }
}

void TextureCache::finish(const std::string& path, CachedTexture& out, Imports::Result result) {
    release(out);
    out.failed = true;
    const std::optional<assets::ImportedTexture>& imported = result.value;
    if (!imported) {
        log::error("Texture {}: {}", path, result.error);
        return;
    }
    const assets::ImageData* image = &imported->image;
    out.width = imported->sourceWidth;
    out.height = imported->sourceHeight;
    out.filter = settingsOf(path).smooth ? SpriteFilter::Linear : SpriteFilter::Nearest;
    out.texture = m_device->createTexture({.width = image->width,
                                           .height = image->height,
                                           .format = rhi::Format::RGBA8UnormSrgb,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = image->rgba.data(),
                                           .debugName = path});
    out.failed = !out.texture;
    ++out.revision;
    if (!m_previews) return;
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
    out.failed |= !out.preview;
}

const CachedTexture* TextureCache::get(std::string_view path) {
    if (!m_device || !m_database) return nullptr;
    const assets::AssetInfo* info = m_database->find(path);
    if (!info || info->type != assets::AssetType::Texture) return nullptr;
    auto it = m_textures.find(std::string(path));
    if (it == m_textures.end()) {
        it = m_textures.emplace(std::string(path), CachedTexture{}).first;
        if (m_imports.pending(it->first)) finish(it->first, it->second, m_imports.take(it->first));
        else load(it->first, it->second);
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
        if (m_imports.pending(c.path)) (void)m_imports.take(c.path); // it read the old file: get() loads it again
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
