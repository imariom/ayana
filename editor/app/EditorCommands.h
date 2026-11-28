#pragma once

#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneDelta.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

struct EditorContext;

// Scene edits shared by the menus, the Hierarchy, the Scene view and the
// Inspector, plus the undo history.
//
// Undo (D-036): a stack of named steps, each a SceneDelta (the changed
// entities before and after). The commands keep one baseline copy of the scene
// as of the last step; when an edit ends, the difference to the baseline
// becomes the next step. An edit is an ImGui value change inside the Inspector
// or an explicit markEdit() from tools (gizmos, tile painting, structural
// commands); it stays one step while a widget or the viewport is held.
class EditorCommands {
public:
    enum class Create { Empty, Cube, Sphere, Sprite, Tilemap, DirectionalLight, Camera, AudioSource };

    explicit EditorCommands(EditorContext& ctx) : m_ctx(ctx) {}

    // --- Creation (selects the new entity) ---
    // `at`: world position; default is in front of the editor camera (3D) or
    // the 2D view center.
    scene::EntityId create(Create what, scene::EntityId parent = scene::kNoEntity,
                           std::optional<math::vec3> at = std::nullopt);
    scene::EntityId createSprite(const std::string& texturePath, scene::EntityId parent = scene::kNoEntity,
                                 std::optional<math::vec3> at = std::nullopt);
    scene::EntityId createModel(const std::string& modelPath, scene::EntityId parent = scene::kNoEntity,
                                std::optional<math::vec3> at = std::nullopt);
    scene::EntityId createAudioSource(const std::string& clipPath, scene::EntityId parent = scene::kNoEntity,
                                      std::optional<math::vec3> at = std::nullopt);
    math::vec3 spawnPoint() const;

    // --- Selection-based edits ---
    void deleteSelected();
    void duplicateSelected();
    void copySelected();
    void cutSelected();
    void paste(scene::EntityId parent);
    bool canPaste() const { return m_clipboard && !m_clipboard->roots().empty(); }
    bool hasSelection() const;

    // --- Prefabs (D-037) ---
    // An instance of the prefab at `path` (selected). `at`: world position, as for create().
    scene::EntityId instantiatePrefab(const std::string& path, scene::EntityId parent = scene::kNoEntity,
                                      std::optional<math::vec3> at = std::nullopt);
    // Saves the object tree as Prefabs/<name>.prefab and makes it an instance of it. Empty on success.
    std::string createPrefab(scene::EntityId root);
    // On the instance `e` belongs to: write it to its prefab (other instances follow) / go back to the
    // prefab's values / make it ordinary objects.
    std::string applyPrefab(scene::EntityId e);
    void revertPrefab(scene::EntityId e);
    void unpackPrefab(scene::EntityId e);

    // --- Hierarchy edits ---
    void rename(scene::EntityId id, const std::string& name);
    bool reparent(scene::EntityId id, scene::EntityId parent, scene::EntityId before);

    // --- Undo ---
    // Marks the scene as edited this frame. `name` labels the undo step ("Create Cube");
    // without one the step is named from what changed ("Change Light on Sun").
    void markEdit(std::string_view name = {}) {
        m_editedThisFrame = true;
        if (!name.empty() && m_pendingName.empty()) m_pendingName = name;
    }
    bool canUndo() const { return !m_undo.empty() && !playing(); }
    bool canRedo() const { return !m_redo.empty() && !playing(); }
    void undo();
    void redo();
    // History for the Undo History panel: steps applied (oldest first) and undone (next redo first).
    usize redoCount() const { return m_redo.size(); }
    const std::string& undoName(usize i) const { return m_undo[i].name; }
    const std::string& redoName(usize i) const { return m_redo[m_redo.size() - 1 - i].name; }
    // Undoes or redoes until `applied` steps are applied (0 = the scene as opened).
    void jumpTo(usize applied);
    // A discrete command (create, delete, paste, ...) is its own undo step: commits
    // whatever was edited before it, then marks the edit with `name` (empty: named
    // from what changed).
    void beginCommand(std::string_view name = {});
    // Called once per frame after the UI is built.
    void endFrame();
    // Drops the history (new scene, project change).
    void clearHistory();
    usize undoCount() const { return m_undo.size(); }
    // Unsaved changes since the scene was loaded or saved.
    bool dirty() const { return m_dirty; }
    void setClean() { m_dirty = false; }
    void setDirty() { m_dirty = true; }
    // An asset file moved: rewrite its path in the undo/redo history too.
    void renameAssetReferences(std::string_view from, std::string_view to);

private:
    struct Step {
        std::string name;
        scene::SceneDelta delta;
        std::vector<Guid> selectionBefore; // the primary last
        std::vector<Guid> selectionAfter;
    };
    static constexpr usize kMaxHistory = 200;

    // Turns the difference to the baseline into an undo step (if there is one).
    void commit();
    void flushEdit();
    void resetBaseline();
    std::string describe(const scene::SceneDelta& d) const;

    bool playing() const;
    bool imguiEditedScene() const;
    void select(scene::EntityId id);
    std::vector<Guid> selectionGuids() const;
    void restoreSelection(const std::vector<Guid>& guids);

    EditorContext& m_ctx;
    std::optional<scene::Scene> m_clipboard; // copied entities (one root per copied object)
    std::vector<Step> m_undo;
    std::vector<Step> m_redo;
    std::optional<scene::Scene> m_baseline; // the scene as of the last step
    std::vector<Guid> m_baselineSelection;
    std::string m_pendingName;
    bool m_editedThisFrame = false;
    bool m_sessionOpen = false;
    bool m_dirty = false;
};

} // namespace ayana::editor
