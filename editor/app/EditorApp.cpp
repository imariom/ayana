#include "EditorApp.h"

#include "../panels/AssetsPanel.h"
#include "../panels/ConsolePanel.h"
#include "../panels/HierarchyPanel.h"
#include "../panels/InspectorPanel.h"
#include "../panels/SceneViewPanel.h"
#include "../panels/TilePalettePanel.h"
#include "DockChrome.h"
#include "DockConstraints.h"
#include "Fonts.h"
#include "Icons.h"
#include "SystemInfo.h"
#include "Widgets.h"

#include <ayana/core/Backends.h>
#include <ayana/core/Log.h>
#include <ayana/core/Profile.h>

#include <imgui_internal.h>

#include <array>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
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
        else if (a == "--theme") o.theme = std::string_view(next()) == "light" ? ThemeMode::Light : ThemeMode::Dark;
        else if (a == "--default-layout") o.defaultLayout = true;
        else if (a == "--debug-floating") o.debugFloating = true;
        else if (a == "--debug-chrome") o.debugChromePath = next();
        else if (a == "--debug-click-search") o.debugClickSearch = true;
        else if (a == "--no-native-menus") o.nativeMenus = false;
        else if (a == "--debug-dock-sizes") o.debugDockSizes = true;
        else if (a == "--debug-drag-splitter") o.debugDragSplitter = true;
        else if (a == "--debug-play") o.debugPlay = true;
        else if (a == "--play") o.play = true;
        else if (a == "--mute") o.mute = true;
        else if (a == "--debug-edit") o.debugEdit = true;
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
    if (!o.screenshotPath.empty()) {
        if (o.maxFrames == 0) o.maxFrames = 90;
        o.defaultLayout = true; // deterministic output
    }
    return o;
}

// --- Lifecycle -------------------------------------------------------------------------

EditorApp::EditorApp(EditorOptions options) : m_options(std::move(options)), m_scene(scene::Scene::makeDefault()) {}

EditorApp::~EditorApp() {
    if (m_device) m_device->waitIdle();
    if (m_sceneView) m_sceneView->releaseTarget(m_ctx);
    for (rhi::TextureHandle* t : {&m_ctx.thumbnailCube, &m_ctx.thumbnailSphere, &m_ctx.thumbnailMaterial})
        if (*t && m_device) m_device->destroy(*t);
    m_panels.clear();
    m_scripts.shutdown();
    m_consoleLua.shutdown();
    m_audio.shutdown();
    m_models.shutdown();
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
    registerAllBackends();
    log::info("Ayana Editor {}", versionString());

    m_platform = platform::createPlatform();
    const rhi::BackendInfo* backend = rhi::findBackend();
    if (!m_platform || !backend) return false;

    platform::WindowDesc wd;
    wd.title = "Ayana Editor";
    wd.width = m_options.width > 0 ? m_options.width : 1440;
    wd.height = m_options.height > 0 ? m_options.height : 900;
    wd.maximized = m_options.screenshotPath.empty() && m_options.width == 0;
    wd.surface = backend->surface;
    m_window = m_platform->createWindow(wd);
    if (!m_window) return false;

    m_device = rhi::createDevice(*backend);
    i32 pw = 0, ph = 0;
    m_window->sizeInPixels(pw, ph);
    m_swapchain = m_device->createSwapchain(
        {m_window->nativeSurface(), static_cast<u32>(pw), static_cast<u32>(ph), rhi::Format::BGRA8Unorm, true});
    if (!m_swapchain) return false;
    if (!m_renderer.init(*m_device, rhi::Format::BGRA8Unorm)) return false;

    m_scene.applyMainCamera(m_camera);
    openProject();

    // --- Dear ImGui ---
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDockingTransparentPayload = true;
    m_settingsDir = userSettingsDir();
    m_iniPath = m_settingsDir + "editor-layout.ini";
    io.IniFilename = m_options.defaultLayout ? nullptr : m_iniPath.c_str();
    loadSettings();
    if (m_options.theme) setTheme(*m_options.theme);
    else setTheme(theme().mode);
    loadFonts();

    m_imgui = ImGuiBackend::create(*m_platform, *m_window, *m_device);
    if (!m_imgui) return false;

    // --- Context & panels ---
    m_ctx.scene = &m_scene;
    m_ctx.commands = &m_commands;
    m_ctx.createMenu = [this](bool asChild) { return createMenuItems(asChild); };
    m_ctx.frameSelected = [this] { frameSelected(); };
    m_ctx.runLua = [this](const std::string& source, std::string& out) {
        scripting::ScriptSystem& vm = m_ctx.playing ? m_scripts : m_consoleLua;
        if (!vm.initialized()) m_consoleLua.init(m_scene, nullptr, nullptr, scriptLoader());
        const scripting::ScriptSystem::Result r = vm.execute(source);
        out = r.text;
        if (!m_ctx.playing) m_commands.markEdit(); // Console Lua may edit the scene: one undo step
        return r.ok;
    };
    m_ctx.createScriptAsset = [this](const std::string& name) { return createScriptAsset(name); };
    m_ctx.device = m_device.get();
    m_ctx.renderer = &m_renderer;
    m_ctx.camera = &m_camera;
    m_ctx.fly = &m_fly;
    m_ctx.camera2D = &m_camera2D;
    m_ctx.pan2D = &m_pan2D;
    m_camera2D.position = {0.0f, 1.5f};
    m_ctx.dimension = m_options.start2D ? 1 : 0;
    m_ctx.input = &m_input;
    m_ctx.timer = &m_timer;
    m_ctx.targetLabel = std::format("macOS · {}", rhi::toString(m_device->info().backend));
    m_ctx.setTheme = [this](ThemeMode mode) { applyTheme(mode); };
    m_ctx.resetLayout = [this] { m_resetLayout = true; };
    m_ctx.requestQuit = [this] { m_running = false; };
    for (const scene::Entity& e : m_scene.entities())
        if (e.meshRenderer) {
            m_ctx.selected = e.id; // the first mesh (the demo cube)
            break;
        }

    m_panels.push_back(std::make_unique<HierarchyPanel>());
    auto sceneView = std::make_unique<SceneViewPanel>();
    m_sceneView = sceneView.get();
    m_panels.push_back(std::move(sceneView));
    m_panels.push_back(std::make_unique<PlaceholderPanel>("Game", "Game", icons::kGamepad, "M2 (Play mode)",
                                                         SizeLimits{{360.0f, 260.0f}, {FLT_MAX, FLT_MAX}}));
    m_panels.push_back(std::make_unique<PlaceholderPanel>("Animation", "Animation", icons::kPlay, "M4",
                                                         SizeLimits{{360.0f, 260.0f}, {FLT_MAX, FLT_MAX}}));
    m_panels.push_back(std::make_unique<InspectorPanel>());
    m_panels.push_back(std::make_unique<AssetsPanel>());
    m_panels.push_back(std::make_unique<TilePalettePanel>());
    m_panels.push_back(std::make_unique<ConsolePanel>());
    m_panels.push_back(std::make_unique<PlaceholderPanel>("Profiler", "Profiler", icons::kActivity, "M6",
                                                         SizeLimits{{300.0f, 150.0f}, {FLT_MAX, 640.0f}}));

    // macOS: content under a transparent title bar + native menu bar (like VS Code).
    m_integratedTitle = m_window->setIntegratedTitleBar(metrics().titleBarHeight);
#if defined(__APPLE__)
    m_nativeMenus = m_options.nativeMenus;
#endif
    m_menus = buildMenuModel();
    if (m_nativeMenus) {
        platform::AppMenuInfo app;
        app.about = [this] { showAbout(); };
        app.preferences = [] { log::info("Preferences arrive in M2 (mockup 08)"); };
        m_nativeMenus = m_platform->setNativeMenuBar(m_menus, app);
        if (!m_nativeMenus) m_menus = buildMenuModel();
    }

    log::info("Engine initialized · {} · {}", rhi::toString(m_device->info().backend), m_device->info().adapterName);
    log::info("Loaded {} with {} objects", m_ctx.sceneFile, m_scene.entities().size());
    log::info("Tip: hold the right mouse button in the Scene view and use WASD to fly");
    return true;
}

