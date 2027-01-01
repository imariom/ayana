#include "ayana/render/MaterialCache.h"

#include "ayana/render/Styles.h"
#include "ayana/render/TerrainCache.h"
#include "ayana/render/TextureCache.h"
#include "ayana/assets/Image.h"
#include "ayana/assets/Import.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>

namespace ayana::render {

MaterialCache::MaterialCache() : terrains(std::make_unique<TerrainCache>()) {}
MaterialCache::~MaterialCache() = default;

void MaterialCache::init(rhi::Device& device, const assets::AssetDatabase& database, TextureCache* pictures) {
    m_pictures = pictures;
    m_device = &device;
    m_database = &database;
    shaders.init(database, rhi::shaderTarget(device));
    skies.init(device, database);
    terrains->init(&device, database, *this);
}

void MaterialCache::shutdown() {
    terrains->shutdown();
    skies.shutdown();
    shaders.shutdown();
    m_imports.clear();
    m_tasks.clear();
    m_materials.clear();
    for (const auto& [key, texture] : m_textures)
        if (texture) m_device->destroy(texture);
    m_textures.clear();
    m_device = nullptr;
}

std::vector<MaterialCache::Key> MaterialCache::texturesOf(const MaterialAsset& m, const ShaderAsset* shader) {
    using enum assets::TextureUse;
    std::vector<Key> out{Key{m.baseColorTexture, Color}, Key{m.metallicRoughnessTexture, Data}, Key{m.normalTexture, Normal}, Key{m.emissiveTexture, Color}, Key{m.occlusionTexture, Data}};
    if (shader)
        for (const ShaderSetting& s : shader->settings) {
            if (s.kind != ShaderSetting::Kind::Texture) continue;
            const auto it = std::ranges::find(m.settings, s.name, &MaterialSetting::name);
            out.emplace_back(it == m.settings.end() ? std::string() : it->texture, s.raw ? Data : Color);
        }
    return out;
}

namespace {
float linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
math::vec4 asRead(const ShaderSetting& s, math::vec4 v) {
    return s.kind == ShaderSetting::Kind::Color ? math::vec4{linear(v.x), linear(v.y), linear(v.z), v.w} : v;
}
// Where a setting's number is among the shader's.
std::optional<usize> placeOf(const ShaderAsset& shader, std::string_view name) {
    usize at = 0;
    for (const ShaderSetting& s : shader.settings) {
        if (s.kind == ShaderSetting::Kind::Texture) continue;
        if (s.name == name) return at;
        ++at;
    }
    return std::nullopt;
}
} // namespace

std::array<math::vec4, ShaderAsset::kMaxValues + 1> GpuMaterial::block(std::span<const MaterialSetting> own, float time, math::vec2 textureSize) const {
    std::array<math::vec4, ShaderAsset::kMaxValues + 1> out{};
    std::ranges::copy(values, out.begin());
    if (!shader) return out;
    for (const MaterialSetting& o : own)
        if (const std::optional<usize> at = placeOf(shader->asset, o.name)) out[*at] = asRead(*shader->asset.find(o.name), o.value);
    out.back() = {time, shader->asset.margin, textureSize.x, textureSize.y};
    return out;
}

MaterialAsset MaterialCache::parse(const std::string& path) const {
    std::vector<std::string> errors;
    const std::optional<std::string> text = readTextFile(m_database->absolutePath(path));
    if (!text) log::error("Material {} can't be read", path);
    MaterialAsset m = parseMaterial(text.value_or(std::string()), m_database, errors);
    for (const std::string& e : errors) log::warn("Material {}: {}", path, e);
    return m;
}

MaterialAsset MaterialCache::settingsOf(const std::string& model, const assets::ModelMaterial& from) {
    const auto image = [&](const std::string& name) -> std::string {
        if (name.empty() || name.front() == '#') return name.empty() ? name : model + name;
        return (std::filesystem::path(model).parent_path() / name).lexically_normal().generic_string();
    };
    MaterialAsset m;
    m.baseColor = from.baseColor.xyz();
    m.opacity = from.baseColor.w;
    m.baseColorTexture = image(from.baseColorTexture);
    m.metallic = from.metallic;
    m.roughness = from.roughness;
    m.metallicRoughnessTexture = image(from.metallicRoughnessTexture);
    m.normalTexture = image(from.normalTexture);
    m.normalStrength = from.normalStrength;
    m.occlusionTexture = image(from.occlusionTexture);
    m.occlusionStrength = from.occlusionStrength;
    m.emissive = from.emissive;
    m.emissiveTexture = image(from.emissiveTexture);
    m.tiling = from.tiling;
    using Alpha = assets::ModelMaterial::Alpha;
    m.blend = from.alpha == Alpha::Mask ? MaterialBlend::Cutout : from.alpha == Alpha::Blend ? MaterialBlend::Transparent : MaterialBlend::Opaque;
    m.cutoff = from.cutoff;
    m.doubleSided = from.doubleSided;
    m.clearCoat = from.clearCoat;
    m.coatRoughness = from.coatRoughness;
    m.sheen = from.sheen;
    m.sheenRoughness = from.sheenRoughness;
    m.lightThrough = from.lightThrough;
    m.throughColor = from.throughColor;
    return m;
}

MaterialCache::Reader MaterialCache::readerOf(const Key& key) const {
    const assets::TextureUse use = key.second;
    const bool blocks = m_device->supports(rhi::Format::BC7Unorm) && m_device->supports(rhi::Format::BC5Unorm);
    const std::filesystem::path cache = m_database->cacheFolder();
    if (const assets::AssetInfo* a = m_database->find(key.first)) {
        if (a->type != assets::AssetType::Texture) return {};
        return [=, source = m_database->absolutePath(a->path), settings = assets::TextureImport::from(a->settings)](std::string& error) {
            return assets::importMaterialTexture(source, settings, use, blocks, cache, &error);
        };
    }
    const usize hash = key.first.rfind('#');
    const assets::AssetInfo* model = hash == std::string::npos ? nullptr : m_database->find(std::string_view(key.first).substr(0, hash));
    if (!model || model->type != assets::AssetType::Model) return {};
    const usize index = std::strtoull(key.first.c_str() + hash + 1, nullptr, 10);
    return [=, source = m_database->absolutePath(model->path), settings = assets::ModelImport::from(model->settings)](std::string& error) {
        return assets::importMaterialImage(source, index, settings, use, blocks, cache, &error);
    };
}

void MaterialCache::finish(const Key& key, Imports::Result result) {
    rhi::TextureHandle& texture = m_textures[key];
    if (!result.value) {
        log::error("Texture {}: {}", key.first, result.error);
        return;
    }
    using enum rhi::Format;
    const bool color = key.second == assets::TextureUse::Color;
    const rhi::Format format = result.value->packing == assets::TexturePacking::Bc5 ? BC5Unorm
                               : result.value->packing == assets::TexturePacking::Bc7 ? (color ? BC7UnormSrgb : BC7Unorm)
                                                                                      : (color ? RGBA8UnormSrgb : RGBA8Unorm);
    texture = m_device->createTexture({.width = result.value->width,
                                       .height = result.value->height,
                                       .mipLevels = rhi::maxMipLevels(result.value->width, result.value->height),
                                       .format = format,
                                       .usage = rhi::TextureUsage::Sampled,
                                       .initialData = result.value->bytes.data(),
                                       .debugName = key.first});
}

rhi::TextureHandle MaterialCache::texture(const Key& key) {
    if (key.first.empty()) return {};
    if (assets::isCameraPicture(key.first)) { // not kept here: its size may change
        const CachedTexture* t = m_pictures ? m_pictures->get(key.first) : nullptr;
        return t ? t->texture : rhi::TextureHandle{};
    }
    if (const auto it = m_textures.find(key); it != m_textures.end()) return it->second;
    const Reader read = readerOf(key);
    if (!read) {
        log::warn("A material's texture {} isn't in the project", key.first);
        return m_textures[key];
    }
    if (const std::string task = taskName(key); m_imports.pending(task)) {
        m_tasks.erase(task);
        finish(key, m_imports.take(task));
        return m_textures[key];
    }
    Imports::Result r;
    r.value = read(r.error);
    finish(key, std::move(r));
    return m_textures[key];
}

void MaterialCache::resolve(GpuMaterial& m) {
    m.shader = m.asset.shader.empty() ? nullptr : shaders.get(m.asset.shader);
    const std::vector<Key> keys = texturesOf(m.asset, m.shader ? &m.shader->asset : nullptr);
    m.baseColor = texture(keys[0]);
    m.metallicRoughness = texture(keys[1]);
    m.normal = texture(keys[2]);
    m.emissive = texture(keys[3]);
    m.occlusion = texture(keys[4]);
    m.textures = {};
    for (usize i = 5; i < keys.size(); ++i) m.textures[i - 5] = texture(keys[i]);
    m.values = {};
    if (!m.shader) return;
    for (const ShaderSetting& s : m.shader->asset.settings) {
        const std::optional<usize> at = placeOf(m.shader->asset, s.name);
        if (!at) continue;
        const auto it = std::ranges::find(m.asset.settings, s.name, &MaterialSetting::name);
        m.values[*at] = asRead(s, it == m.asset.settings.end() ? s.value : it->value);
    }
}

const GpuMaterial* MaterialCache::get(std::string_view path) {
    if (!m_device || !m_database) return nullptr;
    if (const auto it = m_materials.find(path); it != m_materials.end()) return it->second.get();
    if (const Style* style = findStyle(path)) {
        auto m = std::make_unique<GpuMaterial>(GpuMaterial{.asset = {.shader = std::string(path), .settings = {}}, .bare = true});
        resolve(*m);
        return m_materials.emplace(std::string(style->path), std::move(m)).first->second.get();
    }
    const assets::AssetInfo* a = m_database->find(path);
    if (!a || a->type != assets::AssetType::Material) return nullptr;
    auto m = std::make_unique<GpuMaterial>(GpuMaterial{.asset = parse(a->path)});
    resolve(*m);
    return m_materials.emplace(a->path, std::move(m)).first->second.get();
}

const GpuMaterial* MaterialCache::styled(const GpuMaterial& of, const GpuMaterial& style, const std::string& name) {
    const std::string key = name + "|" + style.asset.shader;
    if (const auto it = m_materials.find(key); it != m_materials.end()) return it->second.get();
    auto m = std::make_unique<GpuMaterial>(GpuMaterial{.asset = of.asset});
    m->asset.shader = style.asset.shader;
    resolve(*m);
    return m_materials.emplace(key, std::move(m)).first->second.get();
}

const GpuMaterial* MaterialCache::ofShader(const std::string& shader, bool seeThrough) {
    if (!m_device || !m_database) return nullptr;
    const std::string name = (seeThrough ? "see-through|" : "opaque|") + shader;
    if (const auto it = m_materials.find(name); it != m_materials.end()) return it->second.get();
    auto m = std::make_unique<GpuMaterial>();
    m->asset.shader = shader;
    m->asset.baseColor = {0.35f, 0.37f, 0.42f}; // so that what glows shows
    if (seeThrough) m->asset.blend = MaterialBlend::Transparent;
    resolve(*m);
    return m_materials.emplace(name, std::move(m)).first->second.get();
}

const GpuMaterial* MaterialCache::ofModel(const std::string& model, u32 index, const assets::ModelMaterial& material) {
    if (!m_device || !m_database) return nullptr;
    const std::string name = model + "#" + std::to_string(index);
    if (const auto it = m_materials.find(name); it != m_materials.end()) return it->second.get();
    auto m = std::make_unique<GpuMaterial>(GpuMaterial{.asset = settingsOf(model, material)});
    resolve(*m);
    return m_materials.emplace(name, std::move(m)).first->second.get();
}

void MaterialCache::terrain(CachedTerrain& t) {
    GpuMaterial& m = t.material;
    m = {};
    const u32 walls = std::min<u32>(t.look.walls, static_cast<u32>(t.look.layers.size()) - 1);
    const bool eight = t.eight;
    m.asset.shader = terrainStyle(eight).path;
    m.asset.roughness = 1.0f;
    m.shader = shaders.get(m.asset.shader);
    const auto& layers = t.look.layers;
    using enum assets::TextureUse;
    if (!m.shader) { // still compiling: one color
        m.asset.baseColor = layers[0].tint;
        return;
    }
    m.baseColor = t.layers;
    rhi::TextureHandle* const bumps[] = {&m.metallicRoughness, &m.normal, &m.emissive, &m.occlusion};
    const usize count = eight ? 8 : 4; // values: a look for each, then how rough, how bumpy, and the rest
    for (usize i = 0; i < count; ++i) {
        m.textures[i] = texture({layers[i].color, Color});
        rhi::TextureHandle& bump = i < 4 ? *bumps[i] : m.textures[4 + i];
        bump = texture({layers[i].normal, Normal});
        m.values[i] = {layers[i].tint.x, layers[i].tint.y, layers[i].tint.z, 1.0f / std::max(layers[i].size, 0.01f)};
        (&m.values[count + i / 4].x)[i % 4] = layers[i].roughness;
        (&m.values[count + count / 4 + i / 4].x)[i % 4] = bump ? layers[i].bump : 0.0f;
    }
    m.values[count + count / 2] = {static_cast<float>(t.data->points()), t.look.soft, t.look.uneven, static_cast<float>(walls)};
}

void MaterialCache::preview(const std::string& path, const MaterialAsset* asset) {
    if (!get(path)) return;
    GpuMaterial& m = *m_materials.find(path)->second;
    m.asset = asset ? *asset : parse(path);
    resolve(m);
}

void MaterialCache::preload(const std::string& path, JobSystem& jobs) {
    if (!m_device || !m_database || m_materials.contains(path)) return;
    preloadTextures(parse(path), jobs);
}

void MaterialCache::preloadModel(const std::string& model, u32 index, const assets::ModelMaterial& material, JobSystem& jobs) {
    if (m_device && m_database && !m_materials.contains(model + "#" + std::to_string(index))) preloadTextures(settingsOf(model, material), jobs);
}

void MaterialCache::preloadTextures(const MaterialAsset& material, JobSystem& jobs) {
    for (const Key& key : texturesOf(material, shaders.asset(material.shader))) {
        if (key.first.empty() || assets::isCameraPicture(key.first) || m_textures.contains(key) || m_imports.pending(taskName(key))) continue;
        Reader read = readerOf(key);
        if (!read) continue;
        m_tasks[taskName(key)] = key;
        m_imports.start(taskName(key), jobs, std::move(read));
    }
}

bool MaterialCache::loadingModel(const std::string& model, const assets::ModelMaterial& material) {
    return !m_tasks.empty() && loadingTextures(settingsOf(model, material));
}

bool MaterialCache::loadingTextures(const MaterialAsset& material) {
    return std::ranges::any_of(texturesOf(material, shaders.asset(material.shader)), [&](const Key& key) { return m_imports.pending(taskName(key)); });
}

bool MaterialCache::loading(const std::string& path) {
    if (m_tasks.empty() || !m_database || m_materials.contains(path)) return false;
    std::vector<std::string> ignored;
    return loadingTextures(parseMaterial(readTextFile(m_database->absolutePath(path)).value_or(std::string()), m_database, ignored));
}

void MaterialCache::update() {
    for (const std::string& changed : shaders.update()) // compiled, or gone: its materials are drawn another way
        for (auto& [path, m] : m_materials)
            if (m->asset.shader == changed) resolve(*m);
    const std::vector<std::string> finished = m_imports.finished();
    if (finished.empty()) return;
    const Key key = m_tasks.extract(finished.front()).mapped(); // one a frame
    finish(key, m_imports.take(finished.front()));
}

void MaterialCache::forgetTextures(const std::function<bool(const std::string&)>& which) {
    std::erase_if(m_tasks, [&](const auto& task) {
        if (!which(task.second.first)) return false;
        (void)m_imports.take(task.first); // it read the old file
        return true;
    });
    std::erase_if(m_textures, [&](const auto& t) {
        if (!which(t.first.first)) return false;
        if (t.second) m_device->destroy(t.second);
        return true;
    });
}

void MaterialCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    skies.onAssetsChanged(changes);
    terrains->onAssetsChanged(changes);
    shaders.onAssetsChanged(changes);
    bool again = false; // what a material's textures are may have changed, or where they are
    for (const assets::AssetChange& c : changes) {
        const std::string& was = c.kind == assets::AssetChange::Kind::Moved ? c.from : c.path;
        if (c.type == assets::AssetType::Material) {
            if (c.kind != assets::AssetChange::Kind::Added) m_materials.erase(was); // get() loads it again
            if (c.kind == assets::AssetChange::Kind::Modified) log::info("Reloaded material {}", c.path);
        } else if (c.type == assets::AssetType::Texture) {
            forgetTextures([&](const std::string& name) { return name == was; });
            again = true;
        } else if (c.type == assets::AssetType::Model && c.kind != assets::AssetChange::Kind::Added) { // and the images inside it
            const auto inside = [&](const std::string& name) { return name.size() > was.size() && name.starts_with(was) && name[was.size()] == '#'; };
            forgetTextures(inside);
            std::erase_if(m_materials, [&](const auto& m) { return inside(m.first); });
        }
    }
    if (again) m_materials.clear();
}

} // namespace ayana::render
