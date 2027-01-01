#pragma once

#include "OtherPlayers.h"
#include "app/FirstSteps.h"
#include "app/NavigationMeshes.h"
#include "EditorContext.h"
#include "FlowWatch.h"
#include "FontPicker.h"
#include "EditorEvents.h"
#include "GameMouse.h"
#include "ShaderReload.h"

#include <imgui_internal.h>
#include "ImGuiBackend.h"
#include "Extensions.h"
#include "Packages.h"
#include "SourceControl.h"
#include "SystemInfo.h"

#include <ayana/scene/CameraPictures.h>
#include <ayana/scene/Ui.h>
#include <ayana/scene/DebugDraw.h>
#include <ayana/scene/Recorder.h>
#include <ayana/core/FrameStats.h>
#include <ayana/render/FontCache.h>
#include <ayana/platform/InputState.h>
#include <ayana/platform/Menu.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/platform/Platform.h>
#include <ayana/core/JobSystem.h>
#include <ayana/packaging/Package.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/Screenshot.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include "EditorCommands.h"
#include <ayana/core/Log.h>
#include "CommandPalette.h"
#include "ProfilerData.h"
#include "ProjectHub.h"
#include "Layouts.h"
#include "Preferences.h"
#include "Recovery.h"
#include "TimelinePreview.h"
#include "checks/Checks.h"

#include "assist/AgentHost.h"
#include "assist/AssistSession.h"
#include "assist/Keys.h"
#include "assist/McpServer.h"

#include <ayana/scene/Physics3D.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scripting/NativeModule.h>
#include <ayana/scripting/ScriptSystem.h>
#if AYANA_HAS_DOTNET
#include <ayana/dotnet/CSharpScripts.h>
#endif
#include <ayana/scene/Prefab.h>
#include <ayana/scene/AssetPreloader.h>
#include <ayana/scene/Scene.h>

#include <array>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayana::editor {

class Panel;
class FlowPanel;
class SceneViewPanel;

