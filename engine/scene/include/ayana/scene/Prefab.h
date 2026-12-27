#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Model.h"
#include "ayana/core/Guid.h"
#include "ayana/reflect/Type.h"
#include "ayana/scene/Scene.h"

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Prefabs (D-037). A prefab asset (.prefab) is a scene file with one root
// entity. An instance is a copy of that tree whose entities carry a PrefabLink
// to their source in the prefab; scene files store instances as the prefab
// plus what differs (overrides), so later prefab changes reach every instance
// except where it overrides them.

namespace ayana::scene {

// Loads prefab assets on demand and reloads them when their file changes.
class PrefabLibrary {
public:
    explicit PrefabLibrary(const assets::AssetDatabase* assets) : m_assets(assets) {}

    // The prefab's content, or null if it is missing or doesn't parse (`error` says why).
    const Scene* get(std::string_view path, std::string* error = nullptr);
    // The copy loaded last, without checking the file (null if never loaded). Lets
    // the editor compare an instance with the previous version after the file changed.
    const Scene* cached(std::string_view path) const {
        const auto it = m_entries.find(std::string(path));
        return it != m_entries.end() ? it->second.scene.get() : nullptr;
    }
    // The next get() reads the file again, though it's the same: something it refers to changed. cached() stays until then.
    void expire(std::string_view path) {
        if (const auto it = m_entries.find(std::string(path)); it != m_entries.end()) it->second.modified = -1;
    }
    // Drops the cached copy (the next get() reloads).
    void forget(std::string_view path) { m_entries.erase(std::string(path)); }
    void clear() { m_entries.clear(); } // another project was opened
    const assets::AssetDatabase* assets() const { return m_assets; }

private:
    struct Entry {
        i64 modified = -1;
        u64 revision = 0; // AssetInfo::revision: a rewrite within one clock tick keeps `modified` (D-162)
        std::unique_ptr<Scene> scene;
        std::string error;
        bool loading = false; // guards against a prefab that contains itself
    };
    const assets::AssetDatabase* m_assets;
    std::unordered_map<std::string, Entry> m_entries;
};

// The Guid an instance gives a prefab part: derived from the instance root and
// the part's source, so it is stable without being saved (and reversible:
// source = partGuid(root, guid)).
inline Guid partGuid(const Guid& instanceRoot, const Guid& source) {
    return {instanceRoot.hi ^ source.hi, instanceRoot.lo ^ source.lo};
}

// Copies `prefab` (its one root and everything under it) into `scene` under
// `parent`, linking every entity. The root gets `rootGuid`; parts get
// `explicitGuids[source]` when given (copied instances) or partGuid().
// Parts whose source is in `removed` (and their children) are left out.
EntityId instantiatePrefab(Scene& scene, const Scene& prefab, std::string_view path, EntityId parent,
                           const Guid& rootGuid = Guid::generate(),
                           const std::unordered_map<Guid, Guid>* explicitGuids = nullptr,
                           const std::vector<Guid>* removed = nullptr);

// The instance root an entity belongs to (itself for a root), or kNoEntity.
EntityId instanceRoot(const Scene& scene, EntityId e);
// The entities of an instance (linked to `root`), root first, in display order.
std::vector<EntityId> instanceEntities(const Scene& scene, EntityId root);

// Whether an instance entity's component (or one field of it, when `field` is
// given) differs from the prefab. Added components count as overridden.
bool isOverridden(const Scene& scene, EntityId e, const Scene& prefab, const reflect::TypeInfo& type,
                  const reflect::FieldInfo* field = nullptr);

// Makes the instance match the prefab again: values, components and removed
// parts. The root keeps its Transform (where the instance sits) and its name;
// objects added under the instance stay.
void revertInstance(Scene& scene, EntityId root, const Scene& prefab);

// The prefab content for an instance as it is now ("Apply"): its linked parts
// with their sources' Guids, plus objects added under it (which become parts:
// their links are added to the scene). The root's Transform is reset.
Scene prefabFromInstance(Scene& scene, EntityId root);

// Makes a prefab from an ordinary object tree: returns its content and links
// the objects to it in place (they become an instance, keeping their Guids).
Scene makePrefab(Scene& scene, EntityId root, std::string_view path);

// A model's parts as a prefab called `name`: an object for each node, placed as in the model, showing its part of the file at
// `path` (D-243). `model` was loaded as ModelForm::Parts.
Scene modelPrefab(const assets::ModelData& model, std::string_view path, std::string_view name);

// The prefab at `path` changed from `oldPrefab` to `newPrefab`: updates every
// instance in the scene. Values the instance didn't override (equal to the old
// prefab) take the new value; parts and components follow the prefab unless
// the instance removed or added them. Returns the number of instances.
usize updatePrefabInstances(Scene& scene, std::string_view path, const Scene& oldPrefab, const Scene& newPrefab);

} // namespace ayana::scene