int EditorApp::run() {
    while (m_running) {
        AYANA_PROFILE_FRAME();
        frame(m_timer.tick());
        const u64 n = m_timer.frameIndex();
        if (m_options.debugClickSearch && n == 20) {
            // Click the middle of the title-bar search field through the OS event path.
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            m_window->postTestClick(vp->Size.x * 0.5f, metrics().titleBarHeight * 0.5f);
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
        if (m_options.maxFrames != 0 && n >= m_options.maxFrames) m_running = false;
    }
    if (m_options.debugClickSearch)
        log::info("debug-click-search: search field {}", m_searchActivated ? "received the click" : "did NOT receive the click");
    if (m_options.debugDockSizes) logDockSizes();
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
    saveSettings();
    return exitCode;
}

// --- Settings --------------------------------------------------------------------------------

void EditorApp::openProject() {
#ifdef AYANA_DEFAULT_PROJECT
    const std::string fallback = AYANA_DEFAULT_PROJECT;
#else
    const std::string fallback;
#endif
    const std::string dir = m_options.projectPath.empty() ? fallback : m_options.projectPath;
    if (dir.empty()) return;
    m_project = assets::openProject(dir);
    if (!m_project) return;
    if (!m_assets.open(m_project->assetsDir())) {
        m_project.reset();
        return;
    }
    m_textures.init(*m_device, m_assets);
    m_models.init(*m_device, m_assets);
    if (!m_audio.initialized() && m_audio.init()) {
        if (m_options.mute || m_options.maxFrames > 0) m_audio.setMasterVolume(0.0f);
        m_ctx.audio = &m_audio;
    }
    m_audio.setAssetRoot(m_project->assetsDir());
    m_ctx.project = &*m_project;
    m_ctx.assets = &m_assets;
    m_ctx.textures = &m_textures;
    m_ctx.models = &m_models;
    m_ctx.projectName = m_project->name;
    m_ctx.assetsFolderRequest = m_options.assetsFolder;
    m_window->setTitle("Ayana Editor - " + m_project->name);
    log::info("Opened project {} ({})", m_project->name, m_project->root.string());
}

void EditorApp::pollAssets(f32 dt) {
    // Rescan the Assets folder twice a second; reload what changed on disk.
    if (!m_assets.isOpen()) return;
    m_assetPollTimer += dt;
    if (m_assetPollTimer < 0.5) return;
    m_assetPollTimer = 0.0;
    const auto changes = m_assets.refresh();
    if (changes.empty()) return;
    for (const assets::AssetChange& c : changes) {
        const char* what = c.kind == assets::AssetChange::Kind::Added      ? "added"
                           : c.kind == assets::AssetChange::Kind::Modified ? "modified"
                                                                           : "removed";
        log::info("Asset {}: {}", what, c.path);
    }
    m_textures.onAssetsChanged(changes);
    m_models.onAssetsChanged(changes);
    for (const assets::AssetChange& c : changes)
        if (c.type == assets::AssetType::Script && c.kind != assets::AssetChange::Kind::Removed) m_scripts.reload(c.path);
        else if (c.type == assets::AssetType::Audio) m_audio.invalidate(c.path);
}

scripting::ScriptSystem::SourceLoader EditorApp::scriptLoader() {
    return [this](const std::string& path) -> std::optional<std::string> {
        if (!m_assets.isOpen()) return std::nullopt;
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
    m_assets.refresh();
    log::info("Created Scripts/{}.lua", name);
    return "Scripts/" + name + ".lua";
}

void EditorApp::loadSettings() {
    std::ifstream f(m_settingsDir + "editor-settings.txt");
    std::string line;
    while (std::getline(f, line)) {
        if (line == "theme=light") setTheme(ThemeMode::Light);
        else if (line == "theme=dark") setTheme(ThemeMode::Dark);
    }
}

void EditorApp::saveSettings() const {
    if (m_settingsDir.empty() || !m_options.screenshotPath.empty()) return;
    std::ofstream f(m_settingsDir + "editor-settings.txt");
    f << "theme=" << toString(theme().mode) << "\n";
}

void EditorApp::applyTheme(ThemeMode mode) {
    setTheme(mode);
    log::info("Theme: {}", toString(mode));
}

// --- Frame -------------------------------------------------------------------------------------

void EditorApp::frame(f32 dt) {
    AYANA_PROFILE_FUNCTION();
    // Input
    m_input.beginFrame();
    m_events.clear();
    if (!m_platform->pollEvents(m_events)) m_running = false;
    const ImGuiIO& io = ImGui::GetIO();
    for (const platform::Event& e : m_events) {
        if (e.type == platform::EventType::WindowCloseRequested) m_running = false;
        const bool isKey = e.type == platform::EventType::KeyDown || e.type == platform::EventType::KeyUp;
        if (isKey && io.WantTextInput && !m_ctx.flying) continue; // typing into a field
        if (m_options.debugClickSearch && e.type == platform::EventType::MouseButtonDown)
            log::info("debug-click-search: mouse down at ({:.0f}, {:.0f})", e.x, e.y);
        m_input.handle(e);
    }

    pollAssets(dt);

    // Simulation
    if (m_ctx.is2D()) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        m_ctx.flying = m_pan2D.update(m_camera2D, m_input, dt, m_ctx.viewportHovered || m_ctx.flying,
                                      {mouse.x - m_ctx.viewportPos.x, mouse.y - m_ctx.viewportPos.y}, m_ctx.viewportSize,
                                      m_ctx.framebufferScale);
    } else {
        m_ctx.flying = m_fly.update(m_camera, m_input, dt, m_ctx.viewportHovered || m_ctx.flying);
    }
    m_window->setRelativeMouseMode(m_ctx.flying && !m_ctx.is2D());
    if (m_options.debugPlay) debugPlay(m_timer.frameIndex());
    if (m_options.play && m_timer.frameIndex() == 2) play();
    // Play mode: scripts, then physics, then trigger/collision callbacks (Step while paused).
    const bool advance = m_ctx.playing && (!m_ctx.paused || m_stepRequested);
    if (advance) {
        const float step = m_stepRequested ? physics::World2D::kFixedStep : dt;
        m_scripts.setInputEnabled(!ImGui::GetIO().WantTextInput);
        m_scripts.update(step);
        m_physics.step(m_scene, step);
        m_scripts.dispatchPhysicsEvents();
    }
    m_stepRequested = false;
    m_pan2D.keyboardPan = !m_ctx.playing;
    m_audio.setPaused(m_ctx.playing && m_ctx.paused);
    m_audio.update();
    if (!m_ctx.playing || !m_ctx.paused) m_scene.update(dt);

    // UI
    m_imgui->newFrame();
    if (m_options.debugDragSplitter) debugDragSplitter(m_timer.frameIndex());
    if (m_options.debugPaint) debugPaint(m_timer.frameIndex());
    if (m_options.debugEdit) debugEdit(m_timer.frameIndex());
    ImGui::NewFrame();
    drawUi();
    m_commands.endFrame();
    ImGui::Render();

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
    for (const scene::Entity& e : m_scene.entities())
        if (e.meshRenderer) mat = e.meshRenderer->material;

    const std::array<std::pair<render::MeshId, rhi::TextureHandle*>, 3> jobs = {{
        {render::MeshId::Cube, &m_ctx.thumbnailCube},
        {render::MeshId::Sphere, &m_ctx.thumbnailSphere},
        {render::MeshId::Sphere, &m_ctx.thumbnailMaterial},
    }};
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        *jobs[i].second = makeTarget("AssetThumbnail");
        world.draws.clear();
        render::Material m = i == 1 ? render::Material{{0.70f, 0.70f, 0.72f}, 0.0f, 0.55f} : mat;
        world.draws.push_back({jobs[i].first, nullptr, math::rotation(math::quat::fromAxisAngle({0, 1, 0}, 0.5f)), m});
        m_thumbnailRenderer.render(cmd, world, cam, *jobs[i].second, size, size);
        const rhi::TextureBarrier b[] = {{*jobs[i].second, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd.barrier(b);
    }
    m_thumbnailRenderer.shutdown(); // destruction is deferred until the GPU is done
}

void EditorApp::renderFrame() {
    i32 pw = 0, ph = 0;
    m_window->sizeInPixels(pw, ph);
    m_swapchain->resize(static_cast<u32>(pw), static_cast<u32>(ph));

    m_device->beginFrame();
    rhi::CommandList* cmd = m_device->beginCommandList();
    if (!m_thumbnailsRendered) renderThumbnails(*cmd);

    if (m_ctx.viewportTexture) {
        m_scene.buildRenderWorld(m_world, m_assets.isOpen() ? &m_textures : nullptr,
                                 m_assets.isOpen() ? &m_models : nullptr);
        m_world.drawGrid = m_ctx.showGrid;
        m_world.time = static_cast<f32>(m_timer.totalSeconds());
        if (m_ctx.is2D()) {
            m_world.clearColor = {0.030f, 0.040f, 0.075f};
            m_renderer.render2D(*cmd, m_world, m_camera2D, m_ctx.viewportTexture, m_ctx.viewportWidth,
                                m_ctx.viewportHeight, m_ctx.framebufferScale);
        } else {
            m_renderer.render(*cmd, m_world, m_camera, m_ctx.viewportTexture, m_ctx.viewportWidth, m_ctx.viewportHeight);
        }
        const rhi::TextureBarrier b[] = {
            {m_ctx.viewportTexture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
        cmd->barrier(b);
    }

    const rhi::TextureHandle backbuffer = m_swapchain->acquireNextImage();
    if (backbuffer) {
        const ThemeColors& c = colors();
        const ImVec4 bg = c.bgWindow.vec4();
        // UNORM swapchain: theme colors are already sRGB-encoded values.
        const rhi::ColorAttachment color{backbuffer, rhi::LoadOp::Clear, rhi::StoreOp::Store, {bg.x, bg.y, bg.z, 1.0f}};
        cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "EditorUI"});
        m_imgui->render(*cmd, ImGui::GetDrawData());
        cmd->endRenderPass();
        const bool lastFrame = m_options.maxFrames != 0 && m_timer.frameIndex() >= m_options.maxFrames;
        if (lastFrame && !m_options.screenshotPath.empty()) m_screenshot.record(*m_device, *cmd, backbuffer);
        const rhi::TextureBarrier p[] = {{backbuffer, rhi::ResourceState::RenderTarget, rhi::ResourceState::Present}};
        cmd->barrier(p);
        m_device->submit(cmd, {.present = m_swapchain.get()});
    } else {
        m_device->submit(cmd);
    }
    m_device->endFrame();
}

// --- UI ---------------------------------------------------------------------------------------

void EditorApp::play() {
    if (m_ctx.playing) return;
    m_sceneBeforePlay = m_scene; // the scene is plain data: a copy is the snapshot
    m_physics.start(m_scene);
    m_scripts.init(m_scene, &m_physics, &m_input, scriptLoader(), m_audio.initialized() ? &m_audio : nullptr);
    m_scripts.startScripts();
    m_ctx.playing = true;
    m_ctx.paused = false;
    log::info("Play");
}

void EditorApp::stop() {
    if (!m_ctx.playing) return;
    m_scripts.shutdown();
    m_audio.stopAll();
    m_audio.setPaused(false);
    m_physics.stop(m_scene);
    m_scene = m_sceneBeforePlay; // discard everything that happened while playing
    m_ctx.playing = false;
    m_ctx.paused = false;
    log::info("Stop: scene restored");
}

void EditorApp::togglePause() {
    if (m_ctx.playing) m_ctx.paused = !m_ctx.paused;
}

void EditorApp::stepFrame() {
    if (!m_ctx.playing) play();
    m_ctx.paused = true;
    m_stepRequested = true;
}

void EditorApp::drawUi() {
    dispatchMenuShortcuts();
    drawTitleBar();
    drawToolbar();
    if (m_ctx.playing) drawPlayBanner();
    drawStatusBar();
    drawDockSpace();
    if (m_ctx.playing) drawPlayFrame();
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
        const char* state = m_ctx.paused ? "Paused" : "Playing";
        const ImVec2 ss = ui::textSize(fonts().semibold, fs, state);
        ui::drawText(dl, fonts().semibold, fs, {p0.x + 32.0f, IM_ROUND(cy - ss.y * 0.5f)}, c.playTint.u32(), state);
        const char* msg = "Edits made now are discarded on Stop.";
        const ImVec2 ms = ui::textSize(f, fs, msg);
        ui::drawText(dl, f, fs, {p0.x + 32.0f + ss.x + 10.0f, IM_ROUND(cy - ms.y * 0.5f)}, c.textPrimary.u32(), msg);
        const char* keep = "Keep selected changes";
        const ImVec2 ks = ui::textSize(fonts().semibold, fs, keep);
        ImGui::SetCursorScreenPos({p1.x - ks.x - 16.0f, IM_ROUND(cy - ks.y * 0.5f)});
        if (ImGui::InvisibleButton("##keep", ks)) log::info("Keeping changes made in Play mode arrives with undo/serialization (M2)");
        ui::drawText(dl, fonts().semibold, fs, {p1.x - ks.x - 16.0f, IM_ROUND(cy - ks.y * 0.5f)},
                     ImGui::IsItemHovered() ? c.textPrimary.u32() : c.playTint.u32(), keep);
    }
    ImGui::End();
}

void EditorApp::drawPlayFrame() {
    // 2 px play.tint frame around the window.
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::GetForegroundDrawList(vp)->AddRect(vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y},
                                               colors().playTint.u32(), 0.0f, 2.0f);
}

