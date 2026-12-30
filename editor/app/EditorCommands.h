#pragma once

#include "ParticlePresets.h"
#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneDelta.h>
#include <ayana/scene/Ui.h>

#include <filesystem>
#include <functional>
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
    enum class Create {
        Empty, Plane, Cube, Sphere, Capsule, Cylinder, Cone, Rock, Terrain, Water, Fluid, Cloth, Hair,
        Road, Scatter, NavigationMesh, WorldStreamer, GlobalIllumination, ReflectionProbe, PhysicsCube, Character, BreakableWall,
        Water2D, Haze2D, PixelWorld, GlobalIllumination2D, Decal, Sprite, Tilemap, Shape2D, Ground2D, DirectionalLight, PointLight, SpotLight, Environment, Weather, PostProcessing, Camera, AudioSource, AudioZone, Light2D, ParticleEmitter, ParticleEmitter3D,
        UiCanvas, UiPanel, UiImage, UiText, UiRow, UiColumn, UiGrid, UiButton, UiToggle, UiSlider, UiProgressBar, UiScrollView, UiTextInput, UiScrollbar, UiKeyboard
    };

    explicit EditorCommands(EditorContext& ctx) : m_ctx(ctx) {}

    // --- Creation (selects the new entity) ---
    // `at`: world position; default is in front of the editor camera (3D) or
    // the 2D view center.
    // A scrollbar for a scroll view, wired to it (polish 3.22); used by create().
    static scene::EntityId addScrollbar(scene::Scene& s, scene::EntityId view, scene::UiScrollbarDirection dir);
    scene::EntityId create(Create what, scene::EntityId parent = scene::kNoEntity,
                           std::optional<math::vec3> at = std::nullopt);
    scene::EntityId createSprite(const std::string& texturePath, scene::EntityId parent = scene::kNoEntity,
                                 std::optional<math::vec3> at = std::nullopt);
    scene::EntityId createModel(const std::string& modelPath, scene::EntityId parent = scene::kNoEntity,
                                std::optional<math::vec3> at = std::nullopt);
    scene::EntityId createAudioSource(const std::string& clipPath, scene::EntityId parent = scene::kNoEntity,
                                      std::optional<math::vec3> at = std::nullopt);
    // One of the engine's own meshes (BuiltinAssets.h), by name. kNoEntity for what isn't a mesh.
    scene::EntityId createBuiltin(std::string_view name, scene::EntityId parent = scene::kNoEntity,
                                  std::optional<math::vec3> at = std::nullopt);
    // Gives an object that shows a mesh a material file; "": the default look. False when it shows none.
    bool setMaterial(scene::EntityId id, const std::string& materialPath);
    math::vec3 spawnPoint() const;

    // --- Selection-based edits ---
    void deleteSelected();
    void duplicateSelected();
    void copySelected();
    void cutSelected();
    void paste(scene::EntityId parent);
    bool canPaste() const { return m_clipboard && !m_clipboard->roots().empty(); }
    bool hasSelection() const;
    void selectAll();
    void deselectAll();
    void invertSelection();
    void selectChildren(); // the selected objects' children, and theirs
    // An empty object where the selected ones are, with them in it.
    scene::EntityId createEmptyParent();

    // --- Placing the selection (the Scene view's and the Hierarchy's menus, D-315) ---
    // Several objects keep their places around the main one. Not for UI elements: their canvas places them.
    bool canPlaceSelection() const;
    void moveToView();    // where a new object would go
    void alignWithView(); // 3D: at the Scene view's camera, looking the way it does
    void moveToGrid();    // onto the nearest point of the move snap's grid
    enum class ResetPart { Position, Rotation, Scale, All };
    void resetTransform(ResetPart part);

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

    // --- Steps (M3-B readiness item c, D-052) ---
    // Everything between beginStep and the matching endStep (scene edits, commands, file changes) is ONE
    // named undo step: Assist proposals, multi-part tools. Nests; the outermost name wins.
    void beginStep(std::string_view name);
    void endStep();
    bool inStep() const { return m_stepDepth > 0; }

    // --- File changes (asset operations, prefab files, project settings) ---
    // Call after the change was made, inside a command (beginCommand / markEdit / beginStep), so it
    // undoes with that step. Paths are absolute. A file's .meta sidecar moves with it when undone / redone.
    void recordMove(const std::filesystem::path& from, const std::filesystem::path& to);
    void recordCreated(const std::filesystem::path& path); // a new file or folder (undo moves it to staging)
    // A text file rewritten (nullopt: it didn't exist / was removed). Writes to the same file within one
    // step merge, keeping the first `before`.
    void recordWrite(const std::filesystem::path& path, std::optional<std::string> before, std::optional<std::string> after);
    // Deletes an asset undoably: moves it (and its .meta) into <project>/Library/Deleted and records the move.
    // Returns an error message or "".
    std::string removeToStaging(const std::filesystem::path& path);
    // Sends everything in the staging folder to the OS Trash (`trash`; permanent delete when it fails).
    // Called when the history is dropped: project close, quit, open.
    void purgeStaging(const std::function<bool(const std::string&)>& trash);
    // Set by the app: called after undo / redo restored a file (reload project settings, ...).
    std::function<void(const std::filesystem::path&)> onFileRestored;
    // Set by the app: a file or folder was moved, by hand or by undo / redo.
    std::function<void(const std::filesystem::path& from, const std::filesystem::path& to)> onFileMoved;
    // True once for a path that undo / redo just wrote, so the asset-change handler doesn't turn it into a
    // new edit (prefab instance updates).
    bool takeRestored(const std::filesystem::path& path);

    // A new object with a Particle Emitter 2D set to a starting point (Create > Effects), one undo step.
    scene::EntityId createEffect(ParticlePreset preset, scene::EntityId parent = scene::kNoEntity);
    // Sets an existing emitter to a starting point (the card's Start From menu), one undo step.
    void applyEffectPreset(scene::EntityId id, ParticlePreset preset);

    // --- Undo ---
    // Marks the scene as edited this frame. `name` labels the undo step ("Create Cube");
    // without one the step is named from what changed ("Change Light on Sun").
    void markEdit(std::string_view name = {}) {
        m_editedThisFrame = true;
        if (!name.empty() && m_pendingName.empty()) m_pendingName = name;
    }
    // The same, when the scene differs from what it was at the last step: after something that may have changed it (an extension's
    // function), without calling the scene edited when it didn't. It compares them, so not for every frame.
    void markIfChanged(std::string_view name = {});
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
    void setClean() { m_dirty = m_dirtyBefore = false; }
    void setDirty() { m_dirty = m_dirtyBefore = true; }
    // An asset file moved: rewrite its path in the undo/redo history too.
    void renameAssetReferences(std::string_view from, std::string_view to);

