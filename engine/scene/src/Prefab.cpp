#include "ayana/scene/Prefab.h"

#include "ayana/core/Log.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/SceneDelta.h"
#include "ayana/scene/SceneFile.h"
#include "ayana/scene/ScriptList.h"
#include "ayana/scene/Ui.h"

#include <algorithm>
#include <unordered_set>

namespace ayana::scene {

using reflect::TypeInfo;

// ---- PrefabLibrary ----

const Scene* PrefabLibrary::get(std::string_view path, std::string* error) {
    const assets::AssetInfo* asset = m_assets ? m_assets->find(path) : nullptr;
    if (!asset) {
        if (error) *error = std::string("prefab not found: ") + std::string(path);
        return nullptr;
    }
    Entry& e = m_entries[std::string(path)];
    if (e.loading) {
        if (error) *error = std::string("prefab contains itself: ") + std::string(path);
        return nullptr;
    }
    if (e.modified != asset->modified || e.revision != asset->revision) {
        e.modified = asset->modified;
        e.revision = asset->revision;
        e.loading = true;
        e.error.clear();
        std::optional<Scene> loaded = loadSceneFile(m_assets->absolutePath(path), &e.error, m_assets, nullptr, this);
        e.loading = false;
        e.scene = loaded ? std::make_unique<Scene>(std::move(*loaded)) : nullptr;
        if (!e.scene) log::error("Prefab {}: {}", path, e.error);
    }
    if (!e.scene && error) *error = e.error;
    return e.scene.get();
}

// ---- Helpers ----

namespace {

// The components prefabs carry: every reflected one except the Scene-managed Hierarchy and the link itself.
const std::vector<const TypeInfo*>& prefabComponents() {
    static const std::vector<const TypeInfo*> types = [] {
        registerReflection();
        std::vector<const TypeInfo*> out;
        for (const TypeInfo* t : reflect::registry().components())
            if (t->id != reflect::typeId<Hierarchy>() && t->id != reflect::typeId<PrefabLink>()) out.push_back(t);
        return out;
    }();
    return types;
}

ecs::World& mutableWorld(const Scene& s) { return const_cast<ecs::World&>(s.world()); } // ComponentOps::get isn't const

bool isCore(const TypeInfo& t) { return t.id == reflect::typeId<EntityInfo>() || t.id == reflect::typeId<Transform>(); }

// Sets `dst`'s component of type `t` to `src`'s (adding it), or removes it when `src` has none.
void copyComponent(const TypeInfo& t, Scene& dst, EntityId d, const Scene& src, EntityId s) {
    // An object's eye and lock are of the scene it's in (D-390). A UI document's are its own (D-128).
    if (t.id == reflect::typeId<UiEditorFlags>() && !src.has<UiRect>(s) && !src.has<UiCanvas>(s)) return;
    const void* from = t.component->get(mutableWorld(src), s);
    void* to = t.component->get(dst.world(), d);
    if (!from) {
        if (to && !isCore(t)) t.component->remove(dst.world(), d);
        return;
    }
    if (!to) to = t.component->add(dst.world(), d);
    t.copy(to, from);
}

void copyAllComponents(Scene& dst, EntityId d, const Scene& src, EntityId s) {
    for (const TypeInfo* t : prefabComponents()) copyComponent(*t, dst, d, src, s);
}

// The prefab entities that belong to the instance: its first root and everything under it.
std::vector<EntityId> prefabEntities(const Scene& prefab) {
    if (prefab.roots().empty()) return {};
    const EntityId root = prefab.roots().front();
    std::vector<EntityId> out;
    for (const EntityId e : prefab.all())
        if (prefab.isDescendantOf(e, root)) out.push_back(e);
    return out;
}

std::vector<EntityId> subtreeOf(const Scene& scene, EntityId root) {
    std::vector<EntityId> out{root};
    for (usize i = 0; i < out.size(); ++i) {
        const std::vector<EntityId>& kids = scene.children(out[i]);
        out.insert(out.end(), kids.begin(), kids.end());
    }
    return out;
}

// An instance's Scripts follow the prefab's entry by entry and property by property (D-095). A missing
// component counts as an empty list.
void mergeScriptList(Scene& scene, EntityId instance, const Scripts* oldPrefab, const Scripts* newPrefab) {
    if (!oldPrefab && !newPrefab) return;
    Scripts* mine = scene.get<Scripts>(instance);
    Scripts merged = mergeScripts(oldPrefab ? *oldPrefab : Scripts{}, newPrefab ? *newPrefab : Scripts{},
                                  mine ? *mine : Scripts{});
    if (merged.entries.empty() && !newPrefab) scene.remove<Scripts>(instance);
    else if (mine) *mine = std::move(merged);
    else if (!merged.entries.empty()) scene.set(instance, std::move(merged));
}

EntityId createPart(Scene& scene, const Scene& prefab, EntityId src, EntityId parent, const Guid& guid,
                    std::string_view path, const Guid& rootGuid) {
    EntityId id = scene.create(prefab.name(src), parent, guid);
    if (id == kNoEntity) id = scene.create(prefab.name(src), parent); // Guid taken (e.g. pasted twice): a fresh one
    copyAllComponents(scene, id, prefab, src);
    scene.set(id, PrefabLink{std::string(path), prefab.guid(src), rootGuid});
    return id;
}

} // namespace

// ---- Instances ----

EntityId instantiatePrefab(Scene& scene, const Scene& prefab, std::string_view path, EntityId parent, const Guid& rootGuid,
                           const std::unordered_map<Guid, Guid>* explicitGuids, const std::vector<Guid>* removed) {
    const std::vector<EntityId> parts = prefabEntities(prefab);
    if (parts.empty()) return kNoEntity;
    std::unordered_map<Guid, EntityId> made; // source -> instance entity
    EntityId root = kNoEntity;
    for (const EntityId src : parts) {
        const Guid sg = prefab.guid(src);
        EntityId target = parent;
        if (src != parts.front()) {
            if (removed && std::find(removed->begin(), removed->end(), sg) != removed->end()) continue;
            const auto p = made.find(prefab.guid(prefab.parent(src)));
            if (p == made.end()) continue; // under a removed part
            target = p->second;
        }
        Guid guid = src == parts.front() ? rootGuid : partGuid(rootGuid, sg);
        if (explicitGuids && src != parts.front())
            if (const auto it = explicitGuids->find(sg); it != explicitGuids->end()) guid = it->second;
        const EntityId id = createPart(scene, prefab, src, target, guid, path, rootGuid);
        made.emplace(sg, id);
        if (root == kNoEntity) root = id;
    }
    return root;
}

EntityId instanceRoot(const Scene& scene, EntityId e) {
    const PrefabLink* link = scene.get<PrefabLink>(e);
    return link ? scene.find(link->instance) : kNoEntity;
}

std::vector<EntityId> instanceEntities(const Scene& scene, EntityId root) {
    std::vector<EntityId> out;
    if (!scene.exists(root)) return out;
    const Guid rootGuid = scene.guid(root);
    for (const EntityId e : subtreeOf(scene, root))
        if (const PrefabLink* link = scene.get<PrefabLink>(e); link && link->instance == rootGuid) out.push_back(e);
    return out;
}

bool isOverridden(const Scene& scene, EntityId e, const Scene& prefab, const TypeInfo& type, const reflect::FieldInfo* field) {
    const PrefabLink* link = scene.get<PrefabLink>(e);
    if (!link) return false;
    const EntityId src = prefab.find(link->source);
    if (src == kNoEntity) return false;
    const void* mine = type.component->get(mutableWorld(scene), e);
    const void* theirs = type.component->get(mutableWorld(prefab), src);
    if (!mine) return false;
    if (!theirs) return true; // added on the instance
    if (field) return !reflect::valuesEqual(*field->type, field->get(mine), field->get(theirs));
    return !sameComponentValues(type, mine, theirs);
}

void revertInstance(Scene& scene, EntityId root, const Scene& prefab) {
    const PrefabLink* rootLink = scene.get<PrefabLink>(root);
    if (!rootLink) return;
    const std::string path = rootLink->prefab;
    const Guid rootGuid = scene.guid(root);
    std::unordered_map<Guid, EntityId> bySource;
    for (const EntityId e : instanceEntities(scene, root)) {
        const Guid source = scene.get<PrefabLink>(e)->source;
        bySource.emplace(source, e);
        const EntityId src = prefab.find(source);
        if (src == kNoEntity) continue;
        const std::string name = scene.name(e);
        for (const TypeInfo* t : prefabComponents()) {
            if (e == root && t->id == reflect::typeId<Transform>()) continue; // where the instance sits
            copyComponent(*t, scene, e, prefab, src);
        }
        if (e == root) scene.info(e).name = name; // and what it's called
    }
    // Parts the instance removed come back.
    for (const EntityId src : prefabEntities(prefab)) {
        const Guid sg = prefab.guid(src);
        if (bySource.contains(sg)) continue;
        const auto p = bySource.find(prefab.guid(prefab.parent(src)));
        if (p == bySource.end()) continue;
        bySource.emplace(sg, createPart(scene, prefab, src, p->second, partGuid(rootGuid, sg), path, rootGuid));
    }
}

Scene prefabFromInstance(Scene& scene, EntityId root) {
    const PrefabLink rootLink = *scene.get<PrefabLink>(root);
    const Guid rootGuid = scene.guid(root);
    Scene prefab(scene.name(root));
    std::unordered_map<EntityId, EntityId> made; // instance entity -> prefab entity
    for (const EntityId e : subtreeOf(scene, root)) {
        // Objects added under the instance become parts (with the Guid partGuid() gives them back).
        PrefabLink* link = scene.get<PrefabLink>(e);
        if (!link || link->instance != rootGuid)
            link = &scene.set(e, PrefabLink{rootLink.prefab, partGuid(rootGuid, scene.guid(e)), rootGuid});
        const EntityId parent = e == root ? kNoEntity : made.at(scene.parent(e));
        const EntityId p = prefab.create(scene.name(e), parent, link->source);
        copyAllComponents(prefab, p, scene, e);
        made.emplace(e, p);
    }
    prefab.transform(made.at(root)).position = {}; // instances say where they are
    return prefab;
}

Scene makePrefab(Scene& scene, EntityId root, std::string_view path) {
    // Children that belonged to another instance become parts of this prefab.
    scene.set(root, PrefabLink{std::string(path), Guid::generate(), scene.guid(root)});
    return prefabFromInstance(scene, root);
}

usize updatePrefabInstances(Scene& scene, std::string_view path, const Scene& oldPrefab, const Scene& newPrefab) {
    std::vector<EntityId> roots;
    for (const EntityId e : scene.all())
        if (const PrefabLink* l = scene.get<PrefabLink>(e); l && l->prefab == path && l->instance == scene.guid(e))
            roots.push_back(e);
    ecs::World& world = scene.world();
    for (const EntityId root : roots) {
        const Guid rootGuid = scene.guid(root);
        std::unordered_map<Guid, EntityId> bySource;
        for (const EntityId e : instanceEntities(scene, root)) bySource.emplace(scene.get<PrefabLink>(e)->source, e);
        std::unordered_set<Guid> skipped; // parts the instance removed (and what's under them)
        for (const EntityId n : prefabEntities(newPrefab)) {
            const Guid sg = newPrefab.guid(n);
            const EntityId o = oldPrefab.find(sg);
            const auto found = bySource.find(sg);
            if (found == bySource.end()) {
                const Guid parentSource = newPrefab.guid(newPrefab.parent(n));
                if (o != kNoEntity || skipped.contains(parentSource)) { // removed on the instance: stays removed
                    skipped.insert(sg);
                    continue;
                }
                const auto p = bySource.find(parentSource); // a new part
                if (p == bySource.end()) continue;
                bySource.emplace(sg, createPart(scene, newPrefab, n, p->second, partGuid(rootGuid, sg), path, rootGuid));
                continue;
            }
            const EntityId i = found->second;
            mergeScriptList(scene, i, o != kNoEntity ? oldPrefab.get<Scripts>(o) : nullptr, newPrefab.get<Scripts>(n));
            for (const TypeInfo* t : prefabComponents()) {
                if (t->id == reflect::typeId<Scripts>()) continue;
                const void* cn = t->component->get(mutableWorld(newPrefab), n);
                const void* co = o != kNoEntity ? t->component->get(mutableWorld(oldPrefab), o) : nullptr;
                void* ci = t->component->get(world, i);
                if (cn && !co) { // added to the prefab
                    if (!ci) t->copy(t->component->add(world, i), cn);
                } else if (!cn && co) { // removed from the prefab: unless the instance changed it
                    if (ci && sameComponentValues(*t, ci, co) && !isCore(*t)) t->component->remove(world, i);
                } else if (cn && co && ci) { // fields the instance didn't override follow the prefab
                    for (const reflect::FieldInfo& f : t->fields) {
                        if (f.attributes.flag("Transient")) continue;
                        if (i == root && t->id == reflect::typeId<Transform>()) continue;
                        // An instance is called what its object is called: applying "Coin (2)" must not
                        // rename the other coins (the root's name never follows the prefab).
                        if (i == root && t->id == reflect::typeId<EntityInfo>() && f.name == "name") continue;
                        if (reflect::valuesEqual(*f.type, f.get(ci), f.get(co)))
                            reflect::copyValue(*f.type, f.get(ci), f.get(cn));
                    }
                }
            }
        }
        // Parts removed from the prefab go away.
        for (const auto& [source, e] : bySource)
            if (newPrefab.find(source) == kNoEntity && oldPrefab.find(source) != kNoEntity && e != root) scene.destroy(e);
    }
    return roots.size();
}

Scene modelPrefab(const assets::ModelData& model, std::string_view path, std::string_view name) {
    Scene out;
    const EntityId root = out.create(std::string(name));
    std::vector<bool> shown(model.nodes.size());
    for (const assets::ModelMesh& m : model.meshes) shown[static_cast<usize>(m.node)] = true;
    // A model's only root is the prefab's, unless it's moved or turned: an instance's root says where the instance is.
    const auto tops = std::ranges::count_if(model.nodes, [](const assets::ModelNode& n) { return n.parent < 0; });
    const auto still = [](const assets::ModelNode& n) {
        return math::length(n.position) == 0.0f && n.rotation.w == 1.0f && n.scale.x == 1.0f && n.scale.y == 1.0f && n.scale.z == 1.0f;
    };
    const bool shared = tops == 1 && still(model.nodes.front());
    std::vector<EntityId> made;
    for (usize i = 0; i < model.nodes.size(); ++i) {
        const assets::ModelNode& n = model.nodes[i];
        const EntityId e = shared && i == 0 ? root : out.create(n.name);
        if (e != root) {
            out.setParent(e, n.parent < 0 ? root : made[static_cast<usize>(n.parent)], kNoEntity, false);
            Transform& t = out.transform(e);
            t.position = n.position;
            t.rotation = n.rotation;
            t.scale = n.scale;
        }
        if (shown[i]) {
            MeshRenderer mesh;
            mesh.model = path;
            mesh.part = n.name;
            mesh.material.baseColor = {1.0f, 1.0f, 1.0f}; // no tint
            out.set(e, mesh);
        }
        made.push_back(e);
    }
    return out;
}

} // namespace ayana::scene