struct EditorOptions {
    std::string screenshotPath;          // --screenshot <file.png>
    u64 maxFrames = 0;                   // --frames <n>
    std::string frameStatsPath;          // --frame-stats <file.json>: frame times and memory, no vsync (polish 6.5)
    std::optional<ThemeMode> theme;      // --theme dark-gray|light-gray (D-301)
    bool defaultLayout = false;          // --default-layout (ignore saved layout)
    i32 width = 0, height = 0;           // --size WxH (points)
    bool noSplash = false;               // --no-splash: straight to the Project Hub (checks and screenshots skip it anyway)
    bool backgroundScripts = false;      // --background-scripts: a check in which scripts compile as for a person (D-435)
    bool splash = false;                 // --splash: the splash from the first moment, also in checks (D-434)
    std::string splashPath;              // --splash-screenshot <file.png>: the splash halfway through its work
    bool hubMotion = false;              // --hub-motion: the Hub's animations even in checks and screenshots (D-304)
    bool panelWindows = false;           // --panel-windows: a scripted run with undocked panels in windows of their own
    bool debugWindows = false;           // --debug-windows: a panel leaves the window and comes back (D-241)
    bool debugFloating = false;          // --debug-floating: undock panels to check floating chrome
    std::string debugChromePath;         // --debug-chrome <png>: snapshot the native title bar
    bool debugClickSearch = false;       // --debug-click-search: post a click on the search button
    bool nativeMenus = true;             // --no-native-menus: draw menus in the window (as on Windows/Linux)
    std::string projectPath;             // --project <dir> (default: samples/Sandbox)
    std::string shaderFolder;            // --shaders <dir>: reload these live, not the engine's shaders/ (TODO 4.4)
    std::string settingsDir;             // --settings-dir <dir>, AYANA_SETTINGS_DIR: settings, layouts, recent projects
    std::string projectsDir;             // --projects-dir <dir>, AYANA_PROJECTS_DIR: new projects (~/Ayana Projects)
    std::string assetsFolder;            // --assets-folder <path>: folder the Assets panel opens
    bool start2D = false;                // --view 2d
    bool debugPaint = false;             // --debug-paint: scripted tile painting, logs the result
    bool debugDragSplitter = false;      // --debug-drag-splitter: drag the Hierarchy splitter past its limit
    bool debugDockSizes = false;         // --debug-dock-sizes: stress the panel limits, log sizes at exit
    bool debugPlay = false;              // --debug-play: Play, let crates fall, Stop, log positions
    bool debugTimeTravel = false;        // --debug-time-travel: Play, pause, look back, come back (D-284)
    bool play = false;                   // --play: enter Play mode on startup (for screenshots)
    bool debugLive = false;              // --debug-live: Play, edit Player's sprite FPS as if in the Inspector (screenshots)
    bool projectSettings = false;        // --project-settings: open File > Project Settings (screenshots)
    bool playFromCamera = false;         // --play-from-camera: the same through Run > Play From Camera
    bool mute = false;                   // --mute (implied by --frames: scripted runs stay quiet)
    std::string rhi;                     // --rhi metal|vulkan (default: AYANA_RHI or the first backend)
    std::string scene;                   // --scene <asset path>: open this scene instead of the start scene
    bool writeSampleScenes = false;      // --write-sample-scenes: regenerate the Sandbox scenes and exit
    std::vector<std::string> openFiles;  // --open <file in the project>: in the Code panel, at startup; as often as wanted
    std::string selectName;              // --select <name>: select that object at startup (screenshots)
    bool hub = false;
    std::string debugRecovery;           // --debug-recovery <stage> (a project copy): see debugRecovery()
    std::string debugCrash;              // --debug-crash segv|abort|assert|exception: crash once the editor is up (tests)
    std::string debugHubDir;             // --debug-hub <folder>: create projects from the templates there                    // --hub: start in the Project Hub even with a default project
    bool upgradeProject = false;         // --upgrade-project: rewrite every .scene in the current format and exit
    bool customChrome = false;           // --chrome custom: borderless window + our own window buttons
                                         // (the Windows / Linux top bar; default there)
    std::string layout;                  // --layout <name>: start with this layout preset
    bool debugEdit = false;              // --debug-edit: scripted picking, gizmo drags, undo, edit commands
    bool debugPlatformer = false;        // --debug-platformer: play Main.scene with scripted input and Lua checks
    bool debugSample = false;            // --debug-sample: play Meadow Dash (its Lua export) from the menu (D-192)
    bool debugAssets = false;            // --debug-assets: new folder, rename, new scene, open (use a project copy)
    bool debugReload = false;            // --debug-reload (on a project copy): Lua reload events and the status bar
    bool debugHotReload = false;         // --debug-hotreload (on a project copy with Spinner.cs): C# hot reload in Play
    bool debugScriptsUi = false;         // --debug-scripts-ui (on a project copy): Create > Script > C# / C++, undo
    bool debugCppHotReload = false;      // --debug-cpp-hotreload (on a C++ module project copy): hot reload in Play
    bool debugCpp = false;               // --debug-cpp (on a C++ module project copy): build, Play, errors
    bool debugInspector = false;         // --debug-inspector: click, type, tab and drag the Inspector's number fields
    bool debugScriptCards = false;       // --debug-script-cards: reorder, switch, remove and add scripts by mouse
    bool debugFonts = false;
    std::string debugUiInspector; // --debug-ui-inspector anchors|borders: presets with Alt and Shift; the popover or the 9-slice editor
    bool debugUiDesigner = false;        // --debug-ui-designer: drag, resize, snap, undo and nudge with the mouse             // --debug-fonts: the font picker: tabs, the confirmation, the copy, undo
    bool debugCollidersGame = false;     // --debug-colliders game: ends on the Game view
    bool debugColliders = false;         // --debug-colliders: the Edit Collider tool drags an edge; undo / redo
    bool debugLighting = false;          // --debug-lighting: a light and an emitter: preview, undo, the Lit toggle
    bool debugEffects = false;           // --debug-effects: Create > Effects, Start From, pause, restart, undo
    bool debugWater = false;             // --debug-water: a Water 2D under the player: drawn, ripples, undo
    bool debugShadows = false;           // --debug-shadows: a polygon caster's points: drag, add, Delete, undo
    bool debugAssist = false;            // --debug-assist: the mock's Crate request, Accept, one undo
    bool debugMcp = false;               // --debug-mcp (on a project copy): an agent's Proposal, Accept, undo, Reject
    bool debugTabs = false;              // --debug-tabs: click an inactive tab's close button
    bool debugMenus = false;             // --debug-menus: a context menu and its submenu open (screenshot)
    bool debugFileSystem = false;        // --debug-filesystem (on a project copy): the FileSystem panel
    bool debugDebugger = false;          // --debug-debugger (on a C# project copy): Wait for Debugger, Attach Debugger
    bool debugCSharp = false;            // --debug-csharp (on a project copy with a Spinner.cs): build, Play, errors
    bool debugBuild = false;             // --debug-build (on a project copy): File > Build Game makes a game (D-207)
    bool debugImport = false;            // --debug-import (on a project copy): import settings apply, undo and are kept (D-205)
    bool debugFileUndo = false;          // --debug-file-undo (on a project copy): asset ops, settings, prefab Apply undo
    bool debugResize = false;            // --debug-resize: the window from below its minimum up to 4K; panels stay in
    std::string debugResizeShots;        // --debug-resize-shots <dir>: a picture of each size
    bool debugLongSession = false;       // --debug-long-session: 600 edits, undo / redo, play / stop; memory levels off
    bool debugSkin = false;              // --debug-skin: a Sprite Skin's mesh, bones and weights edited, undone (D-299)
    bool debugProcedural = false;        // --debug-procedural: Scatters and Roads placed again with their rules, undone (D-296)
    bool debugConsole = false;           // --debug-console: clickable diagnostics in the Console (M3 step 1)
    bool debugPalette = false;           // --debug-palette: searches, runs a command, stays open (screenshots)
    bool debugTimeline = false;          // --debug-timeline: a clip edited on the Animator panel's timeline (D-224)
    bool debugTerrain = false;           // --debug-terrain: setting terrains up and painting them (D-223)
    bool debugRulers = false;            // --debug-rulers: the 2D view's rulers and pixel grid (D-220)
    bool debugView3D = false;            // --debug-view3d: the 3D Scene view: framing, orbiting, axes, picking, outlines (TODO 2.10)
    bool debugLights = false;            // --debug-lights: 3D lights made from the menu, their handles dragged, undone (TODO 2.4)
    bool debugMaterial = false;          // --debug-material: a material file made, edited, undone and shown (D-239)
    bool debugSorting = false;           // --debug-sorting: sorting layers: picking, Project Settings, undo (D-214)
    bool debugTopBar = false;            // --debug-topbar: Play, Layout, History and the project menu (D-313)
    bool debugSlicer = false;            // --debug-slicer: slicing, dragging frames, pivots and shapes; undo (D-213)
    bool debugProfiler = false;          // --debug-profiler: CPU scopes, GPU passes and memory during Play; picking a frame
    bool debugAnimator = false;          // --debug-animator: a clip and an animator on the Player, edited, undone, played
    bool debugPlacing = false;           // --debug-placing: plane handles, surface and vertex snapping, flat views (TODO 3.14)
    bool debugNavigation = false;        // --debug-navigation: the Inspector's Build of a Navigation Mesh (TODO 3.9)
    bool debugPreferences = false;       // --debug-preferences: the Preferences window (D-318)
    std::string workflow;                // --debug-browse, -files, ...: the checks in checks/WorkflowChecks.cpp (D-326)
    bool debugContext = false;           // --debug-context: what follows the selection: icon colors, More, the Scene tools (D-322 to D-324)
    bool debugSliders = false;           // --debug-sliders: sliders on components and scripts, while playing too (D-317)
    bool debugAnimator3D = false;        // --debug-animator3d: the Animator panel on an animator for 3D (TODO 3.7)
    bool debugPrefab = false;            // --debug-prefab: apply, revert, create, instantiate (use a project copy)
    bool debugSceneIo = false;           // --debug-scene-io: edit, save to a temp file, reopen, compare
    std::string checkName;               // the first --debug-* flag without "--debug-": a scripted check (D-153)
    bool debugLayouts = false;           // --debug-layouts: panel toggles, presets, save / load a layout
    std::string debugQuitLayout;         // --debug-quit-layout fullscreen|focus|check: the layout kept on quit
    int preferencesPage = -1;            // --preferences <page 0..9>: open Preferences (screenshots)
    std::vector<std::string> prefs;      // --pref key=value: override one preference (repeatable)
    int debugTopBarLevel = -1;           // --debug-topbar-level <0..3>: force a responsive level (screenshots)

    static EditorOptions parse(int argc, char** argv);
};

