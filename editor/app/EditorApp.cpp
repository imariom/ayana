#include "EditorApp.h"

#include "CodeTheme.h"

#include "BuiltinAssets.h"

#include "../panels/AssetsPanel.h"
#include "../panels/AssistPanel.h"
#include "../panels/FileSystemPanel.h"
#include "../panels/ConsolePanel.h"
#include "../panels/HistoryPanel.h"
#include "../panels/SourceControlPanel.h"
#include "../panels/SceneGeometry.h"
#include "../panels/NetworkPanel.h"
#include "../panels/PackagesPanel.h"
#include "../panels/ProfilerPanel.h"
#include "../panels/SlicerPanel.h"
#include "../panels/GamePanel.h"
#include "../panels/AddElementPanel.h"
#include "../panels/UiDesignerPanel.h"
#include "../panels/HierarchyPanel.h"
#include "../panels/InspectorPanel.h"
#include "../panels/SceneViewPanel.h"
#include "../panels/AnimatorPanel.h"
#include "../panels/BehaviorPanel.h"
#include "../panels/FlowPanel.h"
#include "../panels/CodePanel.h"
#include "../panels/MaterialGraphPanel.h"
#include "../panels/TimelinePanel.h"
#include "ayana/assets/MapFile.h"
#include <ayana/net/Session.h>
#include <ayana/scene/Localization.h>
#include <ayana/scripting/Api.h>
#include "../panels/TilePalettePanel.h"
#include "DockChrome.h"
#include "DockConstraints.h"
#include "Fonts.h"
#include "Icons.h"
#include "SystemInfo.h"
#include "UiKinds.h"
#include "Widgets.h"

#include <ayana/scene/Ui.h>
#include <ayana/scripting/SaveData.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <ayana/embedded/Inter-OFL.h>
#include <ayana/embedded/Inter-Regular.h>
#if defined(__APPLE__)
#include <ayana/embedded/window-icon-macos.h>
#elif !defined(_WIN32)
#include <ayana/embedded/window-icon.h>
#endif
#include <ayana/assets/Image.h>
#include <ayana/core/CrashReport.h>
#include <ayana/core/Paths.h>
#include <ayana/core/Backends.h>
#include <ayana/core/Debugger.h>
#include <ayana/core/Log.h>
#include <ayana/core/Profile.h>
#include <ayana/core/ShaderCode.h>
#include <ayana/scene/Parallax.h>
#include <ayana/scene/SampleScenes.h>
#include <ayana/reflect/Registry.h>
#include <ayana/scene/SceneDelta.h>
#include <ayana/scene/SceneFile.h>

#include <imgui_internal.h>

#include <array>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <thread>
#include <chrono>
#include <fstream>
#include <map>
#include <iterator>
#include <string_view>

namespace ayana::editor {

// --- Options -------------------------------------------------------------------------

EditorOptions EditorOptions::parse(int argc, char** argv) {
    EditorOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--screenshot") o.screenshotPath = next();
        else if (a == "--frames") o.maxFrames = std::strtoull(next(), nullptr, 10);
        else if (a == "--frame-stats") o.frameStatsPath = next();
        else if (a == "--shaders") o.shaderFolder = next();
        else if (a == "--theme") {
            const std::string_view t = next();
            o.theme = themeModeFromString(t);
        }
        else if (a == "--default-layout") o.defaultLayout = true;
        else if (a == "--no-splash") o.noSplash = true;
        else if (a == "--background-scripts") o.backgroundScripts = true;
        else if (a == "--splash") o.splash = true;
        else if (a == "--splash-screenshot") o.splashPath = next(), o.splash = true;
        else if (a == "--hub-motion") o.hubMotion = true;
        else if (a == "--settings-dir") o.settingsDir = next();
        else if (a == "--projects-dir") o.projectsDir = next();
        else if (a == "--debug-floating") o.debugFloating = true;
        else if (a == "--panel-windows") o.panelWindows = true;
        else if (a == "--debug-windows") o.debugWindows = o.panelWindows = true;
        else if (a == "--debug-chrome") o.debugChromePath = next();
        else if (a == "--debug-click-search") o.debugClickSearch = true;
        else if (a == "--no-native-menus") o.nativeMenus = false;
        else if (a == "--debug-dock-sizes") o.debugDockSizes = true;
        else if (a == "--debug-drag-splitter") o.debugDragSplitter = true;
        else if (a == "--debug-play") o.debugPlay = true;
        else if (a == "--debug-time-travel") o.debugTimeTravel = o.start2D = true;
        else if (a == "--play") o.play = true;
        else if (a == "--play-from-camera") o.playFromCamera = true;
        else if (a == "--project-settings") o.projectSettings = true;
        else if (a == "--debug-live") o.debugLive = true;
        else if (a == "--mute") o.mute = true;
        else if (a == "--chrome") o.customChrome = std::string_view(next()) == "custom";
        else if (a == "--layout") o.layout = next();
        else if (a == "--scene") o.scene = next();
        else if (a == "--rhi") o.rhi = next();
        else if (a == "--preferences") o.preferencesPage = std::atoi(next());
        else if (a == "--pref") o.prefs.emplace_back(next());
        else if (a == "--write-sample-scenes") o.writeSampleScenes = true;
        else if (a == "--upgrade-project") o.upgradeProject = true;
        else if (a == "--hub") o.hub = true;
        else if (a == "--debug-crash") o.debugCrash = next();
        else if (a == "--debug-hub") o.debugHubDir = next(), o.hub = true;
        else if (a == "--select") o.selectName = next();
        else if (a == "--open") o.openFiles.push_back(next());
        else if (a == "--debug-edit") o.debugEdit = true;
        else if (a == "--debug-layouts") o.debugLayouts = true;
        else if (a == "--debug-quit-layout") o.debugQuitLayout = next();
        else if (a == "--debug-scene-io") o.debugSceneIo = true;
        else if (a == "--debug-prefab") o.debugPrefab = true;
        else if (a == "--debug-palette") o.debugPalette = true;
        else if (a == "--debug-animator3d") o.debugAnimator3D = true;
        else if (a == "--debug-placing") o.debugPlacing = true;
        else if (a == "--debug-navigation") o.debugNavigation = true;
        else if (a == "--debug-preferences") o.debugPreferences = true;
        else if (a == "--debug-context") o.debugContext = true;
        else if (a.starts_with("--debug-") && EditorApp::isWorkflowCheck(a.substr(8))) o.workflow = a.substr(8);
        else if (a == "--debug-sliders") o.debugSliders = true;
        else if (a == "--debug-animator") o.debugAnimator = true;
        else if (a == "--debug-profiler") o.debugProfiler = true;
        else if (a == "--debug-sorting") o.debugSorting = true;
        else if (a == "--debug-material") o.debugMaterial = true;
        else if (a == "--debug-lights") o.debugLights = true;
        else if (a == "--debug-view3d") o.debugView3D = true;
        else if (a == "--debug-timeline") o.debugTimeline = true;
        else if (a == "--debug-terrain") o.debugTerrain = o.start2D = true;
        else if (a == "--debug-rulers") o.debugRulers = o.start2D = true;
        else if (a == "--debug-slicer") o.debugSlicer = true;
        else if (a == "--debug-console") o.debugConsole = true;
        else if (a == "--debug-reload") o.debugReload = true;
        else if (a == "--debug-import") o.debugImport = true;
        else if (a == "--debug-build") o.debugBuild = true;
        else if (a == "--debug-file-undo") o.debugFileUndo = true;
        else if (a == "--debug-long-session") o.debugLongSession = true;
        else if (a == "--debug-procedural") o.debugProcedural = true;
        else if (a == "--debug-skin") o.debugSkin = true;
        else if (a == "--debug-resize") o.debugResize = true;
        else if (a == "--debug-resize-shots") o.debugResizeShots = next();
        else if (a == "--debug-csharp") o.debugCSharp = true;
        else if (a == "--debug-debugger") o.debugDebugger = true;
        else if (a == "--debug-filesystem") o.debugFileSystem = true;
        else if (a == "--debug-menus") o.debugMenus = true;
        else if (a == "--debug-tabs") o.debugTabs = true;
        else if (a == "--debug-topbar") o.debugTopBar = true;
        else if (a == "--debug-inspector") o.debugInspector = true;
        else if (a == "--debug-script-cards") o.debugScriptCards = true;
        else if (a == "--debug-fonts") o.debugFonts = true;
        else if (a == "--debug-ui-designer") o.debugUiDesigner = true;
        else if (a == "--debug-ui-inspector") o.debugUiInspector = next();
        else if (a == "--debug-lighting") o.debugLighting = o.start2D = true;
        else if (a == "--debug-effects") o.debugEffects = o.start2D = true;
        else if (a == "--debug-shadows") o.debugShadows = o.start2D = true;
        else if (a == "--debug-water") o.debugWater = o.start2D = true;
        else if (a == "--debug-colliders") {
            o.debugColliders = o.start2D = true;
            if (i + 1 < argc && std::string_view(argv[i + 1]) == "game") o.debugCollidersGame = (++i, true);
        }
        else if (a == "--debug-assist") o.debugAssist = true;
        else if (a == "--debug-mcp") o.debugMcp = true;
        else if (a == "--debug-recovery") o.debugRecovery = next();
        else if (a == "--debug-hotreload") o.debugHotReload = true;
        else if (a == "--debug-cpp") o.debugCpp = true;
        else if (a == "--debug-cpp-hotreload") o.debugCppHotReload = true;
        else if (a == "--debug-scripts-ui") o.debugScriptsUi = true;
        else if (a == "--debug-assets") o.debugAssets = true;
        else if (a == "--debug-platformer") o.debugPlatformer = true;
        else if (a == "--debug-sample") o.debugSample = true;
        else if (a == "--debug-topbar-level") o.debugTopBarLevel = std::atoi(next());
        else if (a == "--project") o.projectPath = next();
        else if (a == "--assets-folder") o.assetsFolder = next();
        else if (a == "--view") o.start2D = std::string_view(next()) == "2d";
        else if (a == "--debug-paint") o.debugPaint = o.start2D = true;
        else if (a == "--size") {
            const std::string_view v = next();
            const auto x = v.find('x');
            if (x != std::string_view::npos) {
                o.width = std::atoi(std::string(v.substr(0, x)).c_str());
                o.height = std::atoi(std::string(v.substr(x + 1)).c_str());
            }
        }
    }
    if (!o.screenshotPath.empty() && o.maxFrames == 0) o.maxFrames = 90;
    // Screenshots and scripted runs start from the default layout and never save the
    // user's settings: their clicks and output must not depend on (or change) them.
    // Every --debug-* flag is a scripted run (a hand-kept list once missed one, which then wrote to the
    // user's recent projects).
    const bool scripted = std::any_of(argv + 1, argv + argc,
                                      [](const char* arg) { return std::string_view(arg).starts_with("--debug-"); });
    for (int i = 1; i < argc && o.checkName.empty(); ++i)
        if (const std::string_view arg = argv[i]; arg.starts_with("--debug-")) o.checkName = arg.substr(8);
    // A settings folder of its own (--settings-dir, AYANA_SETTINGS_DIR) is used for real even by scripted runs: it
    // can't touch the user's settings, and a check can quit and start again with what it saved (D-156).
    if (o.settingsDir.empty())
        if (const char* env = std::getenv("AYANA_SETTINGS_DIR"); env && *env) o.settingsDir = env;
    if (o.projectsDir.empty())
        if (const char* env = std::getenv("AYANA_PROJECTS_DIR"); env && *env) o.projectsDir = env;
    if ((!o.screenshotPath.empty() || scripted) && o.settingsDir.empty()) o.defaultLayout = true;
    return o;
}

// --- Lifecycle -------------------------------------------------------------------------

EditorApp::EditorApp(EditorOptions options) : m_options(std::move(options)), m_scene(scene::Scene::makeDefault()) {
    if (!m_options.checkName.empty()) m_checks.begin(m_options.checkName);
    m_simulation.add(m_physics);
    if (m_physics3D) m_simulation.add(*m_physics3D);
}

EditorApp::~EditorApp() {
    m_packages.reset();
    m_git.reset(); // its thread runs programs through the platform, which goes last
    m_assist.reset();
    stopAgents("The editor closed");
    m_commands.purgeStaging([this](const std::string& p) { return m_platform && m_platform->moveToTrash(p); });
    if (m_device) m_device->waitIdle();
    if (m_sceneView) m_sceneView->releaseTarget(m_ctx);
    if (m_gamePanel) m_gamePanel->releaseTarget(m_ctx);
    m_cameraPictures.shutdown();
    if (m_gameRendererReady) m_gameRenderer.shutdown();
    if (m_uiDesigner) m_uiDesigner->releaseTarget(m_ctx);
    if (m_uiRendererReady) m_uiRenderer.shutdown();
    if (m_modelThumbRendererReady) m_modelThumbRenderer.shutdown();
    for (auto& [path, thumb] : m_ctx.modelThumbnails)
        if (thumb.texture && m_device) m_device->destroy(thumb.texture);
    for (rhi::TextureHandle& t : m_ctx.thumbnailShapes)
        if (t) m_device->destroy(std::exchange(t, {}));
    for (rhi::TextureHandle* t : {&m_ctx.thumbnailMaterial, &m_ctx.shaderPreview.texture})
        if (*t && m_device) m_device->destroy(*t);
    m_panels.clear();
    m_scripts.shutdown();
    m_consoleLua.shutdown();
    finishSound();
    m_audio.shutdown();
    m_models.shutdown();
    m_materials.shutdown();
    m_fonts.shutdown();
    m_textures.shutdown();
    m_renderer.shutdown();
    if (ImGui::GetCurrentContext()) {
        m_imgui.reset();
        ImGui::DestroyContext();
    }
    m_swapchain.reset();
    m_device.reset();
    m_window.reset();
    m_platform.reset();
}

bool EditorApp::init() {
    // The splash is for a person: never for checks, screenshots, timed runs or tools, unless they ask.
    m_startup.allowed = m_options.splash || (!m_options.noSplash && m_options.screenshotPath.empty() && m_options.checkName.empty() && m_options.maxFrames == 0 &&
                                             m_options.frameStatsPath.empty() && !m_options.upgradeProject && !m_options.writeSampleScenes);
    startStep("Opening the window", 0.0f);
    prepareSound();
    registerAllBackends();
    log::info("Ayana Editor {}", versionString());

    if (!m_options.settingsDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(m_options.settingsDir, ec);
        m_settingsDir = (std::filesystem::path(m_options.settingsDir) / "").string(); // with the trailing separator
        log::info("Settings in {}", m_settingsDir);
    } else {
        m_settingsDir = userSettingsDir();
    }
    // Crash reports (D-204), and a line in the Console when the last session left one.
    const std::filesystem::path crashes = std::filesystem::path(m_settingsDir) / "Crashes";
    if (const std::filesystem::path report = newestCrashReport(crashes, crashes / ".seen"); !report.empty()) {
        log::warn("Ayana crashed last time. The report is {} (Help > Show Crash Reports)", report.string());
        std::ofstream(crashes / ".seen") << report.filename().string() << '\n';
    }
    installCrashReports(crashes, "Ayana Editor");
    if (!m_options.defaultLayout) { // scripted runs: defaults
        const std::string settings = m_settingsDir + "editor-settings.txt";
        // Someone's first time here gets the First Steps card (D-397); a check or a picture never does.
        if (std::error_code ec; !std::filesystem::exists(settings, ec) && m_options.checkName.empty() && m_options.screenshotPath.empty() && m_options.maxFrames == 0)
            m_prefs.firstSteps = 0;
        m_prefs.load(settings);
    }
    for (const std::string& kv : m_options.prefs)
        if (!m_prefs.set(kv)) log::warn("--pref {}: unknown setting", kv);

    // A check or a picture leaves the front of the screen, and the keyboard, to whoever is using them.
    if ((m_options.maxFrames > 0 || !m_options.checkName.empty()) && !m_options.debugClickSearch) platform::stayInBackground();
    m_platform = platform::createPlatform();
    // --rhi, then AYANA_RHI, then Preferences > Platforms & SDKs, then the first backend.
    const char* envRhi = std::getenv("AYANA_RHI");
    const rhi::BackendInfo* backend = rhi::findBackend(m_options.rhi);
    if (m_options.rhi.empty() && !(envRhi && *envRhi) && !m_prefs.rhi.empty())
        if (const rhi::BackendInfo* preferred = rhi::findBackend(m_prefs.rhi)) backend = preferred;
    if (!m_platform || !backend) return false;

    platform::WindowDesc wd;
    wd.title = "Ayana Editor";
    wd.width = m_options.width > 0 ? m_options.width : 1440;
    wd.height = m_options.height > 0 ? m_options.height : 900;
    m_fillScreen = m_options.screenshotPath.empty() && m_options.width == 0; // syncHubWindow() does it (D-389)
    wd.surface = backend->surface;
#if !defined(__APPLE__)
    m_options.customChrome = true; // Windows / Linux: borderless window, our own top bar and window buttons
#endif
    wd.borderless = m_options.customChrome;
    m_window = m_platform->createWindow(wd);
    if (!m_window) return false;
    // On Windows it comes from the .exe (windows/editor.rc, D-233).
#if defined(__APPLE__)
    const auto icon = assets::decodeImage(embedded::window_icon_macosCode()); // with the Dock's margin
    if (icon) m_window->setIcon(icon->width, icon->height, icon->rgba);
#elif !defined(_WIN32)
    const auto icon = assets::decodeImage(embedded::window_iconCode());
    if (icon) m_window->setIcon(icon->width, icon->height, icon->rgba);
#endif

    rhi::DeviceDesc deviceDesc;
    deviceDesc.enableValidation = m_prefs.gpuValidation;
    deviceDesc.cacheFolder = std::filesystem::path(m_settingsDir) / "Cache";
    m_device = !m_options.rhi.empty() || (envRhi && *envRhi) ? rhi::createDevice(*backend, deviceDesc) : rhi::createDeviceOrAnother(*backend, deviceDesc);
    if (!m_device) return false; // the backend logged why (no loader, no Vulkan 1.3 device, ...)
    i32 pw = 0, ph = 0;
    m_window->sizeInPixels(pw, ph);
    m_swapchain = m_device->createSwapchain(
        {m_window->nativeSurface(), static_cast<u32>(pw), static_cast<u32>(ph), rhi::Format::BGRA8Unorm,
         m_options.frameStatsPath.empty()}); // measured without waiting for the display
    if (!m_swapchain) return false;
    // --- Dear ImGui --- before all that takes long, so that the splash can show it
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    GImGui->ConfigDockingTabBarFlags |= ImGuiTabBarFlags_NoTabListScrollingButtons; // the wheel scrolls tabs (DockChrome, D-345)
    io.ConfigDragClickToInputText = true; // a click types into a number field, a drag changes it (D-084)
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDockingTransparentPayload = true;
    m_iniPath = m_settingsDir + "editor-layout.ini";
    io.IniFilename = m_options.defaultLayout ? nullptr : m_iniPath.c_str();
    if (m_options.theme)
        m_prefs.theme = *m_options.theme == ThemeMode::LightGray ? Preferences::ThemeChoice::LightGray
                                                                 : Preferences::ThemeChoice::DarkGray;
    m_systemDark = m_platform->systemPrefersDark();
    loadFonts();
    m_imgui = ImGuiBackend::create(*m_platform, *m_window, *m_device, m_swapchain->format());
    if (!m_imgui) return false;
    // A scripted check owns the mouse (D-160); click-search alone needs the real one, through the OS.
    m_imgui->setIgnoreRealMouse(!m_options.checkName.empty() && !m_options.debugClickSearch);
    applyPreferences();
    // macOS: content under a transparent title bar + native menu bar (like VS Code).
    // Windows / Linux: borderless window; the top bar has the menus and window buttons.
    if (m_options.customChrome) m_customChrome = m_window->setCustomChrome();
    else m_integratedTitle = m_window->setIntegratedTitleBar(metrics().topBarHeight);

    // With a project to open, a good part of the line is that.
    m_startup.from = !m_options.hub && (!m_options.projectPath.empty() || !m_prefs.startInHub) ? 0.45f : 0.8f;
    m_recent = assets::RecentProjects(std::filesystem::path(m_settingsDir) / "recent-projects.txt");
    m_recent.load();
    prepareDotnet();
    startStep("Preparing graphics", 0.1f);
    if (!m_renderer.init(*m_device, rhi::Format::BGRA8Unorm, [this, share = m_startup.from - 0.1f, made = 0u]() mutable { startProgress(0.1f + share * static_cast<float>(++made) / render::Renderer::kStartPipelines); })) return false;
    if (!scripting::useShaderCompiler()) log::warn("The shader compiler isn't here: a project's own shaders only draw if they were compiled before");
#if defined(AYANA_SLANGC)
    // A development build reloads the engine's shaders when they're saved (TODO 4.4, D-277); an installed one has no
    // sources or compiler, and start() says no.
    m_shaderReload.start({m_options.shaderFolder.empty() ? std::filesystem::path(AYANA_SOURCE_DIR) / "shaders" : std::filesystem::path(m_options.shaderFolder),
                          AYANA_SLANGC, rhi::shaderTarget(*m_device)});
#endif

    startStep("Finding projects", m_startup.from);
    openProject();
    m_camera2D.position = {0.0f, 1.5f}; // a scene with a 2D camera moves the view there (setScene)
    if (!m_options.writeSampleScenes && !m_options.upgradeProject && !m_showHub) {
        loadStartScene();
        loadSceneAssets();
    }

    startStep("Preparing the editor", 0.97f);
    m_layoutStore.open(m_settingsDir + "layouts");
    loadSettings();
    if (!m_options.layout.empty()) {
        m_currentLayout = m_options.layout;
        m_pendingLayout = m_options.layout; // --layout: rebuild even when an ini exists
    }
    applyPreferences();
    if (m_options.preferencesPage >= 0) openPreferences(m_options.preferencesPage);

    // --- Context & panels ---
    m_ctx.scene = &m_scene;
    m_ctx.commands = &m_commands;
    m_ctx.prefabs = &m_prefabs;
    m_ctx.liveScriptProperties = [this](scene::EntityId e, const Guid& script) { return m_scripts.scriptProperties(e, script); };
    m_ctx.setLiveScriptProperties = [this](scene::EntityId e, const Guid& script, std::span<const scene::ScriptProperty> values) {
        m_scripts.setScriptProperties(e, script, values);
    };
    m_ctx.createMenu = [this](bool asChild) { return createMenuItems(asChild); };
    m_ctx.frameSelected = [this] { frameSelected(); };
    m_ctx.setViewSide = [this](SceneViewSide side) { setViewSide(side); };
    m_orbit.beforeTurn = [this] { setViewSide(SceneViewSide::Perspective); };
    m_ctx.openAssistSettings = [this] { openPreferences(10); };
    m_ctx.openProjectSettings = [this](ProjectPage page) { openProjectSettings(page); };
    m_ctx.runLua = [this](const std::string& source, std::string& out) {
        scripting::ScriptSystem& vm = m_ctx.playing ? m_scripts : m_consoleLua;
        if (!vm.initialized()) m_consoleLua.init(m_scene, nullptr, nullptr, scriptLoader());
        const scripting::ScriptSystem::Result r = vm.execute(source);
        out = r.text;
        if (!m_ctx.playing) m_commands.markEdit(); // Console Lua may edit the scene: one undo step
        return r.ok;
    };
    m_ctx.createScriptAsset = [this](const std::string& name) { return createScriptAsset(name); };
    m_ctx.createCSharpScript = [this](const std::string& name, const std::string& folder) {
        return createCSharpScript(name, folder);
    };
    m_ctx.createCppBehaviour = [this](const std::string& name) { return createCppBehaviour(name); };
    m_ctx.device = m_device.get();
    m_ctx.profiler = &m_profilerData;
    m_ctx.renderer = &m_renderer;
    m_ctx.camera = &m_camera;
    m_ctx.fly = &m_fly;
    m_ctx.camera2D = &m_camera2D;
    m_ctx.pan2D = &m_pan2D;
    if (m_options.start2D) m_ctx.dimension = 1; // else the opened scene chose (setScene)
    m_ctx.input = &m_input;
    m_ctx.timer = &m_timer;
    #if defined(__APPLE__)
    constexpr const char* kHostOs = "macOS";
#elif defined(_WIN32)
    constexpr const char* kHostOs = "Windows";
#else
    constexpr const char* kHostOs = "Linux";
#endif
    m_ctx.targetLabel = std::format("{} · {}", kHostOs, rhi::toString(m_device->info().backend));
    m_ctx.setTheme = [this](ThemeMode mode) { applyTheme(mode); };
    m_ctx.resetLayout = [this] { requestLayout(m_currentLayout); };
    m_ctx.requestQuit = [this] { requestQuit(); };
    m_ctx.showPanel = [this](const std::string& id) { showPanel(id); };
    m_ctx.openAsset = [this](const std::string& path) { openAsset(path); };
    m_ctx.playPreview = [this](const std::string& path) { playPreview(path); };
    m_ctx.fontPreview = [this](const std::string& path) { return m_fontPicker.preview(m_assets.absolutePath(path)); };
    m_ctx.openSlicer = [this] { showPanel("SpriteSlicer"); };
    m_ctx.openSceneAsset = [this](const std::string& asset) { openScene(m_assets.absolutePath(asset).string()); };
    m_ctx.openDiagnostic = [this](const Diagnostic& d) { openDiagnostic(d); };
    m_ctx.openFile = [this](const std::string& path) { openFile(path); };
    m_ctx.openFontPicker = [this](const std::string& current, const std::string& forWhat, bool crisp,
                                  std::function<void(const std::string&, bool)> apply) {
        m_fontPicker.open({current, forWhat, crisp, std::move(apply)});
    };
    m_fontPicker.browse = [this](std::function<void(std::vector<std::string>)> done) {
        m_platform->showOpenFileDialog(m_window.get(), {{"Fonts", "ttf;otf;ttc"}}, {}, true, std::move(done));
    };
    m_fontPicker.defaultFontData = embedded::Inter_RegularCode();
    m_fontPicker.defaultFontLicense = embedded::Inter_OFLCode();
    m_ctx.revealFile = [this](const std::string& path) { m_platform->revealInFileManager(path); };
    m_git = std::make_unique<SourceControl>(*m_platform);
    m_ctx.git = m_git.get();
    installPackageOps();
    m_ctx.extensions = &m_extensions;
    m_ctx.beforeFilesChange = [this](std::function<void()> run) {
        confirmDiscard([this, run = std::move(run)] {
            std::error_code ec;
            m_sceneTime = std::filesystem::last_write_time(m_scenePath, ec);
            run();
        });
    };
    m_ctx.events = &m_bus;
    m_ctx.compileCSharp = [this] { compileCSharp(true); };
    // Undo / redo restored a file: the project settings are re-read (D-052); prefabs and other assets
    // follow through the asset refresh.
    m_commands.onFileMoved = [this](const std::filesystem::path& from, const std::filesystem::path& to) {
        // Not into Library/Deleted: a file that's deleted stays open as one that's gone.
        if (m_codePanel && m_project && !to.lexically_relative(m_project->root / "Library").generic_string().starts_with("Deleted")) m_codePanel->moved(from, to);
    };
    m_commands.onFileRestored = [this](const std::filesystem::path& file) {
        if (!m_project || file != m_project->root / "project.ayana") return;
        if (std::optional<assets::Project> p = assets::openProject(m_project->root)) {
            *m_project = std::move(*p);
            m_ctx.projectName = m_project->name;
            updateWindowTitle();
            if (m_ctx.playing) m_physics.setGravity(m_project->gravity);
            if (m_ctx.playing && m_physics3D) m_physics3D->setGravity(m_project->gravity3D);
        }
    };
    m_reloadSubscription = m_bus.subscribe<ScriptReloadEvent>([this](const ScriptReloadEvent& e) {
        m_reloadStatus = e;
        m_hasReloadStatus = true;
        m_reloadStatusTime = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0.0;
        if (m_codePanel && e.state == ScriptReloadEvent::State::Compiling) m_codePanel->building(e.language, e.language == "Lua" ? e.files : std::vector<std::string>{});
    });
    installAssetOps();
    installFlowOps();
    if (!m_options.selectName.empty())
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == m_options.selectName) {
                m_ctx.selected = e;
                break;
            }
    if (m_assets.find(m_options.selectName)) { // or an asset, by its path
        m_ctx.selected = scene::kNoEntity;
        m_ctx.selectedAsset = m_options.selectName;
    }

    m_panels.push_back(std::make_unique<HierarchyPanel>());
    // The UI workspace (polish 3.13): shown with the UI Designer.
    m_panels.push_back(std::make_unique<HierarchyPanel>(true));
    m_panels.push_back(std::make_unique<AddElementPanel>());
    m_panels.back()->open = false;
    m_panels[m_panels.size() - 2]->open = false;
    auto sceneView = std::make_unique<SceneViewPanel>();
    m_sceneView = sceneView.get();
    m_panels.push_back(std::move(sceneView));
    auto game = std::make_unique<GamePanel>();
    m_gamePanel = game.get();
    m_panels.push_back(std::move(game));
    auto designer = std::make_unique<UiDesignerPanel>();
    m_uiDesigner = designer.get();
    m_panels.push_back(std::move(designer));
    m_panels.push_back(std::make_unique<SlicerPanel>());
    m_panels.back()->open = false; // closed until it's asked for (D-213)
    m_panels.push_back(std::make_unique<InspectorPanel>());
    // FileSystem before Assets: ImGui orders a dock group's tabs by window creation (the Default layout, D-081).
    m_panels.push_back(std::make_unique<FileSystemPanel>());
    m_panels.push_back(std::make_unique<AssetsPanel>());
    m_panels.push_back(std::make_unique<TilePalettePanel>());
    m_panels.push_back(std::make_unique<AnimatorPanel>()); // M3-G step 18
    m_panels.back()->open = false;                          // closed until Window > Animator (D-190)
    m_panels.push_back(std::make_unique<MaterialGraphPanel>()); // closed by itself until a graph is opened (TODO 6.1)
    auto flowPanel = std::make_unique<FlowPanel>(); // and until a graph is (TODO 8.6)
    m_flowPanel = flowPanel.get();
    m_panels.push_back(std::move(flowPanel));
    m_panels.push_back(std::make_unique<BehaviorPanel>());      // and this one, until a behavior is (TODO 7.3)
    m_panels.push_back(std::make_unique<CodePanel>());          // and this one, until a script is (TODO 8.1)
    m_codePanel = static_cast<CodePanel*>(m_panels.back().get());
    m_codePanel->pathOf = [this](const std::string& asset) { return m_assets.isOpen() ? m_assets.absolutePath(asset) : std::filesystem::path(asset); };
    installScriptHelp();
    m_panels.push_back(std::make_unique<TimelinePanel>());
    m_panels.back()->open = false;                          // closed until Window > Timeline, or a timeline is opened (D-365)
    m_ctx.clipsOf = [this](scene::EntityId e) { return m_timelinePreview.clips(m_ctx, e); };
    m_panels.push_back(std::make_unique<ConsolePanel>());
    m_consolePanel = static_cast<ConsolePanel*>(m_panels.back().get());
    m_panels.push_back(std::make_unique<ProfilerPanel>());
    m_panels.back()->open = false; // closed until Window > Profiler (D-208)
    m_panels.push_back(std::make_unique<NetworkPanel>());
    m_panels.back()->open = false; // closed until Window > Network (D-402)
    m_ctx.scripts = &m_scripts;
    m_panels.push_back(std::make_unique<HistoryPanel>());
    m_panels.push_back(std::make_unique<SourceControlPanel>());
    m_panels.back()->open = false; // closed until the status bar's Git or Window > Git (D-337)
    m_panels.push_back(std::make_unique<PackagesPanel>());
    m_panels.back()->open = false; // closed until Window > Packages (D-406)
    m_panels.push_back(std::make_unique<AssistPanel>());
    m_assistPanel = static_cast<AssistPanel*>(m_panels.back().get());

