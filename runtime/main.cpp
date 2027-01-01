// ayana-player: standalone runtime without the editor. Renders the same
// scene as the editor's Scene view, full window.
//
// --headless runs a deterministic, time-limited playtest instead (no window, GPU or audio) and reports as
// JSON (Headless.h, D-055):
//   ayana-player --headless [--project DIR] [--scene ASSET] [--max-seconds N] [--seed S] [--screen WxH] [--click NAME|X,Y@T]
//                [--watch EXPR]... [--hold KEY@START[-END]]... [--mouse X,Y@T]... [--wheel DY@T]...
//                [--report json] [--report-file PATH]
// C#: --csharp auto|jit|aot (NativeAOT library or the hosted runtime, D-059), --build-scripts.
// Speed: --frame-stats FILE.json [--frames N] writes frame times (mean, p50, p99, worst) and peak memory, measured
// without vsync (polish 6.5).
// Save data (D-180): --save-dir DIR instead of the per-user folder (the player) or <project>/Library/SaveData
// (--headless).
// Mods (D-408), when the project allows them: --mods DIR, a folder that holds them, instead of Mods beside the save data.
// Analytics (D-383): --send-analytics sends them from a project that isn't packaged too, to try a server out.
// Multiplayer (D-401), without the game's own menu: --host [PORT], --join ADDRESS[:PORT], and --server [PORT], which runs the game for others
// with no window or player of its own until it's stopped; --name, --password, --players N. With --headless they run in real time.
// Debugging: --wait-for-debugger [--debugger-timeout S] holds OnStart until a debugger attaches (D-064).

#include "CSharpGame.h"
#include <ayana/core/Files.h>
#include "CppGame.h"
#include "DebuggerWait.h"
#include "Headless.h"
#include "Mods.h"
#include "Packaged.h"

#include <ayana/scene/CameraPictures.h>
#include <ayana/scene/Ui.h>
#include <ayana/core/CrashReport.h>
#include <ayana/core/Paths.h>
#include <ayana/core/Backends.h>
#include <ayana/core/FrameStats.h>
#include <ayana/core/JobSystem.h>
#include <ayana/core/Log.h>
#include <ayana/core/Profile.h>
#include <ayana/core/Time.h>
#include <ayana/core/Types.h>
#include <ayana/platform/InputState.h>
#include <ayana/platform/Platform.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/Screenshot.h>
#include <ayana/rhi/Device.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/audio/AudioEngine.h>
#include <ayana/render/FontCache.h>
#include <ayana/render/TextureCache.h>
#include <ayana/scene/Parallax.h>
#include <ayana/scene/Physics3D.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/SaveData.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <ayana/scene/Localization.h>
#include <ayana/scripting/ScriptSystem.h>
#include <ayana/scripting/Api.h>
#include <ayana/scene/AssetPreloader.h>
#include <ayana/scene/Scene.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace ayana;

