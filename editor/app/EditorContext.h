#pragma once

#include "../panels/CodeLook.h"
#include "Theme.h"

#include "flow/FlowNodes.h"

#include <ayana/assets/Terrain.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/audio/AudioEngine.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Diagnostic.h>
#include <ayana/core/EventBus.h>
#include <ayana/core/Time.h>
#include <ayana/platform/InputState.h>
#include <ayana/render/Camera.h>
#include <ayana/render/Camera2D.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/platform/Platform.h>
#include <ayana/scene/Accessibility.h>
#include <ayana/scene/Prefab.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Terrain.h>
#include <ayana/scene/Timeline.h>
#include <ayana/scripting/ScriptProperties.h>

#include <algorithm>
#include <functional>
#include <span>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct ImFont;

namespace ayana::scripting {
class ScriptSystem;
}

namespace ayana::packaging {
struct FetchedPackage;
}

namespace ayana::editor {

class FlowWatch;
class EditorCommands;
struct ProfilerData;

// Drag and drop payload types.
inline constexpr const char* kPayloadEntity = "AYANA_ENTITY"; // scene::EntityId
inline constexpr const char* kPayloadFile = "AYANA_FILE";     // other files: EditorContext::draggedFiles
inline constexpr const char* kPayloadAsset = "AYANA_ASSET";   // asset path (chars, no terminator)

// The 2D tool strip: Select, the tile tools, and Edit Collider (D-135).
enum TileTool : int { kTileSelect = 0, kTileBrush, kTileRect, kTileFill, kTileErase, kTilePick, kEditCollider };

// State shared between the editor shell and its panels.
// How the 3D Scene view looks at the level (TODO 3.14): from anywhere, or flat along an axis. Front looks along -Z, with X to the right, as in 2D.
enum class SceneViewSide : int { Perspective, Top, Bottom, Front, Back, Right, Left };
inline constexpr const char* kSceneViewSides[] = {"Perspective", "Top", "Bottom", "Front", "Back", "Right", "Left"};

class Extensions;
class Packages;
class SourceControl;

// Project Settings' pages, in their order (D-344).
enum class ProjectPage : int { Game, Input, Physics, Materials, CollisionLayers, SortingLayers, Graphics, Ai };

struct EditorContext {
    scene::Scene* scene = nullptr;
    // Selection (D-036). `selected` is the primary object (the Inspector, the
    // gizmo); `selection` holds every selected object when more than one is.
    // Code that assigns `selected` directly makes a single selection: the list
    // only counts while it contains `selected`.
    scene::EntityId selected = scene::kNoEntity;
    std::vector<scene::EntityId> selection;
    // Play mode: components whose values are copied back to the scene on Stop
    // (entity Guid + component type; D-036).
    std::vector<std::pair<Guid, const void*>> keepOnStop;
    bool keepsOnStop(scene::EntityId e, const void* type) const {
        const Guid g = scene ? scene->guid(e) : Guid{};
        return std::find(keepOnStop.begin(), keepOnStop.end(), std::pair{g, type}) != keepOnStop.end();
    }

    // Play mode: fields edited in the Inspector since Play started (mockup 06: amber outline and a note).
    struct LiveEdit {
        Guid entity;
        const void* type = nullptr;
        std::string field;
        friend bool operator==(const LiveEdit&, const LiveEdit&) = default;
    };
    std::vector<LiveEdit> liveEdits;
    bool editedLive(scene::EntityId e, const void* type, std::string_view field) const {
        const Guid g = scene ? scene->guid(e) : Guid{};
        return std::ranges::any_of(liveEdits, [&](const LiveEdit& l) { return l.entity == g && l.type == type && l.field == field; });
    }