#if defined(__APPLE__)
    m_nativeMenus = m_options.nativeMenus && !m_options.customChrome;
#endif
    m_menus = buildMenuModel();
    if (m_nativeMenus) {
        platform::AppMenuInfo app;
        app.about = [this] { showAbout(); };
        app.preferences = [this] { openPreferences(); };
        m_nativeMenus = m_platform->setNativeMenuBar(m_menus, app);
        if (!m_nativeMenus) m_menus = buildMenuModel();
    }

    finishSound();
    startStep("First picture", 1.0f);
    log::info("Engine initialized · {} · {}", rhi::toString(m_device->info().backend), m_device->info().adapterName);
    log::info("Loaded {} with {} objects", m_ctx.sceneFile, m_scene.size());
    log::info("Tip: hold the right mouse button in the Scene view and use WASD to fly");
    return true;
}

int EditorApp::run() {
    if (m_options.upgradeProject) {
        // Opening the project already created any missing .meta files; now resave every prefab and scene in
        // the current form: entities and assets by Guid (D-034), scripts as lists (D-095). Prefabs first:
        // scenes save their instances against them.
        if (!m_assets.isOpen()) return 1;
        int failures = 0, upgraded = 0;
        for (const assets::AssetType type : {assets::AssetType::Prefab, assets::AssetType::Ui, assets::AssetType::Scene}) {
            std::vector<std::string> paths; // saving rescans nothing, but keep the list apart from the database
            for (const assets::AssetInfo* a : m_assets.all())
                if (a->type == type && !assets::madeElsewhere(a->path)) paths.push_back(a->path); // other programs' aren't ours to write
            for (const std::string& asset : paths) {
                std::string error;
                const auto path = m_assets.absolutePath(asset);
                auto sc = scene::loadSceneFile(path, &error, &m_assets, nullptr, &m_prefabs);
                if (sc && scene::saveSceneFile(*sc, path, &error, &m_assets, &m_prefabs)) {
                    log::info("Upgraded {}", asset);
                    ++upgraded;
                } else {
                    log::error("{}: {}", asset, error);
                    ++failures;
                }
            }
            m_assets.refresh();
            m_prefabs.clear();
        }
        log::info("Upgraded {} prefab(s) and scene(s), {} failed", upgraded, failures);
        return failures == 0 ? 0 : 1;
    }
    if (m_options.writeSampleScenes) {
        if (!m_assets.isOpen()) return 1;
        std::error_code ec;
        std::filesystem::create_directories(m_assets.absolutePath("Scenes"), ec);
        std::filesystem::create_directories(m_assets.absolutePath("Prefabs"), ec);
        int failures = 0;
        // The platformer's coins and slimes are instances of prefabs (D-037): the first of each becomes the
        // prefab, the others are linked to it (they only differ in name and position).
        scene::Scene platformer = scene::makePlatformer();
        auto prefabFor = [&](const char* script, const char* path) {
            std::vector<scene::EntityId> group;
            for (const scene::EntityId e : platformer.all())
                if (const scene::Scripts* list = platformer.get<scene::Scripts>(e))
                    if (!list->entries.empty() && list->entries.front().path == script) group.push_back(e);
            if (group.empty()) return;
            const scene::Scene prefab = scene::makePrefab(platformer, group.front(), path);
            std::string error;
            if (!scene::saveSceneFile(prefab, m_assets.absolutePath(path), &error, &m_assets)) {
                log::error("{}: {}", path, error);
                ++failures;
                return;
            }
            const Guid source = platformer.get<scene::PrefabLink>(group.front())->source;
            for (usize i = 1; i < group.size(); ++i)
                platformer.set(group[i], scene::PrefabLink{path, source, platformer.guid(group[i])});
            log::info("Wrote {} ({} instances)", path, group.size());
        };
        prefabFor("Scripts/coin.lua", "Prefabs/Coin.prefab");
        prefabFor("Scripts/slime.lua", "Prefabs/Slime.prefab");
        m_assets.refresh(); // .meta files for the new prefabs
        for (const auto& [file, sc] : {std::pair{"Scenes/Main.scene", platformer},
                                       std::pair{"Scenes/Showcase3D.scene", scene::makeShowcase3D()},
                                       std::pair{"Scenes/Physics.scene", scene::makePhysicsDemo()},
                                       std::pair{"Scenes/Effects.scene", scene::makeEffectsDemo()}}) {
            std::string error;
            if (scene::saveSceneFile(sc, m_assets.absolutePath(file), &error, &m_assets, &m_prefabs)) log::info("Wrote {}", file);
            else {
                log::error("{}: {}", file, error);
                ++failures;
            }
        }
        return failures == 0 ? 0 : 1;
    }
    while (m_running) {
        AYANA_PROFILE_FRAME();
        m_frameStats.frame();
        profiledFrame(m_timer.tick());
        endStartup();
        const u64 n = m_timer.frameIndex();
        if (m_options.debugClickSearch && n == 20) {
            // Click the middle of the title-bar search button through the OS event path.
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            (void)vp;
            m_window->postTestClick(m_searchRect.GetCenter().x - ImGui::GetMainViewport()->Pos.x,
                                    metrics().topBarHeight * 0.5f);
        }
        if (m_options.debugDockSizes && n == 10) {
            // Try to make the side panels absurdly large / small; constraints must win.
            for (auto& p : m_panels) {
                ImGuiWindow* w = ImGui::FindWindowByName(p->windowId().c_str());
                if (!w || !w->DockNode) continue;
                const std::string_view id = p->id();
                if (id == "Hierarchy") w->DockNode->Size.x = w->DockNode->SizeRef.x = 2000.0f;
                if (id == "Inspector") w->DockNode->Size.x = w->DockNode->SizeRef.x = 20.0f;
                if (id == "Hierarchy" || id == "Inspector") w->DockNode->WantLockSizeOnce = true;
                if (id == "Console" && w->DockNode->ParentNode) { // the bottom row (Assets | Console)
                    ImGuiDockNode* row = w->DockNode->ParentNode;
                    row->Size.y = row->SizeRef.y = 2000.0f;
                    row->WantLockSizeOnce = true;
                }
            }
        }
        if (m_options.debugClickSearch && n == 30) m_window->postTestClick(140.0f, 300.0f); // content area control
        if ((m_options.debugClickSearch && n == 40) || (m_options.debugDockSizes && n == 30)) endCheck();
        if (m_options.maxFrames != 0 && n >= m_options.maxFrames) m_running = false;
        // Preferences > Performance: about 10 fps in the background (not while playing).
        if (m_prefs.throttleUnfocused && !m_windowFocused && !m_ctx.playing && m_options.maxFrames == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(90));
    }
    // Quitting in Fullscreen Panel or Focus Mode: the mode ends first, so the layout kept for the next start is the
    // whole one, not the mode's (D-156). The restored layout is applied the way View > Layout applies one, over a
    // few frames; only when the layout is saved at all (not in scripted runs).
    // The UI Designer's workspace ends too: its panels aren't the layout's (D-389).
    const bool designer = m_uiWorkspace && m_currentLayout != "UI";
    if (ImGui::GetIO().IniFilename && !m_showHub && (m_fullscreenRestore || m_focusMode || designer)) {
        if (m_fullscreenRestore) toggleFullscreenPanel();
        if (m_focusMode) toggleFocusMode();
        const auto settle = [this] {
            for (int i = 0; i < 10 && (i < 2 || m_focusFrames > 0 || m_pendingLayoutData); ++i) frame(m_timer.tick());
        };
        settle();
        if (m_uiWorkspace && m_currentLayout != "UI") {
            showPanel("Scene");
            settle(); // its tab is chosen
            settle(); // and the layout from before is back
        }
        log::info("Quit in Fullscreen Panel, Focus Mode or the UI Designer: saved the whole layout");
    }
    if (m_options.debugClickSearch)
        check(m_searchActivated, "click-search: a click on the title bar's search button reaches it (through the OS)");
    if (m_options.debugDockSizes) {
        logDockSizes();
        checkDockSizes();
    }
    if (!m_options.debugChromePath.empty())
        log::info("debug-chrome: {}", m_window->snapshotNativeChrome(m_options.debugChromePath) ? m_options.debugChromePath
                                                                                                 : "snapshot failed");
    int exitCode = 0;
    if (m_screenshot.pending()) {
        m_device->waitIdle();
        if (!m_screenshot.writePng(*m_device, m_options.screenshotPath)) exitCode = 1;
    } else if (!m_options.screenshotPath.empty()) {
        log::error("No frame was captured for {}", m_options.screenshotPath);
        exitCode = 1;
    }
    if (!m_options.frameStatsPath.empty()) {
        const std::string what = m_ctx.sceneFile + (m_ctx.playing ? " (playing)" : "");
        log::info("Frame stats ({}): {}", m_options.frameStatsPath, m_frameStats.json("editor", what));
        if (!m_frameStats.write(m_options.frameStatsPath, "editor", what)) exitCode = 1;
    }
    saveSettings();
    m_recovery.close(true);
    if (m_checks.finish() > 0) exitCode = 1; // a scripted check failed, or something logged an error (D-153)
    return exitCode;
}

// --- Settings --------------------------------------------------------------------------------

void EditorApp::openProject() {
    // A plain launch opens the Project Hub (D-038); --project opens that project. Scripted runs,
    // screenshots and the sample tools use the Sandbox so their output doesn't depend on the Hub.
    const bool tooling = m_options.defaultLayout || m_options.writeSampleScenes || m_options.upgradeProject;
    const std::string fallback = tooling ? (resourceRoot(AYANA_SOURCE_DIR) / "samples" / "Sandbox").string() : "";
    std::string dir = m_options.projectPath.empty() ? fallback : m_options.projectPath;
    // Preferences > General: reopen the last project instead of the Hub.
    if (dir.empty() && !tooling && !m_prefs.startInHub && !m_recent.entries().empty()) {
        std::error_code ec;
        const std::filesystem::path last = m_recent.entries().front().path;
        if (std::filesystem::exists(last / "project.ayana", ec)) dir = last.string();
    }
    // The very first launch opens the default sample (D-087), on the first frame once the editor is up.
    m_openSampleOnStart = dir.empty() && !tooling && !m_options.hub && m_recent.entries().empty();
    if (m_options.hub || dir.empty()) {
        m_showHub = true;
        m_window->setTitle("Ayana");
        return;
    }
    if (!openProjectAt(dir)) m_showHub = true;
}

// The project's repository; and once Git has changed files, the open scene is read again if its file is another now.
void EditorApp::followGit() {
    m_git->open(m_project ? m_project->root : std::filesystem::path());
    if (m_gitDone == m_git->done()) return;
    m_gitDone = m_git->done();
    if (!m_assets.isOpen()) return;
    applyAssetChanges(m_assets.refresh());
    if (m_ctx.playing || m_commands.dirty() || m_scenePath.empty()) return;
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(m_scenePath, ec);
    if (!ec && written != m_sceneTime) openScene(m_scenePath);
}

void EditorApp::pollAssets(f32 dt) {
    // Rescan the Assets folder twice a second; reload what changed on disk.
    if (!m_assets.isOpen()) return;
    updateOwnNodes();
    m_assetPollTimer += dt;
    if (m_assetPollTimer < 0.5) return;
    m_assetPollTimer = 0.0;
    applyAssetChanges(m_assets.refresh());
    // Source/ isn't an asset folder: the C++ module is checked here (D-060). Gone (deleted, undone): unloaded.
    if (m_cppModule.loaded() && !projectHasCpp() && !m_ctx.playing) {
        m_cppModule.unload();
        m_cppAttempt = std::filesystem::file_time_type::min(); // back again, it's loaded again
        m_ctx.nativeClasses.clear();
        m_ctx.nativeStatus = "No C++ module: add Source/CMakeLists.txt (see docs/SCRIPTING.md)";
        log::info("C++: the project has no module any more; unloaded");
    }
    if (m_project && !m_cppBuild.valid() && !m_gameBuild.valid() && projectHasCpp() &&
        scripting::nativeModuleSourceTime(m_project->root) > m_cppAttempt &&
        ((!m_cppRoot.empty() && m_cppRoot != m_project->root) || !m_cppModule.loaded() || scripting::nativeModuleStale(m_project->root)))
        startCppBuild();
}