class EditorApp {
public:
    static bool isWorkflowCheck(std::string_view name); // one of checks/WorkflowChecks.cpp's
    explicit EditorApp(EditorOptions options);
    ~EditorApp();
    EditorApp(const EditorApp&) = delete;
    EditorApp& operator=(const EditorApp&) = delete;

    bool init();
    int run();

private:
    void frame(f32 dt);
    void drawUi();
    void drawTopBar();
    void drawWindowButtons(ImVec2 topRight, std::vector<ImRect>& controls);
    void drawLayoutDialogs();
    void requestLayout(const std::string& name);
    void saveCurrentLayoutAs(const std::string& name);
    // Panel areas around the viewport: 0 left, 1 bottom, 2 right (-1: center / floating).
    int panelArea(const Panel& panel) const;
    void assignHiddenPanels();
    bool panelAreaVisible(int area) const;
    void togglePanelArea(int area);
    std::vector<std::string> selectedTabs() const; // open panels whose tab is selected; the central area's last
    void toggleFocusMode();      // View > Focus Mode: hide every panel area around the viewport, or bring them back
    void toggleFullscreenPanel(); // View > Fullscreen Panel: the hovered panel fills the window, or the layout returns
    void showPanel(const std::string& id); // open (where it was) and select its tab
    std::vector<std::string> panelIds() const;
    std::vector<std::string> closedPanelIds() const;
    void drawStatusBar();
    void drawDockSpace();

    void renderFrame();
    void renderThumbnails(rhi::CommandList& cmd);
    void renderModelThumbnails(rhi::CommandList& cmd); // a few requested ones per frame
    void renderShaderPreview(rhi::CommandList& cmd);
    render::Renderer m_modelThumbRenderer;
    bool m_modelThumbRendererReady = false;
    void updateWindowMinimumSize(ImVec2 dockMin);
    void play(bool runScripts = true); // false: Run > Simulate Physics
    void stop();
    void playFromCamera();
    void togglePause();
    void stepFrame();
    void drawPlayBanner();
    // Time travel (TODO 4.2, D-284): the paused game's past, in the Play banner, and the selected object's trail.
    void drawTimeTravel(ImVec2 from, ImVec2 to);
    void backToPresent();
    void updateTrail();
    void drawPlayFrame();
    void openProject(); // at startup: --project, the default project, or the Hub
    // Command palette (CommandPalette.cpp, D-039).
    void openPalette(int filter = 0);
    void drawPalette();
    std::vector<PaletteEntry> paletteEntries(std::string_view query, int filter);
    // Project Hub (ProjectHub.cpp, D-038, D-300): a fixed 920 x 600 window.
    static constexpr float kHubWindowW = 920.0f, kHubWindowH = 600.0f;
    void syncHubWindow(); // the Hub's size when it's shown, the editor's own again when a project opens
    void drawHub();
    void drawHubProjects(ImVec2 pos, float width, float bottom);
    void drawHubTemplates(const std::vector<HubTemplate>& templates, ImVec2 pos, float width, float bottom);
    void drawHubThemeMenu(ImVec2 anchor);
    void hubFileDropped(const std::string& path);
    bool hubRunProject(const std::filesystem::path& dir);
    bool hubDuplicateProject(const std::filesystem::path& dir);
    void hubRenameProject(const std::filesystem::path& dir, const std::string& name);
    void drawHubNewProject(const std::vector<HubTemplate>& templates); // the New project page
    void drawHubOpenProject();                                         // the Open project page
    std::vector<HubTemplate> hubTemplates() const;
    int hubNewTemplateIndex(const std::vector<HubTemplate>& templates) const;
    const HubState::Thumb* hubThumbnail(const std::filesystem::path& png);
    void drawLogo(ImDrawList* dl, ImVec2 pos, float size); // the Ayana "A" (top bar; D-232)
    // The official wordmark, the "A" and "yana" (D-302), `height` points tall: light text on Dark gray, dark on Light gray.
    void drawWordmark(ImDrawList* dl, ImVec2 pos, float height, float alpha = 1.0f, bool onDark = false);
    bool openProjectAt(const std::filesystem::path& dir); // closes the current project first
    void openProjectFromHub(const std::filesystem::path& dir);
    void openProjectDialog();
    void closeProject();
    void showHub();
    void openDefaultSample();
    bool m_openSampleOnStart = false;
    std::filesystem::path projectsFolder() const;
    std::string createProject(const HubTemplate& tmpl, bool empty3D, const std::string& name,
                              const std::filesystem::path& location, bool git = false,
                              const std::string& remote = {});
    void initGitRepository(const std::filesystem::path& dir, const std::string& remote); // D-308
    void pollAssets(f32 dt);
    void applyAssetChanges(const std::vector<assets::AssetChange>& changes); // reload caches, scripts, audio
    // Lua files that changed: reloaded in Play mode, syntax-checked otherwise; publishes ScriptReloadEvents.
    void reloadLuaScripts(const std::vector<std::string>& paths);
    void drawStatusActivity(float x, float cy, float limit);
    void drawReloadStatus(float& x, float cy);
    // Builds the project's C# scripts if they changed (or `force`), then loads them: classes for the Inspector,
    // instances on Play. False when there are compile errors (logged; Play refuses to start).
    bool compileCSharp(bool force = false);
    bool projectHasCSharp() const;
    void startCSharpBuild(); // background build (a .cs file changed)
    // Opening a project, and Play as a person asks for it (D-435): what's stale compiles in the background, and Play comes after it.
    void openScripts();
    bool scriptsCompile() const;
    std::string compilingText() const; // for the status bar: what compiles now, "" for nothing
    bool compileStaleScripts(); // starts what's needed; true if anything compiles
    void askPlay(bool fromCamera = false); // asked again while it waits: not any more
    void updateWaitingPlay();
    enum class WaitingPlay : u8 { No, Play, FromCamera } m_waitingPlay = WaitingPlay::No;
    std::filesystem::path m_csharpBuildOf, m_cppBuildOf; // the project a background build is for
    void pollCSharpBuild();  // applies a finished background build (every frame)
    // C++ module: like C#. compileCpp builds synchronously if stale (false: errors), startCppBuild in the
    // background (Source/ changed), pollCppBuild applies it.
    bool compileCpp(bool force = false);
    void startCppBuild();
    void pollCppBuild();
    void pollShaders(); // live shader reload (TODO 4.4, D-277)
    bool applyCppBuild(const scripting::BuildResult& result, std::unique_ptr<scripting::NativeModule::Prepared> prepared = {},
                       const std::string& prepareError = {});
    bool loadCppModule();
    void refreshCppClasses();
    bool projectHasCpp() const;
    // Run > Attach Debugger (D-064): writes the project's .vscode/launch.json for this process and opens the IDE.
    void attachDebugger();
    void clearSaveData(); // Run > Clear Save Data: Play mode's saves (<project>/Library/SaveData, D-180)
    // Assets > Open C# Project: Library/Game/Game.csproj in the script editor (M3 step 16).
    void openCSharpProject();
    // <project>/Library/ayana-manifest.json: the engine manifest plus the game code's script classes (D-053).
    std::string projectManifestJson() const;
    void writeProjectManifest();
    bool debuggerAttached() const; // native, or managed (C#)
    void startHeldScripts();       // "Wait for debugger": the debugger came (or the wait was turned off)
    void installAssetOps(); // AssetOps.cpp: Import, Rename, Delete, Show in Finder, ... for the panels
    void logDockSizes() const;
    void checkDockSizes();
    void debugDragSplitter(u64 frame);
    void debugPlay(u64 frame);
    void debugTimeTravel(u64 frame);
    void debugEdit(u64 frame);
    void debugPrefab(u64 frame);
    void debugPalette(u64 frame);
    void debugAnimator(u64 frame);
    void debugAnimator3D(u64 frame);
    void debugNavigation(u64 frame);

