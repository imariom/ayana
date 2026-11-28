#pragma once

#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>

#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

struct EditorContext;

// Scene edits shared by the menus, the Hierarchy, the Scene view and the
// Inspector, plus a snapshot-based undo history.
//
// Undo (D-020): the scene is plain data, so history entries are whole scene
// copies. Every frame where nothing is being edited, endFrame() refreshes a
// "stable" copy; the first frame of an edit pushes that copy onto the undo
// stack. An edit is either an ImGui value change inside the Inspector or an
// explicit markEdit() from tools (gizmos, tile painting, structural commands).
// The edit stays one undo step while a widget or the viewport is held.
// M2 replaces this with a command stack once the ECS lands.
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

    // --- Hierarchy edits ---
    void rename(scene::EntityId id, const std::string& name);
    bool reparent(scene::EntityId id, scene::EntityId parent, scene::EntityId before);

    // --- Undo ---
    void markEdit() { m_editedThisFrame = true; }
    bool canUndo() const { return !m_undo.empty() && !playing(); }
    bool canRedo() const { return !m_redo.empty() && !playing(); }
    void undo();
    void redo();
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
    struct Snapshot {
        scene::Scene scene;
        scene::EntityId selected;
    };
    static constexpr usize kMaxHistory = 100;

    bool playing() const;
    bool imguiEditedScene() const;
    void select(scene::EntityId id);

    EditorContext& m_ctx;
    std::optional<scene::Scene> m_clipboard; // copied entities (one root)
    std::vector<Snapshot> m_undo;
    std::vector<Snapshot> m_redo;
    std::optional<Snapshot> m_stable;
    bool m_editedThisFrame = false;
    bool m_sessionOpen = false;
    bool m_dirty = false;
};

} // namespace ayana::editor