    // Every selected object that still exists (the primary included), in selection order.
    std::vector<scene::EntityId> selectedEntities() const {
        std::vector<scene::EntityId> out;
        if (!scene || !scene->exists(selected)) return out;
        if (std::find(selection.begin(), selection.end(), selected) == selection.end()) return {selected};
        for (const scene::EntityId e : selection)
            if (scene->exists(e)) out.push_back(e);
        return out;
    }
    bool isSelected(scene::EntityId id) const {
        if (id == scene::kNoEntity) return false;
        if (id == selected) return true;
        return std::find(selection.begin(), selection.end(), selected) != selection.end() &&
               std::find(selection.begin(), selection.end(), id) != selection.end();
    }
    void selectOnly(scene::EntityId id) {
        selected = id;
        selection.clear();
    }
    // Ctrl/Cmd-click: adds or removes `id` (the primary moves to the last added).
    void toggleSelected(scene::EntityId id) {
        std::vector<scene::EntityId> list = selectedEntities();
        if (const auto it = std::find(list.begin(), list.end(), id); it != list.end()) {
            list.erase(it);
            selected = list.empty() ? scene::kNoEntity : list.back();
        } else {
            list.push_back(id);
            selected = id;
        }
        selection = std::move(list);
    }
    void setSelection(std::vector<scene::EntityId> list, scene::EntityId primary) {
        selection = std::move(list);
        selected = primary;
        if (selection.size() <= 1) selection.clear();
    }
    // The selected objects without the ones under another selected object, in display order
    // (what delete, duplicate, copy and move act on).
    std::vector<scene::EntityId> selectedRoots() const {
        const std::vector<scene::EntityId> sel = selectedEntities();
        std::vector<scene::EntityId> out;
        if (sel.empty()) return out;
        for (const scene::EntityId e : scene->all()) {
            if (std::find(sel.begin(), sel.end(), e) == sel.end()) continue;
            bool underAnother = false;
            for (scene::EntityId p = scene->parent(e); p != scene::kNoEntity && !underAnother; p = scene->parent(p))
                underAnother = std::find(sel.begin(), sel.end(), p) != sel.end();
            if (!underAnother) out.push_back(e);
        }
        return out;
    }
    EditorCommands* commands = nullptr; // scene edits + undo (EditorCommands.h)
    EventBus* events = nullptr;          // editor events (EditorEvents.h)
    scene::PrefabLibrary* prefabs = nullptr; // prefab assets (D-037)
    bool findRequest = false;           // Edit > Find in Scene: focus the Hierarchy filter
    bool renameRequest = false;         // F2 / context menu: rename the selection in the Hierarchy

    rhi::Device* device = nullptr;
    ProfilerData* profiler = nullptr; // the Profiler panel's frames (D-208)
    render::Renderer* renderer = nullptr;
    render::Camera* camera = nullptr;
    render::FlyCameraController* fly = nullptr;
    render::Camera2D* camera2D = nullptr;
    render::Camera2DController* pan2D = nullptr;
    const platform::InputState* input = nullptr;
    const FrameTimer* timer = nullptr;

    int firstSteps = -1; // the First Steps card: a bit for each step that's done, or closed (FirstSteps.h)