namespace {

// A theme color for the renderer, which works in linear light.
math::vec3 linearColor(const Color& c) {
    const auto linear = [](std::uint8_t v) {
        const float s = static_cast<float>(v) / 255.0f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    return {linear(c.r), linear(c.g), linear(c.b)};
}
bool isLuaPath(std::string_view path) { return path.ends_with(".lua") || path.ends_with(".luau"); }
} // namespace

void EditorApp::applyAssetChanges(const std::vector<assets::AssetChange>& changes) {
    if (changes.empty()) return;
    for (const assets::AssetChange& c : changes) {
        if (c.kind == assets::AssetChange::Kind::Moved) {
            // Same Guid, new path: point the open scene (and its undo history and
            // pre-Play copy) at the new path. Saved scenes refer to the Guid (D-034).
            usize n = scene::renameAssetReferences(m_scene, c.from, c.path);
            if (m_ctx.playing) n += scene::renameAssetReferences(m_sceneBeforePlay, c.from, c.path);
            m_commands.renameAssetReferences(c.from, c.path);
            if (m_project && (m_project->startScene == c.from || m_project->icon == c.from)) { // what the game starts with
                (m_project->startScene == c.from ? m_project->startScene : m_project->icon) = c.path;
                assets::saveProject(*m_project);
            }
            if (n) m_commands.setDirty();
            if (m_assets.isOpen() && m_scenePath == m_assets.absolutePath(c.from).string()) {
                m_scenePath = m_assets.absolutePath(c.path).string();
                updateWindowTitle();
            }
            log::info("Asset moved: {} -> {}{}", c.from, c.path, n ? std::format(" ({} references updated)", n) : "");
            continue;
        }
        const char* what = c.kind == assets::AssetChange::Kind::Added      ? "added"
                           : c.kind == assets::AssetChange::Kind::Modified ? "modified"
                                                                           : "removed";
        log::info("Asset {}: {}", what, c.path);
    }
    // Strings (D-191): a language's file changed, so every table is read again (the current language kept).
    if (m_project && std::any_of(changes.begin(), changes.end(), [](const auto& c) { return c.type == assets::AssetType::Strings; })) {
        const std::string current = scene::strings().language();
        scene::loadStrings(m_assets, m_project->language);
        scene::strings().setLanguage(current);
    }
    // Sprite animation files (D-190): Play reads the new version.
    for (const assets::AssetChange& c : changes)
        if (c.type == assets::AssetType::Animation || c.type == assets::AssetType::Animator || c.type == assets::AssetType::Timeline || c.type == assets::AssetType::Behavior || c.type == assets::AssetType::Model ||
            c.type == assets::AssetType::Texture || c.path.ends_with(".json")) { // an Aseprite file's tags are clips (D-282), Spine's animations too (D-378)
            m_scripts.invalidateAnimation(c.path);
            m_timelinePreview.invalidate(c.path);
            if (c.kind == assets::AssetChange::Kind::Moved) m_scripts.invalidateAnimation(c.from);
        }
    // A prefab changed (saved from Open Prefab, applied, or edited outside): its instances follow,
    // except where they override it (D-037). The library still has the previous version cached.
    std::vector<assets::AssetChange> prefabs;
    for (const assets::AssetChange& c : changes) {
        if (assets::isPrefabLike(c.type)) prefabs.push_back(c); // UI documents too (D-104)
        const usize dot = c.path.find_last_of('.');
        const bool atlas = c.path.ends_with(".atlas"); // of a character's pictures (D-378)
        if (dot == std::string::npos || (!atlas && !assets::isMapPartFile(c.path.substr(dot + 1)))) continue;
        for (const assets::AssetInfo* a : m_assets.all()) // a tileset or a level in a file of its own: any map may have it (D-376)
            if ((atlas ? a->extension == "json" && a->type == assets::AssetType::Prefab : assets::isMapFile(a->extension)) && m_prefabs.cached(a->path) && std::ranges::find(changes, a->path, &assets::AssetChange::path) == changes.end() &&
                std::ranges::find(prefabs, a->path, &assets::AssetChange::path) == prefabs.end()) {
                m_prefabs.expire(a->path);
                prefabs.push_back({assets::AssetChange::Kind::Modified, a->path, a->type});
            }
    }
    for (const assets::AssetChange& c : prefabs) {
        if (c.kind == assets::AssetChange::Kind::Moved) m_prefabs.forget(c.from);
        if (c.kind != assets::AssetChange::Kind::Modified) continue;
        if (m_commands.takeRestored(m_assets.absolutePath(c.path))) {
            m_prefabs.get(c.path); // undo / redo wrote it and restores the instances itself (D-052)
            continue;
        }
        const scene::Scene* cached = m_prefabs.cached(c.path);
        if (!cached) continue; // never loaded: nothing in the scene uses it
        const scene::Scene before = *cached;
        const scene::Scene* now = m_prefabs.get(c.path);
        if (!now) continue;
        scene::Scene& target = m_ctx.playing ? m_sceneBeforePlay : m_scene;
        if (const usize n = scene::updatePrefabInstances(target, c.path, before, *now)) {
            if (!m_ctx.playing) m_commands.markEdit("Update instances of " + c.path.substr(c.path.find_last_of('/') + 1));
            log::info("Prefab {} changed: updated {} instance(s)", c.path, n);
        }
    }
    m_textures.onAssetsChanged(changes);
    m_fonts.onAssetsChanged(changes);
    m_models.onAssetsChanged(changes);
    m_materials.onAssetsChanged(changes);
    for (const assets::AssetChange& c : changes) // model thumbnails are rendered again when asked for
        for (const std::string& p : {c.path, c.from})
            if (const auto it = m_ctx.modelThumbnails.find(p); it != m_ctx.modelThumbnails.end()) {
                if (it->second.texture) m_device->destroy(it->second.texture);
                m_ctx.modelThumbnails.erase(it);
            }
    flowsChanged(changes);
    std::vector<std::string> scripts;
    for (const assets::AssetChange& c : changes)
        if (c.type == assets::AssetType::Script && c.kind != assets::AssetChange::Kind::Removed &&
            c.kind != assets::AssetChange::Kind::Moved && isLuaPath(c.path))
            scripts.push_back(c.path);
        else if (c.type == assets::AssetType::Audio) m_audio.invalidate(c.path);
    reloadLuaScripts(scripts);
    // C# (D-057, D-058): rebuild the game code.
    const bool csChanged = std::any_of(changes.begin(), changes.end(), [](const assets::AssetChange& c) {
        return c.path.ends_with(".cs") || c.from.ends_with(".cs");
    });
    if (csChanged) startCSharpBuild(); // in the background; hot reload while playing (D-058)
}

void EditorApp::reloadLuaScripts(const std::vector<std::string>& paths) {
    if (paths.empty()) return;
    ScriptReloadEvent e;
    e.language = "Lua";
    e.files = paths;
    m_bus.publish(e);
    const auto start = std::chrono::steady_clock::now();
    const scripting::ScriptSystem::SourceLoader load = scriptLoader();
    for (const std::string& path : paths) {
        scripting::ScriptSystem::ReloadResult r;
        if (m_ctx.playing && m_scripts.initialized()) r = m_scripts.reload(path);
        e.instances += r.instances;
        e.diagnostics.insert(e.diagnostics.end(), r.diagnostics.begin(), r.diagnostics.end());
        if (r.instances) continue;
        // Not running (edit mode, or no object uses it): compile only, so syntax errors show on save.
        if (const std::optional<std::string> source = load(path))
            if (std::optional<Diagnostic> d = scripting::ScriptSystem::checkSyntax(path, *source)) {
                log::diagnostic(d->line ? std::format("{}:{}: {}", d->file, d->line, d->message) : d->message, *d);
                e.diagnostics.push_back(std::move(*d));
            }
    }
    e.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    e.state = e.diagnostics.empty() ? ScriptReloadEvent::State::Reloaded : ScriptReloadEvent::State::Failed;
    m_bus.publish(e);
}

scripting::ScriptSystem::SourceLoader EditorApp::scriptLoader() {
    return [this](const std::string& path) -> std::optional<std::string> {
        if (!m_assets.isOpen()) return std::nullopt;
        for (const std::string& graph : m_flowWatch.watched)
            if (auto w = watchedScript(graph, flow::Language::Lua); w && m_assets.assetPath(w->file) == path) return std::move(w->text);
        std::ifstream f(m_assets.absolutePath(path), std::ios::binary);
        if (!f) return std::nullopt;
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
}

std::string EditorApp::createScriptAsset(const std::string& base) {
    if (!m_assets.isOpen()) return {};
    namespace fs = std::filesystem;
    const fs::path dir = m_assets.absolutePath("Scripts");
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string name = base;
    for (int i = 1; fs::exists(dir / (name + ".lua")); ++i) name = base + std::to_string(i);
    std::ofstream f(dir / (name + ".lua"));
    f << "-- " << name << ".lua: attached to an object with a Lua Script component.\n"
         "-- See docs/SCRIPTING.md for the API.\n\n"
         "function on_start(self)\n"
         "    print(self.name .. ' started')\n"
         "end\n\n"
         "function on_update(self, dt)\n"
         "end\n";
    if (!f) return {};
    f.close();
    // Undoable with whatever else this edit did (e.g. the Inspector's Lua Script > New Script; D-052).
    m_commands.markEdit("New Script " + name + ".lua");
    m_commands.recordCreated(dir / (name + ".lua"));
    m_assets.refresh();
    log::info("Created Scripts/{}.lua", name);
    return "Scripts/" + name + ".lua";
}

void EditorApp::loadSettings() {
    // Scripted runs (--default-layout, screenshots) use the defaults on every machine.
    m_currentLayout = m_prefs.layout;
    if (!m_layoutStore.load(m_currentLayout)) m_currentLayout = "Default"; // e.g. a preset that's gone (D-091)
    m_systemDark = m_platform->systemPrefersDark();
    m_ctx.showGrid = m_prefs.showGrid;
    m_ctx.showPixelGrid = m_prefs.showPixelGrid;
    m_ctx.onionSkin = m_prefs.onionSkin;
    m_ctx.showRulers = m_prefs.showRulers;
    m_ctx.snapEnabled = m_prefs.snapEnabled;
    m_ctx.snapSurface = m_prefs.snapSurface;
    m_ctx.snapSurfaceTurn = m_prefs.snapSurfaceTurn;
    m_ctx.snapRotateEnabled = m_prefs.snapRotateEnabled;
    m_ctx.snapScaleEnabled = m_prefs.snapScaleEnabled;
    m_ctx.showColliders = m_prefs.showColliders;
    m_ctx.firstSteps = m_prefs.firstSteps == FirstSteps::kAll ? FirstSteps::kClosed : m_prefs.firstSteps;
    m_ctx.showShadowCasters = m_prefs.showShadowCasters;
    m_ctx.showGameColliders = m_prefs.showGameColliders;
    m_ctx.localAxes = m_prefs.localAxes;
    m_ctx.showStats = m_prefs.showStats;
    m_ctx.shading3D = static_cast<render::Shading>(m_prefs.shading3D);
    m_ctx.sceneLighting2D = m_prefs.sceneLighting2D;
    m_ctx.showCellCoords = m_prefs.showCellCoords;
    m_ctx.snapMove = m_prefs.snapMove;
    m_ctx.snapAngleDegrees = m_prefs.snapAngle;
    m_ctx.snapScale = m_prefs.snapScale;
    m_ctx.codeLook = m_prefs.codeLook;
}

void EditorApp::saveSettings() const {
    if (m_settingsDir.empty() || m_options.defaultLayout) return;
    Preferences p = m_prefs; // plus what the editor changes outside the dialog
    p.layout = m_currentLayout;
    p.showGrid = m_ctx.showGrid;
    p.showPixelGrid = m_ctx.showPixelGrid;
    p.onionSkin = m_ctx.onionSkin;
    p.showRulers = m_ctx.showRulers;
    p.snapEnabled = m_ctx.snapEnabled;
    p.snapSurface = m_ctx.snapSurface;
    p.snapSurfaceTurn = m_ctx.snapSurfaceTurn;
    p.snapRotateEnabled = m_ctx.snapRotateEnabled;
    p.snapScaleEnabled = m_ctx.snapScaleEnabled;
    p.showColliders = m_ctx.showColliders;
    p.showShadowCasters = m_ctx.showShadowCasters;
    p.showGameColliders = m_ctx.showGameColliders;
    p.localAxes = m_ctx.localAxes;
    p.showStats = m_ctx.showStats;
    p.firstSteps = m_ctx.firstSteps;
    for (const auto& panel : m_panels) // another project's stay as they were
        if (const std::string id = panel->id(); id.starts_with("Ext.")) {
            if (panel->open) p.extensionPanels.insert(id);
            else p.extensionPanels.erase(id);
        }
    p.shading3D = static_cast<int>(m_ctx.shading3D);
    p.sceneLighting2D = m_ctx.sceneLighting2D;
    p.showCellCoords = m_ctx.showCellCoords;
    p.snapMove = m_ctx.snapMove;
    p.snapAngle = m_ctx.snapAngleDegrees;
    p.snapScale = m_ctx.snapScale;
    p.codeLook = m_ctx.codeLook;
    if (!p.save(m_settingsDir + "editor-settings.txt")) log::warn("Could not save {}editor-settings.txt", m_settingsDir);
}

void EditorApp::applyTheme(ThemeMode mode) {
    m_prefs.theme = mode == ThemeMode::LightGray ? Preferences::ThemeChoice::LightGray : Preferences::ThemeChoice::DarkGray;
    setTheme(mode);
    saveSettings();
    log::info("Theme: {}", toString(mode));
}

// --- Frame -------------------------------------------------------------------------------------

void EditorApp::profiledFrame(f32 dt) {
    ProfilerData& data = m_profilerData;
    const bool visible = std::exchange(data.visible, false); // the panel sets it again when it draws
    const bool record = visible && data.record;
    m_device->setTimings(record);
    if (!record) {
        frame(dt);
    } else {
        m_profiler.beginFrame(m_timer.frameIndex());
        frame(dt);
        m_profiler.endFrame();
        data.frames.push_back({.cpu = m_profiler.frame(), .deviceFrame = m_device->frameNumber(), .gpu = {}});
        if (data.frames.size() > ProfilerData::kFrames) data.frames.pop_front();
        const rhi::GpuFrameTimes& gpu = m_device->gpuTimes();
        for (ProfilerData::Frame& f : data.frames)
            if (f.deviceFrame == gpu.frame && !f.gpu) f.gpu = gpu;
    }
    if (visible) {
        data.gpuMemory = m_device->memory();
        data.processMemory = processMemoryBytes();
        data.gameSize3D = m_gameRendererReady && m_ctx.gameVisible && m_gameWorld.post.frameRate > 0.0f && !m_scene.hasCamera2D() ? m_gameRenderer.stats().size3D : 0.0f;
    }
}

void EditorApp::frame(f32 dt) {
    AYANA_PROFILE_FUNCTION();
    if (!m_shotWrite.empty() && m_screenshot.pending()) { // a check's picture from last frame
        m_device->waitIdle();
        if (m_screenshot.writePng(*m_device, m_shotWrite)) log::info("Screenshot saved to {}", m_shotWrite);
        else log::error("Couldn't write {}", m_shotWrite);
        m_shotWrite.clear();
    }
    // Input
    m_input.beginFrame();
    for (const platform::Event& e : m_debugEvents) m_input.handle(e);
    m_debugEvents.clear();
    if (!m_openNext.empty()) openProjectNow(std::exchange(m_openNext, {}));
    m_events = std::exchange(m_heldEvents, {});
    if (!m_platform->pollEvents(m_events)) requestQuit();
    m_bus.dispatchQueued(); // events posted by background work (builds)
    pollCSharpBuild();      // a finished C# build: errors, hot reload
    pollCppBuild();         // a finished C++ module build
    updateWaitingPlay();    // Play was asked for while they ran
    pollShaders();          // a saved shader, compiled (TODO 4.4)
    const ImGuiIO& io = ImGui::GetIO();
    for (const platform::Event& e : m_events) {
        if (e.type == platform::EventType::WindowCloseRequested && e.windowId == m_window->id()) requestQuit(); // not a panel's
        if (e.type == platform::EventType::WindowFocusGained || e.type == platform::EventType::WindowFocusLost) {
            m_windowFocused = m_platform->focused(); // any of ours: a panel's window is the editor too
            // Match system: the OS appearance may have changed while we were away.
            if (m_prefs.theme == Preferences::ThemeChoice::System && m_platform->systemPrefersDark() != m_systemDark) {
                m_systemDark = !m_systemDark;
                applyPreferences();
            }
        }
        const bool isKey = e.type == platform::EventType::KeyDown || e.type == platform::EventType::KeyUp ||
                           e.type == platform::EventType::TextInput;
        if (isKey && io.WantTextInput && !m_ctx.flying) continue; // typing into a field
        if (e.type == platform::EventType::FileDropped) {
            if (m_showHub) hubFileDropped(e.text);
            else m_ctx.droppedFiles.emplace_back(e.text);
        }
        if (m_options.debugClickSearch && e.type == platform::EventType::MouseButtonDown)
            log::info("debug-click-search: mouse down at ({:.0f}, {:.0f})", e.x, e.y);
        if (m_options.checkName.empty() || m_options.debugClickSearch) m_input.handle(e);
    }

    {
        AYANA_PROFILE_SCOPE("Watch files");
        followGit();
        updatePackages();
        updateExtensions();
        pollAssets(dt);
    }
    updateRecovery(dt);
    updateAgents();
    updateAssist();
    // Preferences > General: autosave the open scene (only one that has a file and unsaved changes).
    if (m_prefs.autosaveMinutes > 0 && !m_ctx.playing && !m_showHub) {
        m_autosaveTimer += dt;
        if (m_autosaveTimer >= static_cast<f32>(m_prefs.autosaveMinutes) * 60.0f) {
            m_autosaveTimer = 0.0f;
            if (m_commands.dirty() && !m_scenePath.empty() && saveScene()) log::info("Autosaved {}", m_ctx.sceneFile);
        }
    }

    // A right click that doesn't move opens the Scene view's menu; one that does turns or pans the view.
    if (m_input.mousePressed(platform::MouseButton::Right)) m_ctx.rightDragged = false;
    else if (m_input.mouseDown(platform::MouseButton::Right) && std::abs(m_input.mouseDeltaX()) + std::abs(m_input.mouseDeltaY()) > 1.0f)
        m_ctx.rightDragged = true;

    if (std::exchange(m_ctx.inspectorRequest, false)) showPanel("Inspector");
    // Simulation
    if (m_ctx.is2D()) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        m_ctx.flying = m_pan2D.update(m_camera2D, m_input, dt, m_ctx.viewportHovered || m_ctx.flying,
                                      {mouse.x - m_ctx.viewportPos.x, mouse.y - m_ctx.viewportPos.y}, m_ctx.viewportSize,
                                      m_ctx.framebufferScale);
    } else {
        const bool active = m_ctx.viewportHovered || m_ctx.flying;
        // Turning or flying leaves a flat view.
        if (m_ctx.viewSide != SceneViewSide::Perspective && active && m_input.mouseDown(platform::MouseButton::Right) && m_ctx.rightDragged)
            setViewSide(SceneViewSide::Perspective);
        m_ctx.flying = m_fly.update(m_camera, m_input, dt, active);
        m_orbit.held = std::exchange(m_ctx.viewDrag, render::ViewDrag::None); // the Scene view says so again while it lasts
        if (!m_ctx.flying) m_ctx.flying = m_orbit.update(m_camera, m_input, active, [this] { return orbitPivot(); });
    }
    m_firstSteps.update(m_ctx);
    { // A game that locks the cursor has the mouse while the Game view has focus (D-272).
        using platform::MouseButton;
        const bool captured = m_gameMouse.update({
            .playing = m_ctx.playing,
            .paused = m_ctx.paused || m_ctx.waitingForDebugger,
            .gameVisible = m_ctx.gameVisible,
            .gameHovered = m_ctx.gameHovered,
            .clicked = m_input.mousePressed(MouseButton::Left) || m_input.mousePressed(MouseButton::Right) ||
                       m_input.mousePressed(MouseButton::Middle),
            .escape = m_input.keyPressed(platform::Key::Escape),
            .editorFocused = m_windowFocused,
            .gameLocksCursor = m_ctx.gameLocksCursor,
        });
        if (captured && !m_ctx.gameCaptured && !m_cursorLockNoted) {
            m_cursorLockNoted = true;
            log::info("The game has the mouse: press Escape to free it, and click the Game view to give it back");
        }
        m_ctx.gameCaptured = captured;
    }
    m_window->setRelativeMouseMode((m_ctx.flying && !m_ctx.is2D()) || m_ctx.gameCaptured);
    if (m_openSampleOnStart && m_timer.frameIndex() == 1) openDefaultSample();
    if (m_options.debugPlay) debugPlay(m_timer.frameIndex());
    if (m_options.debugTimeTravel) debugTimeTravel(m_timer.frameIndex());
    if (m_options.play && m_timer.frameIndex() == 2) play();
    if (m_options.playFromCamera && m_timer.frameIndex() == 2) playFromCamera();
    if (m_options.debugLive && m_timer.frameIndex() == 4) {
        play();
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") {
                m_ctx.selectOnly(e);
                if (auto* sr = m_scene.get<scene::SpriteRenderer>(e)) sr->fps = 12.0f;
                m_ctx.liveEdits.push_back({m_scene.guid(e), reflect::typeId<scene::SpriteRenderer>(), "fps"});
            }
        log::info("debug-live: {} live edit(s)", m_ctx.liveEdits.size());
    }
    if (m_options.projectSettings && m_timer.frameIndex() == 8) m_projectUi.open = true; // after the startup tab focus
    // "Wait for debugger": nothing runs until one attaches (or the option is turned off).
    if (m_ctx.waitingForDebugger && (!m_ctx.waitForDebugger || debuggerAttached())) startHeldScripts();
    updateNetwork();
    // Play mode: scripts, then physics, then trigger/collision callbacks (Step while paused).
    const bool advance = m_ctx.playing && !m_ctx.waitingForDebugger && (!m_ctx.paused || m_stepRequested);
    if (!m_ctx.playing) m_playSeconds = 0.0;
    else if (advance) m_playSeconds += m_stepRequested ? physics::World2D::kFixedStep : dt;
    if (advance) {
        const float step = m_stepRequested ? physics::World2D::kFixedStep : dt;
        m_scripts.setInputEnabled(!ImGui::GetIO().WantTextInput);
        // Game UI (D-107): the Game view's pointer, in its pixels. What the UI takes, the game doesn't see.
        if (m_ctx.gameWidth > 0 && m_ctx.gameHeight > 0) {
            scene::updateUi(m_scene, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)});
            scene::UiInput ui;
            ui.pointerInside = m_ctx.gameHovered;
            // From ImGui, which knows the pointer in every window; the Game view can be in one of its own (D-241).
            if (const ImVec2 mouse = ImGui::GetIO().MousePos; ImGui::IsMousePosValid(&mouse))
                m_gamePointer = {(mouse.x - m_ctx.gameViewPos.x) * m_ctx.framebufferScale, (mouse.y - m_ctx.gameViewPos.y) * m_ctx.framebufferScale};
            ui.pointer = m_gamePointer;
            m_scripts.setScreen({static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)},
                                m_ctx.framebufferScale, ui.pointer); // input.mouse_* (M3-G step 9)
            ui.down = m_input.mouseDown(platform::MouseButton::Left);
            ui.pressed = m_input.mousePressed(platform::MouseButton::Left);
            ui.released = m_uiMouseWasDown && !ui.down;
            m_uiMouseWasDown = ui.down;
            // World canvases (3.27) are hit through the game's 2D camera.
            scene::lookThroughPointer(m_scene, ui, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)}, m_ctx.framebufferScale);
            ui.dt = step;
            scene::readUiKeys(m_input, m_uiPad, ui);
            if (ui.edit.paste) ui.edit.pasteText = m_platform->clipboardText();
            const scene::UiFrame uiFrame = scene::updateUiInput(m_scene, ui);
            if (uiFrame.copied) m_platform->setClipboardText(uiFrame.clipboard);
            // Typed text arrives only with the window's text input on; ImGui's own fields switch it too, so it's
            // switched off only when the game stops typing and no editor field wants it.
            if (uiFrame.typing) m_window->setTextInput(true);
            else if (m_uiTyping && !ImGui::GetIO().WantTextInput) m_window->setTextInput(false);
            m_uiTyping = uiFrame.typing;
            if (uiFrame.usedPointer) m_input.consumeMouse();
            if (uiFrame.usedWheel) m_input.consumeWheel();
            if (uiFrame.usedKeys) scene::consumeUiKeys(m_input, uiFrame.typing);
            m_scripts.queueUiEvents(uiFrame.events);
            m_scripts.playUiSounds(uiFrame.sounds);
        }
        if (m_scripts.initialized()) {
            m_flowWatch.clock += step;
            m_scripts.runFrame(step, m_simulation);
            stopAtNode();
            if (m_scripts.displayVersion() != m_displaySeen) { // display.set_* (D-191): the player applies them
                if (m_displaySeen == 0)
                    log::info("display settings (fullscreen, resolution, vsync, frame-rate cap) apply in the player; "
                              "the editor keeps its window");
                m_displaySeen = m_scripts.displayVersion();
            }
            // The cursor (D-181, D-272): hidden over the Game view; locked only while the Game view has focus.
            const auto cursor = m_scripts.cursor();
            m_ctx.gameHidesCursor = !cursor.visible;
            m_ctx.gameLocksCursor = cursor.locked;
        } else { // Run > Simulate Physics: no scripts
            m_simulation.syncActive(m_scene);
            m_simulation.step(m_scene, step);
        }
    }
    if (m_quitRequested) { // game.quit(): Play stops, as if Stop were pressed
        m_quitRequested = false;
        m_restartRequested = false;
        log::info("game.quit(): Play stopped");
        stop();
    }
    if (m_restartRequested) { // game.restart(): back to the scene as it was when Play started
        m_restartRequested = false;
        const bool simulate = m_ctx.simulating;
        m_restarting = true; // a multiplayer session goes on (D-401)
        stop();
        play(!simulate);
        m_restarting = false;
    }
    updateGameView();
    m_stepRequested = false;
    m_pan2D.keyboardPan = !m_ctx.playing;
    m_audio.setPaused(m_ctx.playing && m_ctx.paused);
    m_audio.update();
    m_preloader.update();
    pollGameBuild();
    m_scripts.showPictures(m_textures); // texture.* (D-375); none once the game stops
    if (!m_ctx.waitingForDebugger && (!m_ctx.playing || !m_ctx.paused))
        // In Play, game time (D-175): scaled, 0 while the game is paused (game.pause()).
        m_scene.update(m_ctx.playing ? dt * m_scripts.gameTimeScale() : dt, m_ctx.playing, // edit mode: previews only
                       m_ctx.playing || !m_ctx.particlesPaused);
    if (advance) m_recorder.record(m_scene, m_playSeconds); // time travel (D-284)
    m_ctx.timeTraveling = m_recorder.showing();
    updateTrail();

    // UI
    setCodeFont(m_ctx.codeLook.font);
    setCodeTheme(m_ctx.codeLook.theme);
    m_imgui->newFrame();
    if (m_options.debugDragSplitter) debugDragSplitter(m_timer.frameIndex());
    if (m_options.debugPaint) debugPaint(m_timer.frameIndex());
    if (m_options.debugPrefab) debugPrefab(m_timer.frameIndex());
    if (m_options.debugPalette) debugPalette(m_timer.frameIndex());
    if (m_options.debugAnimator) debugAnimator(m_timer.frameIndex());
    if (m_options.debugPlacing) debugPlacing(m_timer.frameIndex());
    if (m_options.debugNavigation) debugNavigation(m_timer.frameIndex());
    if (m_options.debugPreferences) debugPreferences(m_timer.frameIndex());
    if (m_options.debugContext) debugContext(m_timer.frameIndex());
    if (!m_options.workflow.empty()) debugWorkflow();
    if (m_options.debugSliders) debugSliders(m_timer.frameIndex());
    if (m_options.debugAnimator3D) debugAnimator3D(m_timer.frameIndex());
    if (m_options.debugProfiler) debugProfiler(m_timer.frameIndex());
    if (m_options.debugSorting) debugSorting(m_timer.frameIndex());
    if (m_options.debugTimeline) debugTimeline(m_timer.frameIndex());
    if (m_options.debugTerrain) debugTerrain(m_timer.frameIndex());
    if (m_options.debugRulers) debugRulers(m_timer.frameIndex());
    if (m_options.debugSlicer) debugSlicer(m_timer.frameIndex());
    if (m_options.debugConsole) debugConsole(m_timer.frameIndex());
    if (m_options.debugReload) debugReload(m_timer.frameIndex());
    if (m_options.debugImport) debugImport(m_timer.frameIndex());
    if (m_options.debugMaterial) debugMaterial(m_timer.frameIndex());
    if (m_options.debugLights) debugLights(m_timer.frameIndex());
    if (m_options.debugView3D) debugView3D(m_timer.frameIndex());
    if (m_options.debugWindows) debugWindows(m_timer.frameIndex());
    if (m_options.debugBuild) debugBuild(m_timer.frameIndex());
    if (m_options.debugFileUndo) debugFileUndo(m_timer.frameIndex());
    if (m_options.debugLongSession) debugLongSession(m_timer.frameIndex());
    if (m_options.debugProcedural) debugProcedural(m_timer.frameIndex());
    if (m_options.debugSkin) debugSkin(m_timer.frameIndex());
    if (m_options.debugResize) debugResize(m_timer.frameIndex());
    if (m_options.debugCSharp) debugCSharp(m_timer.frameIndex());
    if (m_options.debugDebugger) debugDebugger(m_timer.frameIndex());
    if (m_options.debugFileSystem) debugFileSystem(m_timer.frameIndex());
    if (m_options.debugMenus) debugMenus(m_timer.frameIndex());
    if (m_options.debugTabs) debugTabs(m_timer.frameIndex());
    if (m_options.debugTopBar) debugTopBar(m_timer.frameIndex());
    if (m_options.debugInspector) debugInspector(m_timer.frameIndex());
    if (m_options.debugScriptCards) debugScriptCards(m_timer.frameIndex());
    if (m_options.debugFonts) debugFonts(m_timer.frameIndex());
    if (m_options.debugUiDesigner) debugUiDesigner(m_timer.frameIndex());
    if (!m_options.debugUiInspector.empty()) debugUiInspector(m_timer.frameIndex());
    if (m_options.debugLighting) debugLighting(m_timer.frameIndex());
    if (m_options.debugEffects) debugEffects(m_timer.frameIndex());
    if (m_options.debugShadows) debugShadows(m_timer.frameIndex());
    if (m_options.debugWater) debugWater(m_timer.frameIndex());
    if (m_options.debugColliders) debugColliders(m_timer.frameIndex());
    if (m_options.debugAssist) debugAssist(m_timer.frameIndex());
    if (m_options.debugMcp) debugMcp(m_timer.frameIndex());
    if (!m_options.debugRecovery.empty()) debugRecovery(m_timer.frameIndex());
    m_ctx.reduceMotion = m_prefs.reduceMotion;
    if (m_options.debugHotReload) debugHotReload(m_timer.frameIndex());
    if (m_options.debugCpp) debugCpp(m_timer.frameIndex());
    if (m_options.debugCppHotReload) debugCppHotReload(m_timer.frameIndex());
    if (m_options.debugScriptsUi) debugScriptsUi(m_timer.frameIndex());
    if (!m_options.debugCrash.empty() && m_timer.frameIndex() == 3) crashOnPurpose(m_options.debugCrash);
    if (!m_options.debugHubDir.empty()) debugHub(m_timer.frameIndex());
    if (m_options.debugEdit) debugEdit(m_timer.frameIndex());
    if (m_options.debugLayouts) debugLayouts(m_timer.frameIndex());
    if (!m_options.debugQuitLayout.empty()) debugQuitLayout(m_timer.frameIndex());
    if (m_options.debugSceneIo) debugSceneIo(m_timer.frameIndex());
    if (m_options.debugAssets) debugAssets(m_timer.frameIndex());
    if (m_options.debugPlatformer) debugPlatformer(m_timer.frameIndex());
    if (m_options.debugSample) debugSample(m_timer.frameIndex());
    m_ctx.gameVisible = false; // the Game panel sets it again if its tab is shown
    m_ctx.uiVisible = false;   // and the UI Designer
    m_fontPicker.loadPendingFonts(); // fonts can't be added to ImGui mid-frame
    if (!m_ctx.previewing.empty() && !m_audio.isPlaying(m_previewVoice)) m_ctx.previewing.clear();
    syncHubWindow();
    ImGui::NewFrame();
    {
        AYANA_PROFILE_SCOPE("Editor UI");
        if (m_showHub) drawHub();
        else drawUi();
        drawPreferences();
        drawAbout();
        if (!m_showHub) drawBuildGame();
        // Scatters and Roads whose rules changed this frame place their things again (D-296): in the same undo step.
        if (!m_ctx.playing && !m_showHub && m_ctx.scene && scene::anyStale(*m_ctx.scene)) {
            // In a scene just opened, it's part of opening it: no step to undo, and nothing to save.
            scene::generateStale(*m_ctx.scene, editorGround(m_ctx));
            if (m_sceneJustOpened) m_commands.clearHistory();
            else m_commands.markEdit();
        }
        m_sceneJustOpened = false;
        m_commands.endFrame();
        ImGui::Render();
        m_imgui->updateWindows();
    }

    // GPU
    renderFrame();
}

