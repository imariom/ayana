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
    for (auto& [path, m] : m_models) release(m);
    m_models.clear();
    m_device = nullptr;
}

void ModelCache::release(CachedModel& m) {
    for (CachedModel::Part& p : m.parts) destroyMesh(*m_device, p.mesh);
    m.parts.clear();
}

void ModelCache::load(const std::string& path, CachedModel& out) {
    release(out);
    out.failed = true;
    std::string error;
    const assets::AssetInfo* info = m_database->find(path);
    const auto model = assets::importModel(m_database->absolutePath(path),
                                           info ? assets::ModelImport::from(info->settings) : assets::ModelImport{},
                                           m_database->cacheFolder(), &error);
    if (!model) {
        log::error("Model {}: {}", path, error);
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
        part.mesh = uploadMesh(*m_device, vertices, mesh.indices, path);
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
        load(it->first, it->second);
    }
    return &it->second;
}

void ModelCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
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