    // Scene viewport (owned by the SceneView panel, rendered by EditorApp).
    rhi::TextureHandle viewportTexture;
    u32 viewportWidth = 0;
    u32 viewportHeight = 0;
    bool viewportHovered = false;
    math::vec2 viewportPos{};    // top-left of the Scene image, in screen points
    math::vec2 viewportSize{};   // size of the Scene image, in points
    float framebufferScale = 1.0f;
    // Game view (GamePanel draws it; EditorApp renders into gameTexture when gameVisible).
    rhi::TextureHandle gameTexture;
    u32 gameWidth = 0, gameHeight = 0;
    math::vec2 gameViewSize{};  // points
    math::vec2 gameViewPos{};   // the Game view's top-left, in screen points (game UI input, D-107)
    bool gameHovered = false;   // the mouse is over the Game view
    bool gameHidesCursor = false; // a script hid the cursor (input.set_cursor_visible): hidden over the Game view
    bool gameLocksCursor = false; // a script locked the cursor (input.set_cursor_locked)
    bool gameCaptured = false;    // ...and has the mouse now: hidden and held (D-272)
    bool gameVisible = false;   // reset every frame; set while the Game tab is shown
    bool gameHasCamera = false;
    // The UI Designer (D-105): the canvas it shows, rendered by EditorApp at `uiPreview` (pixels) into uiTexture.
    rhi::TextureHandle uiTexture;
    u32 uiWidth = 0, uiHeight = 0;
    bool uiVisible = false; // reset every frame; set while the designer's tab is shown
    bool uiWorkspace = false; // the UI layout is in use (polish 3.13): the Assets panel shows UI assets (3.18)
    scene::EntityId uiCanvas = scene::kNoEntity;
    int uiForceState = -1; // the UI Designer's State preview: every button drawn in this state (polish 3.16)
    bool flying = false;
    bool playing = false;   // Play mode: scene copied, physics running; Stop restores the copy
    bool paused = false;
    bool timeTraveling = false; // a paused game shows its past (D-284): edits are off
    bool simulating = false; // Play without scripts (Run > Simulate Physics)
    // Play with several players (D-402), and on a connection as bad as this: milliseconds there and back, and percent lost.
    int playWith = 1;
    float playLag = 0.0f, playLost = 0.0f;
    const scripting::ScriptSystem* scripts = nullptr; // the game's
    bool waitForDebugger = false;    // Run > Wait for Debugger: Play holds OnStart until one attaches (D-064)
    bool waitingForDebugger = false; // Play started and is holding OnStart
    bool showGrid = true;
    bool showPixelGrid = true; // 2D: the art's pixels, once zoomed in far enough (D-220)
    bool panelWindows = false; // undocked panels are windows of their own (D-241); else they float in the main one
    bool onionSkin = false;    // Animator: the frames before and after, faintly (D-225)
    bool showRulers = true;    // 2D: world units along the top and left edges (D-220)
    bool showColliders = false; // every object's; the selection's are always shown (D-393)
    bool showGameColliders = false; // the Game view too (D-135)
    scene::ColorVision seenAs = scene::ColorVision::Normal; // the Game view as a color-blind player sees it (D-382)
    bool showShadowCasters = false; // every Shadow Caster 2D's outline, not just the selection's (D-142)
    // Set by the Edit Shape tool while a polygon point is selected, and by the Sprite Slicer while it has the keyboard:
    // Edit > Delete removes what's selected there instead of the object. Returns true when it handled the key.
    std::function<bool()> deleteInTool;
    bool particlesPaused = false;   // the edit-mode particle preview holds still (D-139)
    render::Shading shading3D = render::Shading::Lit; // Scene view, 3D (D-336)
    bool sceneLighting2D = true;    // Scene view, 2D: lighting and bloom, or full brightness (D-088)
    bool snapEnabled = false;       // move snapping (also the Rect tool and 2D dragging); Ctrl inverts while dragging
    bool snapSurface = false;       // 3D: the gizmo's middle puts things on what's under the mouse; Shift inverts while dragging (TODO 3.14)
    bool snapSurfaceTurn = false;   // and turns them to stand on it
    bool snapRotateEnabled = false; // rotate snapping (D-074)
    bool snapScaleEnabled = false;  // scale snapping
    bool localAxes = true;          // 3D: the gizmo turns with the object, or stays along the world's axes (D-254)
    bool showStats = false;         // Scene view overlays (Show menu, D-074)
    bool reduceMotion = false;      // Preferences: no animation that carries no information
    CodeLook codeLook;              // how the Code panel shows a file (D-422)
    bool showCellCoords = true;     // 2D: the hovered tile cell, while a tile tool is active
    float snapMove = 0.5f;         // world units
    float snapAngleDegrees = 15.0f;
    float snapScale = 0.1f;
    int activeTool = 0; // 3D: Select, Move, Rotate, Scale, Rect
    int tileTool = 0;   // 2D: Select, Brush, Rect, Fill, Eraser, Picker (see TileTool)
    bool scatterPaint = false; // 3D: dragging in the Scene view paints the selected Scatter's cells (D-296); Alt erases
    float scatterBrush = 2.0f; // and how far, in world units
    // 3D: dragging in the Scene view shapes the selected Terrain's ground, or paints a layer on it (D-367).
    struct GroundTool {
        enum class Kind : u8 { None, Raise, Smooth, Flatten, Paint, Plant, Hole, Cave } kind = Kind::None; // Raise with Alt: lower. Plant (D-368): clear. Hole (D-468): close. Cave: fill
        float size = 12.0f;    // the brush's radius, in units
        float strength = 0.5f; // 0 to 1
        float rough = 0.3f;    // Cave: how uneven its walls are, 0 to 1
        float since = 0.0f;    // Cave: seconds since it dug last
        math::vec3 face;       // and where the ground was then, under the mouse
        float reach = 0.0f;    // and how far behind it that ball went
        i32 layer = 1;         // Paint
        i32 plant = 0;         // Plant: which kind
        assets::TerrainHills hills; // Make Hills' settings
        bool byShape = true;        // and whether it paints the layers too
        std::string stroke, before; // the file a stroke is on now ("": none), and what was in it
        float goal = 0.0f;          // Flatten: the height it started at
    } ground;
    // 2D: a Sprite Skin's tools in the Scene view (D-299). Bones: drag on the picture to add one (from the selected bone's
    // end, hanging from it), drag a bone's end to turn and stretch it, its start to move it. Weights: drag to paint the
    // selected bone's weight onto the points; Alt takes it away.
    enum class SkinTool : u8 { None, Bones, Weights };
    SkinTool skinTool = SkinTool::None;
    i32 skinBone = -1;         // the selected bone, by its place in the list
    float skinBrush = 0.3f;    // the weights brush's radius, in the sprite's units
    float skinStrength = 0.5f; // how much a drag across a point adds, 0 to 1
    int skinPreviewFrame = -10; // the last ImGui frame the Animator panel posed a skin; after it, skins rest again
    i32 brushTile = 0;  // tile index the brush, rect and fill tools paint
    scene::TileStamp brushStamp; // or this block of them, when it's more than one tile (D-221)
    bool stamping() const { return brushStamp.tiles.size() > 1; }
    void setBrush(scene::TileStamp stamp) {
        brushStamp = std::move(stamp);
        if (!stamping() && !brushStamp.tiles.empty()) brushTile = brushStamp.tiles.front();
        brushTerrain = {};
        brushArea = {};
    }
    // Or one of a tileset's terrains, which picks the tiles (D-223).
    struct TerrainBrush {
        std::string tileset;
        i32 index = -1;
    } brushTerrain;
    void setTerrainBrush(const std::string& tileset, i32 index) {
        brushStamp = {};
        brushTerrain = {tileset, index};
        brushArea = {};
    }
    // Or one of the map's tileset's areas, whose rules paint every layer they name (D-283).
    struct AreaBrush {
        std::string tileset;
        i32 index = -1;
    } brushArea;
    void setAreaBrush(const std::string& tileset, i32 index) {
        brushStamp = {};
        brushTerrain = {};
        brushArea = {tileset, index};
    }
    const std::vector<assets::TileArea>& areasOf(const std::string& tileset) { return terrains.areas(tileset); }
    i32 areaBrush(const std::string& tileset) {
        return brushArea.tileset == tileset && brushArea.index < static_cast<i32>(areasOf(tileset).size()) ? brushArea.index : -1;
    }
    // A tileset's terrains, and which of them the tile tools paint (-1: plain tiles).
    const std::vector<assets::TileTerrain>& terrainsOf(const std::string& tileset) { return terrains.of(tileset); }
    i32 terrainBrush(const std::string& tileset) {
        return brushTerrain.tileset == tileset && brushTerrain.index < static_cast<i32>(terrainsOf(tileset).size()) ? brushTerrain.index : -1;
    }
    scene::TerrainLibrary terrains; // reads `assets`
    std::array<std::string, 5> toolKeys{"Q", "W", "E", "R", "T"}; // Select, Move, Rotate, Scale, Rect (D-334)
    int dimension = 0;  // 0 = 3D, 1 = 2D
    bool is2D() const { return dimension == 1; }

