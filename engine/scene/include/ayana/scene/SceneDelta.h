#pragma once

#include "ayana/core/Guid.h"
#include "ayana/reflect/Type.h"
#include "ayana/scene/Scene.h"

#include <memory>
#include <string_view>
#include <vector>

// What changed between two versions of a scene, entity by entity (D-036). The
// editor's undo history stores one of these per step instead of whole scene
// copies: memory grows with the size of the edit, not the size of the scene.

namespace ayana::scene {

// An owned copy of one component, made through reflection.
class ComponentValue {
public:
    ComponentValue(const reflect::TypeInfo& type, const void* source);
    ~ComponentValue();
    ComponentValue(const ComponentValue& other);
    ComponentValue& operator=(const ComponentValue& other);
    ComponentValue(ComponentValue&& other) noexcept;
    ComponentValue& operator=(ComponentValue&& other) noexcept;

    const reflect::TypeInfo& type() const { return *m_type; }
    void* data() { return m_data; }
    const void* data() const { return m_data; }

private:
    void release();
    const reflect::TypeInfo* m_type;
    void* m_data;
};

// One entity as it was at some point: its components (every reflected one
// except Hierarchy), its parent and where it sat among its siblings. Entities
// are identified by Guid so a deleted entity comes back as itself.
struct EntityState {
    Guid guid;
    bool exists = false;
    Guid parent;      // null: a root
    Guid nextSibling; // null: last among its siblings
    usize order = 0;  // position in the scene's display order (apply() needs it)
    std::vector<ComponentValue> components;
};

struct SceneDelta {
    std::vector<EntityState> before; // the changed entities in the old scene (exists = false: it was created)
    std::vector<EntityState> after;  // ... and in the new one (exists = false: it was deleted)
    bool empty() const { return before.empty(); }
};

// Equal as far as undo is concerned: Transient fields (runtime state such as
// animation clocks) don't count; a type's own operator== is used when it has one.
bool sameComponentValues(const reflect::TypeInfo& type, const void* a, const void* b);

// Captures an entity's state (exists = false if the Guid isn't in the scene).
EntityState captureEntity(const Scene& scene, const Guid& guid);
// Whether an entity is still as `state` says (as undo counts it: Transient fields don't), without copying it.
bool entityMatches(const Scene& scene, EntityId id, const EntityState& state);

// Every entity whose components, parent or sibling position differ, plus
// created and deleted ones.
SceneDelta diffScenes(const Scene& before, const Scene& after);

// Makes the scene match the states: creates missing entities (with their
// Guids), sets their components, parents and order, and deletes the ones
// that shouldn't exist. Undo applies a delta's `before`, redo its `after`.
void applyStates(Scene& scene, const std::vector<EntityState>& states);

// Rewrites asset fields equal to `from` inside one reflected object (asset moves).
usize renameAssetReferences(const reflect::TypeInfo& type, void* object, std::string_view from, std::string_view to);

} // namespace ayana::scene
