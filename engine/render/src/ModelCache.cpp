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
    m_models.clear();
    m_device = nullptr;
}

void ModelCache::release(CachedModel& m) {
    for (CachedModel::Part& p : m.parts) destroyMesh(*m_device, p.mesh);
    m.parts.clear();
}

assets::ModelImport ModelCache::settingsOf(std::string_view path) const {
    const assets::AssetInfo* info = m_database->find(path);
    return info ? assets::ModelImport::from(info->settings) : assets::ModelImport{};
}

void ModelCache::load(const std::string& path, CachedModel& out) {
    Imports::Result r;
    r.value = assets::importModel(m_database->absolutePath(path), settingsOf(path), m_database->cacheFolder(), &r.error);
    finish(path, out, std::move(r));
}

void ModelCache::preload(const std::string& path, JobSystem& jobs) {
    if (!m_device || !m_database || m_models.contains(path)) return;
    m_imports.start(path, jobs,
                    [source = m_database->absolutePath(path), settings = settingsOf(path),
                     cache = m_database->cacheFolder()](std::string& error) {
                        return assets::importModel(source, settings, cache, &error);
                    });
}

void ModelCache::update() {
    const std::vector<std::string> finished = m_imports.finished();
    if (!finished.empty()) finish(finished.front(), m_models[finished.front()], m_imports.take(finished.front()));
}

void ModelCache::finish(const std::string& path, CachedModel& out, Imports::Result result) {
    release(out);
    out.failed = true;
    const std::optional<assets::ModelData>& model = result.value;
    if (!model) {
        log::error("Model {}: {}", path, result.error);
        return;
    }
    bool textured = false;
    for (const assets::ModelMesh& mesh : model->meshes) {
        const assets::ModelMaterial& src = model->materials[mesh.material];
        textured |= !src.baseColorTexture.empty();
        CachedModel::Part part;
        // ModelVertex and Vertex share their layout (position, normal, uv).
        std::vector<Vertex> vertices(mesh.vertices.size());
        std::memcpy(vertices.data(), mesh.vertices.data(), vertices.size() * sizeof(Vertex));
        part.mesh = uploadMesh(*m_device, vertices, mesh.indices, path, mesh.tangents, mesh.skin);
        part.material.baseColor = src.baseColor.xyz();
        part.material.metallic = src.metallic;
        part.material.roughness = src.roughness;
        out.parts.push_back(part);
    }
    if (textured) log::warn("Model {}: base color textures are not rendered yet (M4); using the color factors", path);
    out.boundsMin = model->boundsMin;
    out.boundsMax = model->boundsMax;
    out.triangles = model->triangleCount();
    out.failed = false;
    ++out.revision;
}

const CachedModel* ModelCache::get(std::string_view path) {
    if (!m_device || !m_database) return nullptr;
    const assets::AssetInfo* info = m_database->find(path);
    if (!info || info->type != assets::AssetType::Model) return nullptr;
    auto it = m_models.find(std::string(path));
    if (it == m_models.end()) {
        it = m_models.emplace(std::string(path), CachedModel{}).first;
        if (m_imports.pending(it->first)) finish(it->first, it->second, m_imports.take(it->first));
        else load(it->first, it->second);
    }
    return &it->second;
}

void ModelCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        if (m_imports.pending(c.path)) (void)m_imports.take(c.path); // it read the old file: get() loads it again
        auto it = m_models.find(c.path);
        if (it == m_models.end()) continue;
        if (c.kind == assets::AssetChange::Kind::Removed) {
            release(it->second);
            m_models.erase(it);
        } else if (c.kind == assets::AssetChange::Kind::Modified) {
            load(it->first, it->second);
            log::info("Reloaded model {}", c.path);
        }
    }
}

} // namespace ayana::render
