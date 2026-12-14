#pragma once

// Proposals (D-044, D-165): what an AI wants to change, as a list of operations. A Proposal is parsed and checked
// whole before anyone sees it, so an accepted one never stops halfway. Applying goes through an Executor: the editor
// routes it to EditorCommands inside one undo step; tests use the scene directly.
//
// In JSON (the `propose` tool's input):
//   { "title": "Create Crate",
//     "operations": [
//       { "op": "create", "kind": "Cube", "name": "Crate", "position": [2, 0, 0], "as": "crate" },
//       { "op": "set", "target": "$crate", "component": "Collider2D", "fields": { "density": 2 } } ] }
// Objects are named by Guid, or "$name" for one an earlier operation created with "as": "name".

#include "ValueJson.h"

#include <ayana/math/Math.h>
#include <ayana/scene/Prefab.h>
#include <ayana/scene/Scene.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor::assist {

// What `create` can make: the Create menu's object kinds (EditorCommands::Create).
const std::vector<std::string>& createKinds();

struct Operation {
    enum class Kind { Create, Instantiate, Delete, Rename, Reparent, Set, RemoveComponent };
    Kind kind = Kind::Create;
    std::string target;   // Delete, Rename, Reparent, Set, RemoveComponent: an object reference
    std::string as;       // Create, Instantiate: the "$name" later operations use
    std::string what;     // Create: the kind ("Cube"); Instantiate: the prefab's asset path
    std::string name;     // Create, Instantiate (optional), Rename
    std::optional<std::string> parent; // Create, Instantiate, Reparent: a reference; "" = the scene root
    std::optional<math::vec3> position; // Create, Instantiate: world position
    std::string component; // Set, RemoveComponent: the type's name ("Collider2D")
    Json fields;           // Set
};

struct Proposal {
    std::string title;
    std::vector<Operation> operations;
};

// Reads a Proposal from the `propose` tool's input. Returns an error message ("operations[1]: unknown op 'move'"),
// or "" when the JSON has the right shape. Objects, types and values are checked by check().
std::string parseProposal(const Json& input, Proposal& out);

// The parts of applying that go through the editor: each returns the new object, or kNoEntity with `error`.
class Executor {
public:
    virtual ~Executor() = default;
    virtual scene::EntityId create(const std::string& kind, scene::EntityId parent, std::optional<math::vec3> position,
                                   std::string& error) = 0;
    virtual scene::EntityId instantiate(const std::string& prefab, scene::EntityId parent,
                                        std::optional<math::vec3> position, std::string& error) = 0;
    virtual void destroy(scene::EntityId id) = 0;
    virtual void rename(scene::EntityId id, const std::string& name) = 0;
    virtual bool reparent(scene::EntityId id, scene::EntityId parent) = 0;
};

// Applies everything to the scene directly (Scene::create, ...): what check() and the tests use.
class SceneExecutor final : public Executor {
public:
    // `prefabs` may be null: then `instantiate` fails with an error.
    SceneExecutor(scene::Scene& scene, scene::PrefabLibrary* prefabs) : m_scene(scene), m_prefabs(prefabs) {}
    scene::EntityId create(const std::string& kind, scene::EntityId parent, std::optional<math::vec3> position,
                           std::string& error) override;
    scene::EntityId instantiate(const std::string& prefab, scene::EntityId parent, std::optional<math::vec3> position,
                                std::string& error) override;
    void destroy(scene::EntityId id) override { m_scene.destroy(id); }
    void rename(scene::EntityId id, const std::string& name) override { m_scene.info(id).name = name; }
    bool reparent(scene::EntityId id, scene::EntityId parent) override { return m_scene.setParent(id, parent); }

private:
    scene::Scene& m_scene;
    scene::PrefabLibrary* m_prefabs;
};

struct ApplyResult {
    std::string error;                     // "" on success; else which operation failed and why
    std::map<std::string, Guid> created;   // "$name" (without the $) -> the new object's Guid
};

// Applies the operations in order. Stops at the first error (the caller undoes what was applied).
ApplyResult apply(const Proposal& proposal, scene::Scene& scene, Executor& executor);

// Applies to a copy of `scene` and reports the first error, or "": an empty answer means apply() on the real scene
// with the editor's executor won't fail on references, components, fields or values.
std::string check(const Proposal& proposal, const scene::Scene& scene, scene::PrefabLibrary* prefabs);

// One line per operation for the card ("Create Cube 'Crate' at (2, 0, 0)"), with objects named from the scene.
std::vector<std::string> describe(const Proposal& proposal, const scene::Scene& scene);

} // namespace ayana::editor::assist