    // The timeline that the Timeline panel previews (D-365): set each frame it does, and shown by EditorApp while the views are drawn.
    struct TimelineShown {
        std::string path;
        const scene::Timeline* timeline = nullptr;
        scene::EntityId owner = scene::kNoEntity;
        float seconds = 0.0f;
        int frame = -10; // ImGui's
    } timeline;
    std::function<std::vector<std::string>(scene::EntityId)> clipsOf; // an animated object's animations, or its 2D states

    // Asset thumbnails rendered once at startup (see EditorApp::renderThumbnails).
    std::array<rhi::TextureHandle, 9> thumbnailShapes; // the built-in meshes, by MeshId
    rhi::TextureHandle thumbnailMaterial;
    // Model assets: rendered on demand (the Assets panel asks, EditorApp renders a few per frame).
    struct ModelThumbnail {
        rhi::TextureHandle texture;
        u64 revision = 0;
        bool failed = false;
    };
    // A shader on a shape, which the Material Graph panel shows (D-374): it sets this each frame that it does, and EditorApp draws it.
    struct ShaderPreview {
        std::string path;
        int shape = 0; // a ball, a cube, a sprite
        bool seeThrough = false;
        rhi::TextureHandle texture;
        u32 size = 0;
        int frame = -10; // ImGui's
    } shaderPreview;
    std::unordered_map<std::string, ModelThumbnail> modelThumbnails;
    std::vector<std::string> modelThumbnailRequests;
    // The thumbnail of a model asset, or a null handle (and a request) when it isn't ready.
    rhi::TextureHandle modelThumbnail(const std::string& path) {
        const auto it = modelThumbnails.find(path);
        if (it != modelThumbnails.end()) return it->second.texture;
        if (std::find(modelThumbnailRequests.begin(), modelThumbnailRequests.end(), path) == modelThumbnailRequests.end())
            modelThumbnailRequests.push_back(path);
        return {};
    }