void EditorApp::renderThumbnails(rhi::CommandList& cmd) {
    m_thumbnailsRendered = true;
    const auto size = static_cast<u32>(std::lround(metrics().assetTile * ImGui::GetIO().DisplayFramebufferScale.x));
    if (!m_thumbnailRenderer.init(*m_device, rhi::Format::BGRA8Unorm)) return;
    auto makeTarget = [&](const char* name) {
        return m_device->createTexture({.width = size,
                                        .height = size,
                                        .format = rhi::Format::BGRA8Unorm,
                                        .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                        .debugName = name});
    };
    render::Camera cam;
    cam.fovY = math::radians(32.0f);
    cam.position = {2.15f, 1.6f, 2.85f};
    cam.lookAt({0.0f, 0.0f, 0.0f});
    render::RenderWorld world;
    world.drawGrid = false;
    world.drawSky = false;
    world.clearColor = {0.035f, 0.036f, 0.042f};
    world.sun.direction = math::normalize(math::vec3{-0.5f, -0.8f, -0.4f});
    world.sun.intensity = 2.6f;

    // Use the scene's cube material so the thumbnails match the viewport.
    render::Material mat;
    for (const scene::EntityId e : m_scene.all())
        if (const scene::MeshRenderer* mr = m_scene.get<scene::MeshRenderer>(e)) mat = mr->material;

    std::vector<std::pair<render::MeshId, rhi::TextureHandle*>> jobs{{render::MeshId::Sphere, &m_ctx.thumbnailMaterial}};
    for (const BuiltinAsset& b : builtinAssets()) // the rock takes a while to make: an icon stands for it
        if (b.kind == BuiltinAsset::Kind::Mesh && b.mesh != render::MeshId::Rock) jobs.emplace_back(b.mesh, &m_ctx.thumbnailShapes[static_cast<usize>(b.mesh)]);
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        *jobs[i].second = makeTarget("AssetThumbnail");
        world.draws.clear();
        render::Material m = i == 0 ? mat : render::Material{{0.70f, 0.70f, 0.72f}, 0.0f, 0.55f};
        const float fit = jobs[i].first == render::MeshId::Capsule ? 0.6f : 1.0f; // it's two units high
        world.draws.push_back({jobs[i].first, nullptr, math::trs({}, math::quat::fromAxisAngle({0, 1, 0}, 0.5f), math::vec3(fit)), m});
        m_thumbnailRenderer.render(cmd, world, cam, *jobs[i].second, size, size);
        const rhi::TextureBarrier b[] = {{*jobs[i].second, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd.barrier(b);
    }
    m_thumbnailRenderer.shutdown(); // destruction is deferred until the GPU is done
}

void EditorApp::renderModelThumbnails(rhi::CommandList& cmd) {
    if (!m_assets.isOpen()) {
        m_ctx.modelThumbnailRequests.clear();
        return;
    }
    if (!m_modelThumbRendererReady) {
        if (!m_modelThumbRenderer.init(*m_device, rhi::Format::BGRA8Unorm)) {
            m_ctx.modelThumbnailRequests.clear();
            return;
        }
        m_modelThumbRendererReady = true;
    }
    const auto size = static_cast<u32>(std::lround(metrics().assetTile * ImGui::GetIO().DisplayFramebufferScale.x));
    render::RenderWorld world;
    world.drawGrid = false;
    world.drawSky = false;
    world.clearColor = {0.035f, 0.036f, 0.042f};
    world.sun.direction = math::normalize(math::vec3{-0.5f, -0.8f, -0.4f});
    world.sun.intensity = 2.6f;
    constexpr usize kPerFrame = 2; // loading a model can take a while: spread them out
    for (usize n = 0; n < kPerFrame && !m_ctx.modelThumbnailRequests.empty(); ++n) {
        const std::string path = m_ctx.modelThumbnailRequests.front();
        m_ctx.modelThumbnailRequests.erase(m_ctx.modelThumbnailRequests.begin());
        EditorContext::ModelThumbnail& thumb = m_ctx.modelThumbnails[path];
        const render::CachedModel* model = m_models.get(path);
        if (!model || model->failed || model->parts.empty()) {
            thumb.failed = true; // the Assets panel keeps the icon
            continue;
        }
        // Frame the bounds from the usual three-quarter view.
        const math::vec3 center = (model->boundsMin + model->boundsMax) * 0.5f;
        const float radius = std::max(0.01f, math::length(model->boundsMax - model->boundsMin) * 0.5f);
        render::Camera cam;
        cam.fovY = math::radians(32.0f);
        cam.nearPlane = radius * 0.01f;
        cam.farPlane = radius * 100.0f;
        const float dist = radius / std::sin(cam.fovY * 0.5f) * 1.05f;
        cam.position = center + math::normalize(math::vec3{2.15f, 1.6f, 2.85f}) * dist;
        cam.lookAt(center);
        world.draws.clear();
        for (const render::CachedModel::Part& part : model->parts)
            world.draws.push_back({render::MeshId::None, &part.mesh, math::mat4::identity(), part.material,
                                   m_materials.ofModel(path, part.index, model->materials[part.index])});
        if (thumb.texture) m_device->destroy(thumb.texture); // reloaded: replace (destruction is deferred)
        thumb.texture = m_device->createTexture({.width = size,
                                                 .height = size,
                                                 .format = rhi::Format::BGRA8Unorm,
                                                 .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                                 .debugName = "ModelThumbnail"});
        thumb.revision = model->revision;
        thumb.failed = false;
        m_modelThumbRenderer.render(cmd, world, cam, thumb.texture, size, size);
        const rhi::TextureBarrier b[] = {{thumb.texture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd.barrier(b);
    }
}

// The Material Graph panel's preview (D-374): its shader on a ball, a cube or a sprite.
void EditorApp::renderShaderPreview(rhi::CommandList& cmd) {
    const EditorContext::ShaderPreview& p = m_ctx.shaderPreview;
    if (!p.texture || p.frame != ImGui::GetFrameCount() || !m_assets.isOpen()) return;
    if (!m_modelThumbRendererReady) m_modelThumbRendererReady = m_modelThumbRenderer.init(*m_device, rhi::Format::BGRA8Unorm);
    if (!m_modelThumbRendererReady) return;
    const render::GpuMaterial* material = m_materials.ofShader(p.path, p.seeThrough);
    render::RenderWorld world;
    world.drawGrid = world.drawSky = false;
    world.time = static_cast<f32>(m_timer.totalSeconds());
    world.clearColor = {0.035f, 0.036f, 0.042f};
    if (p.shape == 2) {
        // The selected object's picture, when it's a sprite with one.
        const scene::SpriteRenderer* sprite = m_scene.exists(m_ctx.selected) ? m_scene.get<scene::SpriteRenderer>(m_ctx.selected) : nullptr;
        const render::CachedTexture* picture = sprite && !sprite->texture.empty() ? m_textures.get(sprite->texture) : nullptr;
        if (!picture || picture->failed) picture = m_textures.white();
        render::SpriteDraw d;
        d.texture = picture->texture;
        d.filter = picture->filter;
        d.material = material;
        d.emissive = 1.0f;
        if (sprite && picture != m_textures.white()) {
            const render::FrameView frame = render::frameView(*picture, sprite->columns, sprite->rows, sprite->firstFrame);
            d.uvRect = frame.uv;
            const float longest = std::max({frame.size.x, frame.size.y, 1.0f});
            d.size = {frame.size.x / longest, frame.size.y / longest};
        }
        world.sprites.push_back(d);
        render::Camera2D camera;
        camera.pixelsPerUnit = camera.zoom = static_cast<float>(p.size) * 0.72f;
        m_modelThumbRenderer.render2D(cmd, world, camera, p.texture, p.size, p.size, 1.0f);
    } else {
        world.sun.direction = math::normalize(math::vec3{-0.5f, -0.8f, -0.4f});
        world.sun.intensity = 2.6f;
        render::Camera camera;
        camera.fovY = math::radians(32.0f);
        camera.position = p.shape == 0 ? math::vec3{1.18f, 0.88f, 1.57f} : math::vec3{1.72f, 1.28f, 2.28f};
        camera.lookAt({0.0f, 0.0f, 0.0f});
        world.draws.push_back({p.shape == 0 ? render::MeshId::Sphere : render::MeshId::Cube, nullptr, math::trs({}, math::quat::fromAxisAngle({0, 1, 0}, 0.5f), math::vec3(1.0f)), {}, material});
        m_modelThumbRenderer.render(cmd, world, camera, p.texture, p.size, p.size);
    }
    const rhi::TextureBarrier b[] = {{p.texture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
    cmd.barrier(b);
}

void EditorApp::renderFrame() {
    i32 pw = 0, ph = 0;
    m_window->sizeInPixels(pw, ph);
    m_swapchain->resize(static_cast<u32>(pw), static_cast<u32>(ph));

    {
        AYANA_PROFILE_SCOPE_IN(Wait, "Wait for the GPU");
        m_device->beginFrame();
    }
    rhi::CommandList* cmd = m_device->beginCommandList();
    if (!m_thumbnailsRendered && !m_showHub) renderThumbnails(*cmd); // from the Hub: prepareRenderers()
    else if (m_showHub) prepareRenderers(*cmd);
    if (!m_ctx.modelThumbnailRequests.empty()) renderModelThumbnails(*cmd);
    renderShaderPreview(*cmd);

    m_timelinePreview.begin(m_ctx, m_scene); // the scene as a timeline has it, until the views are drawn (D-365)
    if (m_assets.isOpen() && !m_showHub) { // what other cameras see (D-451), before it's shown
        m_cameraPictures.prepare(m_scene, m_textures, &m_materials);
        m_cameraPictures.draw(*m_device, *cmd, m_scene, {.textures = m_textures, .models = &m_models, .materials = &m_materials, .fonts = &m_fonts,
                                                         .sortingLayers = m_project ? std::span<const assets::SortingLayer>(m_project->sortingLayers) : std::span<const assets::SortingLayer>(),
                                                         .antiAlias = !m_project || m_project->antiAlias, .time = static_cast<f32>(m_timer.totalSeconds())});
    }
    if (m_ctx.viewportTexture) {
        const math::vec4 view = m_camera2D.visibleRect(m_ctx.viewportWidth, m_ctx.viewportHeight, m_ctx.framebufferScale);
        if (m_project) m_world.sortingLayers = m_project->sortingLayers;
        m_world.antiAlias = !m_project || m_project->antiAlias;
        std::optional<SceneEyeView> eye(std::in_place, m_scene, !m_ctx.playing); // what the Hierarchy's eye hides (D-390)
        m_world.outline.objects.clear(); // the line around what's selected, and what's under it (D-471)
        if (std::vector<scene::EntityId> lined = m_ctx.selectedEntities(); !lined.empty()) {
            for (usize i = 0; i < lined.size(); ++i) {
                m_world.outline.objects.push_back(lined[i].bits());
                const std::vector<scene::EntityId>& under = m_scene.children(lined[i]);
                lined.insert(lined.end(), under.begin(), under.end());
            }
            std::ranges::sort(m_world.outline.objects);
            const ImVec4 c = colors().gizmoSelected.vec4();
            m_world.outline.color = {c.x, c.y, c.z, 1.0f};
            m_world.outline.width = 2.0f * m_ctx.framebufferScale;
        }
        m_scene.buildRenderWorld(m_world, m_assets.isOpen() ? &m_textures : nullptr,
                                 m_assets.isOpen() ? &m_models : nullptr, m_ctx.is2D() ? &view : nullptr, nullptr,
                                 m_assets.isOpen() ? &m_materials : nullptr);
        const scene::Tilemap* map = m_ctx.is2D() && m_scene.exists(m_ctx.selected) ? m_scene.get<scene::Tilemap>(m_ctx.selected) : nullptr;
        m_world.drawGrid = m_ctx.showGrid && (!map || map->grid == scene::TileGridShape::Square); // the Scene view draws the map's own (D-377)
        if (!m_ctx.is2D() && m_camera.orthoHeight > 0.0f) m_world.environment.fogDensity = 0.0f; // a flat view is from far away
        // The art's pixels, from 6 points each on and fully from 10 (D-220).
        const float artPixel = m_camera2D.screenPixelsPerUnit(m_ctx.framebufferScale) / m_ctx.framebufferScale / m_camera2D.pixelsPerUnit;
        m_world.pixelGrid2D = m_ctx.showPixelGrid ? std::clamp((artPixel - 6.0f) / 4.0f, 0.0f, 1.0f) : 0.0f;
        m_world.post.frameRate = 0.0f; // the Game view follows the frame rate (D-459)
        m_world.post.motionBlur = 0.0f; // one looks around here, and wants to see (D-450)
        m_world.lighting2D = m_ctx.sceneLighting2D; // the Game view and player are always lit
        // UI in the world (3.27) shows in the Scene view too.
        scene::drawWorldUi(m_scene, m_world, m_assets.isOpen() ? &m_textures : nullptr, m_assets.isOpen() ? &m_fonts : nullptr);
        eye.reset();
        m_world.time = static_cast<f32>(m_timer.totalSeconds());
        if (m_ctx.is2D() && m_ctx.playing && m_scripts.initialized()) // draw.* shows in the Scene view too (D-186)
            m_scripts.drawDebug(m_world, m_camera2D, {static_cast<float>(m_ctx.viewportWidth), static_cast<float>(m_ctx.viewportHeight)},
                                m_ctx.framebufferScale, m_assets.isOpen() ? &m_textures : nullptr,
                                m_assets.isOpen() ? &m_fonts : nullptr);
        else if (m_ctx.playing && m_scripts.initialized())
            m_scripts.drawDebug(m_world, m_camera, {static_cast<float>(m_ctx.viewportWidth), static_cast<float>(m_ctx.viewportHeight)},
                                m_ctx.framebufferScale, m_assets.isOpen() ? &m_fonts : nullptr);
        if (m_ctx.is2D()) m_trail.emit(m_world, m_camera2D, {static_cast<float>(m_ctx.viewportWidth), static_cast<float>(m_ctx.viewportHeight)},
                                       m_ctx.framebufferScale, m_assets.isOpen() ? &m_textures : nullptr, m_assets.isOpen() ? &m_fonts : nullptr);
        else m_trail.emit(m_world, m_camera, {static_cast<float>(m_ctx.viewportWidth), static_cast<float>(m_ctx.viewportHeight)},
                          m_ctx.framebufferScale, m_assets.isOpen() ? &m_fonts : nullptr);
        if (!m_ctx.is2D()) m_navigationView.addTo(m_world, m_ctx);
        if (m_ctx.is2D()) {
            m_world.clearColor = {0.030f, 0.040f, 0.075f};
            m_renderer.render2D(*cmd, m_world, m_camera2D, m_ctx.viewportTexture, m_ctx.viewportWidth,
                                m_ctx.viewportHeight, m_ctx.framebufferScale);
        } else {
            m_world.drawSky = m_world.occlusion = true;
            m_world.reflectionsLive = !m_ctx.playing; // D-358: they follow what's edited
            m_world.shadeAs(m_ctx.shading3D);
            if (m_ctx.shading3D == render::Shading::Wireframe) {
                m_world.clearColor = linearColor(colors().bgInput);
                m_world.wireColor = linearColor(colors().textSecondary);
            }
            m_renderer.render(*cmd, m_world, m_camera, m_ctx.viewportTexture, m_ctx.viewportWidth, m_ctx.viewportHeight);
        }
        const rhi::TextureBarrier b[] = {
            {m_ctx.viewportTexture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd->barrier(b);
    }

    // The UI Designer's canvas (D-105): the game's camera view behind it, when there is one. Before the Game view,
    // so the layout scripts see last is the game's.
    if (m_ctx.uiVisible && m_ctx.uiTexture && m_scene.exists(m_ctx.uiCanvas)) {
        if (!m_uiRendererReady) m_uiRendererReady = m_uiRenderer.init(*m_device, rhi::Format::BGRA8Unorm);
        render::Camera2D cam2;
        const bool hasCamera = m_scene.mainCamera2D(cam2, static_cast<float>(m_ctx.uiHeight));
        const math::vec4 shown = cam2.visibleRect(m_ctx.uiWidth, m_ctx.uiHeight, 1.0f);
        if (m_project) m_uiWorld.sortingLayers = m_project->sortingLayers;
        m_scene.buildRenderWorld(m_uiWorld, m_assets.isOpen() ? &m_textures : nullptr, m_assets.isOpen() ? &m_models : nullptr,
                                 hasCamera ? &shown : nullptr);
        if (!hasCamera) m_uiWorld.clear(); // a UI document alone, or a 3D scene: the canvas on a plain background
        m_uiWorld.drawGrid = false;
        m_uiWorld.time = static_cast<f32>(m_timer.totalSeconds());
        m_uiWorld.clearColor = hasCamera ? math::vec3{0.030f, 0.040f, 0.075f} : math::vec3{0.045f, 0.045f, 0.055f};
        {
            const UiDesignerView view(m_scene, !m_ctx.playing); // the UI Elements panel's eye (D-128)
            scene::updateUi(m_scene, {static_cast<float>(m_ctx.uiWidth), static_cast<float>(m_ctx.uiHeight)}, &m_uiWorld,
                            m_assets.isOpen() ? &m_textures : nullptr, m_assets.isOpen() ? &m_fonts : nullptr,
                            m_ctx.uiCanvas, m_ctx.uiForceState);
        }
        if (m_uiRendererReady) m_uiRenderer.render2D(*cmd, m_uiWorld, cam2, m_ctx.uiTexture, m_ctx.uiWidth, m_ctx.uiHeight, 1.0f);
        const rhi::TextureBarrier b[] = {{m_ctx.uiTexture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd->barrier(b);
    }

    if (m_ctx.gameVisible && m_ctx.gameTexture) {
        if (!m_gameRendererReady) m_gameRendererReady = m_gameRenderer.init(*m_device, rhi::Format::BGRA8Unorm);
        render::Camera2D cam2;
        const auto parts = m_gameRendererReady && m_assets.isOpen() ? m_scene.screenParts() : std::vector<scene::Scene::ScreenPart>(); // a split screen (D-452)
        const math::vec4 gamePart = (parts.empty() ? scene::Scene::ScreenPart{} : m_scene.screenPartOf(m_scene.mainCamera())).pixels({static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)});
        const bool game2D = m_gameRendererReady && m_scene.mainCamera2D(cam2, parts.empty() ? m_ctx.gameViewSize.y : gamePart.w / m_ctx.framebufferScale);
        const math::vec4 view = cam2.visibleRect(static_cast<u32>(gamePart.z), static_cast<u32>(gamePart.w), m_ctx.framebufferScale);
        const scene::ParallaxView parallax = scene::ParallaxView::of(cam2, m_ctx.framebufferScale); // D-219
        if (m_project) m_gameWorld.sortingLayers = m_project->sortingLayers;
        m_gameWorld.antiAlias = !m_project || m_project->antiAlias;
        m_scene.buildRenderWorld(m_gameWorld, m_assets.isOpen() ? &m_textures : nullptr,
                                 m_assets.isOpen() ? &m_models : nullptr, game2D ? &view : nullptr, game2D ? &parallax : nullptr,
                                 m_assets.isOpen() ? &m_materials : nullptr);
        m_gameWorld.drawGrid = false;
        m_gameWorld.time = static_cast<f32>(m_timer.totalSeconds());
        // Game UI (D-102), at the Game view's size in pixels.
        scene::updateUi(m_scene, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)},
                        &m_gameWorld, m_assets.isOpen() ? &m_textures : nullptr, m_assets.isOpen() ? &m_fonts : nullptr);
        if (m_ctx.playing && m_scripts.initialized()) // screen.fade (D-183), over the game and its UI
            m_scripts.drawScreenFade(m_gameWorld, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)},
                                     m_assets.isOpen() ? &m_textures : nullptr);
        if (m_ctx.playing && m_scripts.initialized() && game2D && parts.empty()) // draw.* (D-186)
            m_scripts.drawDebug(m_gameWorld, cam2, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)},
                                m_ctx.framebufferScale, m_assets.isOpen() ? &m_textures : nullptr,
                                m_assets.isOpen() ? &m_fonts : nullptr);
        const auto accessible = [&] { // D-382, over all of it
            scene::drawAccessibility(m_gameWorld, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)},
                                     m_assets.isOpen() ? &m_textures : nullptr, m_assets.isOpen() ? &m_fonts : nullptr, m_ctx.seenAs);
        };
        render::Camera cam3;
        if (!parts.empty()) {
            accessible();
            const auto debug = [&] { return m_ctx.playing && m_scripts.initialized(); };
            m_cameraPictures.drawParts(*m_device, *cmd, m_scene, {.textures = m_textures, .models = &m_models, .materials = &m_materials, .fonts = &m_fonts, .sortingLayers = m_gameWorld.sortingLayers,
                                                                  .antiAlias = m_gameWorld.antiAlias, .time = m_gameWorld.time, .density = m_ctx.framebufferScale,
                                                                  .debug2D = [&](render::RenderWorld& w, const render::Camera2D& c, math::vec2 size) { if (debug()) m_scripts.drawDebug(w, c, size, m_ctx.framebufferScale, &m_textures, &m_fonts); },
                                                                  .debug3D = [&](render::RenderWorld& w, const render::Camera& c, math::vec2 size) { if (debug()) m_scripts.drawDebug(w, c, size, m_ctx.framebufferScale, &m_fonts); }},
                                       parts, m_gameRenderer, rhi::Format::BGRA8Unorm, m_gameWorld, game2D ? nullptr : &m_gameWorld, m_ctx.gameTexture, m_ctx.gameWidth, m_ctx.gameHeight);
        } else if (game2D) {
            accessible();
            m_gameWorld.clearColor = {0.030f, 0.040f, 0.075f};
            m_gameRenderer.render2D(*cmd, m_gameWorld, cam2, m_ctx.gameTexture, m_ctx.gameWidth, m_ctx.gameHeight,
                                    m_ctx.framebufferScale);
        } else if (m_gameRendererReady) {
            cam3 = m_camera;
            if (!m_scene.applyMainCamera(cam3)) m_gameWorld.drawSky = true;
            if (m_ctx.playing && m_scripts.initialized())
                m_scripts.drawDebug(m_gameWorld, cam3, {static_cast<float>(m_ctx.gameWidth), static_cast<float>(m_ctx.gameHeight)},
                                    m_ctx.framebufferScale, m_assets.isOpen() ? &m_fonts : nullptr);
            accessible();
            m_gameRenderer.render(*cmd, m_gameWorld, cam3, m_ctx.gameTexture, m_ctx.gameWidth, m_ctx.gameHeight);
        }
        const rhi::TextureBarrier b[] = {{m_ctx.gameTexture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd->barrier(b);
    }

    m_timelinePreview.end(m_scene);

    m_imgui->prepare(*cmd, ImGui::GetDrawData()); // texture uploads happen outside the render pass
    const rhi::TextureHandle backbuffer = [this] {
        AYANA_PROFILE_SCOPE_IN(Wait, "Wait for the display");
        return m_swapchain->acquireNextImage();
    }();
    if (backbuffer) {
        const ThemeColors& c = colors();
        const ImVec4 bg = c.bgWindow.vec4();
        // UNORM swapchain: theme colors are already sRGB-encoded values.
        const rhi::ColorAttachment color{backbuffer, rhi::LoadOp::Clear, rhi::StoreOp::Store, {bg.x, bg.y, bg.z, 1.0f}};
        cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "EditorUI"});
        {
            AYANA_PROFILE_SCOPE("Record the editor UI");
            m_imgui->render(*cmd, ImGui::GetDrawData());
        }
        cmd->endRenderPass();
        const bool lastFrame = m_options.maxFrames != 0 && m_timer.frameIndex() >= m_options.maxFrames;
        if (lastFrame && !m_options.screenshotPath.empty()) m_screenshot.record(*m_device, *cmd, backbuffer);
        else if (!m_shotNow.empty() && !m_screenshot.pending()) {
            m_screenshot.record(*m_device, *cmd, backbuffer);
            m_shotWrite = std::move(m_shotNow);
            m_shotNow.clear();
        }
        const rhi::TextureBarrier p[] = {{backbuffer, rhi::ResourceState::RenderTarget, rhi::ResourceState::Present}};
        cmd->barrier(p);
        AYANA_PROFILE_SCOPE_IN(Render, "Submit");
        m_device->submit(cmd, {.present = m_swapchain.get()});
    } else {
        m_device->submit(cmd);
    }
    { // panels in windows of their own, showing what was drawn above
        const ImVec4 bg = colors().bgWindow.vec4();
        m_imgui->renderWindows({bg.x, bg.y, bg.z, 1.0f}, [this](rhi::CommandList& list, ImGuiViewport&, rhi::TextureHandle picture) {
            if (m_windowShot.empty() || m_screenshot.pending()) return;
            m_screenshot.record(*m_device, list, picture);
            m_shotWrite = std::move(m_windowShot);
            m_windowShot.clear();
        });
    }
    m_device->endFrame();
}