    void debugWorkflow();
    void debugContext(u64 frame);
    void debugSliders(u64 frame);
    void debugPreferences(u64 frame);
    void debugPlacing(u64 frame);
    void setViewSide(SceneViewSide side);
    void debugProfiler(u64 frame);
    void debugSorting(u64 frame);
    void debugRulers(u64 frame);
    void debugTerrain(u64 frame);
    void debugTimeline(u64 frame);
    void debugSlicer(u64 frame);
    void profiledFrame(f32 dt); // frame(), recorded for the Profiler panel when it's shown
    void debugConsole(u64 frame);
    void debugReload(u64 frame);
    void debugFileUndo(u64 frame);
    void debugImport(u64 frame);
    void debugMaterial(u64 frame);
    void debugLights(u64 frame);
    void debugView3D(u64 frame);
    void debugWindows(u64 frame);
    void debugBuild(u64 frame);
    // File > Build Game (BuildGame.cpp, D-207)
    bool canBuildGame() const;
    void buildGame();
    void pollGameBuild();
    void debugLongSession(u64 frame);
    void debugProcedural(u64 frame);
    void debugSkin(u64 frame);
    void debugResize(u64 frame);
    void debugCSharp(u64 frame);
    void debugDebugger(u64 frame);
    void debugFileSystem(u64 frame);
    void debugMenus(u64 frame);
    void debugTabs(u64 frame);
    void debugTopBar(u64 frame);
    void debugInspector(u64 frame);
    void debugScriptCards(u64 frame);
    void debugFonts(u64 frame);
    void debugUiDesigner(u64 frame);
    void debugUiInspector(u64 frame);
    void debugLighting(u64 frame);
    void debugEffects(u64 frame);
    void debugShadows(u64 frame);
    void debugWater(u64 frame);
    void deleteCommand(); // Edit > Delete
    void debugColliders(u64 frame);
    void debugAssist(u64 frame);
    class AssistPanel* m_assistPanel = nullptr;
    void debugHotReload(u64 frame);
    void debugCpp(u64 frame);
    void debugCppHotReload(u64 frame);
    void debugScriptsUi(u64 frame);
    int m_debugUiStage = 0;
    int m_debugCppStage = 0;
    struct DebugHotReload {
        int stage = 0;
        u64 frameAtSave = 0;
        float rotationBefore = 0.0f;
        double longestFrameMs = 0.0;
    } m_debugHot;
    int m_debugCSharpStage = 0;
    void saveProjectSettings(); // undoable (D-052)
    struct DebugReload {
        int stage = 0;
        bool done = false; // the current stage's Reloaded / Failed event arrived
        ScriptReloadEvent last;
        std::string playerSource;
        std::vector<std::string> results; // "Reloaded Scripts/x.lua 1", one per finished reload
        EventBus::Subscription subscription;
    } m_debugReloadState;
    int m_debugConsoleOpens = 0; // --debug-console: files opened from its rows
    void debugHub(u64 frame);
    void debugLayouts(u64 frame);
    void debugQuitLayout(u64 frame);
    void debugSceneIo(u64 frame);
    void debugAssets(u64 frame);
    void debugPlatformer(u64 frame);
    void debugSample(u64 frame);
    void debugPaint(u64 frame);
    void applyTheme(ThemeMode mode);
    std::vector<platform::MenuItem> buildMenuModel();
    void drawImGuiMenus(bool inPopup);
    void dispatchMenuShortcuts();
    void frameSelected();
    math::vec3 orbitPivot() const; // what the 3D view turns around: the middle of the selection, or of what's in front
    void newScene();
    // Scene files (SceneFiles.cpp). Actions that would drop unsaved changes go
    // through confirmDiscard(), which asks Save / Don't Save / Cancel first.
    void openScene(const std::string& absolutePath);
    void openSceneDialog();
    bool saveScene();      // to the current file, or Save As when there is none
    void saveSceneAs();
    void setScene(scene::Scene scene, std::string absolutePath);
    // `files`: also about those in the Code panel, when what follows closes the project or changes its files.
    void confirmDiscard(std::function<void()> action, bool files = true);
    void requestQuit();
    void loadStartScene();
    void drawSceneDialogs();