    // C# game code (D-057): the classes of the last successful build, for the Inspector's C# Script picker.
    struct ScriptClassInfo {
        std::string name;
        std::vector<scripting::PropertyDecl> properties; // with their default values
    };
    std::vector<ScriptClassInfo> csharpClasses;
    std::string csharpStatus; // why there are no classes ("" when there are)
    std::function<void()> compileCSharp;
    // C++ gameplay module (D-060): its behaviour classes, for the C++ Script picker.
    std::vector<ScriptClassInfo> nativeClasses;
    std::string nativeStatus;

    // Project and assets (null when no project is open).
    const assets::Project* project = nullptr;
    std::function<void()> openAssistSettings; // Preferences > AI
    std::function<void(ProjectPage)> openProjectSettings;
    assets::AssetDatabase* assets = nullptr;
    render::TextureCache* textures = nullptr;
    render::ModelCache* models = nullptr;
    render::MaterialCache* materials = nullptr;
    audio::AudioEngine* audio = nullptr;   // previews in the editor; Play mode sounds
    std::string assetsFolderRequest; // folder the Assets panel should show next (consumed by the panel)
    std::string selectedAsset;       // the Assets panel's selection (asset path), for the Assets menu
    std::string currentAssetFolder;  // the folder the Assets panel shows ("" = root)

    // Any files of the project, by absolute path (FileOps.cpp, D-330). Each is one undo step; they return an error or "".
    struct FileOps {
        std::function<bool(const std::filesystem::path&)> fixed; // can't be renamed, moved or deleted
        std::function<std::string(const std::filesystem::path& file, const std::string& name)> rename;
        std::function<std::string(const std::vector<std::filesystem::path>&)> remove;
        std::function<std::string(const std::vector<std::filesystem::path>&, const std::filesystem::path& folder)> move;
        // A folder, or an empty file when the name has an extension. Where it is, or empty.
        std::function<std::filesystem::path(const std::filesystem::path& folder, const std::string& name)> create;
        std::function<void(const std::vector<std::filesystem::path>& from, const std::filesystem::path& folder)> import;
        // A text file's new contents, called `name` in the history. The scene isn't changed by it. While playing it's written, and no step.
        std::function<std::string(const std::filesystem::path& file, const std::string& text, const std::string& name)> write;
    } files;
    std::vector<std::filesystem::path> draggedFiles; // the ones dragged now, or last
    // What Delete, Rename and Select All do while a panel of files has the focus, instead of the scene's objects. The panel
    // sets them each frame.
    // Scripts that Proposals change (TODO 8.4, D-424), from the project's folder: as they are in the Code panel, saved or not.
    struct Scripts {
        std::function<std::optional<std::string>(const std::string& file)> read;
        std::function<std::string(const std::string& file, const std::string& text)> write; // an error, or ""; undone with the step it's in
    } scriptTexts;

    struct PanelCommands {
        std::function<void()> remove, rename, selectAll;
        std::function<void()> save; // File > Save, while the Code panel is written in
    } panelCommands;
    std::vector<std::filesystem::path> droppedFiles; // dropped on the window from Finder or Explorer; the panel under the mouse takes them

