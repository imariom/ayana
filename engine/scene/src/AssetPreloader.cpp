#include "ayana/scene/AssetPreloader.h"

#include "ayana/core/Files.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/SceneFile.h"
#include "ayana/scene/Timeline.h"

#include <algorithm>
#include <map>
#include <set>
#include <span>

namespace ayana::scene {

namespace {

void collect(const reflect::TypeInfo& type, const void* object, std::set<std::string>& out);

void collectValue(const reflect::FieldInfo& field, const reflect::TypeDesc& type, const void* value, std::set<std::string>& out) {
    if (type.kind == reflect::Kind::String && field.attributes.has("Asset")) {
        if (const auto& path = *static_cast<const std::string*>(value); !path.empty()) out.insert(path);
    } else if (type.kind == reflect::Kind::Struct) {
        if (const reflect::TypeInfo* t = reflect::registry().find(type.type)) collect(*t, value, out);
    } else if (type.kind == reflect::Kind::Vector) {
        auto* items = const_cast<void*>(value); // the accessors take void*; nothing is written
        for (usize i = 0; i < type.vector.size(items); ++i) collectValue(field, *type.element, type.vector.at(items, i), out);
    }
}

void collect(const reflect::TypeInfo& type, const void* object, std::set<std::string>& out) {
    for (const reflect::FieldInfo& f : type.fields) collectValue(f, *f.type, f.get(const_cast<void*>(object)), out);
}

// Files that name others: scenes, prefabs, UI documents, timelines (their sounds), animators (their clips) and clips (their sheet).
bool namesOthers(assets::AssetType t) {
    using enum assets::AssetType;
    return t == Scene || t == Animator || t == Animation || t == Timeline || assets::isPrefabLike(t);
}

} // namespace

std::vector<std::string> assetReferences(const Scene& scene) {
    registerReflection();
    std::set<std::string> out;
    auto& world = const_cast<Scene&>(scene).world(); // read only
    for (const reflect::TypeInfo* t : reflect::registry().components())
        for (const EntityId id : scene.all())
            if (const void* c = t->component->get(world, id)) collect(*t, c, out);
    return {out.begin(), out.end()};
}

void AssetPreloader::init(const assets::AssetDatabase& database, JobSystem& jobs, render::TextureCache* textures,
                          render::ModelCache* models, render::MaterialCache* materials) {
    m_database = &database;
    m_jobs = &jobs;
    m_textures = textures;
    m_models = models;
    m_materials = materials;
    m_started.clear();
    m_modelTextures.clear();
}

bool AssetPreloader::start(std::string_view path, std::string& error, const Scene* opened) {
    const assets::AssetInfo* asset = m_database ? m_database->find(path) : nullptr;
    if (!asset || asset->type == assets::AssetType::Folder) {
        error = "no such asset";
        return false;
    }
    std::set<std::string> needs;
    std::set<std::string> seen{asset->path};
    std::map<std::string, std::set<assets::ModelForm>> forms; // how scenes show each model
    std::vector<std::string> open; // files that name others, read in turn
    if (namesOthers(asset->type)) open.push_back(asset->path);
    else needs.insert(asset->path);
    for (usize i = 0; i < open.size(); ++i) {
        const assets::AssetInfo& file = *m_database->find(open[i]);
        const std::filesystem::path source = m_database->absolutePath(file.path);
        std::vector<std::string> refs;
        std::vector<std::string> ignored; // whoever plays a broken file reports it
        if (file.type == assets::AssetType::Animator) {
            for (const auto& state : parseAnimator(readTextFile(source).value_or(std::string()), ignored).states) refs.push_back(state.clip);
        } else if (file.type == assets::AssetType::Timeline) {
            for (const auto& track : parseTimeline(readTextFile(source).value_or(std::string()), ignored).tracks)
                if (track.kind == Timeline::Track::Kind::Sound)
                    for (const auto& sound : track.items) refs.push_back(sound.name);
        } else if (file.type == assets::AssetType::Animation) {
            refs.push_back(parseClip(readTextFile(source).value_or(std::string()), ignored).texture);
        } else {
            std::string why;
            const bool here = i == 0 && opened;
            const std::optional<Scene> read = here ? std::nullopt : loadSceneFile(source, &why, m_database, &ignored);
            if (const Scene* scene = here ? opened : read ? &*read : nullptr) {
                refs = assetReferences(*scene);
                for (const EntityId e : scene->all())
                    if (const MeshRenderer* m = scene->get<MeshRenderer>(e); m && !m->model.empty())
                        forms[m->model].insert(scene->has<Animator3D>(e) ? assets::ModelForm::Animated : m->part.empty() ? assets::ModelForm::Whole : assets::ModelForm::Parts);
            } else if (i == 0) {
                error = why;
                return false;
            }
        }
        for (const std::string& ref : refs) {
            const assets::AssetInfo* a = m_database->find(ref);
            if (!a || !seen.insert(a->path).second) continue;
            if (namesOthers(a->type)) open.push_back(a->path);
            else needs.insert(a->path);
        }
    }
    std::vector<std::string>& list = m_started[asset->path];
    list.clear();
    for (const std::string& need : needs) {
        const assets::AssetType type = m_database->find(need)->type;
        if (type == assets::AssetType::Texture && m_textures) {
            m_textures->preload(need, *m_jobs);
        } else if (type == assets::AssetType::Model && m_models) {
            const auto shown = forms.find(need);
            if (shown == forms.end()) m_models->preload(need, *m_jobs);
            else for (const assets::ModelForm form : shown->second) m_models->preload(need, *m_jobs, form);
            if (m_materials) m_modelTextures.insert(need);
        } else if (type == assets::AssetType::Material && m_materials) {
            m_materials->preload(need, *m_jobs); // and its textures
        } else if (type == assets::AssetType::Sky && m_materials) {
            m_materials->skies.preload(need, *m_jobs);
        } else {
            continue;
        }
        list.push_back(need);
    }
    return true;
}

bool AssetPreloader::ready(const std::string& path) const {
    if (m_modelTextures.contains(path)) return false; // its meshes say which those are
    if (m_models && m_materials &&
        std::ranges::any_of(m_models->loadedMaterials(path), [&](const assets::ModelMaterial& m) { return m_materials->loadingModel(path, m); }))
        return false;
    return !(m_textures && m_textures->loading(path)) && !(m_models && m_models->loading(path)) &&
           !(m_materials && (m_materials->loading(path) || m_materials->skies.loading(path)));
}

usize AssetPreloader::count(std::string_view path) const {
    const auto it = m_started.find(std::string(path));
    return it == m_started.end() ? 0 : it->second.size();
}

float AssetPreloader::progress(std::string_view path) const {
    const auto it = m_started.find(std::string(path));
    if (it == m_started.end()) return 0.0f;
    if (it->second.empty()) return 1.0f;
    const auto done = std::count_if(it->second.begin(), it->second.end(), [this](const std::string& p) { return ready(p); });
    return static_cast<float>(done) / static_cast<float>(it->second.size());
}

void AssetPreloader::update() {
    if (m_textures) m_textures->update();
    if (m_models) m_models->update();
    std::erase_if(m_modelTextures, [this](const std::string& path) {
        if (m_models->loading(path)) return false;
        const std::span<const assets::ModelMaterial> materials = m_models->loadedMaterials(path);
        for (u32 i = 0; i < materials.size(); ++i) m_materials->preloadModel(path, i, materials[i], *m_jobs);
        return true;
    });
    if (m_materials) m_materials->update();
}

} // namespace ayana::scene