private:
    void placeAt(scene::EntityId id, math::vec3 at);
    struct FileOp {
        enum class Kind : u8 { Move, Write } kind = Kind::Move;
        std::filesystem::path from, to; // Move: redo moves from -> to, undo to -> from
        std::filesystem::path path;     // Write
        std::optional<std::string> before, after;
    };
    struct Step {
        std::string name;
        scene::SceneDelta delta;
        std::vector<FileOp> files; // applied after the scene on redo, undone before it
        std::vector<Guid> selectionBefore; // the primary last
        std::vector<Guid> selectionAfter;
    };
    static constexpr usize kMaxHistory = 200;

    // Turns the difference to the baseline into an undo step (if there is one).
    void commit();
    void applyFiles(const std::vector<FileOp>& ops, bool undo);
    std::filesystem::path stagingDir() const;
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
    std::vector<FileOp> m_pendingFiles;
    std::vector<std::filesystem::path> m_restored;
    int m_stepDepth = 0;
    std::string m_stepName;
    bool m_editedThisFrame = false;
    bool m_sessionOpen = false;
    unsigned m_previousActive = 0; // the ImGui item that was active last frame
    unsigned m_sessionWidget = 0; // the ImGui item held when the open edit began (a focus move ends the step)
    bool m_dirty = false;
    // The scene's saved state before the edit in progress: a step that only changes files (New Folder, Rename,
    // Project Settings) gives it back, because the scene itself didn't change.
    bool m_dirtyBefore = false;
};

} // namespace ayana::editor