namespace {
struct Options {
    std::string screenshotPath; // --screenshot <file.png>
    std::string frameStatsPath; // --frame-stats <file.json>: frame times and memory, without vsync (polish 6.5)
    u64 maxFrames = 0;          // --frames <n>: quit after n frames (0 = run until closed)
    bool view2D = false;        // --view 2d
    bool debugDraw = false;     // --debug-draw: scripts' draw.* shows in a release build too (D-186)
    std::string projectPath;    // --project <dir>
    std::string scene;          // --scene <asset path>: instead of the project's start scene
    std::string rhi;            // --rhi metal|vulkan
    bool sendAnalytics = false; // --send-analytics: also from a project that isn't packaged, to try a server out (D-383)
    bool headless = false;      // --headless (D-055)
    bool buildScripts = false;  // --build-scripts: rebuild the C# game code first (D-057)
    // For the editor's Play with several players (D-402):
    std::string sceneFrom;      // --scene-from FILE: what --scene looks like, unsaved changes included
    std::string title;          // --title TEXT: the window's
    int row = -1;               // --row N: the window goes in a row at the bottom of the screen
    bool quiet = false;         // --quiet: no sound
    bool inBackground = false;  // --in-background: the window doesn't take the keyboard
    bool endsWithHost = false;  // --ends-with-host: closes when the game it joined ends
    runtime::HeadlessOptions playtest;
    bool badOption = false;
};

Options parseOptions(int argc, char** argv) {
    Options o;
    bool limited = false; // --max-seconds
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--screenshot" && i + 1 < argc) o.screenshotPath = argv[++i];
        else if (a == "--debug-draw") o.debugDraw = true;
        else if (a == "--frames" && i + 1 < argc) o.maxFrames = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--frame-stats" && i + 1 < argc) o.frameStatsPath = argv[++i];
        else if (a == "--view" && i + 1 < argc) o.view2D = std::string_view(argv[++i]) == "2d";
        else if (a == "--project" && i + 1 < argc) o.projectPath = argv[++i];
        else if (a == "--scene" && i + 1 < argc) o.scene = argv[++i];
        else if (a == "--rhi" && i + 1 < argc) o.rhi = argv[++i];
        else if (a == "--headless") o.headless = true;
        else if (a == "--build-scripts") o.buildScripts = o.playtest.buildScripts = true;
        else if (a == "--csharp" && i + 1 < argc) {
            const std::string_view v = argv[++i];
            o.playtest.csharpMode = v == "jit" ? 1 : v == "aot" ? 2 : 0;
            o.badOption |= v != "jit" && v != "aot" && v != "auto";
        }
        else if (a == "--wait-for-debugger") o.playtest.waitForDebugger = true;
        else if (a == "--debugger-timeout" && i + 1 < argc) o.playtest.debuggerTimeout = std::strtod(argv[++i], nullptr);
        else if (a == "--max-seconds" && i + 1 < argc) {
            o.playtest.maxSeconds = std::strtod(argv[++i], nullptr);
            limited = true;
        } else if (a == "--host" || a == "--server") { // [PORT]
            using Kind = scripting::ScriptSystem::OnlineStart::Kind;
            o.playtest.online.kind = a == "--host" ? Kind::Host : Kind::Server;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') {
                const int port = std::atoi(argv[++i]);
                if (port > 0 && port <= 65535) o.playtest.online.port = static_cast<u16>(port);
                else o.badOption = true;
            }
        } else if (a == "--join" && i + 1 < argc) {
            o.playtest.online.kind = scripting::ScriptSystem::OnlineStart::Kind::Join;
            o.playtest.online.address = argv[++i];
        } else if (a == "--players" && i + 1 < argc) o.playtest.online.players = static_cast<u32>(std::clamp(std::atoi(argv[++i]), 1, 64));
        else if (a == "--scene-from" && i + 1 < argc) o.sceneFrom = argv[++i];
        else if (a == "--title" && i + 1 < argc) o.title = argv[++i];
        else if (a == "--row" && i + 1 < argc) o.row = std::atoi(argv[++i]);
        else if (a == "--quiet") o.quiet = true;
        else if (a == "--in-background") o.inBackground = true;
        else if (a == "--ends-with-host") o.endsWithHost = true;
        else if (a == "--name" && i + 1 < argc) o.playtest.online.name = argv[++i];
        else if (a == "--password" && i + 1 < argc) o.playtest.online.password = argv[++i];
        else if (a == "--seed" && i + 1 < argc) o.playtest.seed = std::atoi(argv[++i]);
        else if (a == "--watch" && i + 1 < argc) o.playtest.watch.emplace_back(argv[++i]);
        else if (a == "--click" && i + 1 < argc) o.playtest.click.emplace_back(argv[++i]);
        else if (a == "--screen" && i + 1 < argc) {
            const std::string v = argv[++i];
            const auto x = v.find('x');
            if (x != std::string::npos) {
                o.playtest.screenWidth = std::max(1, std::atoi(v.substr(0, x).c_str()));
                o.playtest.screenHeight = std::max(1, std::atoi(v.substr(x + 1).c_str()));
            }
        }
        else if (a == "--hold" && i + 1 < argc) o.playtest.hold.emplace_back(argv[++i]);
        else if (a == "--mouse" && i + 1 < argc) o.playtest.mouse.emplace_back(argv[++i]);
        else if (a == "--wheel" && i + 1 < argc) o.playtest.wheel.emplace_back(argv[++i]);
        else if (a == "--send-analytics") o.sendAnalytics = true;
        else if (a == "--save-dir" && i + 1 < argc) o.playtest.saveDir = argv[++i];
        else if (a == "--mods" && i + 1 < argc) o.playtest.modsDir = argv[++i];
        else if (a == "--crash-dir" && i + 1 < argc) o.playtest.crashDir = argv[++i];
        else if (a == "--debug-crash" && i + 1 < argc) o.playtest.debugCrash = argv[++i];
        else if (a == "--report-file" && i + 1 < argc) o.playtest.reportFile = argv[++i];
        else if (a == "--report" && i + 1 < argc) {
            o.playtest.reportToStdout = std::string_view(argv[++i]) == "json";
            o.badOption |= !o.playtest.reportToStdout;
        } else if (!a.empty() && a.front() == '-' && a != "-NSDocumentRevisionsDebugMode") {
            o.badOption = true;
            std::fprintf(stderr, "ayana-player: unknown option %s\n", argv[i]);
        }
    }
    if (!o.screenshotPath.empty() && o.maxFrames == 0) o.maxFrames = 60;
    if (o.playtest.online.kind == scripting::ScriptSystem::OnlineStart::Kind::Server) { // no window, no player, no end
        o.headless = true;
        o.playtest.endless = !limited;
    }
    return o;
}
} // namespace