namespace {


void drawLogo(ImDrawList* dl, ImVec2 pos, float size) {
    const ThemeColors& c = colors();
    // "A" mark: accent triangle with a light crossbar (logo.crossbar).
    const ImVec2 a{pos.x + size * 0.5f, pos.y};
    const ImVec2 b{pos.x, pos.y + size};
    const ImVec2 d{pos.x + size, pos.y + size};
    dl->AddTriangleFilled(a, b, d, c.accent.u32());
    const ImVec2 hole0{pos.x + size * 0.5f, pos.y + size * 0.42f};
    dl->AddTriangleFilled(hole0, {pos.x + size * 0.28f, pos.y + size}, {pos.x + size * 0.72f, pos.y + size},
                          colors().bgWindow.u32());
    dl->AddLine({pos.x + size * 0.18f, pos.y + size * 0.74f}, {pos.x + size * 0.82f, pos.y + size * 0.74f},
                c.logoCrossbar.u32(), 2.0f);
}

ImVec2 toLocal(ImVec2 p) {
    const ImVec2 o = ImGui::GetMainViewport()->Pos;
    return {p.x - o.x, p.y - o.y};
}

} // namespace

// Title row (STYLE.md: logo · menus · centered search · project · avatar).
// On macOS the menus live in the system menu bar and the row sits under a
// transparent title bar next to the window buttons, like VS Code: no logo,
// no menus, search centered on the window.
void EditorApp::drawTitleBar() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const bool imguiMenus = !m_nativeMenus;
    const float barH = m.titleBarHeight;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {12.0f, (barH - m.fontMenu) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    const ImU32 barBg = m_ctx.playing ? c.playChrome.u32() : c.bgWindow.u32();
    ImGui::PushStyleColor(ImGuiCol_WindowBg, barBg);
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, barBg);
    ImGui::PushFont(fonts().regular, m.fontMenu);
    const bool open = ImGui::BeginViewportSideBar("##TitleBar", vp, ImGuiDir_Up, barH,
                                                  kBarFlags | (imguiMenus ? ImGuiWindowFlags_MenuBar : 0));
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetWindowPos();
        const float cy = origin.y + barH * 0.5f;
        float contentLeft = origin.x + m_window->titleBarLeftInset();

        if (imguiMenus && ImGui::BeginMenuBar()) {
            const float lx = ImMax(origin.x + 20.0f, contentLeft);
            drawLogo(dl, {lx, cy - m.logoSize * 0.5f}, m.logoSize);
            const ImVec2 ws = ui::textSize(fonts().heading, m.fontLogo, "Ayana");
            ui::drawText(dl, fonts().heading, m.fontLogo, {lx + m.logoSize + 10.0f, IM_ROUND(cy - ws.y * 0.5f)},
                         c.textPrimary.u32(), "Ayana");
            ImGui::SetCursorScreenPos({lx + m.logoSize + 10.0f + ws.x + 26.0f,
                                       IM_ROUND(cy - m.fontMenu * 0.5f - ImGui::GetStyle().FramePadding.y)});
            ImGui::PushStyleColor(ImGuiCol_Text, c.textPrimary.u32());
            drawImGuiMenus();
            ImGui::PopStyleColor();
            contentLeft = ImGui::GetCursorScreenPos().x;
            ImGui::EndMenuBar();
        }

        // The rest of the row lives outside the menu bar's clip rect.
        ImGui::PushClipRect(origin, {origin.x + vp->Size.x, origin.y + barH}, false);

        // Right: project · scene, avatar.
        const float right = origin.x + vp->Size.x - 16.0f;
        const float avatarR = m.avatarSize * 0.5f;
        const ImVec2 ac{right - avatarR, cy};
        dl->AddCircleFilled(ac, avatarR, c.accent.u32(), 32);
        const ImVec2 is = ui::textSize(fonts().semibold, m.fontCaption + 0.5f, "AY");
        ui::drawText(dl, fonts().semibold, m.fontCaption + 0.5f, {IM_ROUND(ac.x - is.x * 0.5f), IM_ROUND(ac.y - is.y * 0.5f)},
                     c.onAccent.u32(), "AY");
        const std::string proj = m_ctx.projectName + " · " + m_ctx.sceneFile;
        const ImVec2 ps = ui::textSize(fonts().regular, m.fontMenu, proj);
        const float projX = right - avatarR * 2.0f - 14.0f - ps.x;
        ui::drawText(dl, fonts().regular, m.fontMenu, {projX, IM_ROUND(cy - ps.y * 0.5f)}, c.textPrimary.u32(), proj);

        // Search (command palette entry point): centered on the window when
        // there is room, otherwise between the left content and the project name.
        const float searchH = m.fieldHeight;
        float searchW = ImMin(440.0f, vp->Size.x * 0.34f);
        float sx = origin.x + (vp->Size.x - searchW) * 0.5f;
        if (imguiMenus || sx < contentLeft + 24.0f) sx = ImMax(sx, contentLeft + 60.0f);
        searchW = ImMin(searchW, projX - 32.0f - sx);
        ImRect searchRect;
        if (searchW > 160.0f) {
            ImGui::SetCursorScreenPos({sx, cy - searchH * 0.5f});
            ImGui::PushFont(fonts().regular, m.fontUi + 0.5f);
            ui::searchField("##globalsearch", m_search, sizeof(m_search), "Search assets, objects, commands...", searchW,
                            searchH, m_nativeMenus ? "⌘ K" : "Ctrl K");
            ImGui::PopFont();
            searchRect = ImRect({sx, cy - searchH * 0.5f}, {sx + searchW, cy + searchH * 0.5f});
            if (GImGui->ActiveId == ImGui::GetID("##globalsearch")) m_searchActivated = true;
        }

        if (m_integratedTitle) {
            // Everything in the row drags the window except the controls.
            const ImVec2 s0 = toLocal(searchRect.Min), s1 = toLocal(searchRect.Max);
            const ImVec2 a0 = toLocal({ac.x - avatarR, ac.y - avatarR});
            std::vector<platform::RectF> controls = {{s0.x, s0.y, s1.x - s0.x, s1.y - s0.y},
                                                     {a0.x, a0.y, avatarR * 2, avatarR * 2}};
            if (imguiMenus) controls.push_back({0.0f, 0.0f, toLocal({contentLeft, 0}).x, barH}); // logo + menus
            m_window->setTitleBarDragRegion({0.0f, 0.0f, vp->Size.x, barH}, controls);
        }
        ImGui::PopClipRect();
    }
    ImGui::PopFont();
    ImGui::End();
}