    // Asset file operations (EditorApp, AssetOps.cpp). Paths are asset paths
    // relative to the Assets folder; functions return an error message or "".
    struct AssetOps {
        std::function<void(const std::string& folder)> importFiles; // native dialog, copies into `folder`
        std::function<void(const std::string& path)> reveal;        // Finder / Explorer
        std::function<void(const std::string& path)> openExternally;
        std::function<std::string(const std::string& path, const std::string& newName)> rename;
        std::function<std::string(const std::string& path)> remove;  // to the Trash once the project closes
        std::function<std::string(const std::string& folder)> newFolder;
        std::function<std::string(const std::string& folder)> newScene;
        std::function<std::string(const std::string& folder)> newUi; // a UI document (D-104)
        std::function<std::string(const std::string& folder)> newScript;
        // Sprite animation (M3-G step 18, D-190): a clip / an animator; the new asset's path, or "" on failure.
        std::function<std::string(const std::string& folder)> newClip;
        std::function<std::string(const std::string& folder)> newAnimator;
        std::function<std::string(const std::string& folder)> newTimeline;
        std::function<std::string(const std::string& folder)> newBehavior; // what a character does (D-411)
        std::function<std::string(const std::string& folder)> newTerrain; // a flat ground (D-367)
        std::function<std::string(const std::string& folder)> newPicture; // what a camera draws into (D-451)
        std::function<std::string(const std::string& folder)> newLook; // a color lookup strip that changes nothing yet (D-353)
        // A material with these settings (D-239); the new asset's path, or "" on failure.
        std::function<std::string(const std::string& folder)> newShader; // a project's own (D-354)
        std::function<std::string(const std::string& folder)> newShaderGraph; // the same, made of nodes (D-374)
        std::function<std::string(const std::string& folder, const render::MaterialAsset& material)> newMaterial;
        // The parts of a model as a prefab beside it (D-243); the new asset's path, or "" on failure, which is logged.
        std::function<std::string(const std::string& model)> newModelPrefab;
        // Writes a text asset as one undo step called `name` (the Animator panel's edits). An error, or "".
        std::function<std::string(const std::string& path, const std::string& text, const std::string& name)> writeText;
        std::function<void(const std::string& path)> reimport;      // "" = everything
        std::function<void()> refresh;
        std::function<bool()> hasCSharpProject;
        std::function<void()> openCSharpProject;
    } assetOps;

    // Flow graphs (TODO 8.6, D-427; FlowFiles.cpp). A graph's script is written with it, in the same undo step.
    struct FlowWritten {
        enum class State : u8 { Written, Problems, ByHand, Taken, Failed, Node } state = State::Written; // ByHand: changed; Taken: not this graph's; Node: it's part of others
        std::filesystem::path script;
        std::vector<flow::Problem> problems;
    };
    struct FlowOps {
        std::function<const flow::Catalog&()> catalog;
        std::function<std::string(const std::string& folder, flow::Language language)> create; // the new asset's path, or ""
        std::function<FlowWritten(const std::string& path, const flow::Graph& graph, const std::string& step, bool overHand)> save;
        std::function<FlowWritten(const std::string& path, const flow::Graph& graph)> look; // as `save` would do, without writing; no problems in it
        std::function<std::string(const FlowWritten&)> trouble; // why it isn't written, or ""; its problems aside
        std::function<std::optional<std::pair<scene::ScriptLanguage, std::string>>(const std::string& path)> script; // what an object runs; none yet
        std::function<std::string(const std::string& file, const std::string& text)> put; // a whole graph, new or not, from the project's folder (D-431): an error, or ""
        std::function<std::string(const std::string& path, const std::string& text, const std::string& wanted)> ask; // Assist, to change it: why it can't, or ""
        // Takes these nodes out into a file beside it, a node of one's own (D-430), and saves the graph with that in their place. "": done.
        std::function<std::string(const std::string& path, flow::Graph& graph, const std::set<int>& nodes, const std::string& name)> makeNode;
        std::function<std::string(std::string_view kind)> nodeFile; // the graph that a node of one's own is, or ""
        u64 nodes = 0;                                              // one more each time what those are has changed
        FlowWatch* seen = nullptr;                                    // of the graphs that are watched (D-429)
        std::function<void(const std::string& path, bool on)> watch;  // while it's on, a copy of its script runs that says what it does
    } flow;

    Packages* packages = nullptr; // the project's packages (D-406)
    Extensions* extensions = nullptr; // what packages and the project add to the editor (D-407)
    std::string extensionTool;        // the Scene view tool of theirs that's in the hand; "": none
    // Each is one undo step; an error, or "".
    struct PackageOps {
        std::function<void(bool zip)> choose; // the system's dialog for a folder or a .zip, then fetches it
        std::function<std::string(const packaging::FetchedPackage&)> place;
        std::function<std::string(const std::string& id)> remove;
    } packageOps;

