#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/core/JobSystem.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/ModelCache.h"
#include "ayana/render/TextureCache.h"

#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

class Scene;

// Every asset path the components of a scene name (AYANA_FIELD(Asset = ...)), sorted, each once.
std::vector<std::string> assetReferences(const Scene& scene);

// Loads what a scene, prefab, texture, model or material needs ahead of its use (assets.preload, D-206): files are read and
// decoded on worker threads while the game goes on. Without it they load when first drawn.
class AssetPreloader {
public:
    // Null caches (a headless run) have nothing to load: everything is ready at once.
    void init(const assets::AssetDatabase& database, JobSystem& jobs, render::TextureCache* textures,
              render::ModelCache* models, render::MaterialCache* materials = nullptr);

    // Starts loading `path` and what it names. False, with `error` set, if there's no such asset or a scene can't be read.
    // `open`: the scene at `path`, if it has been read already.
    bool start(std::string_view path, std::string& error, const Scene* open = nullptr);
    // How many files start(path) asked for.
    usize count(std::string_view path) const;
    // How much of what start(path) asked for is ready, 0 to 1. 0 for a path never started.
    float progress(std::string_view path) const;
    // Once a frame: hands finished work to the GPU, a limited amount each time.
    void update();

private:
    bool ready(const std::string& path) const;

    const assets::AssetDatabase* m_database = nullptr;
    JobSystem* m_jobs = nullptr;
    render::TextureCache* m_textures = nullptr;
    render::ModelCache* m_models = nullptr;
    render::MaterialCache* m_materials = nullptr;
    std::unordered_map<std::string, std::vector<std::string>> m_started; // path -> the textures, models and materials it needs
    std::set<std::string> m_modelTextures; // models whose own textures start once the model itself is loaded
};

} // namespace ayana::scene
