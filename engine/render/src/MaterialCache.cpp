#include "ayana/render/MaterialCache.h"

#include "ayana/assets/Image.h"
#include "ayana/assets/Import.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>

namespace ayana::render {

void MaterialCache::init(rhi::Device& device, const assets::AssetDatabase& database) {
    m_device = &device;
    m_database = &database;
}

void MaterialCache::shutdown() {
    m_imports.clear();
    m_tasks.clear();
    m_materials.clear();
    for (const auto& [key, texture] : m_textures)
        if (texture) m_device->destroy(texture);
    m_textures.clear();
    m_device = nullptr;
}

std::array<MaterialCache::Key, 4> MaterialCache::texturesOf(const MaterialAsset& m) {
    return {Key{m.baseColorTexture, true}, Key{m.metallicRoughnessTexture, false}, Key{m.normalTexture, false}, Key{m.emissiveTexture, true}};
}

MaterialAsset MaterialCache::parse(const std::string& path) const {
    std::vector<std::string> errors;
    const std::optional<std::string> text = readTextFile(m_database->absolutePath(path));
    if (!text) log::error("Material {} can't be read", path);
    MaterialAsset m = parseMaterial(text.value_or(std::string()), m_database, errors);
    for (const std::string& e : errors) log::warn("Material {}: {}", path, e);
    return m;
}

std::optional<MaterialCache::Pixels> MaterialCache::read(const std::filesystem::path& source, const assets::TextureImport& settings,
                                                         const std::filesystem::path& cache, bool color, std::string& error) {
    const std::optional<assets::ImportedTexture> t = assets::importTexture(source, settings, cache, &error);
    if (!t) return std::nullopt;
    return Pixels{assets::mipChain(t->image, color), t->image.width, t->image.height};
}

void MaterialCache::finish(const Key& key, Imports::Result result) {
    rhi::TextureHandle& texture = m_textures[key];
    if (!result.value) {
        log::error("Texture {}: {}", key.first, result.error);
        return;
    }
    texture = m_device->createTexture({.width = result.value->width,
                                       .height = result.value->height,
                                       .mipLevels = rhi::maxMipLevels(result.value->width, result.value->height),
                                       .format = key.second ? rhi::Format::RGBA8UnormSrgb : rhi::Format::RGBA8Unorm,
                                       .usage = rhi::TextureUsage::Sampled,
                                       .initialData = result.value->rgba.data(),
                                       .debugName = key.first});
}

rhi::TextureHandle MaterialCache::texture(const Key& key) {
    if (key.first.empty()) return {};
    if (const auto it = m_textures.find(key); it != m_textures.end()) return it->second;
    const assets::AssetInfo* a = m_database->find(key.first);
    if (!a || a->type != assets::AssetType::Texture) {
        log::warn("A material's texture {} isn't in the project", key.first);
        return m_textures[key];
    }
    if (const std::string task = taskName(key); m_imports.pending(task)) {
        m_tasks.erase(task);
        finish(key, m_imports.take(task));
        return m_textures[key];
    }
    Imports::Result r;
    r.value = read(m_database->absolutePath(a->path), assets::TextureImport::from(a->settings), m_database->cacheFolder(), key.second, r.error);
    finish(key, std::move(r));
    return m_textures[key];
}

void MaterialCache::resolve(GpuMaterial& m) {
    const std::array<Key, 4> keys = texturesOf(m.asset);
    m.baseColor = texture(keys[0]);
    m.metallicRoughness = texture(keys[1]);
    m.normal = texture(keys[2]);
    m.emissive = texture(keys[3]);
}

const GpuMaterial* MaterialCache::get(std::string_view path) {
    if (!m_device || !m_database) return nullptr;
    if (const auto it = m_materials.find(path); it != m_materials.end()) return it->second.get();
    const assets::AssetInfo* a = m_database->find(path);
    if (!a || a->type != assets::AssetType::Material) return nullptr;
    auto m = std::make_unique<GpuMaterial>(GpuMaterial{.asset = parse(a->path)});
    resolve(*m);
    return m_materials.emplace(a->path, std::move(m)).first->second.get();
}

void MaterialCache::preview(const std::string& path, const MaterialAsset* asset) {
    if (!get(path)) return;
    GpuMaterial& m = *m_materials.find(path)->second;
    m.asset = asset ? *asset : parse(path);
    resolve(m);
}

void MaterialCache::preload(const std::string& path, JobSystem& jobs) {
    if (!m_device || !m_database || m_materials.contains(path)) return;
    for (const Key& key : texturesOf(parse(path))) {
        const assets::AssetInfo* a = key.first.empty() || m_textures.contains(key) ? nullptr : m_database->find(key.first);
        if (!a || a->type != assets::AssetType::Texture) continue;
        m_tasks[taskName(key)] = key;
        m_imports.start(taskName(key), jobs,
                        [source = m_database->absolutePath(a->path), settings = assets::TextureImport::from(a->settings),
                         cache = m_database->cacheFolder(), color = key.second](std::string& error) { return read(source, settings, cache, color, error); });
    }
}

bool MaterialCache::loading(const std::string& path) const {
    if (m_tasks.empty() || !m_database || m_materials.contains(path)) return false;
    std::vector<std::string> ignored;
    const MaterialAsset m = parseMaterial(readTextFile(m_database->absolutePath(path)).value_or(std::string()), m_database, ignored);
    return std::ranges::any_of(texturesOf(m), [&](const Key& key) { return m_imports.pending(taskName(key)); });
}

void MaterialCache::update() {
    const std::vector<std::string> finished = m_imports.finished();
    if (finished.empty()) return;
    const Key key = m_tasks.extract(finished.front()).mapped(); // one a frame
    finish(key, m_imports.take(finished.front()));
}

void MaterialCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    bool again = false; // what a material's textures are may have changed, or where they are
    for (const assets::AssetChange& c : changes) {
        const std::string& was = c.kind == assets::AssetChange::Kind::Moved ? c.from : c.path;
        if (c.type == assets::AssetType::Material) {
            if (c.kind != assets::AssetChange::Kind::Added) m_materials.erase(was); // get() loads it again
            if (c.kind == assets::AssetChange::Kind::Modified) log::info("Reloaded material {}", c.path);
        } else if (c.type == assets::AssetType::Texture) {
            for (const bool color : {false, true}) {
                const Key key{was, color};
                if (const std::string task = taskName(key); m_imports.pending(task)) {
                    (void)m_imports.take(task); // it read the old file
                    m_tasks.erase(task);
                }
                if (const auto it = m_textures.find(key); it != m_textures.end()) {
                    if (it->second) m_device->destroy(it->second);
                    m_textures.erase(it);
                }
            }
            again = true;
        }
    }
    if (again) m_materials.clear();
}

} // namespace ayana::render