// --- UI ---------------------------------------------------------------------------------------

void EditorApp::updateGameView() {
    // The game camera's visible size, for scripts (game.view_size) and the Game view.
    render::Camera camera3D;
    const bool has3D = m_scene.applyMainCamera(camera3D);
    const math::vec2 whole = m_ctx.gameVisible ? m_ctx.gameViewSize : m_ctx.viewportSize;
    const math::vec4 part = m_scene.screenPartOf(m_scene.mainCamera()).pixels(whole * m_ctx.framebufferScale); // of a split screen (D-452), or with bars (D-458)
    const math::vec2 viewPts{part.z / m_ctx.framebufferScale, part.w / m_ctx.framebufferScale};
    render::Camera2D cam;
    if (viewPts.y > 1.0f && m_scene.mainCamera2D(cam, viewPts.y)) {
        const float ppuPts = cam.screenPixelsPerUnit(m_ctx.framebufferScale) / m_ctx.framebufferScale;
        m_scripts.setViewSize({viewPts.x / ppuPts, viewPts.y / ppuPts});
        m_ctx.gameHasCamera = true;
    } else {
        m_ctx.gameHasCamera = has3D;
    }
}

void EditorApp::play(bool runScripts) {
    if (m_ctx.playing) return;
    writeRecovery(); // before the game's code is built, loaded or run (D-093)
    // C# game code must build first (D-057): Play waits for it and doesn't start over compile errors.
    if (runScripts && projectHasCSharp() && !compileCSharp()) {
        log::error("Fix the C# compile errors before playing (click an error to open it)");
        return;
    }
    if (runScripts && projectHasCpp() && !compileCpp()) {
        log::error("Fix the C++ module's compile errors before playing (click an error to open it)");
        return;
    }
    if (m_codePanel) m_codePanel->building("Lua"); // it says again what's wrong
    m_sceneBeforePlay = m_scene; // the scene is plain data: a copy is the snapshot
    m_scene.resetParticles();    // the edit-mode preview doesn't carry into the game
    m_ctx.liveEdits.clear();
    m_physics.start(m_scene, m_project ? scene::PhysicsSettings2D::from(*m_project) : scene::PhysicsSettings2D{});
    if (m_physics3D) m_physics3D->start(m_scene, m_project ? scene::PhysicsSettings3D::from(*m_project, &m_assets) : scene::PhysicsSettings3D{});
    m_ctx.simulating = !runScripts;
    // Show the game: bring the Game tab forward (Stop brings the Scene tab back).
    if (m_gamePanel && m_gamePanel->open && !m_options.debugPlay && !m_options.debugEdit) {
        m_focusPanels = {"Game"};
        m_focusFrames = 2;
    }
    if (runScripts) {
        m_scripts.setDebugDrawing(true); // the editor is development: draw.* always shows
        m_scripts.init(m_scene, &m_simulation, &m_input, scriptLoader(), m_audio.initialized() ? &m_audio : nullptr);
        m_flowWatch.start();
        m_scripts.context().flow = &m_flowWatch;
        m_scripts.setRestartHandler([this] { m_restartRequested = true; });
        m_scripts.setQuitHandler([this] { m_quitRequested = true; });
        // save.* (D-180): Play mode saves into the project's Library, never where the shipped game saves.
        if (m_project) {
            m_scripts.setSaveFolder(scripting::SaveData::projectFolder(m_project->root));
            m_scripts.setAnalytics(*m_project, false); // logged, never sent (D-383)
        }
        m_scripts.setInputActions(m_project ? &*m_project : nullptr); // after the save folder: the rebinds (D-182)
        // Display settings (D-191): the Game view's; requests are noted, not applied (the editor keeps its window).
        scripting::api::DisplaySettings display;
        display.width = static_cast<i32>(m_ctx.gameViewSize.x);
        display.height = static_cast<i32>(m_ctx.gameViewSize.y);
        m_scripts.setDisplay(display);
        m_displaySeen = m_scripts.displayVersion();
        m_scripts.setRumbleHandler([this](u32 id, float low, float high, float seconds) { // input.rumble
            return m_platform->rumbleGamepad(id, low, high, static_cast<u32>(seconds * 1000.0f));
        });
        m_ctx.gameHidesCursor = m_ctx.gameLocksCursor = false;
        m_cursorLockNoted = false;
        // scene.load (M3-G step 6, D-178): only the Play copy changes; Stop brings back the scene being edited.
        m_scripts.setPreloader(&m_preloader);
        m_scripts.setAssets(&m_assets);
        m_scripts.setSceneLoader(
            [this](const std::string& path, std::string& error) -> std::optional<scene::Scene> {
                if (!m_assets.isOpen()) {
                    error = "no project is open";
                    return std::nullopt;
                }
                return scene::loadSceneFile(m_assets.absolutePath(path), &error, &m_assets, nullptr, &m_prefabs);
            },
            sceneAssetPath());
#if AYANA_HAS_DOTNET
        if (m_csharp && m_csharp->loaded()) {
            std::string error;
            if (!m_csharp->attach(m_scripts, error)) log::error("C#: {}", error);
        }
#endif
        if (m_cppModule.loaded()) {
            std::string error;
            if (!m_cppModule.runtime().attach(m_scripts, error)) log::error("C++: {}", error);
        }
        updateGameView();
        if (m_ctx.waitForDebugger && !debuggerAttached()) {
            m_ctx.waitingForDebugger = true; // OnStart waits (update() polls)
            log::info("Waiting for a debugger: attach to process {} (Run > Attach Debugger). Stop cancels.",
                      currentProcessId());
        } else {
            startGame();
        }
    }
    m_ctx.playing = true;
    m_ctx.paused = false;
    m_gameMouse.play(); // the Game view comes to the front with focus (D-272)
    m_recorder.start(m_scene); // time travel (D-284)
    log::info("Play");
}

void EditorApp::clearSaveData() {
    if (!m_project || m_ctx.playing) return;
    std::string error;
    const int files = scripting::SaveData::clear(scripting::SaveData::projectFolder(m_project->root), error);
    if (files < 0) log::error("Clear Save Data: {}", error);
    else if (files == 0) log::info("Clear Save Data: there was no save data");
    else log::info("Clear Save Data: deleted {} file{}", files, files == 1 ? "" : "s");
}

// Run > Play From Camera: Play with the game's main camera moved to where the Scene view looks from
// (the 2D view's center in 2D). Only the Play copy changes; Stop restores the camera.
void EditorApp::playFromCamera() {
    if (m_ctx.playing) return;
    const bool twoD = m_ctx.dimension == 1;
    play();
    scene::EntityId camera = scene::kNoEntity;
    for (const scene::EntityId e : m_scene.all())
        if (const auto* c = m_scene.get<scene::CameraComponent>(e);
            c && c->enabled && (c->mode == scene::CameraComponent::Mode::Orthographic2D) == twoD && m_scene.isActiveInHierarchy(e)) {
            camera = e;
            break;
        }
    if (camera == scene::kNoEntity) {
        log::warn("Play From Camera: the scene has no {} camera; playing from its own view", twoD ? "2D" : "3D");
        return;
    }
    // The wanted world position / rotation, then into the parent's space.
    math::vec3 position = m_scene.transform(camera).position;
    math::quat rotation = m_scene.transform(camera).rotation;
    const scene::EntityId parent = m_scene.parent(camera);
    const math::mat4 parentWorld = parent != scene::kNoEntity ? m_scene.worldMatrix(parent) : math::mat4::identity();
    math::quat parentRotation{};
    for (scene::EntityId p = parent; p != scene::kNoEntity; p = m_scene.parent(p))
        parentRotation = m_scene.transform(p).rotation * parentRotation;
    if (twoD) {
        const math::vec3 world = math::transformPoint(m_scene.worldMatrix(camera), {0, 0, 0});
        position = math::transformPoint(math::inverse(parentWorld), {m_camera2D.position.x, m_camera2D.position.y, world.z});
    } else {
        position = math::transformPoint(math::inverse(parentWorld), m_camera.position);
        rotation = math::conjugate(parentRotation) * m_camera.rotation;
    }
    m_scene.transform(camera).position = position;
    m_scene.transform(camera).rotation = rotation;
    updateGameView();
    log::info("Play From Camera: {} at ({:.2f}, {:.2f}, {:.2f})", m_scene.name(camera), position.x, position.y, position.z);
}

void EditorApp::stop() {
    if (!m_ctx.playing) return;
    backToPresent(); // the play copy as it is, before what Stop does to it
    m_recorder.stop();
    m_trail.clear();
    m_ctx.waitingForDebugger = false;
#if AYANA_HAS_DOTNET
    if (m_csharp) m_csharp->detach();
#endif
    if (m_cppModule.loaded()) m_cppModule.runtime().detach();
    m_scripts.shutdown(m_restarting);
    if (!m_restarting) m_others.stop();
    if (m_gamePanel && m_gamePanel->open && !m_restartRequested) {
        m_focusPanels = {"Scene"};
        m_focusFrames = 2;
    }
    m_audio.stopAll();
    m_audio.setPaused(false);
    m_simulation.stop(m_scene);
    // Components marked "Keep Values After Play" (D-036): copy their values, minus runtime state.
    struct Kept {
        Guid entity;
        const reflect::TypeInfo* type;
        scene::ComponentValue value;
    };
    std::vector<Kept> kept;
    for (const auto& [guid, typeId] : m_ctx.keepOnStop) {
        const reflect::TypeInfo* t = reflect::registry().find(static_cast<reflect::TypeId>(typeId));
        const scene::EntityId e = m_scene.find(guid);
        if (!t || e == scene::kNoEntity) continue;
        if (const void* c = t->component->get(m_scene.world(), e)) kept.push_back({guid, t, scene::ComponentValue(*t, c)});
    }
    m_ctx.keepOnStop.clear();
    m_ctx.liveEdits.clear();
    m_scene = m_sceneBeforePlay; // discard everything else that happened while playing
    usize keptCount = 0;
    for (Kept& k : kept) {
        const scene::EntityId e = m_scene.find(k.entity);
        if (e == scene::kNoEntity) continue; // created during Play: nothing to keep it on
        void* dst = k.type->component->get(m_scene.world(), e);
        if (!dst) dst = k.type->component->add(m_scene.world(), e);
        for (const reflect::FieldInfo& f : k.type->fields)
            if (!f.attributes.flag("Transient")) reflect::copyValue(*f.type, f.get(dst), f.get(k.value.data()));
        ++keptCount;
    }
    if (keptCount) {
        // One undo step, recorded at the end of the frame (Play mode is over by then).
        m_commands.markEdit(keptCount == 1 ? std::format("Keep Play changes ({} on {})", kept.front().type->displayName,
                                                         m_scene.name(m_scene.find(kept.front().entity)))
                                           : std::format("Keep Play changes ({} components)", keptCount));
    }
    m_ctx.playing = false;
    m_ctx.paused = false;
    m_gameMouse.stop();
    m_ctx.gameCaptured = m_ctx.gameLocksCursor = false;
    if (keptCount) log::info("Stop: scene restored, kept {} component(s)", keptCount);
    else log::info("Stop: scene restored");
}

bool EditorApp::debuggerAttached() const {
    if (nativeDebuggerAttached()) return true;
#if AYANA_HAS_DOTNET
    if (m_csharp && m_csharp->debuggerAttached()) return true;
#endif
    return false;
}

void EditorApp::startHeldScripts() {
    m_ctx.waitingForDebugger = false;
    if (!m_ctx.playing) return;
    if (debuggerAttached()) log::info("Debugger attached: starting the scripts");
    else log::info("Starting the scripts without a debugger");
    updateGameView();
    startGame();
}

// The scripts start, and with several players the others' windows open and join (D-402). The game is only for this computer.
void EditorApp::startGame() {
    const std::string scene = sceneAssetPath();
    bool together = m_ctx.playWith > 1 && !m_restarting;
    if (together && (!m_project || scene.empty())) {
        log::error("Play with {} players: save the scene first, so that the others can open it", m_ctx.playWith);
        together = false;
    }
    std::string password;
    if (together) {
        const Guid g = Guid::generate();
        password = std::format("{:016x}{:016x}", g.hi, g.lo);
        scripting::ScriptSystem::OnlineStart start;
        start.kind = scripting::ScriptSystem::OnlineStart::Kind::Host;
        start.port = 0;
        start.players = static_cast<u32>(m_ctx.playWith);
        start.name = "Player 1";
        start.password = password;
        start.local = true;
        m_scripts.setOnlineStart(std::move(start));
    }
    m_scripts.startScripts();
    const u16 port = together ? m_scripts.onlineStatus().port : u16{0};
    if (port == 0) return;
    OtherPlayers::Start start;
    start.count = m_ctx.playWith - 1;
    start.project = m_project->root;
    start.scene = scene;
    start.port = port;
    start.password = password;
    start.inBackground = m_options.maxFrames > 0 || !m_options.checkName.empty();
    if (m_commands.dirty()) { // they play what's on screen; the file stays as it's saved
        const std::filesystem::path dir = m_project->root / "Library" / "Players";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::string error;
        start.sceneFrom = dir / "unsaved.scene";
        if (!scene::saveSceneFile(m_sceneBeforePlay, start.sceneFrom, &error, m_assets.isOpen() ? &m_assets : nullptr, &m_prefabs)) {
            log::error("Play with several players: {}", error);
            return;
        }
    }
    m_others.start(*m_platform, start);
}

void EditorApp::updateNetwork() {
    m_others.update();
    const std::pair now{m_ctx.playLag, m_ctx.playLost};
    if (now == m_connection) return;
    m_connection = now;
    // Half the way out and half the way in, all of it here: the others' windows know nothing of it.
    net::Conditions c;
    c.lagMs = static_cast<int>(m_ctx.playLag * 0.5f);
    c.lossPercent = m_ctx.playLost;
    c.received = true;
    net::simulate(c);
}