void EditorApp::drawToolbar() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {m.windowPadding * 2.0f, (m.toolbarHeight - m.toolbarControl) * 0.5f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, m_ctx.playing ? c.playChrome.u32() : c.bgWindow.u32());
    const bool open = ImGui::BeginViewportSideBar("##Toolbar", vp, ImGuiDir_Up, m.toolbarHeight, kBarFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (open) {
        const float h = m.toolbarControl;
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ui::dropdownChip("##layout", nullptr, "Layout: Default", h, c.bgPanel.u32(), c.borderControl.u32(),
                         m.radiusButton, m.layoutChipWidth);
        ImGui::SameLine(0.0f, 16.0f);
        static constexpr std::array<const char*, 2> dims = {"3D", "2D"};
        ui::segmented("##dim", dims, m_ctx.dimension, h, m.segmentWidth);

        // Center: Play, Pause, Step
        const float playW = m.playButtonWidth, sq = m.toolbarSquare, gap = 6.0f;
        const float groupW = playW + gap + sq + gap + sq;
        ImGui::SetCursorScreenPos({vp->Pos.x + (vp->Size.x - groupW) * 0.5f, origin.y});
        if (ui::primaryButton("##play", m_ctx.playing ? icons::kSquare : icons::kPlay, m_ctx.playing ? "Stop" : "Play",
                              {playW, h}))
            m_ctx.playing ? stop() : play();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s (%s)", m_ctx.playing ? "Stop" : "Play", m_nativeMenus ? "⌘P" : "Ctrl+P");
        ImGui::SameLine(0.0f, gap);
        if (ui::secondaryButton("##pause", icons::kPause, "", {sq, h}, !m_ctx.playing)) togglePause();
        if (m_ctx.paused) { // pressed state
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRect(a, b, c.accent.u32(), m.radiusButton, 2.0f);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pause (%s)", m_nativeMenus ? "⇧⌘P" : "Ctrl+Shift+P");
        ImGui::SameLine(0.0f, gap);
        if (ui::secondaryButton("##step", icons::kStepForward, "", {sq, h})) stepFrame();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Step Frame (%s)", m_nativeMenus ? "⌥⌘P" : "Ctrl+Alt+P");

        // Right: target + Build & Run
        const float buildW = m.buildButtonWidth;
        const std::string target = "Target: " + m_ctx.targetLabel;
        const float targetW = ui::textSize(fonts().regular, m.fontUi + 0.5f, target).x + 76.0f;
        const float right = vp->Pos.x + vp->Size.x - m.windowPadding * 2.0f;
        ImGui::SetCursorScreenPos({right - buildW - 12.0f - targetW, origin.y});
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        ui::dropdownChip("##target", nullptr, std::string("     ") + target, h, c.bgPanel.u32(), c.borderControl.u32(),
                         m.radiusButton, targetW);
        ImGui::GetWindowDrawList()->AddCircleFilled({tp.x + 20.0f, tp.y + h * 0.5f}, 4.5f, c.statusOk.u32());
        ImGui::SameLine(0.0f, 12.0f);
        if (ui::secondaryButton("##build", icons::kHammer, "Build & Run", {buildW, h}))
            log::info("Build & Run arrives with the packaging pipeline (M5)");
    }
    ImGui::End();
}

void EditorApp::drawStatusBar() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgWindow.u32());
    const bool open = ImGui::BeginViewportSideBar("##StatusBar", vp, ImGuiDir_Down, m.statusBarHeight, kBarFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        const float w = ImGui::GetWindowWidth();
        const float cy = o.y + m.statusBarHeight * 0.5f;
        dl->AddLine(o, {o.x + w, o.y}, c.borderPanel.u32());
        ImFont* f = fonts().regular;
        const float fs = m.fontUi + 0.5f;
        auto textAt = [&](float x, std::string_view s, ImU32 col) {
            const ImVec2 ts = ui::textSize(f, fs, s);
            ui::drawText(dl, f, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, col, s);
            return ts.x;
        };
        // Left: status + shader task
        float x = o.x + 22.0f;
        dl->AddCircleFilled({x + 4.0f, cy}, 5.0f, c.statusOk.u32());
        x += 18.0f;
        x += textAt(x, "Ready", c.textPrimary.u32()) + 24.0f;
        ui::drawIcon(dl, icons::kLoaderCircle, {x + 7.0f, cy}, m.iconSize - 1.0f, c.textSecondary.u32());
        x += 24.0f;
        x += textAt(x, "Shaders compiled 4/4", c.textPrimary.u32()) + 14.0f;
        dl->AddRectFilled({x, cy - 2.5f}, {x + m.progressWidth, cy + 2.5f}, c.bgBadge.u32(), m.radiusSmall);
        dl->AddRectFilled({x, cy - 2.5f}, {x + m.progressWidth, cy + 2.5f}, c.accent.u32(), m.radiusSmall);

        // Right: git · memory · version (1px dividers)
        const GitStatus::Info gi = m_git.info();
        std::string git = gi.branch.empty() ? "Git: none" : "Git: " + gi.branch;
        if (!gi.branch.empty() && gi.changes >= 0)
            git += gi.changes == 0 ? " · clean" : std::format(" · {} change{}", gi.changes, gi.changes == 1 ? "" : "s");
        const std::string mem = std::format("Memory {:.0f} MB", static_cast<double>(processMemoryBytes()) / (1024.0 * 1024.0));
        const std::string ver = std::format("Ayana {}", versionString());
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
        rightItem(mem, icons::kMemoryStick, true);
        rightItem(git, icons::kGitBranch, false);
    }
    ImGui::End();
}