    SourceControl* git = nullptr; // the project's repository (D-337)
    // Before Git changes files, or keeps them: asks about unsaved changes first, then goes on.
    std::function<void(std::function<void()>)> beforeFilesChange;

    std::string projectName = "Untitled";
    std::string sceneFile = "Main.scene";
    bool sceneDirty = false; // unsaved changes
    std::string targetLabel; // e.g. "macOS · Metal"

    // Create menu items (Create menu, Hierarchy "+" and context menu); `asChild`
    // parents new objects to the selection.
    std::function<std::vector<platform::MenuItem>(bool asChild)> createMenu;

    std::function<void()> frameSelected;
    // What the Inspector's menus copied (D-315): a component, one property of one, a script, or a script's property.
    struct ComponentClip {
        const reflect::TypeInfo* type = nullptr;
        const reflect::FieldInfo* field = nullptr; // one property: `value` is its component
        std::shared_ptr<void> value;
    };
    ComponentClip componentClip, fieldClip;
    std::optional<scene::ScriptEntry> scriptClip;
    std::optional<scene::ScriptProperty> scriptValueClip;
    // While playing: a running script's properties as they are now, and changing them in it (D-317).
    std::function<std::vector<scene::ScriptProperty>(scene::EntityId, const Guid&)> liveScriptProperties;
    std::function<void(scene::EntityId, const Guid&, std::span<const scene::ScriptProperty>)> setLiveScriptProperties;
    bool addComponentRequest = false; // the Inspector opens its Add Component menu (then clears it)
    bool inspectorRequest = false;    // the Inspector comes to the front (then cleared)
    bool rightDragged = false;        // the mouse moved since its right button went down: it turned the view, and opens no menu
    SceneViewSide viewSide = SceneViewSide::Perspective; // change it with setViewSide
    std::function<void(SceneViewSide)> setViewSide;
    render::NavigationStyle navigation = render::NavigationStyle::Ayana; // whose mouse buttons move the Scene view (D-470)
    render::ViewDrag viewDrag = render::ViewDrag::None; // the 3D view's gizmo, or a button under it, is being dragged
    std::function<void(const std::string& assetPath)> openSceneAsset;
    std::function<void(const std::string& id)> showPanel; // opens a panel where it was, and brings it to the front
    std::function<void(const std::string& assetPath)> openAsset;   // what a double click does (D-326); not for folders
    std::function<void(const std::string& assetPath)> playPreview; // plays a sound, or stops it if it's playing
    std::string previewing;                                        // the sound that's playing so; empty: none
    std::function<ImFont*(const std::string& assetPath)> fontPreview; // null until it's loaded, or if it can't be shown
    std::function<void()> openSlicer; // the Sprite Slicer, on the selected texture (D-213)
    // Any file in the project, by absolute path (the FileSystem panel): scenes and prefabs open in the editor,
    // code and text in the script editor (Preferences > External Tools), the rest in the system's default app.
    std::function<void(const std::string& absolutePath)> openFile;
    std::function<void(const std::string& absolutePath)> revealFile; // Finder / Explorer
    std::string fileSystemReveal; // an absolute path the FileSystem panel should expand to and select (then clears)
    // Opens a diagnostic's file at its line in the script editor (Console rows; M3-B readiness item e).
    std::function<void(const Diagnostic&)> openDiagnostic;
    // Runs Lua from the Console: the Play mode VM while playing, else an edit-mode VM on the scene.
    // Returns false on error; `out` gets the values or the error message.
    std::function<bool(const std::string& source, std::string& out)> runLua;
    // Writes a new script asset from a template; returns its asset path ("" on failure).
    std::function<std::string(const std::string& name)> createScriptAsset;
    // C# / C++ scripts from templates (D-062): the new class's name, "" on failure.
    std::function<std::string(const std::string& name, const std::string& folder)> createCSharpScript;
    std::function<std::string(const std::string& name)> createCppBehaviour;
    // The font picker (D-103) for a UI Text: its current font, the object's name, its crisp setting, and what to do
    // with the choice.
    std::function<void(const std::string& current, const std::string& forWhat, bool crisp,
                       std::function<void(const std::string& asset, bool crisp)> apply)>
        openFontPicker;
    std::function<void(ThemeMode)> setTheme;
    std::function<void()> resetLayout;
    std::function<void()> requestQuit;
};

} // namespace ayana::editor