void EditorApp::togglePause() {
    if (!m_ctx.playing) return;
    if (m_ctx.paused) backToPresent(); // the game goes on from now, not from the past shown
    m_ctx.paused = !m_ctx.paused;
}

void EditorApp::backToPresent() {
    if (m_recorder.showing()) m_recorder.present(m_scene);
}

void EditorApp::stepFrame() {
    backToPresent();
    if (!m_ctx.playing) play();
    m_ctx.paused = true;
    m_stepRequested = true;
}

void EditorApp::drawUi() {
    dispatchMenuShortcuts();
    m_ctx.panelCommands = {}; // a panel of files with the focus sets them again
    drawTopBar();
    if (m_ctx.playing) drawPlayBanner();
    else drawAgentBanner();
    drawStatusBar();
    drawDockSpace();
    drawLayoutDialogs();
    drawSceneDialogs();
    drawRecoveryDialog();
    drawAgentPrompt();
    drawProjectSettings();
    m_fontPicker.draw(m_ctx);
    if (m_commands.dirty() != m_ctx.sceneDirty) updateWindowTitle();
    if (m_ctx.playing && m_prefs.tintWhilePlaying) drawPlayFrame();
    drawPalette();
}

namespace {
constexpr ImGuiWindowFlags kBarFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse |
                                       ImGuiWindowFlags_NoNavFocus;
} // namespace

// STYLE.md section 7: a floating banner under the toolbar while playing.
void EditorApp::drawPlayBanner() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float h = m.fieldHeight + 4.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.playChrome.u32());
    const bool open = ImGui::BeginViewportSideBar("##PlayBanner", vp, ImGuiDir_Up, h + 6.0f, kBarFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        const ImVec2 p0{o.x + m.windowPadding, o.y + 3.0f};
        const ImVec2 p1{o.x + vp->Size.x - m.windowPadding, o.y + 3.0f + h};
        dl->AddRectFilled(p0, p1, c.playBanner.u32(), m.radiusButton);
        const float cy = (p0.y + p1.y) * 0.5f;
        dl->AddCircleFilled({p0.x + 18.0f, cy}, 4.5f, c.playTint.u32());
        ImFont* f = fonts().regular;
        const float fs = m.fontUi + 0.5f;
        const char* state = m_ctx.waitingForDebugger ? "Waiting for debugger"
                            : m_ctx.paused           ? "Paused"
                            : m_ctx.simulating       ? "Simulating physics"
                                                     : "Playing";
        const ImVec2 ss = ui::textSize(fonts().semibold, fs, state);
        ui::drawText(dl, fonts().semibold, fs, {p0.x + 32.0f, IM_ROUND(cy - ss.y * 0.5f)}, c.playTint.u32(), state);
        const std::string waitMsg =
            std::format("Attach to process {} (Run > Attach Debugger, F5). Scripts start when it attaches.",
                        currentProcessId());
        const char* msg = m_ctx.waitingForDebugger ? waitMsg.c_str() : "Edits made now are discarded on Stop.";
        const ImVec2 ms = ui::textSize(f, fs, msg);
        if (m_ctx.paused && !m_ctx.waitingForDebugger && m_recorder.frames() >= 2)
            drawTimeTravel({p0.x + 32.0f + ss.x + 14.0f, p0.y}, {p1.x - 220.0f, p1.y});
        else
            ui::drawText(dl, f, fs, {p0.x + 32.0f + ss.x + 10.0f, IM_ROUND(cy - ms.y * 0.5f)}, c.textPrimary.u32(), msg);
        // Keeps every component the user edited in the Inspector since Play (D-036's "Keep Values After Play").
        const char* keep = "Keep selected changes";
        const ImVec2 ks = ui::textSize(fonts().semibold, fs, keep);
        ImGui::SetCursorScreenPos({p1.x - ks.x - 16.0f, IM_ROUND(cy - ks.y * 0.5f)});
        const bool any = !m_ctx.liveEdits.empty();
        if (ImGui::InvisibleButton("##keep", ks) && any) {
            usize added = 0;
            for (const EditorContext::LiveEdit& l : m_ctx.liveEdits) {
                const std::pair key{l.entity, l.type};
                if (std::find(m_ctx.keepOnStop.begin(), m_ctx.keepOnStop.end(), key) == m_ctx.keepOnStop.end()) {
                    m_ctx.keepOnStop.push_back(key);
                    ++added;
                }
            }
            log::info("Keeping {} edited component(s) on Stop", added);
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetTooltip("%s", any ? "Keep the components you edited in the Inspector when you press Stop"
                                        : "Edit values in the Inspector first; this keeps them on Stop");
        ui::drawText(dl, fonts().semibold, fs, {p1.x - ks.x - 16.0f, IM_ROUND(cy - ks.y * 0.5f)},
                     c.playTint.withAlpha(any ? (hovered ? 1.0f : 0.85f) : 0.45f).u32(), keep);
        if (any && hovered)
            dl->AddLine({p1.x - ks.x - 16.0f, IM_ROUND(cy + ks.y * 0.5f)}, {p1.x - 16.0f, IM_ROUND(cy + ks.y * 0.5f)},
                        c.playTint.u32());
    }
    ImGui::End();
}

void EditorApp::drawPlayFrame() {
    // 2 px play.tint frame around the window, following its rounded corners.
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float radius = m_window ? m_window->cornerRadius() : 0.0f;
    ImGui::GetForegroundDrawList(vp)->AddRect({vp->Pos.x + 1.0f, vp->Pos.y + 1.0f},
                                               {vp->Pos.x + vp->Size.x - 1.0f, vp->Pos.y + vp->Size.y - 1.0f},
                                               colors().playTint.u32(), std::max(radius - 1.0f, 0.0f), 2.0f);
}

// Status bar: the last script reload (ScriptReloadEvent). "Compiling …" while a build runs, "… reloaded ·
// N ms" for a few seconds, "…: N errors" until the next reload (click: open the first error).
// The status bar's left side is live (D-085): the editor's state, script reloads, the newest Console message and
// what's selected. `limit` is where the right side starts.
void EditorApp::drawStatusActivity(float x, float cy, float limit) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = fonts().regular;
    const float fs = m.fontUi + 0.5f;
    const double now = ImGui::GetTime();
    const auto text = [&](float at, std::string_view s, ImU32 col) {
        const ImVec2 ts = ui::textSize(f, fs, s);
        ui::drawText(dl, f, fs, {at, IM_ROUND(cy - ts.y * 0.5f)}, col, s);
        return ts.x;
    };
    const auto divider = [&] {
        x += 14.0f;
        dl->AddLine({x, cy - 9.0f}, {x, cy + 9.0f}, c.borderPanel.u32());
        x += 14.0f;
    };
    // A clickable stretch of the bar, with a hover fill and a hand cursor.
    const auto hotspot = [&](const char* id, float width, const char* tip) {
        const float h = m.statusBarHeight - 6.0f;
        const ImVec2 at{x - 6.0f, cy - h * 0.5f};
        ImGui::SetCursorScreenPos(at);
        const bool pressed = ImGui::InvisibleButton(id, {width + 12.0f, h});
        if (ImGui::IsItemHovered()) {
            dl->AddRectFilled(at, {at.x + width + 12.0f, at.y + h}, c.bgHover.u32(), m.radiusSmall);
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (tip && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", tip);
        }
        return pressed;
    };

    // 1. State: what the editor is doing, with the play clock while a game runs.
    std::string state = "Ready";
    ImU32 dot = c.statusOk.u32();
    bool pulse = false;
    const auto clock = [this] {
        const int s = static_cast<int>(m_playSeconds);
        return std::format("{}:{:02}", s / 60, s % 60);
    };
    if (m_ctx.waitingForDebugger) {
        state = "Waiting for debugger", dot = c.statusWarning.u32(), pulse = true;
    } else if (m_ctx.playing && m_ctx.paused) {
        state = "Paused · " + clock(), dot = c.statusWarning.u32();
    } else if (m_ctx.playing) {
        state = (m_ctx.simulating ? "Simulating · " : "Playing · ") + clock(), dot = c.playTint.u32(), pulse = true;
    }
    float radius = 4.5f;
    if (pulse && !m_prefs.reduceMotion) {
        const float t = 0.5f + 0.5f * std::sin(static_cast<float>(now) * 4.5f);
        dl->AddCircleFilled({x + 4.0f, cy}, radius + 1.0f + 3.0f * t, ImGui::ColorConvertFloat4ToU32(
            {ImGui::ColorConvertU32ToFloat4(dot).x, ImGui::ColorConvertU32ToFloat4(dot).y,
             ImGui::ColorConvertU32ToFloat4(dot).z, 0.25f * (1.0f - t)}), 24);
    }
    dl->AddCircleFilled({x + 4.0f, cy}, radius, dot, 24);
    x += 18.0f;
    x += text(x, state, c.textPrimary.u32());

    // Shader pipelines compile at startup: only a failure is worth showing.
    if (const auto [ready, total] = m_renderer.pipelineStatus(); ready != total) {
        divider();
        ui::drawIcon(dl, icons::kCircleAlert, {x + 7.0f, cy}, m.iconSize - 1.0f, c.statusError.u32());
        x += 22.0f;
        x += text(x, std::format("Shaders {}/{}", ready, total), c.statusError.u32());
    }
    drawReloadStatus(x, cy);

    // 2. The selection and unsaved changes (right of the message, so their width is reserved first).
    const std::vector<scene::EntityId> selected = m_ctx.selectedEntities();
    const std::string selection = selected.size() > 1 ? std::format("{} selected", selected.size())
                                  : m_scene.exists(m_ctx.selected) ? m_scene.name(m_ctx.selected)
                                                                   : std::format("{} objects", m_scene.all().size());
    const bool unsaved = m_commands.dirty() && !m_ctx.playing;
    const float selectionW = 22.0f + ui::textSize(f, fs, selection).x +
                             (unsaved ? 28.0f + 12.0f + ui::textSize(f, fs, "Unsaved").x : 0.0f) + 28.0f;

    // 3. The newest Console message (debug lines skipped), flashing briefly when it arrives.
    static std::vector<LogEntry> fresh;
    fresh.clear();
    m_statusSequence = Logger::get().ring().copySince(m_statusSequence, fresh);
    for (const LogEntry& e : fresh)
        if (e.level != LogLevel::Debug) {
            m_statusEntry = e;
            m_statusEntryTime = now;
            m_hasStatusEntry = true;
        }
    const float room = limit - x - 28.0f - selectionW;
    if (m_hasStatusEntry && room > 120.0f) {
        divider();
        const LogEntry& e = m_statusEntry;
        const bool bad = e.level == LogLevel::Error, warn = e.level == LogLevel::Warn;
        const char* glyph = bad ? icons::kCircleAlert : warn ? icons::kTriangleAlert : icons::kInfo;
        const ImU32 iconCol = bad ? c.statusError.u32() : warn ? c.statusWarning.u32() : c.statusInfo.u32();
        std::string msg = e.message.substr(0, e.message.find('\n'));
        const float maxText = room - 22.0f;
        if (ui::textSize(f, fs, msg).x > maxText) {
            while (!msg.empty() && ui::textSize(f, fs, msg + "…").x > maxText) {
                msg.pop_back();
                while (!msg.empty() && (static_cast<unsigned char>(msg.back()) & 0xC0) == 0x80) msg.pop_back();
            }
            msg += "…";
        }
        const float w2 = 22.0f + ui::textSize(f, fs, msg).x;
        const double age = now - m_statusEntryTime;
        if (age < 1.6 && !m_prefs.reduceMotion) { // a soft flash behind a new message
            ImVec4 flash = ImGui::ColorConvertU32ToFloat4(iconCol);
            flash.w = 0.22f * static_cast<float>(1.0 - age / 1.6);
            dl->AddRectFilled({x - 6.0f, cy - 11.0f}, {x + w2 + 6.0f, cy + 11.0f},
                              ImGui::ColorConvertFloat4ToU32(flash), m.radiusSmall);
        }
        if (hotspot("##statusMessage", w2, "Show in the Console")) showPanel("Console");
        ui::drawIcon(dl, glyph, {x + 7.0f, cy}, m.iconSize - 1.0f, iconCol);
        text(x + 22.0f, msg, bad ? c.statusError.u32() : warn ? c.statusWarning.u32()
                                  : age < 8.0 ? c.textPrimary.u32() : c.textMuted.u32());
        x += w2;
    }

    // The selection, and "Unsaved" (click to save).
    if (x + selectionW <= limit) {
        divider();
        ui::drawIcon(dl, selected.empty() ? icons::kLayers : icons::kPointer, {x + 7.0f, cy}, m.iconSize - 1.0f,
                     c.textSecondary.u32());
        x += 22.0f;
        x += text(x, selection, c.textMuted.u32());
        if (unsaved) {
            divider();
            const float w3 = 12.0f + ui::textSize(f, fs, "Unsaved").x;
            if (hotspot("##unsaved", w3, "Unsaved changes: click to save")) saveScene();
            dl->AddCircleFilled({x + 3.0f, cy}, 3.5f, c.statusWarning.u32(), 16);
            text(x + 12.0f, "Unsaved", c.textPrimary.u32());
        }
    }
}

void EditorApp::drawReloadStatus(float& x, float cy) {
    using State = ScriptReloadEvent::State;
    // What compiles now goes before what was said last: one language may be done before the other, and a build may have begun before anything listened.
    const std::string compiling = compilingText();
    static const ScriptReloadEvent kCompiling;
    if (compiling.empty() && (!m_hasReloadStatus || m_reloadStatus.state == State::Compiling)) return;
    const ScriptReloadEvent& e = compiling.empty() ? m_reloadStatus : kCompiling;
    constexpr double kShowReloaded = 6.0; // seconds
    if (e.state == State::Reloaded && ImGui::GetTime() - m_reloadStatusTime > kShowReloaded) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = fonts().regular;
    const float fs = m.fontUi + 0.5f;

    std::string what = e.files.size() == 1 ? e.files[0].substr(e.files[0].find_last_of('/') + 1)
                                           : std::format("{} {} scripts", e.files.size(), e.language);
    std::string label;
    const char* glyph = icons::kCheck;
    ImU32 iconCol = c.statusOk.u32(), textCol = c.textPrimary.u32();
    switch (e.state) {
    case State::Compiling:
        label = compiling;
        glyph = icons::kLoaderCircle;
        iconCol = c.textSecondary.u32();
        break;
    case State::Reloaded: label = std::format("{} reloaded · {:.0f} ms", what, std::max(1.0, e.milliseconds)); break;
    case State::Failed:
        label = std::format("{}: {} error{}", what, e.diagnostics.size(), e.diagnostics.size() == 1 ? "" : "s");
        glyph = icons::kCircleAlert;
        iconCol = textCol = c.statusError.u32();
        break;
    }
    x += 14.0f;
    dl->AddLine({x, cy - 9.0f}, {x, cy + 9.0f}, c.borderPanel.u32());
    x += 14.0f;
    const ImVec2 ts = ui::textSize(f, fs, label);
    const float w = 22.0f + ts.x;
    const float h = m.statusBarHeight - 4.0f;
    const ImVec2 at{x - 4.0f, cy - h * 0.5f};
    ImGui::SetCursorScreenPos(at);
    const bool clicked = ImGui::InvisibleButton("##reloadStatus", {w + 8.0f, h});
    const bool hovered = ImGui::IsItemHovered();
    const bool canOpen = e.state == State::Failed && !e.diagnostics.empty() && !e.diagnostics[0].file.empty();
    if (hovered && canOpen) {
        dl->AddRectFilled(at, {at.x + w + 8.0f, at.y + h}, c.bgHover.u32(), m.radiusSmall);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    if (clicked && canOpen) openDiagnostic(e.diagnostics[0]);
    if (hovered && compiling.empty()) {
        // Above the status bar, so it doesn't cover the item it explains.
        ImGui::SetNextWindowPos({at.x, at.y - 6.0f}, ImGuiCond_Always, {0.0f, 1.0f});
        if (ImGui::BeginTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 480.0f);
            if (e.state == State::Failed) {
                for (const Diagnostic& d : e.diagnostics)
                    ImGui::TextUnformatted(
                        (d.line ? std::format("{}:{}: {}", d.file, d.line, d.message) : d.message).c_str());
                ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
                if (canOpen) ImGui::TextUnformatted("Click to open the first error");
                ImGui::PopStyleColor();
            } else {
                {
                    ui::PathFont pathFont;
                    for (const std::string& file : e.files) ImGui::TextUnformatted(file.c_str());
                }
                if (e.state == State::Reloaded) {
                    ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
                    const std::string where = e.instances ? std::format("Reloaded in {} running object{}", e.instances,
                                                                        e.instances == 1 ? "" : "s")
                                                          : std::string("Checked (not running)");
                    ImGui::TextUnformatted(where.c_str());
                    ImGui::PopStyleColor();
                }
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    ui::drawIcon(dl, glyph, {x + 7.0f, cy}, m.iconSize - 1.0f, iconCol);
    ui::drawText(dl, f, fs, {x + 22.0f, IM_ROUND(cy - ts.y * 0.5f)}, textCol, label);
    x += w;
}

void EditorApp::drawStatusBar() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgStatusBar.u32());
    const bool open = ImGui::BeginViewportSideBar("##StatusBar", vp, ImGuiDir_Down, m.statusBarHeight, kBarFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        const float w = ImGui::GetWindowWidth();
        dl->AddLine({o.x, o.y + 0.5f}, {o.x + w, o.y + 0.5f}, c.borderPanel.u32()); // top hairline
        const float cy = o.y + m.statusBarHeight * 0.5f;
        dl->AddLine(o, {o.x + w, o.y}, c.borderPanel.u32());
        ImFont* f = fonts().regular;
        const float fs = m.fontUi + 0.5f;
        auto textAt = [&](float x, std::string_view s, ImU32 col) {
            const ImVec2 ts = ui::textSize(f, fs, s);
            ui::drawText(dl, f, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, col, s);
            return ts.x;
        };
        // Right: git · fps · memory · version (1px dividers)
        const std::shared_ptr<const SourceControl::Info> gi = m_git->info();
        std::string git = gi->branch.empty() ? "Git: none" : "Git: " + gi->branch;
        if (!gi->branch.empty()) git += gi->files.empty() ? " · clean" : std::format(" · {} change{}", gi->files.size(), gi->files.size() == 1 ? "" : "s");
        const std::string mem = std::format("Memory {:.0f} MB", static_cast<double>(processMemoryBytes()) / (1024.0 * 1024.0));
        const std::string ver = std::format("Ayana {}", versionString());
        // The editor's frame rate (moved here from the Scene view, D-074; Show > Stats has the details).
        const std::string fps = std::format("{:.0f} fps", m_timer.framesPerSecond());
        float rx = o.x + w - 22.0f;
        auto rightItem = [&](std::string_view s, const char* glyph, bool divider) {
            const float tw = ui::textSize(f, fs, s).x;
            rx -= tw;
            textAt(rx, s, c.textPrimary.u32());
            if (glyph) {
                rx -= 22.0f;
                ui::drawIcon(dl, glyph, {rx + 7.0f, cy}, m.iconSize - 1.0f, c.textSecondary.u32());
            }
            if (divider) {
                rx -= 14.0f;
                dl->AddLine({rx, cy - 9.0f}, {rx, cy + 9.0f}, c.borderPanel.u32());
                rx -= 14.0f;
            }
        };
        rightItem(ver, nullptr, true);
        if (m_prefs.statusStats) {
            rightItem(mem, icons::kMemoryStick, true);
            rightItem(fps, icons::kActivity, true);
        }
        if (m_prefs.gitStatus) {
            const float right = rx;
            rightItem(git, icons::kGitBranch, false);
            const ImVec2 a{rx - 8.0f, o.y + 4.0f}, b{right + 8.0f, o.y + m.statusBarHeight - 4.0f};
            ImGui::SetCursorScreenPos(a);
            if (ImGui::InvisibleButton("##git", {b.x - a.x, b.y - a.y})) showPanel("SourceControl");
            ui::debugRect("status.git");
            if (ImGui::IsItemHovered()) {
                dl->AddRectFilled(a, b, c.bgHover.withAlpha(0.5f).u32(), m.radiusButton);
                ImGui::SetTooltip("Open the Git panel");
            }
        }
        drawStatusActivity(o.x + 22.0f, cy, rx - 36.0f);
    }
    ImGui::End();
}

// --debug-time-travel (D-284; the built-in demo scene): Play with the player running right, pause, drag the Play
// banner's timeline back (the player shows where it was, the Inspector is read only, the trail is there), Back to now,
// then a step back with the left arrow, and Resume, which goes on from now.
void EditorApp::debugTimeTravel(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId player = scene::kNoEntity;
    static float now = 0.0f;
    ImGuiIO& io = ImGui::GetIO();
    const auto key = [this](platform::Key k, bool down) {
        platform::Event e;
        e.type = down ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        e.key = k;
        m_input.handle(e);
    };
    const auto over = [&](std::string_view name, float x = 0.5f) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (r == rects.end()) check(false, std::format("time travel: '{}' is there", name));
        else io.AddMousePosEvent(r->min.x + (r->max.x - r->min.x) * x, (r->min.y + r->max.y) * 0.5f);
    };
    const auto x = [&] { return m_scene.exists(player) ? m_scene.worldMatrix(player).cols[3].x : 0.0f; };
    switch (frame) {
    case 5:
        play();
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        break;
    case 10: key(platform::Key::D, true); break;
    case 70:
        key(platform::Key::D, false);
        togglePause();
        m_ctx.selected = player;
        break;
    case 72:
        now = x();
        check(m_ctx.paused && m_recorder.frames() > 30, std::format("time travel: Play is recorded ({} frames)", m_recorder.frames()));
        over("time-travel", 0.1f);
        break;
    case 73: over("time-travel", 0.1f); io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); break;
    case 75: io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); break;
    case 78:
        check(m_recorder.showing() && x() < now - 0.5f, std::format("time travel: dragging back shows the player where it was ({:.2f}, now {:.2f})", x(), now));
        check(m_ctx.timeTraveling, "time travel: the Inspector is read only meanwhile");
        check(m_recorder.trail(m_scene.guid(player)).size() > 10, "time travel: its trail is there");
        over("time-travel-now");
        break;
    case 79: over("time-travel-now"); io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); break;
    case 80: io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); break;
    case 83:
        check(!m_recorder.showing() && std::abs(x() - now) < 1e-4f, std::format("time travel: Back to now puts it back ({:.2f})", x()));
        io.AddKeyEvent(ImGuiKey_LeftArrow, true);
        break;
    case 84: io.AddKeyEvent(ImGuiKey_LeftArrow, false); break;
    case 86:
        check(m_recorder.showing() && m_recorder.shown() + 2 == m_recorder.frames(), "time travel: the left arrow steps a frame back");
        togglePause();
        // Before anything runs again: the present is back (later frames move it on, by however long they take).
        check(!m_ctx.paused && !m_recorder.showing() && std::abs(x() - now) < 1e-4f,
              std::format("time travel: Resume goes on from now (paused {}, showing {}, at {:.3f}, now {:.3f})", m_ctx.paused, m_recorder.showing(), x(), now));
        break;
    case 88:
        stop();
        endCheck();
        break;
    default: break;
    }
    rects.clear();
    ui::collectDebugRects(&rects);
}