void EditorApp::buildDefaultLayout(ImGuiID dockspace, ImVec2 size) {
    const ThemeMetrics& m = metrics();
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, size);
    ImGuiID left = 0, top = 0, center = 0, assets = 0;
    const ImGuiID inspector =
        ImGui::DockBuilderSplitNode(dockspace, ImGuiDir_Right, m.inspectorWidth / size.x, nullptr, &left);
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, m.bottomDockHeight / size.y, nullptr, &top);
    const ImGuiID hierarchy =
        ImGui::DockBuilderSplitNode(top, ImGuiDir_Left, m.hierarchyWidth / (size.x - m.inspectorWidth), nullptr, &center);
    const ImGuiID console = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, 1.0f - m.assetsShare, nullptr, &assets);
    auto dock = [&](const char* id, ImGuiID node) {
        for (auto& p : m_panels)
            if (std::string_view(p->id()) == id) ImGui::DockBuilderDockWindow(p->windowId().c_str(), node);
    };
    // Pre-select a tab in a node (same ID scheme ImGui uses for docked window tabs).
    auto select = [&](const char* id, ImGuiID node) {
        for (auto& p : m_panels)
            if (std::string_view(p->id()) == id)
                if (ImGuiDockNode* n = ImGui::DockBuilderGetNode(node))
                    n->SelectedTabId = ImHashStr("#TAB", 4, ImHashStr(p->windowId().c_str()));
    };
    if (!m_options.debugFloating) dock("Hierarchy", hierarchy); // debug: leave it as a lone floating window
    dock("Scene", center);
    dock("Game", center);
    dock("Animation", center);
    dock("Inspector", inspector);
    dock("Assets", assets);
    dock("TilePalette", assets);
    dock("Console", console);
    dock("Profiler", console);
    select("Scene", center);
    select("Console", console);
    select("Assets", assets);
    ImGui::DockBuilderFinish(dockspace);

    if (m_options.debugFloating) {
        // A floating dock node with two panels, plus Hierarchy as a lone floating window.
        const ImGuiID floating = ImGui::DockBuilderAddNode(0, ImGuiDockNodeFlags_None);
        const ImVec2 o = ImGui::GetMainViewport()->Pos;
        ImGui::DockBuilderSetNodePos(floating, {o.x + 420.0f, o.y + 240.0f});
        ImGui::DockBuilderSetNodeSize(floating, {420.0f, 320.0f});
        dock("Assets", floating);
        dock("Profiler", floating);
        ImGui::DockBuilderFinish(floating);
    }
}