    // The recovery copy of unsaved work (D-093, RecoveryUi.cpp).
    bool recoveryEnabled() const;
    void writeRecovery();            // now, if there's unsaved work (during Play: only code)
    std::vector<Recovery::Copy::Code> unsavedCode() const;
    void updateRecovery(float dt);   // every frame: on time, and gone once saved
    bool restoreRecovery();          // the first of m_foundCopies
    void drawRecoveryDialog();
    void debugRecovery(u64 frame);
    Recovery m_recovery;
    // Scripted checks (D-153): observations that pass or fail, and errors logged during the run.
    CheckRun m_checks;
    bool check(bool ok, std::string_view what) { return m_checks.check(ok, what); }
    void expectErrors(int count) { m_checks.expectErrors(count); } // errors a check provokes on purpose
    int allowErrors(bool on) { return m_checks.allowErrors(on); }   // a compiler's errors, however many
    // The script is done: quit after this frame. With --screenshot the run goes on to its frame count instead, so
    // the picture is taken on the frame it asked for.
    void endCheck() {
        if (m_options.screenshotPath.empty()) m_running = false;
    }
    std::vector<Recovery::Found> m_foundCopies; // from sessions that didn't close properly
    Recovery::Copy m_recoveryCopy;              // what the copy holds
    bool m_recoveryFailed = false;
    void updateWindowTitle();
    bool m_sceneJustOpened = false; // until the next frame: what Scatters and Roads place then is part of opening it (D-296)
    std::string sceneAssetPath() const; // "Scenes/Main.scene" when the file is in the Assets folder
    std::vector<platform::MenuItem> createMenuItems(bool asChildOfSelection);
    std::vector<platform::MenuItem> layoutMenu();
    void drawProjectMenu(ImVec2 pos);     // the top bar's project / scene menu
    void drawLayoutMenu(ImVec2 topRight); // and its Layout menu (D-313)
    void saveLayoutToFile();
    void loadLayoutFromFile();
    bool writeLayoutFile(std::filesystem::path file); // the current layout, as a .layout file
    bool readLayoutFile(const std::filesystem::path& file); // adds it to the saved layouts and switches to it
    void deleteLayout(const std::string& name);
    void resetAllLayouts(); // deletes the saved ones; back to Default
    std::string m_deleteLayout;     // asked for: the dialog confirms it
    bool m_resetAllLayouts = false; // likewise
    bool m_askingAboutLayouts = false; // that dialog is open
    // Shows a panel in a window of its own (also when it's docked), its top right corner at `topRight`.
    void openFloatingPanel(const std::string& id, ImVec2 topRight, ImVec2 size);
    std::vector<platform::MenuItem> viewSideItems();
    std::vector<platform::MenuItem> seenAsItems();
    platform::MenuItem shadingItem(const char* label, render::Shading shading);
    void rebuildMenus(); // after the list of saved layouts changes
    void installFileOps(); // FileOps.cpp
    void installPackageOps(); // PackageOps.cpp
    void updatePackages();
    void updateExtensions(); // D-407
    void extensionMenus(std::vector<platform::MenuItem>& menus);
    static void dropTakenKeys(std::vector<platform::MenuItem>& menus);
    void openAsset(const std::string& path);
    void playPreview(const std::string& path);
    audio::Voice m_previewVoice;
    void showAbout(); // About.cpp
    void drawAbout();
    void drawProjectSettings(); // ProjectSettings.cpp
    void openProjectSettings(ProjectPage page);
    struct ProjectUi {
        bool open = false;
        int page = 0; // a ProjectPage
        char search[64] = {};
        bool edited = false; // a drag or typing goes on
    } m_projectUi;
    // Ayana MCP (Agents.cpp, M3-B0, D-164, D-167): outside AI agents, when Project Settings > AI allows them.
    std::filesystem::path agentSettingsFile() const; // <project>/Library/ai.ayana
    void startAgents();                              // after a project opens: listens if AI is on
    void stopAgents(const std::string& why);         // answers what waits, closes connections, removes mcp.json
    void setAgentsEnabled(bool on);
    void updateAgents(); // every frame: the server's messages, on the main thread
    void drawAgentPrompt();
    void drawAgentBanner();
    void drawAgentSettings(); // the AI section of Project Settings
    bool drawInputSettings(); // the Input section (D-182): true when an action changed
    bool drawSortingLayers();    // sorting layers (D-214): true when one changed
    bool drawPhysicsMaterials(); // physics materials (D-187): true when one changed
    void decideAgentProposal(u64 id, bool accept); // a card's Accept / Reject (D-165)
    std::vector<assist::McpServer::ConnectionInfo> connectedAgents() const; // allowed agents connected now
    void debugMcp(u64 frame);                      // --debug-mcp (Agents.cpp)
    u64 m_lastAgentCard = 0;                       // the newest card shown: a newer one brings Assist forward
    // Run tools (D-168): play, stop, screenshot and playtest, carried out on the main thread; the slow ones answer later.
    void runAgentTool(const assist::Tool& tool, const assist::Json& args, std::function<void(assist::ToolResult)> reply);
    void pollAgentRuns();
    struct AgentShot {
        std::filesystem::path file;
        std::function<void(assist::ToolResult)> reply;
        u64 frame = 0;
        bool requested = false;
    };
    std::vector<AgentShot> m_agentShots;
    struct AgentPlaytest {
        std::filesystem::path report;
        std::function<void(assist::ToolResult)> reply;
        bool unsaved = false;
        std::future<std::pair<int, std::string>> run;
    };
    std::vector<AgentPlaytest> m_agentPlaytests;
    assist::AgentSettings m_agentSettings;
    std::unique_ptr<assist::AgentHost> m_agentHost;
    std::unique_ptr<assist::McpServer> m_mcp; // after m_agentHost: destroyed first
    // What the AI tools read (shared by Assist and agents): the scene, selection, project and last script reload.
    assist::ToolContext toolContext();
    // Ayana Assist (Assist.cpp, M3-B1, D-195): one conversation per open project, with the mock provider for now.
    void startAssist();   // after a project opens
    void updateAssist();  // every frame: the provider's events, then the panel gets the session
    void rebuildAssist(); // a new session for the provider in Preferences > AI (or the reason there's none)
    std::string assistKeyStatus();      // Preferences > AI: where the key comes from (never the key)
    void drawAssistKeyField(ImVec2 at); // Preferences > AI: paste, Save, Remove
    void drawAssistConsent();           // Project Settings > AI: "Let Assist send this project's data to ..."
    std::unique_ptr<assist::AssistSession> m_assist;
    bool m_assistDirty = false; // the provider, model, key or consent changed: rebuild before the next update
    std::string m_assistKeyMessage;
    assist::ApiKey::Source m_assistKeySource = assist::ApiKey::Source::None;
    bool m_assistKeyKnown = false;
    std::string m_assistKeyFor; // the provider m_assistKeySource and m_assistKeyMessage are about
    char m_assistKeyInput[512] = {};
    void loadSettings();
    void saveSettings() const;
    // Preferences (Preferences.cpp, mockup 08, D-040).
    void openPreferences(int page = -1);
    void drawPreferences();
    void applyPreferences(); // theme, accent, scale, density, fonts, motion
    // `command` with {file} (quoted path), {line} and {col} replaced; the path is appended when there's no {file}.
    bool runExternalTool(const std::string& command, const std::string& file, u32 line = 0, u32 column = 0);
    void openDiagnostic(const Diagnostic& d);
    void installScriptHelp(); // what the Code panel asks Assist, and how Proposals change scripts (Assist.cpp)
    void showSuggestion();
    double m_suggestionAt = 0.0;
    bool openCode(const std::filesystem::path& file, u32 line = 0, u32 column = 0);
    // Any project file (the FileSystem panel): scenes / prefabs in the editor, code and text in the script editor.
    void openFile(const std::string& absolutePath);
    void setTitleDragRegion(platform::RectF drag, std::vector<platform::RectF> interactive); // ImGui coords

