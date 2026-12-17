#include "ayana/render/SkyCache.h"

#include "ayana/core/Log.h"

namespace ayana::render {

void SkyCache::init(rhi::Device& device, const assets::AssetDatabase& database) {
    m_device = &device;
    m_database = &database;
}

void SkyCache::shutdown() {
    m_imports.clear();
    for (const auto& [path, sky] : m_skies)
        if (sky) m_device->destroy(sky->texture);
    m_skies.clear();
    m_device = nullptr;
}

const GpuSky* SkyCache::get(std::string_view path) {
    if (!m_device || !m_database) return nullptr;
    if (const auto it = m_skies.find(path); it != m_skies.end()) return it->second.get();
    const assets::AssetInfo* a = m_database->find(path);
    if (!a || a->type != assets::AssetType::Sky) return nullptr;
    Imports::Result r;
    if (m_imports.pending(a->path)) r = m_imports.take(a->path);
    else r.value = assets::importSky(m_database->absolutePath(a->path), m_database->cacheFolder(), &r.error);
    std::unique_ptr<GpuSky>& out = m_skies[a->path];
    if (!r.value) {
        log::error("Sky {}: {}", a->path, r.error);
        return nullptr;
    }
    const rhi::TextureHandle texture = m_device->createTexture({.type = rhi::TextureType::Cube, .width = r.value->size, .height = r.value->size, .layers = 6,
                                                                .mipLevels = r.value->mips, .format = rhi::Format::RGBA16Float, .usage = rhi::TextureUsage::Sampled,
                                                                .initialData = r.value->cube.data(), .debugName = a->path});
    if (texture) out = std::make_unique<GpuSky>(GpuSky{texture, r.value->mips, r.value->around});
    return out.get();
}

void SkyCache::preload(const std::string& path, JobSystem& jobs) {
    if (!m_device || !m_database || m_skies.contains(path)) return;
    m_imports.start(path, jobs, [source = m_database->absolutePath(path), cache = m_database->cacheFolder()](std::string& error) {
        return assets::importSky(source, cache, &error);
    });
}

void SkyCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        const std::string& was = c.kind == assets::AssetChange::Kind::Moved ? c.from : c.path;
        if (c.type != assets::AssetType::Sky) continue;
        if (m_imports.pending(was)) (void)m_imports.take(was); // it read the old file
        if (const auto it = m_skies.find(was); it != m_skies.end()) {
            if (it->second) m_device->destroy(it->second->texture);
            m_skies.erase(it); // get() loads it again
            if (c.kind == assets::AssetChange::Kind::Modified) log::info("Reloaded sky {}", c.path);
        }
    }
}

} // namespace ayana::render