void EditorApp::debugPlay(u64 frame) {
    auto crateY = [this] {
        for (const scene::Entity& e : m_scene.entities())
            if (e.name.rfind("Crate", 0) == 0) return m_scene.worldMatrix(e.id)[3][1];
        return 0.0f;
    };
    auto key = [this](platform::Key k, bool down) {
        platform::Event e;
        e.type = down ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        e.key = k;
        m_input.handle(e);
    };
    auto playerPos = [this] {
        for (const scene::Entity& e : m_scene.entities())
            if (e.name == "Player") return m_scene.worldMatrix(e.id).cols[3].xyz();
        return math::vec3{};
    };
    if (frame == 5) {
        log::info("debug-play: crate y before Play = {:.3f}", crateY());
        play();
    } else if (frame == 10) {
        log::info("debug-play: player at ({:.2f}, {:.2f}), holding D", playerPos().x, playerPos().y);
        key(platform::Key::D, true);
    } else if (frame == 40) {
        key(platform::Key::D, false);
        log::info("debug-play: player after running x = {:.2f}; pressing Space", playerPos().x);
        key(platform::Key::Space, true);
    } else if (frame == 41) {
        key(platform::Key::Space, false);
        log::info("debug-play: audio voices after the jump = {} (music + jump)", m_audio.activeVoices());
    } else if (frame == 52) {
        log::info("debug-play: player y during the jump = {:.2f}", playerPos().y);
    } else if (frame == 65) {
        togglePause();
        log::info("debug-play: crate y after 60 frames = {:.3f} (paused)", crateY());
    } else if (frame == 70) {
        const float y0 = crateY();
        stepFrame();
        log::info("debug-play: paused y = {:.3f}, Step requested", y0);
    } else if (frame == 72) {
        log::info("debug-play: crate y after Step = {:.3f}", crateY());
        stop();
        log::info("debug-play: crate y after Stop = {:.3f}", crateY());
    }
}