    EditorOptions m_options;
    std::unique_ptr<platform::Platform> m_platform;
    std::unique_ptr<platform::Window> m_window;
    std::unique_ptr<rhi::Device> m_device;
    std::unique_ptr<rhi::Swapchain> m_swapchain;
    std::unique_ptr<ImGuiBackend> m_imgui;
    std::optional<assets::Project> m_project;
    bool m_showHub = false;
    enum class WindowMode : u8 { Unset, Editor, Splash, Hub };
    WindowMode m_windowMode = WindowMode::Unset; // what the window's size and chrome are set for (syncHubWindow)
    // Starting up (Startup.cpp, D-434): what's done, how long each step took, and the splash while it takes long.
    struct Startup {
        using Clock = std::chrono::steady_clock;
        Clock::time_point began = Clock::now(), stepBegan = began, drawn;
        std::string step;                                  // what the splash says
        std::vector<std::pair<std::string, double>> times; // each step's milliseconds
        float progress = 0.0f;                             // 0 to 1
        u32 pictures = 0;                                  // of the splash; 0: it wasn't needed
        bool allowed = false, done = false, quit = false;
        bool opening = false;             // a project, with the editor running (D-436)
        float from = 0.0f;                // where the project's part of the line begins
        bool loading = false;             // the scene's files
    };
    Startup m_startup;
    void startStep(std::string step, float progress);
    void startProgress(float progress); // within a step
    bool splashNeeded() const;
    void drawStartup();
    void endStartup(); // after the first frame
    // A project with everything its first scene shows, behind the same picture (D-436).
    void openStep(std::string step, float progress) { startStep(std::move(step), m_startup.from + (1.0f - m_startup.from) * progress); }
    void openProjectNow(const std::filesystem::path& dir);
    // What a project will need, before there is one (D-437): sound and .NET on other threads, the other renderers while the Hub shows.
    void prepareSound();
    void prepareDotnet();
    void finishSound(); // m_audio is another thread's until this
    void prepareRenderers(rhi::CommandList& cmd);
    double m_preparedAt = 0.0; // the last renderer
    void loadSceneAssets();
    std::filesystem::path m_openNext;            // to open once this frame has been drawn
    std::vector<platform::Event> m_heldEvents;   // keys let go of meanwhile, and the like: for the next frame
    static constexpr float kSplashAfter = 0.3f; // a start that's quicker than this has no splash
    static constexpr float kSplashW = 644.0f, kSplashH = 420.0f;
    void drawSplash();
    bool hubMotionOn() const; // the Hub animates: not with Reduce motion, nor in checks and screenshots
    bool m_fillScreen = false;         // the editor's window starts as large as the screen (D-389)
    bool m_editorWindowSaved = false;  // and the editor's size, to give back, is in these
    i32 m_editorWindowW = 0, m_editorWindowH = 0;
    PaletteState m_palette;
    HubState m_hub;
    std::unordered_map<u32, rhi::TextureHandle> m_logos; // by size in pixels
    Preferences m_prefs;
    struct PrefsUi {
        bool open = false;
        int page = 1; // Appearance
        char search[128] = {};
        std::string capture;      // the command whose new keys are waited for
        std::string shortcutNote; // what the last change took away
    } m_prefsUi;
    std::map<std::string, std::string> m_defaultKeys; // every command, with the keys it has at first
    void applyShortcuts(std::vector<platform::MenuItem>& menus);
    void setShortcut(const std::string& command, const std::string& keys);
    std::string shortcutOf(const std::string& command) const;
    void drawShortcuts(float width, std::string_view query);
    struct AboutUi {
        bool open = false;
        bool licenses = false;
        std::string text; // the licenses, read when they're shown
    } m_about;
    bool m_systemDark = true; // the OS appearance, for Match system
    bool m_windowFocused = true;
    f32 m_autosaveTimer = 0.0f;
    assets::RecentProjects m_recent{{}}; // its file is set once the settings folder is known
    assets::AssetDatabase m_assets;
    scene::PrefabLibrary m_prefabs{&m_assets}; // prefab assets, reloaded when their files change
    JobSystem m_jobs; // before the caches, whose imports run on it (D-206)
    render::TextureCache m_textures;
    render::FontCache m_fonts; // game UI text (D-101)
    FontPicker m_fontPicker;   // D-103
    render::ModelCache m_models;
    render::MaterialCache m_materials;
    scene::AssetPreloader m_preloader; // assets.preload in Play
    f64 m_assetPollTimer = 0.0;
    render::Renderer m_renderer;
    render::Renderer m_thumbnailRenderer; // used once at startup, then shut down
    scene::CameraPictures m_cameraPictures; // D-451
    render::Renderer m_gameRenderer;      // the Game view (own targets: it is sized differently)
    render::Renderer m_uiRenderer; // the UI Designer's canvas (D-105)
    render::RenderWorld m_uiWorld;
    bool m_uiRendererReady = false;
    math::vec2 m_gamePointer{};    // over the Game view, in its pixels; kept while there's no pointer
    bool m_uiMouseWasDown = false; // the left button last frame, for game UI clicks (on release)
    bool m_uiTyping = false;       // a game text input is being edited: the window's text input is on (D-111)
    bool m_cursorLockNoted = false; // how to free a captured mouse was logged this Play (D-272)
    GameMouse m_gameMouse;          // whether a game that locks the cursor has the mouse (D-272)
    scene::Recorder m_recorder;     // Play, frame by frame, to look back at while paused (D-284)
    scene::DebugDraw m_trail;       // the selected object's path over it
    ShaderReload m_shaderReload;    // development builds: saved shaders compile and apply live (TODO 4.4)
    u32 m_displaySeen = 0;          // the last display request noted this Play (D-191)
    scene::UiPadMemory m_uiPad;    // the gamepad last frame (UI navigation, D-108)
    class UiDesignerPanel* m_uiDesigner = nullptr;
    bool m_gameRendererReady = false;
    render::RenderWorld m_gameWorld;
    NavigationView m_navigationView;
    TimelinePreview m_timelinePreview; // D-365
    bool m_restartRequested = false;      // game.restart() from a script
    bool m_restarting = false;            // Play stops only to start again
    bool m_quitRequested = false; // game.quit(): Play stops after the frame
    void updateGameView();               // game camera -> script view size, Game view camera flag
    bool m_thumbnailsRendered = false;
    render::ScreenshotCapture m_screenshot;
    std::string m_windowShot; // ... and of the first panel's window
    std::string m_shotNow;   // a picture of this frame, for a check (written at the start of the next one)
    std::string m_shotWrite; // ... and the one recorded last frame, being written
    render::RenderWorld m_world;

