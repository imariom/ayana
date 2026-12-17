#include "ayana/render/ModelCache.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Log.h"

#include <cstring>

namespace ayana::render {

static_assert(sizeof(assets::ModelVertex) == sizeof(Vertex), "model vertices upload as render::Vertex");

void ModelCache::init(rhi::Device& device, const assets::AssetDatabase& database) {
    m_device = &device;
    m_database = &database;
}

void ModelCache::shutdown() {
    m_imports.clear();
    for (auto& [path, m] : m_models) release(m);
    for (auto& [path, p] : m_parts) release(p);
    m_models.clear();
    m_parts.clear();
    m_device = nullptr;
}

void ModelCache::release(CachedModel& m) {
    for (CachedModel::Part& p : m.parts) destroyMesh(*m_device, p.mesh);
    m.parts.clear();
    m.points.clear();
    m.corners.clear();
}

void ModelCache::release(Parts& p) {
    for (auto& [name, m] : p.models) release(m);
    p = {};
}

assets::ModelImport ModelCache::settingsOf(std::string_view path) const {
    const assets::AssetInfo* info = m_database->find(path);
    return info ? assets::ModelImport::from(info->settings) : assets::ModelImport{};
}

ModelCache::Imports::Result ModelCache::import(const std::string& path, assets::ModelForm form) const {
    Imports::Result r;
    r.value = assets::importModel(m_database->absolutePath(path), settingsOf(path), m_database->cacheFolder(), &r.error, form);
    return r;
}

void ModelCache::preload(const std::string& path, JobSystem& jobs, assets::ModelForm form) {
    const bool parts = form == assets::ModelForm::Parts;
    if (!m_device || !m_database || (parts ? m_parts.contains(path) : m_models.contains(path))) return;
    m_imports.start(parts ? path + std::string(kParts) : path, jobs,
                    [source = m_database->absolutePath(path), settings = settingsOf(path), cache = m_database->cacheFolder(),
                     form](std::string& error) { return assets::importModel(source, settings, cache, &error, form); });
}

void ModelCache::update() {
    const std::vector<std::string> finished = m_imports.finished();
    if (finished.empty()) return;
    const std::string& name = finished.front();
    if (name.ends_with(kParts)) {
        const std::string path = name.substr(0, name.size() - kParts.size());
        finishParts(path, m_parts[path], m_imports.take(name));
    } else {
        finish(name, m_models[name], m_imports.take(name));
    }
}

void ModelCache::addPart(CachedModel& out, const assets::ModelData& model, const assets::ModelMesh& mesh, const std::string& path) {
    const assets::ModelMaterial& src = model.materials[mesh.material];
    CachedModel::Part part;
    // ModelVertex and Vertex share their layout (position, normal, uv).
    std::vector<Vertex> vertices(mesh.vertices.size());
    std::memcpy(vertices.data(), mesh.vertices.data(), vertices.size() * sizeof(Vertex));
    part.mesh = uploadMesh(*m_device, vertices, mesh.indices, path, mesh.tangents, mesh.skin, mesh.colors);
    part.index = mesh.material;
    part.material.baseColor = src.baseColor.xyz();
    part.material.metallic = src.metallic;
    part.material.roughness = src.roughness;
    if (keepShapes) {
        const auto base = static_cast<u32>(out.points.size());
        for (const assets::ModelVertex& v : mesh.vertices) out.points.push_back(v.position);
        for (const u32 i : mesh.indices) out.corners.push_back(base + i);
    }
    out.parts.push_back(part);
    out.triangles += mesh.indices.size() / 3;
}

void ModelCache::finish(const std::string& path, CachedModel& out, Imports::Result result) {
    release(out);
    out.failed = true;
    out.triangles = 0;
    const std::optional<assets::ModelData>& model = result.value;
    if (!model) {
        log::error("Model {}: {}", path, result.error);
        return;
    }
    for (const assets::ModelMesh& mesh : model->meshes) addPart(out, *model, mesh, path);
    out.materials = model->materials;
    out.boundsMin = model->boundsMin;
    out.boundsMax = model->boundsMax;
    out.failed = false;
    out.revision = ++m_loads;
}

void ModelCache::finishParts(const std::string& path, Parts& out, Imports::Result result) {
    release(out);
    std::optional<assets::ModelData>& model = result.value;
    if (!model) {
        log::error("Model {}: {}", path, result.error);
        return;
    }
    for (const assets::ModelMesh& mesh : model->meshes) {
        CachedModel& m = out.models[model->nodes[static_cast<usize>(mesh.node)].name];
        if (m.parts.empty()) {
            m.materials = model->materials;
            m.revision = ++m_loads;
            m.boundsMin = m.boundsMax = mesh.vertices.front().position;
        }
        for (const assets::ModelVertex& v : mesh.vertices) {
            m.boundsMin = math::min(m.boundsMin, v.position);
            m.boundsMax = math::max(m.boundsMax, v.position);
        }
        addPart(m, *model, mesh, path);
    }
    out.nodes = std::move(model->nodes);
    out.materials = std::move(model->materials);
}

const assets::AssetInfo* ModelCache::modelAt(std::string_view path) const {
    if (!m_device || !m_database) return nullptr;
    const assets::AssetInfo* info = m_database->find(path);
    return info && info->type == assets::AssetType::Model ? info : nullptr;
}

const CachedModel* ModelCache::get(std::string_view path) {
    if (!modelAt(path)) return nullptr;
    auto it = m_models.find(std::string(path));
    if (it == m_models.end()) {
        it = m_models.emplace(std::string(path), CachedModel{}).first;
        finish(it->first, it->second, m_imports.pending(it->first) ? m_imports.take(it->first) : import(it->first, assets::ModelForm::Whole));
    }
    return &it->second;
}

ModelCache::Parts* ModelCache::partsOf(std::string_view path) {
    if (!modelAt(path)) return nullptr;
    auto it = m_parts.find(std::string(path));
    if (it == m_parts.end()) {
        it = m_parts.emplace(std::string(path), Parts{}).first;
        const std::string task = it->first + std::string(kParts);
        finishParts(it->first, it->second, m_imports.pending(task) ? m_imports.take(task) : import(it->first, assets::ModelForm::Parts));
    }
    return &it->second;
}

const CachedModel* ModelCache::get(std::string_view path, std::string_view part) {
    if (part.empty()) return get(path);
    const Parts* p = partsOf(path);
    const auto it = p ? p->models.find(std::string(part)) : decltype(p->models.end()){};
    return p && it != p->models.end() ? &it->second : nullptr;
}

std::span<const assets::ModelNode> ModelCache::parts(std::string_view path) {
    const Parts* p = partsOf(path);
    return p ? std::span<const assets::ModelNode>(p->nodes) : std::span<const assets::ModelNode>{};
}

std::span<const assets::ModelMaterial> ModelCache::loadedMaterials(const std::string& path) const {
    if (const auto it = m_models.find(path); it != m_models.end()) return it->second.materials;
    if (const auto it = m_parts.find(path); it != m_parts.end()) return it->second.materials;
    return {};
}

void ModelCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        for (const std::string& task : {c.path, c.path + std::string(kParts)})
            if (m_imports.pending(task)) (void)m_imports.take(task); // it read the old file: get() loads it again
        const bool removed = c.kind == assets::AssetChange::Kind::Removed;
        if (!removed && c.kind != assets::AssetChange::Kind::Modified) continue;
        if (const auto it = m_parts.find(c.path); it != m_parts.end()) { // loaded again when a part is next drawn
            release(it->second);
            m_parts.erase(it);
        }
        const auto it = m_models.find(c.path);
        if (it == m_models.end()) continue;
        if (removed) {
            release(it->second);
            m_models.erase(it);
        } else {
            finish(it->first, it->second, import(it->first, assets::ModelForm::Whole));
            log::info("Reloaded model {}", c.path);
        }
    }
}

} // namespace ayana::render