void EditorApp::debugPlay(u64 frame) {
    auto crateY = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e).rfind("Crate", 0) == 0) return m_scene.worldMatrix(e)[3][1];
        return 0.0f;
    };
    auto key = [this](platform::Key k, bool down) {
        platform::Event e;
        e.type = down ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        e.key = k;
        m_input.handle(e);
    };
    auto playerPos = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") return m_scene.worldMatrix(e).cols[3].xyz();
        return math::vec3{};
    };
    static float crateStart = 0.0f, pausedY = 0.0f;
    static math::vec3 start{};
    static double startSeconds = 0.0;
    static float highest = 0.0f; // since the jump: with slow frames it's over before any one frame to look at
    highest = frame <= 40 ? playerPos().y : std::max(highest, playerPos().y);
    if (frame == 5) {
        crateStart = crateY();
        play();
        check(m_ctx.playing, "play: Play starts the game");
    } else if (frame == 10) {
        start = playerPos();
        startSeconds = m_playSeconds;
        key(platform::Key::D, true);
    } else if (frame == 40) {
        key(platform::Key::D, false);
        // By the time held, not the frames: a hidden window can run hundreds of frames a second (the Sandbox player
        // runs at 6 units a second; at least half of that, allowing for the start and friction).
        const double held = m_playSeconds - startSeconds;
        const float moved = playerPos().x - start.x;
        check(moved > 0.05f && moved >= 3.0 * held,
              std::format("play: holding D runs the Player right (x {:.2f} -> {:.2f} in {:.3f} s)", start.x, playerPos().x, held));
        key(platform::Key::Space, true);
    } else if (frame == 41) {
        key(platform::Key::Space, false);
        check(m_audio.activeVoices() >= 2,
              std::format("play: the jump plays its sound over the music ({} voices)", m_audio.activeVoices()));
    } else if (frame == 65) {
        check(highest > start.y + 0.5f, std::format("play: Space jumps (y {:.2f} -> {:.2f} at the top)", start.y, highest));
        togglePause();
        check(crateY() < crateStart - 1.0f,
              std::format("play: the crate falls in Play (y {:.3f} -> {:.3f})", crateStart, crateY()));
    } else if (frame == 70) {
        pausedY = crateY();
        stepFrame();
    } else if (frame == 72) {
        check(std::abs(crateY() - pausedY) < 0.01f, std::format("play: paused, the crate rests ({:.3f})", crateY()));
        stop();
        check(!m_ctx.playing && std::abs(crateY() - crateStart) < 0.001f,
              std::format("play: Stop puts the scene back (crate y {:.3f})", crateY()));
    } else if (frame == 74) {
        // Keep Play changes (D-036): play again, keep the first crate's Transform, stop.
        play();
    } else if (frame == 120) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e).rfind("Crate", 0) == 0) {
                m_ctx.keepOnStop.emplace_back(m_scene.guid(e), reflect::typeId<scene::Transform>());
                break;
            }
        const float y = crateY();
        stop();
        check(std::abs(crateY() - y) < 0.001f && y < crateStart - 1.0f,
              std::format("play: Keep Play Changes keeps the crate where it fell (y {:.3f} in Play, {:.3f} after Stop)",
                          y, crateY()));
    } else if (frame == 122) {
        const std::string last = m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : "";
        check(last == "Keep Play changes (Transform on Crate)", "play: keeping them is one undo step ('" + last + "')");
        m_commands.undo();
        check(std::abs(crateY() - crateStart) < 0.001f,
              std::format("play: undo puts the crate back (y {:.3f})", crateY()));
    } else if (frame == 123) {
        endCheck();
    }
}

void EditorApp::debugDragSplitter(u64 frame) {
    // Drags the splitter right of the Hierarchy 600 pt to the right over 20
    // frames, then releases. Mouse input is queued straight into Dear ImGui
    // (SDL reads the real cursor), so this exercises ImGui's own splitter code.
    // The Hierarchy must stop at its 520 pt maximum without ever overshooting.
    ImGuiWindow* w = ImGui::FindWindowByName("###Hierarchy");
    if (frame == 20) check(w && w->DockNode, "drag-splitter: the Hierarchy is docked");
    if (!w || !w->DockNode) {
        if (frame == 20) endCheck();
        return;
    }
    ImGuiDockNode* node = w->DockNode;
    static float startX = 0.0f, y = 0.0f, maxSeen = 0.0f;
    ImGuiIO& io = ImGui::GetIO();
    static float startWidth = 0.0f;
    if (frame == 20) {
        startWidth = node->Size.x;
        startX = node->Pos.x + node->Size.x + ImGui::GetStyle().DockingSeparatorSize * 0.5f;
        y = node->Pos.y + node->Size.y * 0.5f;
    }
    if (frame >= 20 && frame < 46) {
        const float x = frame < 24 ? startX : startX + 30.0f * static_cast<float>(frame - 23);
        io.AddMousePosEvent(x, y);
    }
    if (frame == 22) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (frame == 46) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (frame >= 22 && frame <= 50) {
        maxSeen = ImMax(maxSeen, node->Size.x);
        log::info("drag frame {:>2}: mouse x {:>6.0f}  Hierarchy width {:.1f}", frame, io.MousePos.x, node->Size.x);
    }
    if (frame == 50) {
        log::info("drag result: max width seen {:.1f} (limit 520)", maxSeen);
        check(node->Size.x > startWidth + 50.0f,
              std::format("drag-splitter: dragging the splitter widens the Hierarchy ({:.0f} -> {:.0f})", startWidth,
                          node->Size.x));
        check(maxSeen <= 520.5f, std::format("drag-splitter: it never goes past its 520 pt maximum ({:.1f})", maxSeen));
        endCheck();
        ImGuiDockNode* parent = node->ParentNode;
        if (parent && parent->ChildNodes[1])
            log::info("drag context: split width {:.0f}, other side {:.0f} (central={}), viewport width {:.0f}",
                      parent->Size.x, parent->ChildNodes[1]->Size.x, parent->ChildNodes[1]->IsCentralNode(),
                      ImGui::GetMainViewport()->Size.x);
    }
}

void EditorApp::debugPlatformer(u64 frame) {
    auto key = [this](platform::Key k, bool down) {
        platform::Event e;
        e.type = down ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        e.key = k;
        m_input.handle(e);
    };
    auto lua = [this](const std::string& code) {
        std::string out;
        m_ctx.runLua(code, out);
        return out;
    };
    const char* state = "local p = scene.find('Player') return string.format('player (%.1f, %.1f) score %d coins %d slimes %d', "
                        "p.position.x, p.position.y, game.state.score or 0, #scene.find_all('Collectible'), "
                        "#scene.find_all('Enemy'))";
    const auto number = [&](const std::string& expression) { return std::strtod(lua("return " + expression).c_str(), nullptr); };
    const auto playerX = [&] { return number("scene.find('Player').position.x"); };
    const auto counts = [&] { // "score 5 coins 16 slimes 2"
        const std::string s = lua(state);
        return s.substr(s.find("score"));
    };
    if (frame == 5) play();
    else if (frame == 10) {
        log::info("platformer: start: {}", lua(state));
        check(counts() == "score 0 coins 16 slimes 3", "platformer: the level starts with 16 coins and 3 slimes (" + counts() + ")");
        key(platform::Key::D, true);
    } else if (frame > 10 && frame < 130 && frame % 30 == 0) {
        key(platform::Key::Space, true);
    } else if (frame > 10 && frame < 130 && frame % 30 == 1) {
        key(platform::Key::Space, false);
    } else if (frame == 130) {
        key(platform::Key::D, false);
        check(playerX() > 6.0, std::format("platformer: running and jumping right for 2 s gets past x 6 ({:.1f})", playerX()));
        // Drop onto the middle slime, wherever its patrol is right now.
        lua("local s = scene.find_all('Enemy')[2] local p = scene.find('Player') "
            "p.position = s.position + vec(0, 2.2, 0) p.velocity = vec(0, -3, 0)");
    } else if (frame > 130 && frame < 230) { // the fall takes game time, however many frames that is
        static bool landed = false;
        if (!landed && ((landed = counts() == "score 5 coins 16 slimes 2") || frame == 229))
            check(landed, "platformer: landing on a slime defeats it for 5 points (" + counts() + ")");
    } else if (frame == 230) { // > 1 s later (the hurt timer): walk into the last slime from the side
        lua("local s = scene.find_all('Enemy')[2] scene.find('Player').position = s.position + vec(-1.6, 0, 0)");
        // Checked now: a few frames on, a slow build (the sanitizers) may already have sent it back to the start.
        check(playerX() > 20.0, std::format("platformer: the Player is by the slime ({:.1f})", playerX()));
        key(platform::Key::D, true);
    } else if (frame > 230 && frame < 260) {
        // Stops running once it's back: on a slow build, the frames that are left are time enough to run far again.
        if (playerX() < 10.0) key(platform::Key::D, false);
        if (frame == 236) log::info("platformer: right after walking into a slime: {}", lua(state));
    } else if (frame == 260) {
        key(platform::Key::D, false);
        check(playerX() < 10.0 && counts() == "score 5 coins 16 slimes 2",
              std::format("platformer: walking into a slime sends the Player back to the start ({:.1f}, {})", playerX(),
                          counts()));
        lua("scene.find('Player').position = vec(60.4, 5.6, 0)"); // at the door
    } else if (frame == 270) {
        const std::string banner = lua("return scene.find('Clear Banner').active");
        check(banner == "true", "platformer: reaching the door shows the Clear banner (" + banner + ")");
    } else if (frame > 270 && frame <= 1500 && !m_debugPlatformerRestarted) {
        // The door restarts the level after 3 s of game time, however many frames that is.
        const bool restarted = counts() == "score 0 coins 16 slimes 3" && playerX() < 5.0;
        if (restarted || frame == 1500) {
            check(restarted, std::format("platformer: then the level restarts ({:.1f}, {})", playerX(), counts()));
            m_debugPlatformerRestarted = true;
            endCheck();
        }
    }
}

// --debug-sample: Meadow Dash (samples/MeadowDash, D-192), the Lua project tools/samples/export_sample.py writes.
// Play starts at the menu; Enter presses its focused New Game, which fades to level 1 and adds the HUD; D runs the
// hero right; Escape pauses and resumes; Stop brings back the menu scene. Steps wait on Play time, not frames: a
// hidden window can run hundreds of frames a second.
void EditorApp::debugSample(u64 frame) {
    auto key = [this](platform::Key k, bool down) { // handled at the start of the next frame (UI keys need the edge)
        platform::Event e;
        e.type = down ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        e.key = k;
        m_debugEvents.push_back(e);
    };
    auto lua = [this](const std::string& code) {
        std::string out;
        m_ctx.runLua(code, out);
        return out;
    };
    auto has = [this](std::string_view name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return true;
        return false;
    };
    const auto next = [&](int step) {
        m_debugSampleStep = step;
        m_debugSampleSince = m_playSeconds;
    };
    const double waited = m_playSeconds - m_debugSampleSince;
    if (frame > 20000 && m_debugSampleStep < 100) {
        check(false, std::format("sample: still at step {} after 20000 frames", m_debugSampleStep));
        m_debugSampleStep = 100;
        endCheck();
        return;
    }
    switch (m_debugSampleStep) {
    case 0:
        if (frame < 5) return;
        check(has("Main Menu") && !has("Player"), "sample: the project opens on the menu scene");
        play();
        next(1);
        return;
    case 1:
        if (waited < 0.5) return;
        check(lua("return ui.find('Continue').active") == "false",
              "sample: with no save, the menu hides Continue (" + lua("return ui.find('Continue').active") + ")");
        key(platform::Key::Enter, true); // New Game is the menu's first selected button
        next(2);
        return;
    case 2:
        key(platform::Key::Enter, false);
        next(3);
        return;
    case 3: {
        const bool started = lua("return scene.current()") == "Scenes/Level1.scene" && lua("return scene.find('Player') ~= nil") == "true";
        if (!started && waited < 10.0) return;
        check(started, "sample: Enter on New Game loads level 1 (" + lua("return scene.current()") + ")");
        check(lua("return scene.is_loaded('Scenes/Hud.scene')") == "true", "sample: level 1 adds the HUD scene");
        m_debugSampleX = std::strtod(lua("return scene.find('Player').position.x").c_str(), nullptr);
        key(platform::Key::D, true);
        next(4);
        return;
    }
    case 4: {
        if (waited < 1.0) return;
        key(platform::Key::D, false);
        const double x = std::strtod(lua("return scene.find('Player').position.x").c_str(), nullptr);
        // The hero runs at 6 units a second; at least half of that, allowing for the start.
        check(x - m_debugSampleX >= 3.0 * waited,
              std::format("sample: D runs the hero right (x {:.1f} -> {:.1f} in {:.2f} s)", m_debugSampleX, x, waited));
        // The HUD scene starts the frame after the level adds it; by now it shows the score.
        check(lua("return ui.text('Score'):match('^Score: %d+$') ~= nil") == "true",
              "sample: the HUD shows the score (" + lua("return ui.text('Score')") + ")");
        key(platform::Key::Escape, true);
        next(5);
        return;
    }
    case 5:
        key(platform::Key::Escape, false);
        next(6);
        return;
    case 6:
        if (waited < 0.2) return;
        check(lua("return game.paused()") == "true" && lua("return ui.find('Pause Menu').active") == "true",
              "sample: Escape pauses and shows the pause menu");
        key(platform::Key::Escape, true);
        next(7);
        return;
    case 7:
        key(platform::Key::Escape, false);
        next(8);
        return;
    case 8:
        if (waited < 0.2) return;
        check(lua("return game.paused()") == "false" && lua("return ui.find('Pause Menu').active") == "false",
              "sample: Escape again resumes");
        stop();
        next(9);
        return;
    case 9:
        check(!m_ctx.playing && has("Main Menu") && !has("Player"), "sample: Stop brings back the menu scene");
        m_debugSampleStep = 100;
        endCheck();
        return;
    default: return;
    }
}

void EditorApp::logDockSizes() const {
    for (auto& p : m_panels) {
        ImGuiWindow* w = ImGui::FindWindowByName(p->windowId().c_str());
        if (!w || !w->DockNode || !p->open) continue;
        const SizeLimits l = p->sizeLimits();
        const ImVec2 s = w->DockNode->Size;
        auto fmt = [](float v) { return v >= FLT_MAX ? std::string("inf") : std::format("{:.0f}", v); };
        log::info("dock size {:<10} {:>5.0f} x {:<5.0f} (min {:.0f} x {:.0f}, max {} x {})", p->id(), s.x, s.y, l.min.x,
                  l.min.y, fmt(l.max.x), fmt(l.max.y));
    }
    log::info("window minimum {} x {}", m_minWindowW, m_minWindowH);
}

// --debug-dock-sizes: after the panels were pushed far past their limits, each docked panel is within them (a pixel
// of rounding allowed).
void EditorApp::checkDockSizes() {
    for (auto& p : m_panels) {
        ImGuiWindow* w = ImGui::FindWindowByName(p->windowId().c_str());
        if (!w || !w->DockNode || !p->open) continue;
        const SizeLimits l = p->sizeLimits();
        const ImVec2 s = w->DockNode->Size;
        const bool within = s.x >= l.min.x - 1.0f && s.y >= l.min.y - 1.0f && s.x <= l.max.x + 1.0f && s.y <= l.max.y + 1.0f;
        check(within, std::format("dock-sizes: {} stays within its limits ({:.0f} x {:.0f})", p->id(), s.x, s.y));
    }
}

void EditorApp::updateWindowMinimumSize(ImVec2 dockMin) {
    const ThemeMetrics& m = metrics();
    // The top bar needs ~760 pt in its narrow form; the dock tree needs its panels' minimums.
    const float w = ImMax(760.0f, dockMin.x + m.windowPadding * 2.0f);
    const float h = ImMax(520.0f, dockMin.y + m.topBarHeight + m.statusBarHeight + m.panelGap * 0.5f + m.windowPadding);
    // In window points: the UI scale (Preferences > General) makes one UI unit that many points (D-158). Without
    // it, at UI scale 2 the window could be half the size its panels need, and their contents overlapped.
    const float scale = m_prefs.uiScale;
    const auto wi = static_cast<i32>(std::ceil(w * scale));
    const auto hi = static_cast<i32>(std::ceil(h * scale));
    if (wi == m_minWindowW && hi == m_minWindowH) return;
    m_minWindowW = wi;
    m_minWindowH = hi;
    m_window->setMinimumSize(wi, hi);
}

void EditorApp::drawDockSpace() {
    ++m_dockFrames;
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 pos{vp->WorkPos.x + m.windowPadding, vp->WorkPos.y + m.panelGap * 0.5f};
    const ImVec2 size{vp->WorkSize.x - m.windowPadding * 2.0f, vp->WorkSize.y - m.panelGap * 0.5f - m.windowPadding};
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("##DockHost", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar(3);

    const ImGuiID dockspace = ImGui::GetID("MainDockSpace");
    m_dockspace = dockspace;
    if (!m_layoutBuilt && ImGui::DockBuilderGetNode(dockspace) == nullptr && m_pendingLayout.empty())
        m_pendingLayout = m_currentLayout; // first run (no saved ini): build the current preset
    else if (!m_layoutBuilt && m_pendingLayout.empty() && !m_pendingLayoutData)
        m_reselectSavedTabs = true; // started from the saved ini: see below
    if (!m_pendingLayout.empty() || m_pendingLayoutData) {
        std::optional<Layout> layout = m_pendingLayoutData ? std::move(m_pendingLayoutData) : m_layoutStore.load(m_pendingLayout);
        const bool temporary = m_pendingLayoutData.has_value() || m_pendingLayout.empty();
        m_pendingLayoutData.reset();
        if (!layout) {
            log::warn("Layout '{}' not found; using Default", m_pendingLayout);
            layout = builtinLayout("Default");
        }
        for (auto& p : m_panels) {
            p->open = std::find(layout->closed.begin(), layout->closed.end(), p->id()) == layout->closed.end();
            // The UI workspace's panels (polish 3.13), the Animator, the Profiler and the Sprite Slicer only where a layout gives them a
            // place: one saved before they existed would otherwise get them in the viewport.
            const std::string_view id = p->id();
            if ((id.starts_with("Ext.") || id == "UiElements" || id == "AddElement" || id == "Animator" || id == "Profiler" ||
                 id == "Network" || id == "SpriteSlicer" || id == "SourceControl" || id == "Packages" || id == "MaterialGraph" || id == "Behavior" || id == "Flow" || id == "Code") &&
                !layoutHasPanel(*layout, p->id()))
                p->open = false;
        }
        applyLayout(*layout, dockspace, size, panelIds());
        m_undock.clear();
        for (const FloatingLayout& f : layout->floating)
            if (f.single()) m_undock.push_back({f.root.panels.front(), {vp->Pos.x + f.pos.x, vp->Pos.y + f.pos.y}, f.size});
        if (m_options.debugFloating) {
            // Floating chrome check: Assets + Profiler in a floating node, Hierarchy alone in another.
            const ImVec2 o = ImGui::GetMainViewport()->Pos;
            const ImGuiID floating = ImGui::DockBuilderAddNode(0, ImGuiDockNodeFlags_None);
            ImGui::DockBuilderSetNodePos(floating, {o.x + 420.0f, o.y + 240.0f});
            ImGui::DockBuilderSetNodeSize(floating, {420.0f, 320.0f});
            ImGui::DockBuilderDockWindow("###Assets", floating);
            ImGui::DockBuilderDockWindow("###Console", floating);
            ImGui::DockBuilderFinish(floating);
            const ImGuiID lone = ImGui::DockBuilderAddNode(0, ImGuiDockNodeFlags_None);
            ImGui::DockBuilderSetNodePos(lone, {o.x + 80.0f, o.y + 180.0f});
            ImGui::DockBuilderSetNodeSize(lone, {280.0f, 360.0f});
            ImGui::DockBuilderDockWindow("###Hierarchy", lone);
            ImGui::DockBuilderFinish(lone);
        }
        if (!temporary) {
            m_currentLayout = layout->name;
            m_fullscreenRestore.reset(); // a chosen layout ends Fullscreen Panel / Focus Mode
            m_fullscreenPanel.clear();
            m_focusMode = false;
        }
        for (auto& h : m_hiddenPanels) h.clear();
        m_focusPanels = selectedPanels(*layout);
        m_assignHiddenPanels = true;
        m_focusFrames = 2;
        m_pendingLayout.clear();
        saveSettings();
    }
    if (!m_options.openFiles.empty() && m_project) {
        for (const std::string& file : m_options.openFiles) {
            const std::string graph = file.ends_with(".flow") ? m_assets.assetPath(m_project->root / file) : std::string();
            if (!graph.empty()) openFlow(graph, 0);
            else if (!openCode(m_project->root / file)) log::error("Can't open {}", file);
        }
        m_options.openFiles.clear();
    }
    m_layoutBuilt = true;

    // Per-panel min/max sizes (Dear ImGui docking has neither per window).
    const ImVec2 dockMin = applyDockConstraints(dockspace, [this](const ImGuiWindow* w) {
        const char* hash = w ? std::strstr(w->Name, "###") : nullptr;
        for (auto& p : m_panels)
            if (hash && std::strcmp(hash + 3, p->id()) == 0) return p->sizeLimits();
        return SizeLimits{};
    });
    updateWindowMinimumSize(dockMin);

    pushDockChromeStyle();
    ImGui::PushStyleColor(ImGuiCol_WindowBg, colors().bgWindow.u32()); // splitter background
    // ImGui fills a hovered / dragged splitter's whole gap; DockChrome draws a thin bar instead (D-073).
    ImGui::PushStyleColor(ImGuiCol_Separator, 0);
    ImGui::PushStyleColor(ImGuiCol_SeparatorHovered, 0);
    ImGui::PushStyleColor(ImGuiCol_SeparatorActive, 0);
    ImGui::DockSpace(dockspace, {0.0f, 0.0f}, ImGuiDockNodeFlags_NoWindowMenuButton | ImGuiDockNodeFlags_NoCloseButton);
    ImGui::PopStyleColor(3);
    if (m_assignHiddenPanels) { // node positions are known once DockSpace() laid the tree out
        assignHiddenPanels();
        m_assignHiddenPanels = false;
    }
    ImGui::PopStyleColor();
    popDockChromeStyle();

    ImGui::End();

    // Every panel's content draws with compact, VS Code-like metrics (D-076, D-079): smaller rows, inputs and
    // text; ImGui's own widgets follow through the font, frame padding and spacing pushed here. The dock chrome
    // (tabs, headers) and the top and status bars keep their own sizes.
    // A layout saved before the Assist panel existed has no place for it: it joins the Inspector's tabs. This has
    // to come from the saved settings, before the windows first exist.
    if (!ImGui::FindWindowByName("###Assist") && !ImGui::FindWindowSettingsByID(ImHashStr("###Assist")))
        if (const ImGuiWindowSettings* inspector = ImGui::FindWindowSettingsByID(ImHashStr("###Inspector"));
            inspector && inspector->DockId)
            ImGui::DockBuilderDockWindow("###Assist", inspector->DockId);
    // And the UI Designer (D-105), next to the Game view.
    if (!ImGui::FindWindowByName("###UiDesigner") && !ImGui::FindWindowSettingsByID(ImHashStr("###UiDesigner")))
        if (const ImGuiWindowSettings* game = ImGui::FindWindowSettingsByID(ImHashStr("###Game")); game && game->DockId)
            ImGui::DockBuilderDockWindow("###UiDesigner", game->DockId);
    for (auto& p : m_panels) // an extension's panel starts beside the Inspector (D-407)
        if (p->open && std::string_view(p->id()).starts_with("Ext.") && !ImGui::FindWindowByName(p->windowId().c_str()) &&
            !ImGui::FindWindowSettingsByID(ImHashStr(p->windowId().c_str())))
            if (const ImGuiWindow* inspector = ImGui::FindWindowByName("###Inspector"); inspector && inspector->DockId)
                ImGui::DockBuilderDockWindow(p->windowId().c_str(), inspector->DockId);
    for (auto& p : m_panels) {
        if (!p->open) continue;
        if (const auto u = std::ranges::find(m_undock, p->id(), &Undock::panel); u != m_undock.end()) {
            ImGui::SetNextWindowDockID(0, ImGuiCond_Always);
            ImGui::SetNextWindowPos(u->pos, ImGuiCond_Always);
            ImGui::SetNextWindowSize(u->size, ImGuiCond_Always);
            m_undock.erase(u);
        }
        if (p->begin(m_ctx.panelWindows)) {
            const ScopedMetrics compact(compactMetrics());
            const ThemeMetrics& cm = metrics();
            ImGui::PushFont(fonts().regular, cm.fontUi);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {7.0f, (cm.inputHeight - cm.fontUi) * 0.5f});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.0f, 4.0f});
            p->draw(m_ctx);
            ImGui::PopStyleVar(2);
            ImGui::PopFont();
        }
        p->end();
    }

    updateUiWorkspace();

    // Chrome after all panels began, so floating dock hosts exist this frame.
    std::vector<Panel*> raw;
    for (auto& p : m_panels) raw.push_back(p.get());
    const DockChromeResult chrome = drawDockChrome(dockspace, raw, m_ctx);
    rememberDocks();
    const Panel* menuFor = chrome.menu;
    for (auto& p : m_panels)
        if (p->takeMenuRequest()) menuFor = p.get();
    // A menu opens over the window that it's begun in, so it's begun in the one that was clicked: from the main one it
    // would be behind a panel's own.
    if (menuFor || chrome.addTabClicked) {
        const ImGuiWindow* clicked = GImGui->HoveredWindow ? GImGui->HoveredWindow->RootWindowDockTree : nullptr;
        m_tabMenuIn = clicked && clicked->ViewportOwned ? clicked->ID : 0;
    }
    if (menuFor) m_tabMenu = menuFor->id();
    const ImGuiWindow* in = m_tabMenuIn ? ImGui::FindWindowByID(m_tabMenuIn) : nullptr;
    if (in && !in->Active) in = nullptr;
    if (in) ImGui::Begin(in->Name);
    if (menuFor) ImGui::OpenPopup("##TabMenu"); // at the mouse: it was right-clicked
    if (chrome.addTabClicked) ImGui::OpenPopup("##AddTab");
    drawTabMenu();
    if (ui::beginPopup("##AddTab")) {
        bool any = false;
        for (auto& p : m_panels) {
            if (p->open) continue;
            any = true;
            if (ui::menuItem(p->title())) {
                p->open = true;
                if (ImGuiDockNode* center = ImGui::DockBuilderGetCentralNode(dockspace))
                    ImGui::SetWindowDock(ImGui::FindWindowByName(p->windowId().c_str()), center->ID, ImGuiCond_Always);
            }
        }
        if (!any) ui::menuItem("All panels are open", nullptr, false, false);
        ui::endPopup();
    }
    if (in) ImGui::End();
    // Newly created windows grab focus; select the default tabs explicitly.
    // Started from the saved ini, ImGui selects the tabs it saved, then gives each new window the focus as it appears;
    // the last panel made (Assist) kept it, and its tab bar then selected it over the saved tab (D-156). Once the dock
    // chrome has seen the saved selection (frame 2; the focus takes the tab from frame 3), those tabs are focused
    // again, the way an applied layout's are. Only the viewport starts over: with the Scene view, whatever showed last (D-389).
    if (m_reselectSavedTabs && m_dockFrames >= 2) {
        m_reselectSavedTabs = false;
        m_focusPanels = selectedTabs();
        const ImGuiWindow* view = ImGui::FindWindowByName("###Scene");
        if (view && view->DockId && m_sceneView->open && m_currentLayout != "UI") {
            std::erase_if(m_focusPanels, [&](const std::string& id) {
                const ImGuiWindow* w = ImGui::FindWindowByName(("###" + id).c_str());
                return w && w->DockId == view->DockId;
            });
            m_focusPanels.emplace_back("Scene");
        }
        m_focusFrames = 2;
    }
    if (m_focusFrames > 0) {
        --m_focusFrames;
        for (const std::string& id : m_focusPanels) {
            const std::string name = "###" + id;
            ImGui::SetWindowFocus(name.c_str());
            const ImGuiWindow* w = ImGui::FindWindowByName(name.c_str());
            if (w && w->DockNode && w->DockNode->TabBar) w->DockNode->TabBar->NextScrollToTabId = w->TabId; // its tab may be scrolled away (D-345)
        }
    }
}