void EditorApp::debugDragSplitter(u64 frame) {
    // Drags the splitter right of the Hierarchy 600 pt to the right over 20
    // frames, then releases. Mouse input is queued straight into Dear ImGui
    // (SDL reads the real cursor), so this exercises ImGui's own splitter code.
    // The Hierarchy must stop at its 520 pt maximum without ever overshooting.
    ImGuiWindow* w = ImGui::FindWindowByName("###Hierarchy");
    if (!w || !w->DockNode) return;
    ImGuiDockNode* node = w->DockNode;
    static float startX = 0.0f, y = 0.0f, maxSeen = 0.0f;
    ImGuiIO& io = ImGui::GetIO();
    if (frame == 20) {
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
        ImGuiDockNode* parent = node->ParentNode;
        if (parent && parent->ChildNodes[1])
            log::info("drag context: split width {:.0f}, other side {:.0f} (central={}), viewport width {:.0f}",
                      parent->Size.x, parent->ChildNodes[1]->Size.x, parent->ChildNodes[1]->IsCentralNode(),
                      ImGui::GetMainViewport()->Size.x);
    }
}

void EditorApp::debugEdit(u64 frame) {
    // Scripted mouse/keyboard input into ImGui: picking, gizmos and undo.
    ImGuiIO& io = ImGui::GetIO();
    auto find = [&](const char* name) {
        for (const scene::Entity& e : m_scene.entities())
            if (e.name == name) return e.id;
        return scene::kNoEntity;
    };
    auto worldPos = [&](scene::EntityId id) { return m_scene.worldMatrix(id).cols[3].xyz(); };
    auto at2D = [&](math::vec2 w) {
        const math::vec2 s = m_camera2D.worldToScreen(w, m_ctx.viewportSize, m_ctx.framebufferScale);
        io.AddMousePosEvent(m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y);
    };
    auto at3D = [&](math::vec3 w) {
        const float aspect = m_ctx.viewportSize.x / m_ctx.viewportSize.y;
        const math::vec4 c = m_camera.projection(aspect) * m_camera.view() * math::vec4(w, 1.0f);
        io.AddMousePosEvent(m_ctx.viewportPos.x + (c.x / c.w * 0.5f + 0.5f) * m_ctx.viewportSize.x,
                            m_ctx.viewportPos.y + (0.5f - c.y / c.w * 0.5f) * m_ctx.viewportSize.y);
    };
    auto down = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); };
    auto up = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); };
    auto key = [&](ImGuiKey k, bool d) { io.AddKeyEvent(k, d); };
    auto name = [&] { const scene::Entity* e = m_scene.get(m_ctx.selected); return e ? e->name : std::string("(none)"); };
    static math::vec3 start;
    static math::vec2 gizmo;
    const scene::EntityId player = find("Player");
    switch (frame) {
    case 18: m_ctx.dimension = 1; m_camera2D.zoom = 32.0f; m_camera2D.position = {0.0f, 1.0f}; break;
    case 20: start = worldPos(player); at2D({start.x, start.y}); break;
    case 21: down(); break;
    case 22: up(); break;
    case 23: log::info("edit: 2D click selected '{}'", name()); break;
    case 25: down(); break;
    case 26: case 27: case 28: case 29: at2D({start.x + 0.5f * static_cast<float>(frame - 25), start.y}); break;
    case 30: up(); break;
    case 31: log::info("edit: dragged Player x {:.2f} -> {:.2f} (undo steps {})", start.x, worldPos(player).x, m_commands.undoCount()); break;
    case 32: m_commands.undo(); break;
    case 33: log::info("edit: after undo x = {:.2f}", worldPos(player).x); m_commands.redo(); break;
    case 34: log::info("edit: after redo x = {:.2f}", worldPos(player).x); key(ImGuiKey_E, true); break;
    case 35: key(ImGuiKey_E, false); break;
    case 36: { // grab the rotate ring at its right side (64 points from the center)
        const math::vec3 p = worldPos(player);
        const math::vec2 s = m_camera2D.worldToScreen({p.x, p.y}, m_ctx.viewportSize, m_ctx.framebufferScale);
        gizmo = {m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y};
        io.AddMousePosEvent(gizmo.x + 64.0f, gizmo.y);
        break;
    }
    case 37: down(); break;
    case 38: io.AddMousePosEvent(gizmo.x + 45.0f, gizmo.y - 45.0f); break;
    case 39: io.AddMousePosEvent(gizmo.x, gizmo.y - 64.0f); break;
    case 40: up(); break;
    case 41: {
        const math::vec3 e = math::toEuler(m_scene.get(player)->transform.rotation);
        log::info("edit: tool {} rotated Player z = {:.1f} deg", m_ctx.activeTool, math::degrees(e.z));
        m_ctx.activeTool = 1;
        break;
    }
    case 43: {
        const usize n = m_scene.size();
        m_commands.duplicateSelected();
        log::info("edit: duplicate -> '{}' ({} -> {} entities)", name(), n, m_scene.size());
        m_commands.deleteSelected();
        log::info("edit: delete -> {} entities, selection '{}'", m_scene.size(), name());
        m_ctx.selected = player;
        m_commands.copySelected();
        m_commands.paste(scene::kNoEntity);
        log::info("edit: paste -> '{}' at root, {} entities", name(), m_scene.size());
        break;
    }
    case 45: m_ctx.dimension = 0; m_scene.applyMainCamera(m_camera); break;
    case 47: at3D(worldPos(find("Cube"))); break;
    case 48: down(); break;
    case 49: up(); break;
    case 50: log::info("edit: 3D click selected '{}'", name()); break;
    case 52: { // drag the X arrow halfway along
        const math::vec3 o = worldPos(find("Cube"));
        start = o;
        const float len = math::length(o - m_camera.position) * 0.24f;
        at3D(o + math::vec3{len * 0.6f, 0.0f, 0.0f});
        break;
    }
    case 53: down(); break;
    case 54: case 55: case 56: {
        const float len = math::length(start - m_camera.position) * 0.24f;
        at3D(start + math::vec3{len * (0.6f + 0.3f * static_cast<float>(frame - 53)), 0.0f, 0.0f});
        break;
    }
    case 57: up(); break;
    case 58: {
        const math::vec3 p = worldPos(find("Cube"));
        log::info("edit: X drag moved Cube ({:.2f}, {:.2f}, {:.2f}) -> ({:.2f}, {:.2f}, {:.2f})", start.x, start.y, start.z,
                  p.x, p.y, p.z);
        break;
    }
    case 60: io.AddMousePosEvent(m_ctx.viewportPos.x + 20.0f, m_ctx.viewportPos.y + m_ctx.viewportSize.y * 0.5f); break;
    case 61: down(); break;
    case 62: up(); break;
    case 63: log::info("edit: click on empty space -> '{}'", name()); break;
    default: break;
    }
}