    scene::Scene m_scene;
    scene::Scene m_sceneBeforePlay;   // restored on Stop
    scene::PhysicsSystem2D m_physics;
    std::unique_ptr<scene::Physics3D> m_physics3D = scene::createPhysics3D(); // null in a build without it
    scene::Simulation m_simulation; // every kind of physics Play runs: those two (D-240)
    audio::AudioEngine m_audio;
    std::future<void> m_soundStart; // after m_audio, so that it's waited for first
    std::future<void> m_dotnetStart;
    scripting::ScriptSystem m_scripts;     // Play mode scripts
    class ConsolePanel* m_consolePanel = nullptr; // owned by m_panels
    class CodePanel* m_codePanel = nullptr;       // this too
    scripting::ScriptSystem m_consoleLua;  // Console Lua while editing
    // C# game code (CSharpScripts.cpp, D-057).
#if AYANA_HAS_DOTNET
    dotnet::Host m_dotnet;
    std::unique_ptr<dotnet::CSharpScripts> m_csharp;
#endif
    bool m_csharpFailed = false;  // the last build had errors
#if AYANA_HAS_DOTNET
    std::future<dotnet::BuildResult> m_csharpBuild; // a background build (D-058)
    bool applyCSharpBuild(const dotnet::BuildResult& result);
#endif
    bool m_csharpFileGone = false;    // the last build missed a file that it was to compile
    bool m_csharpBuildQueued = false; // .cs files changed during a build: build again after it
    // C++ gameplay module (CppModules.cpp, D-060).
    scripting::NativeModule m_cppModule;
    struct CppBuildJob {
        scripting::BuildResult result;
        std::unique_ptr<scripting::NativeModule::Prepared> prepared; // opened on the build thread (D-061)
        std::string prepareError;
        bool outdated = false; // it failed, but files it began with are gone: that says nothing about the code
    };
    std::future<CppBuildJob> m_cppBuild;
    std::future<packaging::Result> m_gameBuild;
    struct BuildSteps { // written by the build's thread
        std::mutex mutex;
        std::vector<std::string> names;
    };
    struct BuildUi {
        bool open = false;
        std::shared_ptr<BuildSteps> steps;
        double started = 0.0;
        std::optional<packaging::Result> result; // of the last build
        bool sizeEdited = false;                 // the window's size is being dragged or typed
    } m_buildUi;
    void drawBuildGame();
    bool drawGameSettings();
    bool drawGamePage();
    bool drawPhysicsPage();
    bool drawCollisionLayers();
    bool m_cppBuildQueued = false;
    bool m_cppFailed = false;
    // Source/ as of the last build attempt. min(), not {}: libstdc++'s file clock counts from 2174, so a zero time is
    // later than every real file and a saved .cpp would never start a build on Linux (D-159).
    bool m_debugPlatformerRestarted = false; // --debug-platformer's last step is done
    int m_debugSampleStep = 0;               // --debug-sample: where it is, and since when (Play seconds)
    double m_debugSampleSince = 0.0;
    double m_debugSampleX = 0.0;
    // Key events a check sends, handled right after the next beginFrame: one sent later in a frame would have its
    // one-frame edge (pressed) cleared before the game and its UI read it.
    std::vector<platform::Event> m_debugEvents;
    std::filesystem::file_time_type m_cppAttempt = std::filesystem::file_time_type::min();
    scripting::ScriptSystem::SourceLoader scriptLoader();
    std::string createScriptAsset(const std::string& name);
    // ScriptTemplates.cpp (D-062): a new script from a template; returns its class name ("" on failure).
    std::string createCSharpScript(const std::string& name, const std::string& folder);
    std::string createCppBehaviour(const std::string& name);
    void makeCppModule(bool undoable); // Source/ with its CMakeLists.txt, when there's none
    // FlowFiles.cpp (D-427)
    void installFlowOps();
    const flow::Catalog& flowCatalog();
    std::filesystem::path flowScript(const std::filesystem::path& graph, flow::Language language) const;
    EditorContext::FlowWritten writeFlowScript(const std::filesystem::path& file, const flow::Graph& graph, bool overHand);
    std::string flowTrouble(const EditorContext::FlowWritten& written) const;
    void flowsChanged(const std::vector<assets::AssetChange>& changes);
    void flowRenamed(const std::filesystem::path& from, const std::filesystem::path& to, const std::function<std::string(const std::filesystem::path&, const std::filesystem::path&)>& move);
    void flowReplaced(const std::filesystem::path& file, const flow::Graph& was, const flow::Graph& now);
    bool warnOfUsers(const std::string& wanted, const std::string& script);
    void openFlow(const std::string& path, u32 line);
    std::unique_ptr<flow::Catalog> m_flowCatalog;
    FlowPanel* m_flowPanel = nullptr;
    std::string m_flowSaved; // the graph that's being saved
    assist::GraphLook lookAtGraph(const std::string& file, const std::string& text); // that a Proposal would make (D-431)
    void updateOwnNodes(); // a graph changed: the project's own nodes (D-430), and the scripts of what uses them
    bool findOwnNodes();   // true: they aren't what they were
    void dropFlowScript(const std::filesystem::path& file, flow::Language language); // nothing writes it any more
    std::vector<std::pair<std::string, flow::Graph>> m_ownNodes;                     // file names, and what's in them
    std::map<std::string, std::string, std::less<>> m_ownFiles;                      // the node's id: its path
    std::filesystem::path m_ownRoot;                                                 // the project they're of
    std::set<std::string, std::less<>> m_ownUsers; // graphs that changed and use some: written once those are known
    bool m_ownDirty = true;
    // Graphs that are watched (TODO 8.7, D-429, FlowWatching.cpp): copies of their scripts run, which say what they do.
    struct WatchedScript {
        std::filesystem::path file; // the script itself
        std::string text;           // what runs in its place
    };
    std::optional<WatchedScript> watchedScript(const std::string& graph, flow::Language language);
    std::filesystem::path codeRoot(flow::Language language); // the folder whose C# or C++ is built: the project's, or a copy of it with the watched ones
    void watchFlow(const std::string& path, bool on);
    void stopAtNode();
    bool flowPlace(std::filesystem::path& file, Diagnostic& d); // a place in a graph's script: the node's, in the graph
    FlowWatch m_flowWatch;
    std::filesystem::path m_csharpRoot, m_cppRoot; // the ones last built
    void createScriptForSelection(bool csharp);
    bool m_stepRequested = false;
    std::string m_scenePath;                  // absolute path of the open scene file ("" = never saved)
    std::function<void()> m_afterDiscard;     // waiting for the "Save changes?" answer
    bool m_openDiscardDialog = false, m_discardFiles = false;
    render::Camera m_camera;
    render::FlyCameraController m_fly;
    render::OrbitCameraController m_orbit;
    float m_viewDistance = 8.0f; // from the 3D view's camera to what it last framed
    render::Camera2D m_camera2D;
    render::Camera2DController m_pan2D;
    FirstSteps m_firstSteps;
    OtherPlayers m_others; // of a Play with several (D-402)
    std::pair<float, float> m_connection{}; // the lag and loss last set
    void startGame();     // the scripts, and the other players
    void updateNetwork();
    platform::InputState m_input;
    FrameTimer m_timer;
    EditorContext m_ctx;
    EditorCommands m_commands{m_ctx};