int main(int argc, char** argv) {
    Options options = parseOptions(argc, argv);
    std::optional<runtime::Packaged> packaged; // a game of its own (D-207), unless it's told to play another project
    if (options.projectPath.empty()) packaged = runtime::findPackaged();
    if (packaged) {
        if (packaged->pack.empty()) return 1;
        options.projectPath = packaged->pack.string();
        options.playtest.packagedLibraries = packaged->libraries.string();
    }
    if (options.projectPath.empty())
        options.projectPath = (resourceRoot(AYANA_SOURCE_DIR) / "samples" / "Sandbox").string();
    if (options.headless) {
        if (options.badOption || options.playtest.maxSeconds <= 0.0) return 2;
        options.playtest.projectPath = options.projectPath;
        options.playtest.scene = options.scene;
        return runtime::runHeadless(options.playtest);
    }
    registerAllBackends();
    log::info("Ayana Player {}", versionString());

    const bool scripted = options.maxFrames > 0; // a test or a picture: it leaves the mouse and the keyboard to whoever is there
    if (scripted || options.inBackground) platform::stayInBackground();
    auto platform = platform::createPlatform();
    const rhi::BackendInfo* backend = rhi::findBackend(options.rhi);
    if (!platform || !backend) return 1;

    platform::WindowDesc desc;
    desc.title = "Ayana Player";
    desc.width = 1280;
    desc.height = 720;
    bool fullscreen = false;
    std::string icon;
    rhi::DeviceDesc deviceDesc;
    if (const auto project = assets::openProject(options.projectPath)) { // as Build Game's window says (D-333)
        if (packaged) desc.title = project->name;
        if (packaged && !scripted && options.playtest.saveDir.empty()) deviceDesc.cacheFolder = scripting::SaveData::userFolder(project->name) / "Cache";
        if (!scripted) {
            desc.width = static_cast<i32>(project->windowWidth);
            desc.height = static_cast<i32>(project->windowHeight);
            fullscreen = project->startFullscreen;
        }
        if (!project->icon.empty()) icon = (project->assetsDir() / project->icon).string();
    }
    if (!options.title.empty()) desc.title = options.title;
    if (options.row >= 0) fullscreen = false;
    desc.surface = backend->surface;
    auto window = platform->createWindow(desc);
    if (!window) return 1;
    if (options.row >= 0) window->placeInRow(options.row);
    if (!icon.empty())
        if (const auto bytes = readFile(icon))
            if (const auto image = assets::decodeImage(*bytes)) window->setIcon(image->width, image->height, image->rgba);
    if (fullscreen) window->setFullscreen(true);

    // One that was asked for by name is the only one that will do.
    const char* named = std::getenv("AYANA_RHI");
    auto device = !options.rhi.empty() || (named && *named) ? rhi::createDevice(*backend, deviceDesc) : rhi::createDeviceOrAnother(*backend, deviceDesc);
    if (!device) return 1; // the backend logged why (no loader, no Vulkan 1.3 device, ...)
    i32 pw = 0, ph = 0;
    window->sizeInPixels(pw, ph);
    constexpr rhi::Format kBackbufferFormat = rhi::Format::BGRA8Unorm;
    auto swapchain = device->createSwapchain(
        {window->nativeSurface(), static_cast<u32>(pw), static_cast<u32>(ph), kBackbufferFormat,
         options.frameStatsPath.empty()}); // measured without waiting for the display
    if (!swapchain) return 1;

    render::Renderer renderer;
    if (!renderer.init(*device, kBackbufferFormat)) return 1;

    // Project assets (textures for sprites and tilemaps).
    assets::AssetDatabase assetDb;
    JobSystem jobs(std::clamp(std::thread::hardware_concurrency(), 2u, 5u) - 1); // before what uses it
    render::TextureCache textures;
    render::FontCache fonts; // game UI text (D-101)
    render::ModelCache models;
    render::MaterialCache materials;
    scene::AssetPreloader preloader; // assets.preload (D-206)
    audio::AudioEngine sound;
    std::string startScene = options.scene;
    std::filesystem::path saveFolder = options.playtest.saveDir; // save.* (D-180); empty: in memory
    scene::PhysicsSettings2D physicsSettings; // the project's gravity and collision layers (D-041, D-132)
    runtime::GameMods gameMods; // D-408
    std::optional<assets::Project> gameProject; // its input actions (D-182)
    if (auto project = assets::openProject(options.projectPath); project && assetDb.open(project->assetsDir(), project->packagesDir())) {
        // A packaged game has its textures compressed already, beside its assets in the pack (D-266).
        assetDb.setCacheFolder(packaged ? options.projectPath / std::filesystem::path("Imported") : project->cacheDir());
        gameProject = project;
        physicsSettings = scene::PhysicsSettings2D::from(*project);
        if (startScene.empty()) startScene = project->startScene;
        if (saveFolder.empty()) saveFolder = scripting::SaveData::userFolder(project->name);
        // Crash reports (D-204) beside the game's save data.
        const std::filesystem::path crashes = options.playtest.crashDir.empty()
                                                  ? scripting::SaveData::userFolder(project->name) / "Crashes"
                                                  : std::filesystem::path(options.playtest.crashDir);
        installCrashReports(crashes, project->name);
        if (!options.playtest.debugCrash.empty()) crashOnPurpose(options.playtest.debugCrash);
        // Beside the save data, wherever --save-dir puts that; a scripted run without it has none, so that it doesn't depend on the player's.
        gameMods.open(*project, !options.playtest.modsDir.empty() ? std::filesystem::path(options.playtest.modsDir) : options.playtest.saveDir.empty() && !packaged ? std::filesystem::path() : saveFolder / "Mods", assetDb,
                      !options.playtest.modsDir.empty());
        scene::loadStrings(assetDb, project->language); // text.get and UI Text keys (D-191)
        textures.init(*device, assetDb);
        fonts.init(device.get(), &assetDb);
        models.init(*device, assetDb);
        if (!packaged) scripting::useShaderCompiler(); // the project's own shaders (D-354); a package has them compiled
        materials.init(*device, assetDb, &textures);
        preloader.init(assetDb, jobs, &textures, &models, &materials);
        if (sound.init()) {
            sound.setAssetFinder([&assetDb](std::string_view path) { return assetDb.absolutePath(path); });
            if (options.maxFrames > 0 || options.quiet) sound.setMasterVolume(0.0f); // scripted runs stay quiet
        }
    }

    const auto sceneFile = [&](const std::string& path) { return !options.sceneFrom.empty() && path == options.scene ? std::filesystem::path(options.sceneFrom) : assetDb.absolutePath(path); };
    scene::Scene scene = scene::Scene::makeDefault();
    if (!startScene.empty() && assetDb.isOpen()) {
        std::string error;
        if (auto loaded = scene::loadSceneFile(sceneFile(startScene), &error, &assetDb)) {
            scene = std::move(*loaded);
            log::info("Opened {}", startScene);
            preloader.start(startScene, error); // all at once on the workers, rather than one by one when drawn
        } else {
            log::error("Can't open {}: {} (showing the built-in demo)", startScene, error);
        }
    }
    const scene::Scene initialScene = scene; // game.restart() goes back to this
    releaseFreedMemory();                    // what reading the scene file used
    scene::PhysicsSystem2D physics;
    scene::Simulation simulation; // every kind of physics the game runs (D-240)
    simulation.add(physics);
    const std::unique_ptr<scene::Physics3D> physics3D = scene::createPhysics3D(); // null in a build without it
    if (physics3D) simulation.add(*physics3D);
    const auto startPhysics = [&] {
        physics.start(scene, physicsSettings);
        if (physics3D) physics3D->start(scene, gameProject ? scene::PhysicsSettings3D::from(*gameProject, &assetDb) : scene::PhysicsSettings3D{});
    };
    startPhysics();
    render::Camera2D camera2D;
    camera2D.position = {0.0f, 1.5f};
    render::Camera camera;
    scene.applyMainCamera(camera);
    render::FlyCameraController fly;
    render::RenderWorld world;
    platform::InputState input;
    scripting::ScriptSystem scripts;
    auto loader = [&assetDb](const std::string& path) -> std::optional<std::string> {
        if (!assetDb.isOpen()) return std::nullopt;
        return readTextFile(assetDb.absolutePath(path));
    };
    runtime::CSharpGame csharp;
    runtime::CppGame cpp;
    if (assetDb.isOpen() && packaged) {
        csharp.loadPackaged(packaged->libraries);
        cpp.loadPackaged(packaged->libraries);
    } else if (assetDb.isOpen()) {
        csharp.load(assetDb.root().parent_path(), options.buildScripts,
                    static_cast<runtime::CSharpGame::Mode>(options.playtest.csharpMode));
        cpp.load(assetDb.root().parent_path(), options.buildScripts);
    }
    // The scene's 2D game camera decides the view (else its perspective camera, or --view 2d); a scene.load
    // decides again.
    bool game2D = scene.hasCamera2D();
    bool restart = false;
    bool running = true;
    bool waitedForDebugger = false;
    if (options.debugDraw) scripts.setDebugDrawing(true);
    // Display settings (D-191): what the window shows, and the last request applied.
    float frameRateCap = 0.0f;
    u32 displayApplied = 0;
    const auto actualDisplay = [&] {
        scripting::api::DisplaySettings d;
        d.fullscreen = window->fullscreen();
        window->sizeInPoints(d.width, d.height);
        d.vsync = swapchain->vsync();
        d.frameRateCap = frameRateCap;
        return d;
    };
    auto startGame = [&] {
        scripts.init(scene, &simulation, &input, loader, sound.initialized() ? &sound : nullptr);
        csharp.attach(scripts);
        cpp.attach(scripts);
        scripts.setRestartHandler([&restart] { restart = true; });
        scripts.setQuitHandler([&running] { running = false; }); // game.quit(): this frame is the last
        scripts.setSaveFolder(saveFolder);
        if (gameProject) scripts.setAnalytics(*gameProject, (packaged && !scripted) || options.sendAnalytics); // D-383
        scripts.setMods(gameMods.list());
        scripts.setInputActions(gameProject ? &*gameProject : nullptr); // after the save folder: the rebinds
        scripts.setRumbleHandler([&platform](u32 id, float low, float high, float seconds) { // input.rumble
            return platform->rumbleGamepad(id, low, high, static_cast<u32>(seconds * 1000.0f));
        });
        scripts.setSceneLoader(
            [&assetDb, &sceneFile](const std::string& path, std::string& error) -> std::optional<scene::Scene> {
                if (!assetDb.isOpen()) {
                    error = "no project is open";
                    return std::nullopt;
                }
                return scene::loadSceneFile(sceneFile(path), &error, &assetDb);
            },
            startScene);
        scripts.setPreloader(&preloader);
        scripts.setAssets(&assetDb);
        scripts.setSceneChangedHandler([&] { // scene.load (M3-G step 6, D-178)
            game2D = scene.hasCamera2D();
            scene.applyMainCamera(camera);
        });
        if (options.playtest.waitForDebugger && !waitedForDebugger) {
            waitedForDebugger = true; // the first start only, not game.restart()
            runtime::waitForDebugger([&csharp] { return csharp.debuggerAttached(); }, options.playtest.debuggerTimeout);
        }
        scripts.setOnlineStart(std::exchange(options.playtest.online, {})); // not again after game.restart()
        gameMods.addTo(scene);
        scripts.startScripts();
        gameMods.keep(scripts);
        displayApplied = scripts.displayVersion();
        scripts.setDisplay(actualDisplay());
    };
    startGame();
    FrameTimer timer;
    render::ScreenshotCapture screenshot;
    scene::CameraPictures cameraPictures;

    std::vector<platform::Event> events;
    int exitCode = 0;
    bool wasOnline = false;
    f64 titleTimer = 0.0;
    bool previousDown = false; // the left button, last frame (UI clicks are on release)
    bool cursorShown = true;   // what setCursorVisible last applied
    scene::UiPadMemory pad;    // the gamepad, last frame (UI navigation, D-108)
    FrameStats frameStats;
    while (running) {
        AYANA_PROFILE_FRAME();
        frameStats.frame();
        const f32 dt = timer.tick();
        const auto frameStart = std::chrono::steady_clock::now();
        input.beginFrame();
        events.clear();
        running = platform->pollEvents(events);
        for (const auto& e : events) {
            if (!scripted) input.handle(e);
            if (e.type == platform::EventType::WindowCloseRequested) running = false;
        }

        // Flying around is for scenes without a camera of their own: the game moves that one.
        const bool flying = !scene.hasCamera() && fly.update(camera, input, dt, true);
        // Game UI first (D-107): what it takes, the game doesn't see.
        {
            const float density = window->pixelDensity();
            scene::updateUi(scene, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())});
            scene::UiInput ui;
            ui.pointerInside = true;
            ui.pointer = {input.mouseX() * density, input.mouseY() * density};
            scripts.setScreen({static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())},
                              density, ui.pointer); // input.mouse_* (M3-G step 9)
            ui.down = input.mouseDown(platform::MouseButton::Left);
            ui.pressed = input.mousePressed(platform::MouseButton::Left);
            ui.released = previousDown && !ui.down;
            previousDown = ui.down;
            ui.dt = dt;
            // World canvases (3.27) are hit through the game's 2D camera.
            scene::lookThroughPointer(scene, ui, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())}, density);
            scene::readUiKeys(input, pad, ui);
            if (ui.edit.paste) ui.edit.pasteText = platform->clipboardText();
            const scene::UiFrame frame = scene::updateUiInput(scene, ui);
            if (frame.copied) platform->setClipboardText(frame.clipboard);
            window->setTextInput(frame.typing); // typed text arrives only while a field is edited (D-111)
            if (frame.usedPointer) input.consumeMouse();
            if (frame.usedWheel) input.consumeWheel();
            if (frame.usedKeys) scene::consumeUiKeys(input, frame.typing);
            scripts.queueUiEvents(frame.events);
            scripts.playUiSounds(frame.sounds);
        }
        const f32 gameDt = scripts.runFrame(dt, simulation); // game time: scaled, 0 while paused (D-175)
        if (scripts.displayVersion() != displayApplied) { // display.set_* (D-191)
            const scripting::api::DisplaySettings want = scripts.display();
            if (want.fullscreen != window->fullscreen()) window->setFullscreen(want.fullscreen);
            if (!want.fullscreen) {
                i32 w = 0, h = 0;
                window->sizeInPoints(w, h);
                if (w != want.width || h != want.height) window->setSize(want.width, want.height);
            }
            if (want.vsync != swapchain->vsync()) swapchain->setVsync(want.vsync);
            frameRateCap = want.frameRateCap;
            displayApplied = scripts.displayVersion();
        }
        scripts.setDisplay(actualDisplay());
        { // the cursor as scripts asked (input.set_cursor_visible / set_cursor_locked, D-181)
            const auto cursor = scripts.cursor();
            window->setRelativeMouseMode(!scripted && (flying || cursor.locked));
            if (cursor.visible != cursorShown) platform->setCursorVisible(cursorShown = cursor.visible);
        }
        scene.update(gameDt, true);                        // sprite clocks, rotators and particles
        wasOnline |= scripts.online();
        if (options.endsWithHost && wasOnline && !scripts.online()) running = false;
        if (restart) { // game.restart(): reload the start scene
            restart = false;
            csharp.detach();
            cpp.detach();
            scripts.shutdown(true);
            sound.stopAll();
            simulation.stop(scene);
            scene = initialScene;
            startPhysics();
            startGame();
            game2D = scene.hasCamera2D(); // a scene.load may have changed it
            scene.applyMainCamera(camera);
        }
        scene.applyMainCamera(camera); // where the game has put it this frame
        sound.update();
        preloader.update();
        window->sizeInPixels(pw, ph);
        swapchain->resize(static_cast<u32>(pw), static_cast<u32>(ph));
        // The 2D camera first, so only the tiles it can see are drawn (D-140).
        const float density = window->pixelDensity();
        render::Camera2D gameCam;
        const math::vec2 screenSize{static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())};
        const auto parts = options.view2D ? std::vector<scene::Scene::ScreenPart>() : scene.screenParts(); // a split screen (D-452)
        const math::vec4 gamePart = parts.empty() ? math::vec4{0.0f, 0.0f, screenSize.x, screenSize.y} : scene.screenPartOf(scene.mainCamera()).pixels(screenSize);
        const bool haveGameCam = game2D && scene.mainCamera2D(gameCam, gamePart.w / density);
        math::vec4 view{};
        const math::vec4* tileView = nullptr;
        if (haveGameCam || options.view2D) {
            view = (haveGameCam ? gameCam : camera2D).visibleRect(static_cast<u32>(gamePart.z), static_cast<u32>(gamePart.w), density);
            tileView = &view;
        }
        scene::ParallaxView parallax;
        if (haveGameCam) parallax = scene::ParallaxView::of(gameCam, density);
        if (gameProject) world.sortingLayers = gameProject->sortingLayers;
        world.antiAlias = !gameProject || gameProject->antiAlias;
        scripts.showPictures(textures);
        if (assetDb.isOpen()) cameraPictures.prepare(scene, textures, &materials);
        scene.buildRenderWorld(world, assetDb.isOpen() ? &textures : nullptr, assetDb.isOpen() ? &models : nullptr,
                               tileView, haveGameCam ? &parallax : nullptr, assetDb.isOpen() ? &materials : nullptr);
        world.drawGrid = false; // that's for building
        world.time = static_cast<f32>(timer.totalSeconds());
        scene::updateUi(scene, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())}, &world,
                        assetDb.isOpen() ? &textures : nullptr, assetDb.isOpen() ? &fonts : nullptr);
        scripts.drawScreenFade(world, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())},
                               assetDb.isOpen() ? &textures : nullptr);
        if (!parts.empty()) {} // each has its own
        else if (haveGameCam) // draw.* (D-186), over everything
            scripts.drawDebug(world, gameCam, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())},
                              density, assetDb.isOpen() ? &textures : nullptr, assetDb.isOpen() ? &fonts : nullptr);
        else if (!options.view2D)
            scripts.drawDebug(world, camera, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())}, density,
                              assetDb.isOpen() ? &fonts : nullptr);
        scene::drawAccessibility(world, {static_cast<float>(swapchain->width()), static_cast<float>(swapchain->height())}, assetDb.isOpen() ? &textures : nullptr,
                                 assetDb.isOpen() ? &fonts : nullptr);

        device->beginFrame();
        if (rhi::TextureHandle backbuffer = swapchain->acquireNextImage()) {
            rhi::CommandList* cmd = device->beginCommandList();
            const scene::CameraPictures::With with{
                .textures = textures, .models = &models, .materials = &materials, .fonts = &fonts, .sortingLayers = world.sortingLayers, .antiAlias = world.antiAlias, .time = world.time, .density = density,
                .debug2D = [&](render::RenderWorld& w, const render::Camera2D& c, math::vec2 size) { scripts.drawDebug(w, c, size, density, &textures, &fonts); },
                .debug3D = [&](render::RenderWorld& w, const render::Camera& c, math::vec2 size) { scripts.drawDebug(w, c, size, density, &fonts); }};
            render::RenderWorld* const world3D = haveGameCam || options.view2D ? nullptr : &world;
            if (assetDb.isOpen()) cameraPictures.draw(*device, *cmd, scene, with, world3D); // what other cameras see (D-451), before it's shown
            if (haveGameCam) {
                const float ppuPts = gameCam.screenPixelsPerUnit(density) / density;
                scripts.setViewSize({gamePart.z / density / ppuPts, gamePart.w / density / ppuPts});
            }
            if (!parts.empty() && assetDb.isOpen()) {
                cameraPictures.drawParts(*device, *cmd, scene, with, parts, renderer, kBackbufferFormat, world, world3D, backbuffer, swapchain->width(), swapchain->height());
            } else if (haveGameCam) {
                world.clearColor = {0.030f, 0.040f, 0.075f};
                renderer.render2D(*cmd, world, gameCam, backbuffer, swapchain->width(), swapchain->height(), density);
            } else if (options.view2D) {
                world.clearColor = {0.030f, 0.040f, 0.075f};
                renderer.render2D(*cmd, world, camera2D, backbuffer, swapchain->width(), swapchain->height(),
                                  window->pixelDensity());
            } else {
                renderer.render(*cmd, world, camera, backbuffer, swapchain->width(), swapchain->height());
            }
            const bool lastFrame = options.maxFrames != 0 && timer.frameIndex() >= options.maxFrames;
            if (lastFrame && !options.screenshotPath.empty()) screenshot.record(*device, *cmd, backbuffer);
            cmd->barrier(std::array{rhi::TextureBarrier{backbuffer, rhi::ResourceState::RenderTarget,
                                                        rhi::ResourceState::Present}});
            device->submit(cmd, {.present = swapchain.get()});
        }
        device->endFrame();

        if (options.maxFrames != 0 && timer.frameIndex() >= options.maxFrames) {
            if (screenshot.pending()) {
                device->waitIdle();
                if (!screenshot.writePng(*device, options.screenshotPath)) exitCode = 1;
            }
            running = false;
        }

        titleTimer += dt;
        if (titleTimer > 0.5 && !packaged && options.title.empty()) {
            titleTimer = 0.0;
            window->setTitle(std::format("Ayana Player - {:.0f} fps ({:.2f} ms)", timer.framesPerSecond(),
                                         timer.smoothedMilliseconds()));
        }
        // display.set_frame_rate_cap (D-191): the rest of this frame's share of a second, asleep.
        if (frameRateCap > 0.0f)
            std::this_thread::sleep_until(frameStart + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                           std::chrono::duration<double>(1.0 / frameRateCap)));
    }
    device->waitIdle();
    if (!options.frameStatsPath.empty()) {
        frameStats.size3D = static_cast<f64>(renderer.stats().size3D);
        log::info("Frame stats ({}): {}", options.frameStatsPath, frameStats.json("player", startScene));
        if (const scripting::StreamingStats st = scripts.streamingStats(); st.loaded > 0) // D-288
            log::info("World streaming: {} cells in, {} out, the longest frame of it {:.2f} ms", st.loaded, st.unloaded, st.longestMs);
        if (!frameStats.write(options.frameStatsPath, "player", startScene)) exitCode = 1;
    }
    csharp.detach();
    cpp.detach();
    scripts.shutdown();
    sound.shutdown();
    simulation.stop(scene);
    cameraPictures.shutdown();
    models.shutdown();
    materials.shutdown();
    fonts.shutdown();
    textures.shutdown();
    renderer.shutdown();
    return exitCode;
}