void EditorApp::debugPaint(u64 frame) {
    // Scripted mouse input into ImGui (SDL reads the real cursor): exercises
    // brush, rectangle, eraser, bucket fill and picker on the demo tilemap.
    scene::Entity* level = nullptr;
    for (const scene::Entity& e : m_scene.entities())
        if (e.tilemap) level = m_scene.get(e.id);
    if (!level) return;
    scene::TileLayer& ground = level->tilemap->layers[1];
    ImGuiIO& io = ImGui::GetIO();
    const math::mat4 w = m_scene.worldMatrix(level->id);
    auto at = [&](i32 x, i32 y) { // screen point at the center of a tilemap cell
        const math::vec2 s = m_camera2D.worldToScreen(
            {w.cols[3].x + static_cast<float>(x) + 0.5f, w.cols[3].y + static_cast<float>(y) + 0.5f}, m_ctx.viewportSize,
            m_ctx.framebufferScale);
        io.AddMousePosEvent(m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y);
    };
    auto down = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); };
    auto up = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); };
    switch (frame) {
    case 18: m_camera2D.zoom = 32.0f; m_camera2D.position = {0.0f, 1.0f}; break; // whole level in view
    case 20: m_ctx.selected = level->id; level->tilemap->activeLayer = 1; m_ctx.tileTool = kTileBrush; m_ctx.brushTile = 13; break;
    case 22: at(-3, 5); break;
    case 23: down(); break;
    case 24: case 25: case 26: case 27: case 28: case 29: at(-3 + static_cast<i32>(frame - 23), 5); break;
    case 30: up(); break;
    case 32: m_ctx.tileTool = kTileRect; m_ctx.brushTile = 6; at(5, 3); break;
    case 33: down(); break;
    case 34: at(6, 4); break;
    case 35: at(7, 5); break;
    case 36: up(); break;
    case 38: m_ctx.tileTool = kTileErase; at(0, 2); break;
    case 39: down(); break;
    case 40: up(); break;
    case 42: m_ctx.tileTool = kTileFill; m_ctx.brushTile = 7; at(-9, -3); break;
    case 43: down(); break;
    case 44: up(); break;
    case 46: m_ctx.tileTool = kTilePick; at(-5, 3); break;
    case 47: down(); break;
    case 48: up(); break;
    case 50:
        log::info("paint: brush row y=5 -> {} {} {} {} {} {} {}", ground.get(-3, 5), ground.get(-2, 5), ground.get(-1, 5),
                  ground.get(0, 5), ground.get(1, 5), ground.get(2, 5), ground.get(3, 5));
        log::info("paint: rect (5..7, 3..5) corners {} {} {} {}", ground.get(5, 3), ground.get(7, 5), ground.get(5, 5),
                  ground.get(7, 3));
        log::info("paint: erased (0,2) = {} (was platform 9)", ground.get(0, 2));
        log::info("paint: fill dirt -> sand: (-9,-3) = {}, (10,-2) = {}, grass (0,-1) = {}", ground.get(-9, -3),
                  ground.get(10, -2), ground.get(0, -1));
        log::info("paint: picked tile {}, tool {}", m_ctx.brushTile, m_ctx.tileTool);
        m_ctx.tileTool = kTileBrush;
        at(-1, 6);
        break;
    default: break;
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

void EditorApp::updateWindowMinimumSize(ImVec2 dockMin) {
    const ThemeMetrics& m = metrics();
    // The toolbar needs ~980 pt; the dock tree needs its panels' minimums.
    const float w = ImMax(980.0f, dockMin.x + m.windowPadding * 2.0f);
    const float h = ImMax(560.0f, dockMin.y + m.titleBarHeight + m.toolbarHeight + m.statusBarHeight +
                                      m.panelGap * 0.5f + m.windowPadding);
    const auto wi = static_cast<i32>(std::ceil(w));
    const auto hi = static_cast<i32>(std::ceil(h));
    if (wi == m_minWindowW && hi == m_minWindowH) return;
    m_minWindowW = wi;
    m_minWindowH = hi;
    m_window->setMinimumSize(wi, hi);
}

void EditorApp::drawDockSpace() {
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
    if (m_resetLayout || (!m_layoutBuilt && ImGui::DockBuilderGetNode(dockspace) == nullptr)) {
        for (auto& p : m_panels) p->open = true;
        buildDefaultLayout(dockspace, size);
        m_focusFrames = 2;
        m_resetLayout = false;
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
    ImGui::DockSpace(dockspace, {0.0f, 0.0f}, ImGuiDockNodeFlags_NoWindowMenuButton | ImGuiDockNodeFlags_NoCloseButton);
    ImGui::PopStyleColor();
    popDockChromeStyle();

    ImGui::End();

    for (auto& p : m_panels) {
        if (!p->open) continue;
        if (p->begin()) p->draw(m_ctx);
        p->end();
    }

    // Chrome after all panels began, so floating dock hosts exist this frame.
    std::vector<Panel*> raw;
    for (auto& p : m_panels) raw.push_back(p.get());
    if (drawDockChrome(dockspace, raw, m_ctx).addTabClicked) ImGui::OpenPopup("##AddTab");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {metrics().menuPadding, metrics().menuPadding});
    if (ImGui::BeginPopup("##AddTab")) {
        bool any = false;
        for (auto& p : m_panels) {
            if (p->open) continue;
            any = true;
            if (ImGui::MenuItem(p->title())) {
                p->open = true;
                if (ImGuiDockNode* center = ImGui::DockBuilderGetCentralNode(dockspace))
                    ImGui::SetWindowDock(ImGui::FindWindowByName(p->windowId().c_str()), center->ID, ImGuiCond_Always);
            }
        }
        if (!any) ImGui::TextDisabled("All panels are open");
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    // Newly created windows grab focus; select the default tabs explicitly.
    if (m_focusFrames > 0) {
        --m_focusFrames;
        for (auto& p : m_panels) {
            const std::string_view id = p->id();
            if (id == "Console" || id == "Scene" || id == "Assets") ImGui::SetWindowFocus(p->windowId().c_str());
        }
    }
}

} // namespace ayana::editor