// --- Panels in windows of their own (D-241) -----------------------------------------------------

namespace {
// The dock node a panel is in when that's in the main window; null when it's closed or undocked.
ImGuiDockNode* mainDockOf(const Panel& p, ImGuiID dockspace) {
    const ImGuiWindow* w = ImGui::FindWindowByName(p.windowId().c_str());
    ImGuiDockNode* node = w ? w->DockNode : nullptr;
    return node && ImGui::DockNodeGetRootNode(node)->ID == dockspace ? node : nullptr;
}
} // namespace

void EditorApp::rememberDocks() {
    for (auto& p : m_panels) {
        const ImGuiDockNode* node = p->open ? mainDockOf(*p, m_dockspace) : nullptr;
        if (!node) continue;
        DockedAt& at = m_dockedAt[p->id()];
        at.node = node->ID;
        at.area = panelArea(*p);
        at.size = node->Size;
        at.beside.clear();
        for (auto& other : m_panels)
            if (other != p && other->open && mainDockOf(*other, m_dockspace) == node) at.beside.push_back(other->id());
    }
}

void EditorApp::undockPanel(const std::string& id) {
    for (auto& p : m_panels) {
        if (p->id() != id) continue;
        const ImGuiDockNode* node = mainDockOf(*p, m_dockspace);
        if (!node) return; // it's out already
        // As large as it was, a little down and to the right, so it's clear that it came off.
        const SizeLimits l = p->sizeLimits();
        const ImVec2 size{std::clamp(node->Size.x, l.min.x, l.max.x), std::clamp(node->Size.y, l.min.y, l.max.y)};
        m_undock.push_back({id, {node->Pos.x + 36.0f, node->Pos.y + 36.0f}, size});
    }
}

void EditorApp::openFloatingPanel(const std::string& id, ImVec2 topRight, ImVec2 size) {
    for (auto& p : m_panels) {
        if (p->id() != id) continue;
        if (!p->open || mainDockOf(*p, m_dockspace)) { // else it's out already, and comes to the front
            const SizeLimits l = p->sizeLimits();
            size = {std::clamp(size.x, l.min.x, l.max.x), std::clamp(size.y, l.min.y, l.max.y)};
            m_undock.push_back({id, {topRight.x - size.x, topRight.y}, size});
        }
    }
    showPanel(id);
}

void EditorApp::dockPanel(const std::string& id) {
    const auto inMain = [this](ImGuiID node) {
        ImGuiDockNode* n = node ? ImGui::DockBuilderGetNode(node) : nullptr;
        return n && ImGui::DockNodeGetRootNode(n)->ID == m_dockspace ? n : nullptr;
    };
    // Where it was; if that place went with it, beside a panel it shared one with; else on the same side of the viewport, as
    // large as before; else with the viewport.
    const DockedAt at = m_dockedAt[id];
    const ImGuiDockNode* node = inMain(at.node);
    for (const std::string& other : at.beside)
        for (auto& p : m_panels)
            if (!node && p->open && p->id() == other) node = mainDockOf(*p, m_dockspace);
    ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(m_dockspace);
    ImGuiWindow* w = ImGui::FindWindowByName(("###" + id).c_str());
    if (!w || !central) return;
    ImGuiDockNode* whole = ImGui::DockBuilderGetNode(m_dockspace);
    if (!node && at.area >= 0 && whole && whole->HostWindow) { // as dropping it on that edge does
        const bool below = at.area == 1; // under the viewport; the others are as high as the window
        const float share = below ? at.size.y / ImMax(central->Size.y, 1.0f) : at.size.x / ImMax(whole->Size.x, 1.0f);
        const ImGuiDir side = below ? ImGuiDir_Down : at.area == 0 ? ImGuiDir_Left : ImGuiDir_Right;
        const float part = ImClamp(share, 0.1f, 0.6f);
        ImGui::DockContextQueueDock(ImGui::GetCurrentContext(), whole->HostWindow, below ? central : whole, w, side,
                                    side == ImGuiDir_Left ? part : 1.0f - part, !below); // the ratio is the left or upper one's
    } else {
        ImGui::SetWindowDock(w, node ? node->ID : central->ID, ImGuiCond_Always);
    }
    showPanel(id);
}

void EditorApp::drawTabMenu() {
    if (!ui::beginPopup("##TabMenu")) return;
    for (auto& p : m_panels) {
        if (p->id() != m_tabMenu) continue;
        if (!mainDockOf(*p, m_dockspace)) {
            if (ui::menuItem("Dock")) dockPanel(p->id());
        } else if (ui::menuItem(m_ctx.panelWindows ? "Open in Its Own Window" : "Undock")) {
            undockPanel(p->id());
        }
        ui::debugRect("tab-menu.dock");
        ui::menuSeparator();
        if (ui::menuItem("Close")) p->open = false;
    }
    ui::endPopup();
}

// --debug-console: a Lua error and a C# compiler error appear as located rows; clicking the Lua row
// "opens" its file (recorded instead of starting an editor); a plain row isn't a link. Then the mouse
// rests on the C# row for the screenshot (hover, tooltip).
void EditorApp::debugConsole(u64 frame) {
    ImGuiIO& io = ImGui::GetIO();
    const auto rowFor = [this](std::string_view file) -> const ConsolePanel::LinkRow* {
        for (const ConsolePanel::LinkRow& r : m_consolePanel->linkRows())
            if (r.file == file) return &r;
        return nullptr;
    };
    if (frame == 5) {
        showPanel("Console");
        m_ctx.openDiagnostic = [this](const Diagnostic& d) {
            check(d.file == "Scripts/player.lua" && d.line == 12,
                  std::format("console: clicking the Lua row opens its file at its line ({} line {})", d.file, d.line));
            ++m_debugConsoleOpens;
        };
        expectErrors(2); // the Lua error and the C# compiler error below
        log::info("console: a plain message (not a link)");
        log::scriptError("Scripts/player.lua:12: attempt to call a nil value (field 'jump')");
        const std::string cs = "/Projects/Sandbox/Assets/Scripts/PlayerController.cs(14,9): error CS0103: The name "
                               "'jumpForse' does not exist in the current context [/Projects/Sandbox/Game.csproj]";
        if (std::optional<Diagnostic> d = parseCompilerLine(cs)) log::diagnostic(cs, *d);
    } else if (frame == 9) {
        // Nothing is logged between pointing and clicking: a new line would scroll the rows.
        // Checked at frame 13: a check logs a line too.
        if (const ConsolePanel::LinkRow* r = rowFor("Scripts/player.lua"))
            io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
    } else if (frame == 10) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    } else if (frame == 11) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (frame == 13) {
        check(m_debugConsoleOpens == 1, std::format("console: the Lua error is a link row, opened once by one click ({})",
                                                    m_debugConsoleOpens));
        check(m_consolePanel->linkRows().size() == 2,
              std::format("console: the two errors are links and the plain message isn't ({} link rows)",
                          m_consolePanel->linkRows().size()));
    } else if (frame == 16) {
        const ConsolePanel::LinkRow* r = rowFor("/Projects/Sandbox/Assets/Scripts/PlayerController.cs");
        check(r != nullptr, "console: the C# compiler error is a link row");
        if (r) io.AddMousePosEvent(r->min.x + (r->max.x - r->min.x) * 0.35f, (r->min.y + r->max.y) * 0.5f);
    } else if (frame == 17) {
        endCheck();
    }
}

// --debug-reload (run it on a copy of a project: it writes scripts). Each stage writes a file, waits for
// the asset scan to report it and for the reload event, and logs what arrived:
//   1 a new valid script (edit mode: checked)   2 a syntax error in it (Failed, line 2)
//   3 Play, player.lua edited (Reloaded in its running object)   4 player.lua broken (Failed)
//   5 player.lua restored (Reloaded)   6 Stop, the new script broken again (the status bar keeps the error;
//   the mouse rests on it for the screenshot).
void EditorApp::debugReload(u64 frame) {
    DebugReload& st = m_debugReloadState;
    const auto write = [this](const std::string& asset, const std::string& text) {
        std::ofstream(m_assets.absolutePath(asset), std::ios::binary) << text;
    };
    if (frame == 5) {
        check(m_assets.isOpen(), "reload: a project is open");
        if (!m_assets.isOpen()) {
            endCheck();
            return;
        }
        expectErrors(3); // the three broken saves below
        st.subscription = m_bus.subscribe<ScriptReloadEvent>([&st](const ScriptReloadEvent& e) {
            static const char* names[] = {"Compiling", "Reloaded", "Failed"};
            std::string files;
            for (const std::string& f : e.files) files += (files.empty() ? "" : ", ") + f;
            log::info("reload: {} {} [{}] instances {} errors {}{}", e.language, names[static_cast<int>(e.state)], files,
                      e.instances, e.diagnostics.size(),
                      e.diagnostics.empty() ? std::string() : std::format(" (first at line {})", e.diagnostics[0].line));
            if (e.state != ScriptReloadEvent::State::Compiling) {
                st.results.push_back(std::format("{} {} {}", names[static_cast<int>(e.state)], files, e.instances));
                st.last = e;
                st.done = true;
            }
        });
        if (std::optional<std::string> src = scriptLoader()("Scripts/player.lua")) st.playerSource = *src;
        write("Scripts/reload_probe.lua", "local speed = 4\nfunction on_update(self, dt) end\n");
        st.stage = 1;
        return;
    }
    if (st.stage == 0 || st.stage > 6 || !st.done) return;
    st.done = false;
    switch (st.stage) {
    case 1: write("Scripts/reload_probe.lua", "local speed = 4\nlocal = 5\n"); break;
    case 2:
        play(true);
        write("Scripts/player.lua", st.playerSource + "\n-- edited by --debug-reload\n");
        break;
    case 3: write("Scripts/player.lua", st.playerSource + "\nfunction on_update(self, dt\n"); break;
    case 4: write("Scripts/player.lua", st.playerSource); break;
    case 5:
        stop();
        write("Scripts/reload_probe.lua", "local speed = 4\nlocal = 6\n");
        break;
    case 6: {
        // Each save, in order: what arrived (Reloaded / Failed, the file, the objects running it).
        const std::vector<std::string> expected = {
            "Reloaded Scripts/reload_probe.lua 0", // 1 a new script, checked in edit mode
            "Failed Scripts/reload_probe.lua 0",   // 2 broken
            "Reloaded Scripts/player.lua 1",       // 3 edited in Play: reloaded in the running Player
            "Failed Scripts/player.lua 1",         // 4 broken in Play: the Player keeps running the old code
            "Reloaded Scripts/player.lua 1",       // 5 fixed
            "Failed Scripts/reload_probe.lua 0",   // 6 broken after Stop
        };
        std::string got;
        for (const std::string& r : st.results) got += (got.empty() ? "" : " | ") + r;
        check(st.results == expected, "reload: each save reloads or fails as it should (" + got + ")");
        check(st.last.diagnostics.size() == 1 && st.last.diagnostics[0].line == 2,
              "reload: a syntax error is reported at its line");
        check(m_hasReloadStatus && m_reloadStatus.state == ScriptReloadEvent::State::Failed,
              "reload: the status bar keeps showing the error");
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::GetIO().AddMousePosEvent(vp->Pos.x + 520.0f, vp->Pos.y + vp->Size.y - metrics().statusBarHeight * 0.5f);
        break;
    }
    default: break;
    }
    if (st.stage == 6) endCheck();
    ++st.stage;
}

// --- Live shader reload (TODO 4.4, D-277) ------------------------------------------------------

void EditorApp::pollShaders() {
    std::optional<ShaderReload::Result> r = m_shaderReload.poll();
    if (!r) return;
    std::string names;
    for (const std::string& m : r->modules) names += (names.empty() ? "" : ", ") + m + ".slang";
    if (!r->ok) {
        log::error("Shaders: {} didn't compile, so the old version stays\n{}", names, r->errors);
        return;
    }
    const auto began = std::chrono::steady_clock::now();
    const std::string& target = m_shaderReload.setup().target;
    std::map<std::string, std::vector<u8>> before;
    for (auto& [module, code] : r->code) {
        before[module] = shaders::replacement(module, target);
        shaders::replace(module, target, std::move(code));
    }
    std::vector<render::Renderer*> renderers;
    for (render::Renderer* each : {&m_renderer, &m_gameRenderer, &m_uiRenderer, &m_modelThumbRenderer})
        if (each->pipelineStatus().second > 0) renderers.push_back(each); // the ones in use
    for (render::Renderer* each : m_cameraPictures.renderers()) renderers.push_back(each);
    usize made = 0;
    while (made < renderers.size() && renderers[made]->reloadShaders()) ++made;
    if (made < renderers.size()) { // back to the code before, in the ones already made again
        for (auto& [module, code] : before) shaders::replace(module, target, std::move(code));
        for (usize i = 0; i < made; ++i) renderers[i]->reloadShaders();
        log::error("Shaders: {} compiled, but its pipelines couldn't be made, so the old version stays", names);
        return;
    }
    const f64 seconds = r->seconds + std::chrono::duration<f64>(std::chrono::steady_clock::now() - began).count();
    log::info("Shaders: {} reloaded in {:.2f} s", names, seconds);
}

// --- Time travel (TODO 4.2, D-284) ----------------------------------------------------------------

// "Look back", a track of the recorded seconds with a knob to drag, how far back it is, and Back to now. Left and right
// arrows step a frame (with Shift, ten).
void EditorApp::drawTimeTravel(ImVec2 from, ImVec2 to) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = (from.y + to.y) * 0.5f, fs = m.fontUi + 0.5f;
    const usize last = m_recorder.frames() - 1;
    usize at = m_recorder.showing() ? m_recorder.shown() : last;
    const char* label = "Look back";
    const ImVec2 ls = ui::textSize(fonts().regular, fs, label);
    ui::drawText(dl, fonts().regular, fs, {from.x, IM_ROUND(cy - ls.y * 0.5f)}, c.textPrimary.u32(), label);
    const std::string back = at == last ? std::string("now") : std::format("-{:.2f} s", m_recorder.timeOf(last) - m_recorder.timeOf(at));
    const char* now = "Back to now";
    const ImVec2 ns = ui::textSize(fonts().semibold, fs, now), bs = ui::textSize(fonts().regular, fs, "-00.00 s");
    const float x0 = from.x + ls.x + 12.0f, x1 = std::max(x0 + 80.0f, to.x - ns.x - bs.x - 36.0f);
    // The track: the recorded seconds, the shown moment as a knob.
    ImGui::SetCursorScreenPos({x0 - 6.0f, from.y});
    ImGui::InvisibleButton("##timetravel", {x1 - x0 + 12.0f, to.y - from.y});
    ui::debugRect("time-travel");
    const auto frameAt = [&](float x) { return static_cast<usize>(std::lround(std::clamp((x - x0) / (x1 - x0), 0.0f, 1.0f) * static_cast<float>(last))); };
    usize want = at;
    if (ImGui::IsItemActive()) want = frameAt(ImGui::GetIO().MousePos.x);
    if (!ImGui::GetIO().WantTextInput) {
        const usize stepBy = ImGui::GetIO().KeyShift ? 10 : 1;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) want = at > stepBy ? at - stepBy : 0;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) want = std::min(last, at + stepBy);
    }
    dl->AddRectFilled({x0, cy - 2.0f}, {x1, cy + 2.0f}, c.borderControl.u32(), 2.0f);
    const float kx = x0 + (x1 - x0) * static_cast<float>(at) / static_cast<float>(last);
    dl->AddRectFilled({x0, cy - 2.0f}, {kx, cy + 2.0f}, c.playTint.u32(), 2.0f);
    dl->AddCircleFilled({kx, cy}, ImGui::IsItemHovered() || ImGui::IsItemActive() ? 7.0f : 6.0f, c.playTint.u32());
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
        ImGui::SetTooltip("Drag back through the last %.1f s: the scene shows as it was. Arrows step a frame. Resume goes on from now.", m_recorder.timeOf(last) - m_recorder.timeOf(0));
    ui::drawText(dl, fonts().regular, fs, {x1 + 12.0f, IM_ROUND(cy - bs.y * 0.5f)}, c.textSecondary.u32(), back);
    // Back to now.
    ImGui::SetCursorScreenPos({x1 + 12.0f + bs.x + 12.0f, IM_ROUND(cy - ns.y * 0.5f)});
    if (ImGui::InvisibleButton("##now", ns)) want = last;
    ui::debugRect("time-travel-now");
    ui::drawText(dl, fonts().semibold, fs, ImGui::GetItemRectMin(), (m_recorder.showing() ? c.playTint : c.textMuted).u32(), now);
    if (want != at) {
        if (want == last) backToPresent();
        else m_recorder.show(m_scene, want);
    }
}

// The selected object's path over the recording, while paused: where it was each frame, and where it is in the frame shown.
void EditorApp::updateTrail() {
    m_trail.clear();
    if (!m_ctx.playing || !m_ctx.paused || m_recorder.frames() < 2 || m_ctx.selected == scene::kNoEntity || !m_scene.exists(m_ctx.selected)) return;
    const std::vector<math::vec3> local = m_recorder.trail(m_scene.guid(m_ctx.selected));
    if (local.size() < 2) return;
    const scene::EntityId parent = m_scene.parent(m_ctx.selected);
    const math::mat4 toWorld = parent != scene::kNoEntity ? m_scene.worldMatrix(parent) : math::mat4{};
    const math::vec4 color(colors().playTint.vec4().x, colors().playTint.vec4().y, colors().playTint.vec4().z, 0.9f);
    constexpr double kAlways = 1e30;
    math::vec3 before = math::transformPoint(toWorld, local.front());
    for (usize i = 1; i < local.size(); ++i) {
        const math::vec3 p = math::transformPoint(toWorld, local[i]);
        m_trail.line(before, p, color, kAlways, true);
        before = p;
    }
    const math::vec3 here = m_scene.worldMatrix(m_ctx.selected).cols[3].xyz();
    if (m_ctx.is2D()) m_trail.circle(here, 0.15f, color, kAlways);
    else m_trail.sphere(here, 0.15f, color, kAlways, true);
}

} // namespace ayana::editor