    std::vector<std::unique_ptr<Panel>> m_panels;
    SceneViewPanel* m_sceneView = nullptr;
    class GamePanel* m_gamePanel = nullptr;
    std::vector<platform::Event> m_events;
    std::vector<platform::MenuItem> m_menus;
    bool m_nativeMenus = false;      // menus live in the OS menu bar (macOS)
    bool m_integratedTitle = false;  // content extends under a transparent title bar (macOS)
    bool m_customChrome = false;     // borderless window, the editor draws the window buttons
    ImRect m_searchRect;
    float m_menusWidth = 520.0f;     // inline menus, measured each frame (custom chrome)
    ImGuiID m_dockspace = 0;
    LayoutStore m_layoutStore;
    std::string m_currentLayout = "Default";
    // The UI workspace (polish 3.13): the "UI" layout while the UI Designer's tab is showing, the layout from
    // before when it isn't. Each keeps the changes made to it.
    void updateUiWorkspace();
    bool m_uiWorkspace = false;
    std::optional<Layout> m_layoutBeforeUi, m_uiLayout;
    std::string m_pendingLayout;     // applied by drawDockSpace() on the next frame
    std::optional<Layout> m_pendingLayoutData; // or this one (fullscreen panel and its restore)
    std::optional<Layout> m_fullscreenRestore; // the layout before Fullscreen Panel
    std::array<std::vector<std::string>, 3> m_fullscreenHidden;
    std::string m_fullscreenPanel;
    std::array<bool, 3> m_focusModeHid{};      // the areas Focus Mode hid
    std::vector<std::string> m_focusModeSelected; // the selected tabs when Focus Mode began
    bool m_reselectSavedTabs = false; // started from the saved ini: select its tabs again (D-156)
    Profiler m_profiler; // the main thread's scopes, while the Profiler panel is shown (D-208)
    ProfilerData m_profilerData;
    FrameStats m_frameStats;           // --frame-stats
    bool m_focusMode = false;
    std::array<std::vector<std::string>, 3> m_hiddenPanels; // closed by the left/bottom/right toggles
    bool m_openSaveLayout = false, m_openManageLayouts = false;
    char m_layoutName[64] = {};
    std::string m_renamingLayout;
    std::vector<std::string> m_focusPanels; // selected tabs of a freshly applied layout
    bool m_assignHiddenPanels = false;      // after a layout: closed panels of empty areas -> toggles
    bool m_searchActivated = false;  // for --debug-click-search

    std::unique_ptr<SourceControl> m_git; // the project's repository (D-337)
    u64 m_gitDone = 0;
    std::unique_ptr<Packages> m_packages; // (D-406)
    u64 m_packagesSeen = 0; // the asset database's version
    Extensions m_extensions{m_ctx};
    u64 m_extensionsSeen = 0; // their version
    std::filesystem::file_time_type m_sceneTime{}; // the open scene's file, before Git changed anything
    void followGit();
    // Editor events (D-051) and the status bar's view of the last script reload.
    EventBus m_bus;
    EventBus::Subscription m_reloadSubscription;
    // The status bar's live area (D-085): the newest Console line, and the play clock.
    u64 m_statusSequence = 0;
    LogEntry m_statusEntry;
    bool m_hasStatusEntry = false;
    double m_statusEntryTime = 0.0;
    double m_playSeconds = 0.0;
    ScriptReloadEvent m_reloadStatus;
    bool m_hasReloadStatus = false;
    double m_reloadStatusTime = 0.0; // ImGui time it arrived
    std::string m_settingsDir;
    std::string m_iniPath;
    bool m_running = true;
    bool m_resetLayout = false;
    bool m_layoutBuilt = false;
    u64 m_dockFrames = 0; // how many frames the panels have been drawn, which the Hub's aren't (D-389)
    int m_focusFrames = 0;
    // Undocking (D-241). Where each panel was last docked: its dock node, and the panels it shared that with.
    struct DockedAt {
        ImGuiID node = 0;
        std::vector<std::string> beside;
        int area = -1;  // panelArea(): the side of the viewport it was on
        ImVec2 size{0.0f, 0.0f};
    };
    std::unordered_map<std::string, DockedAt> m_dockedAt;
    struct Undock {
        std::string panel;
        ImVec2 pos, size;
    };
    std::vector<Undock> m_undock; // asked for from a tab's menu: done when the panel is next drawn
    std::string m_tabMenu;          // the panel whose tab menu is open
    ImGuiID m_tabMenuIn = 0;        // the window of its own that it was opened in, if any
    void rememberDocks();
    void undockPanel(const std::string& id);
    void dockPanel(const std::string& id);
    void drawTabMenu();
    i32 m_minWindowW = 0, m_minWindowH = 0; // frames left to select default tabs after a layout reset
};

} // namespace ayana::editor
