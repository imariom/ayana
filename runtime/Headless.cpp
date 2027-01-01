// ayana-player --headless (D-055). See Headless.h.

#include "Headless.h"

#include <ayana/core/Files.h>
#include "DebuggerWait.h"
#include "CSharpGame.h"
#include "CppGame.h"
#include "Mods.h"

#include <ayana/core/CrashReport.h>
#include <ayana/scene/Ui.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/core/JobSystem.h>
#include <ayana/core/Log.h>
#include <ayana/core/Types.h>
#include <ayana/platform/Event.h>
#include <ayana/platform/InputState.h>
#include <ayana/render/Camera2D.h>
#include <ayana/scene/Physics3D.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Localization.h>
#include <ayana/scene/AssetPreloader.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/Api.h>
#include <ayana/scripting/SaveData.h>
#include <ayana/scripting/ScriptSystem.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <chrono>
#include <csignal>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace ayana::runtime {

namespace {

volatile std::sig_atomic_t stopAsked = 0; // Ctrl+C, or the server's manager

constexpr double kStep = 1.0 / 60.0;          // the fixed simulation step
constexpr float kViewWidth = 1280.0f;         // the view a 2D game camera is sized for (points)
constexpr float kViewHeight = 720.0f;

std::string jsonString(std::string_view s) {
    std::string out = "\"";
    for (const char ch : s) {
        const auto u = static_cast<unsigned char>(ch);
        if (ch == '"') out += "\\\"";
        else if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else if (ch == '\t') out += "\\t";
        else if (u < 0x20) out += std::format("\\u{:04x}", u);
        else out += ch;
    }
    return out + "\"";
}

const char* levelName(LogLevel l) {
    switch (l) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warn: return "warning";
    case LogLevel::Error: return "error";
    }
    return "info";
}

// Every log entry of the run, stamped with the simulated time. A message repeated in a row is one item with a
// count (a script printing every frame would otherwise fill the report).
class Capture final : public LogSink {
public:
    explicit Capture(const double& now) : m_now(now) {}
    struct Item {
        double time; // the first time
        LogEntry entry;
        u64 count = 1;
    };
    void write(const LogEntry& entry) override {
        if (!m_entries.empty() && sameMessage(m_entries.back().entry, entry)) ++m_entries.back().count;
        else m_entries.push_back({m_now, entry});
    }
    const std::vector<Item>& entries() const { return m_entries; }

private:
    const double& m_now;
    std::vector<Item> m_entries;
};

// --hold: a key, a mouse button ("mouse_left"), a gamepad button ("pad_a", "pad2_a") or a gamepad axis at a value
// ("pad_left_x=0.5"), held from START to END (M3-G step 9). Gamepad N has the platform id N.
struct Hold {
    enum class Kind { Key, Mouse, PadButton, PadAxis } kind = Kind::Key;
    platform::Key key = platform::Key::Unknown;
    platform::MouseButton mouse = platform::MouseButton::Left;
    platform::GamepadButton button = platform::GamepadButton::South;
    platform::GamepadAxis axis = platform::GamepadAxis::LeftX;
    float value = 0.0f;
    u32 pad = 0;
    double start = 0.0, end = 1e30;
    bool down = false;
};

std::optional<Hold> parseHold(std::string_view spec) {
    const usize at = spec.find('@');
    if (at == std::string_view::npos) return std::nullopt;
    std::string_view what = spec.substr(0, at);
    Hold h;
    if (what.starts_with("mouse_")) {
        const auto b = scripting::api::mouseButtonFromName(what.substr(6));
        if (!b) return std::nullopt;
        h.kind = Hold::Kind::Mouse;
        h.mouse = *b;
    } else if (what.starts_with("pad")) {
        what.remove_prefix(3);
        h.pad = 1;
        if (!what.empty() && what[0] >= '1' && what[0] <= '4') {
            h.pad = static_cast<u32>(what[0] - '0');
            what.remove_prefix(1);
        }
        if (!what.starts_with("_")) return std::nullopt;
        what.remove_prefix(1);
        if (const usize eq = what.find('='); eq != std::string_view::npos) {
            const auto a = scripting::api::padAxisFromName(what.substr(0, eq));
            if (!a) return std::nullopt;
            try {
                h.value = std::clamp(std::stof(std::string(what.substr(eq + 1))), -1.0f, 1.0f);
            } catch (...) {
                return std::nullopt;
            }
            h.kind = Hold::Kind::PadAxis;
            h.axis = *a;
        } else {
            const auto b = scripting::api::padButtonFromName(what);
            if (!b) return std::nullopt;
            h.kind = Hold::Kind::PadButton;
            h.button = *b;
        }
    } else {
        const std::optional<platform::Key> key = scripting::api::keyFromName(what);
        if (!key) return std::nullopt;
        h.key = *key;
    }
    const std::string times(spec.substr(at + 1));
    const usize dash = times.find('-', 1);
    try {
        h.start = std::stod(times.substr(0, dash));
        if (dash != std::string::npos) h.end = std::stod(times.substr(dash + 1));
    } catch (...) {
        return std::nullopt;
    }
    return h.end > h.start ? std::optional<Hold>(h) : std::nullopt;
}

// A Lua string literal for `s`.
std::string luaString(std::string_view s) {
    std::string out = "\"";
    for (const char ch : s) {
        if (ch == '"' || ch == '\\') out += '\\';
        out += ch;
    }
    return out + "\"";
}

// --watch: "=<Lua expression>", "Name.script.variable" (the object's script variable), or "Name.<path>" (an
// API property or component field: Player.position, Player.SpriteRenderer.fps). Returns the JSON value or
// {"error": ...}.
std::string evaluateWatch(scripting::ScriptSystem& scripts, const scene::Scene& scene, const std::string& watch) {
    auto result = [](const scripting::ScriptSystem::Result& r) {
        return r.ok ? r.text : "{\"error\": " + jsonString(r.text) + "}";
    };
    if (!watch.empty() && watch[0] == '=') return result(scripts.evaluateJson(watch.substr(1)));
    const usize dot = watch.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 == watch.size())
        return "{\"error\": \"expected Name.path, Name.script.variable or =expression\"}";
    const std::string name = watch.substr(0, dot);
    const std::string path = watch.substr(dot + 1);
    scene::EntityId entity = scene::kNoEntity;
    for (const scene::EntityId e : scene.all())
        if (scene.name(e) == name) {
            entity = e;
            break;
        }
    if (entity == scene::kNoEntity) return "{\"error\": " + jsonString("no object named '" + name + "'") + "}";
    if (path.rfind("script.", 0) == 0) return result(scripts.scriptVariableJson(entity, path.substr(7)));
    return result(scripts.evaluateJson("scene.find(" + luaString(name) + ")." + path));
}

} // namespace

int runHeadless(const HeadlessOptions& options) {
    // stdout carries the report; the log goes to stderr (and into the report).
    ConsoleLogSink::sendAllToStderr(true);
    double now = 0.0;
    auto capture = std::make_shared<Capture>(now);
    Logger::get().addSink(capture);

    std::vector<Hold> holds;
    for (const std::string& spec : options.hold) {
        if (std::optional<Hold> h = parseHold(spec)) holds.push_back(*h);
        else {
            log::error("--hold {}: expected KEY@START[-END] (seconds), e.g. d@0.5-2, mouse_left@1, pad_a@1-2, "
                       "pad2_left_x=0.5@1",
                       spec);
            return 2;
        }
    }
    std::vector<u32> pads; // the gamepads the holds use: connected in pad order at the start
    for (const Hold& h : holds)
        if ((h.kind == Hold::Kind::PadButton || h.kind == Hold::Kind::PadAxis) &&
            std::find(pads.begin(), pads.end(), h.pad) == pads.end())
            pads.push_back(h.pad);
    std::sort(pads.begin(), pads.end());

    // --mouse X,Y@T (screen pixels) and --wheel [DX,]DY@T (M3-G step 9).
    struct Move {
        math::vec2 to{};
        double time = 0.0;
        bool done = false;
    };
    std::vector<Move> moves, wheels;
    const auto parseMove = [](const std::string& spec, bool wheel) -> std::optional<Move> {
        const usize at = spec.find('@');
        if (at == std::string::npos) return std::nullopt;
        const std::string xy = spec.substr(0, at);
        const usize comma = xy.find(',');
        Move m;
        try {
            if (comma == std::string::npos) {
                if (!wheel) return std::nullopt;
                m.to = {0.0f, std::stof(xy)};
            } else {
                m.to = {std::stof(xy.substr(0, comma)), std::stof(xy.substr(comma + 1))};
            }
            m.time = std::stod(spec.substr(at + 1));
        } catch (...) {
            return std::nullopt;
        }
        return m;
    };
    for (const std::string& spec : options.mouse) {
        if (auto m = parseMove(spec, false)) moves.push_back(*m);
        else {
            log::error("--mouse {}: expected X,Y@T (screen pixels, seconds), e.g. 960,540@1", spec);
            return 2;
        }
    }
    for (const std::string& spec : options.wheel) {
        if (auto m = parseMove(spec, true)) wheels.push_back(*m);
        else {
            log::error("--wheel {}: expected [DX,]DY@T, e.g. 1@0.5", spec);
            return 2;
        }
    }
    math::vec2 mouseAt{static_cast<float>(options.screenWidth) * 0.5f, static_cast<float>(options.screenHeight) * 0.5f};

    // --click TARGET@T: an element's name, or "X,Y" in screen pixels.
    struct Click {
        std::string target;
        math::vec2 at{-1.0f, -1.0f};
        double time = 0.0;
        int stage = 0; // 0 waiting, 1 pressed, 2 done
    };
    std::vector<Click> clicks;
    scene::UiPadMemory pad;
    for (const std::string& spec : options.click) {
        const usize at = spec.rfind('@');
        Click c;
        try {
            if (at == std::string::npos) throw std::invalid_argument("no @");
            c.time = std::stod(spec.substr(at + 1));
            c.target = spec.substr(0, at);
            if (const usize comma = c.target.find(','); comma != std::string::npos && !c.target.empty() &&
                                                        (std::isdigit(static_cast<unsigned char>(c.target[0])) != 0))
                c.at = {std::stof(c.target.substr(0, comma)), std::stof(c.target.substr(comma + 1))};
        } catch (...) {
            log::error("--click {}: expected NAME@SECONDS or X,Y@SECONDS", spec);
            return 2;
        }
        clicks.push_back(c);
    }

    assets::AssetDatabase assetDb;
    std::optional<assets::Project> project = assets::openProject(options.projectPath);
    if (!project || !assetDb.open(project->assetsDir(), project->packagesDir())) {
        log::error("No project at {}", options.projectPath);
        return 2;
    }
    const bool packaged = !options.packagedLibraries.empty();
    installCrashReports(options.crashDir.empty() ? (packaged ? scripting::SaveData::userFolder(project->name) / "Crashes"
                                                             : project->root / "Library" / "Crashes")
                                                 : std::filesystem::path(options.crashDir),
                        project->name);
    if (!options.debugCrash.empty() && !crashOnPurpose(options.debugCrash)) return 2;
    GameMods gameMods; // D-408
    gameMods.open(*project, !options.modsDir.empty() ? std::filesystem::path(options.modsDir)
                            : !options.saveDir.empty() ? std::filesystem::path(options.saveDir) / "Mods"
                            : packaged ? scripting::SaveData::userFolder(project->name) / "Mods" : std::filesystem::path(), assetDb, !options.modsDir.empty());
    scene::loadStrings(assetDb, project->language); // text.get and UI Text keys (D-191)
    const std::string sceneAsset = options.scene.empty() ? project->startScene : options.scene;
    std::string error;
    std::optional<scene::Scene> loaded =
        sceneAsset.empty() ? std::nullopt : scene::loadSceneFile(assetDb.absolutePath(sceneAsset), &error, &assetDb);
    if (!loaded) {
        log::error("Can't open the scene '{}': {}", sceneAsset, error.empty() ? "no start scene" : error);
        return 2;
    }
    scene::Scene scene = std::move(*loaded);
    const scene::Scene initialScene = scene;

    JobSystem jobs(1);
    scene::AssetPreloader preloader; // nothing is drawn, so nothing needs loading: assets.progress is 1 at once
    preloader.init(assetDb, jobs, nullptr, nullptr);
    scene::PhysicsSystem2D physics;
    scene::Simulation simulation; // every kind of physics the game runs (D-240)
    simulation.add(physics);
    const std::unique_ptr<scene::Physics3D> physics3D = scene::createPhysics3D(); // null in a build without it
    if (physics3D) simulation.add(*physics3D);
    platform::InputState input;
    scripting::ScriptSystem scripts;
    CSharpGame csharp;
    CppGame cpp;
    if (packaged) {
        csharp.loadPackaged(options.packagedLibraries);
        cpp.loadPackaged(options.packagedLibraries);
    } else {
        csharp.load(project->root, options.buildScripts, static_cast<CSharpGame::Mode>(options.csharpMode));
        cpp.load(project->root, options.buildScripts);
    }
    auto loader = [&assetDb](const std::string& path) -> std::optional<std::string> {
        return readTextFile(assetDb.absolutePath(path));
    };
    bool restart = false;
    bool quit = false; // game.quit(): the playtest ends there ("exit": "quit")
    int restarts = 0;
    auto start = [&] {
        scene::PhysicsSettings2D settings = scene::PhysicsSettings2D::from(*project);
        settings.interpolate = false; // reports read where the bodies are (D-133)
        physics.start(scene, settings);
        if (physics3D) {
            scene::PhysicsSettings3D settings3D = scene::PhysicsSettings3D::from(*project, &assetDb);
            settings3D.interpolate = false;
            physics3D->start(scene, settings3D);
        }
        scripts.setDebugDrawing(true); // a playtest is development: draw.* counts its shapes
        scripts.init(scene, &simulation, &input, loader, nullptr); // no audio
        csharp.attach(scripts);
        cpp.attach(scripts);
        scripts.setRestartHandler([&restart] { restart = true; });
        scripts.setQuitHandler([&quit] { quit = true; });
        scripts.setSaveFolder(options.saveDir.empty() ? (packaged ? scripting::SaveData::userFolder(project->name)
                                                                : scripting::SaveData::projectFolder(project->root))
                                                      : std::filesystem::path(options.saveDir));
        scripts.setAnalytics(*project, false);
        scripts.setMods(gameMods.list());
        scripts.setInputActions(&*project); // after the save folder: the rebinds (D-182)
        // Display settings (D-191): the playtest's screen; requests are recorded, nothing to apply them to.
        scripting::api::DisplaySettings display;
        display.width = options.screenWidth;
        display.height = options.screenHeight;
        scripts.setDisplay(display);
        scripts.setSimulatedTime(now);
        scripts.seedRandom(options.seed);
        const auto viewSize = [&] {
            render::Camera2D camera;
            const math::vec4 part = scene.screenPartOf(scene.mainCamera()).pixels({kViewWidth, kViewHeight}); // a split screen's, or with bars
            if (scene.mainCamera2D(camera, part.w)) {
                const float ppu = camera.screenPixelsPerUnit(1.0f);
                scripts.setViewSize({part.z / ppu, part.w / ppu});
            }
        };
        viewSize();
        scripts.setPreloader(&preloader);
        scripts.setAssets(&assetDb);
        scripts.setSceneLoader(
            [&assetDb](const std::string& path, std::string& error) {
                return scene::loadSceneFile(assetDb.absolutePath(path), &error, &assetDb);
            },
            sceneAsset);
        scripts.setSceneChangedHandler(viewSize);
        if (options.waitForDebugger && restarts == 0)
            waitForDebugger([&csharp] { return csharp.debuggerAttached(); }, options.debuggerTimeout);
        if (restarts == 0) scripts.setOnlineStart(options.online);
        gameMods.addTo(scene);
        scripts.startScripts();
        gameMods.keep(scripts);
    };
    if (options.endless) log::info("Server: {}, until it's stopped", sceneAsset);
    else log::info("Playtest: {} for {} s (seed {})", sceneAsset, options.maxSeconds, options.seed);
    if (options.online.kind != scripting::ScriptSystem::OnlineStart::Kind::Alone) { // stopped, it says goodbye to the others
        std::signal(SIGINT, [](int) { stopAsked = 1; });
        std::signal(SIGTERM, [](int) { stopAsked = 1; });
    }
    start();

    const u64 frames = options.endless ? ~u64{0} : static_cast<u64>(std::llround(options.maxSeconds / kStep));
    auto next = std::chrono::steady_clock::now(); // with others, in real time
    u64 frame = 0;
    for (; frame < frames && !stopAsked; ++frame) {
        if (scripts.online()) {
            next += std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(kStep));
            const auto clock = std::chrono::steady_clock::now();
            if (next > clock) std::this_thread::sleep_until(next);
            else if (clock - next > std::chrono::milliseconds(250)) next = clock; // it can't catch up
        } else {
            next = std::chrono::steady_clock::now();
        }
        now = static_cast<double>(frame) * kStep;
        input.beginFrame();
        if (frame == 0)
            for (const u32 id : pads) {
                platform::Event e;
                e.type = platform::EventType::GamepadAdded;
                e.gamepadId = id;
                input.handle(e);
            }
        for (Hold& h : holds) {
            const bool want = now >= h.start && now < h.end;
            if (want == h.down) continue;
            platform::Event e;
            switch (h.kind) {
            case Hold::Kind::Key:
                e.type = want ? platform::EventType::KeyDown : platform::EventType::KeyUp;
                e.key = h.key;
                break;
            case Hold::Kind::Mouse:
                e.type = want ? platform::EventType::MouseButtonDown : platform::EventType::MouseButtonUp;
                e.mouseButton = h.mouse;
                e.x = mouseAt.x;
                e.y = mouseAt.y;
                break;
            case Hold::Kind::PadButton:
                e.type = want ? platform::EventType::GamepadButtonDown : platform::EventType::GamepadButtonUp;
                e.gamepadId = h.pad;
                e.gamepadButton = h.button;
                break;
            case Hold::Kind::PadAxis:
                e.type = platform::EventType::GamepadAxisMoved;
                e.gamepadId = h.pad;
                e.gamepadAxis = h.axis;
                e.axisValue = want ? h.value : 0.0f;
                break;
            }
            input.handle(e);
            h.down = want;
        }
        for (Move& m : moves) { // the headless screen has one pixel per point
            if (m.done || now < m.time) continue;
            platform::Event e;
            e.type = platform::EventType::MouseMove;
            e.x = m.to.x;
            e.y = m.to.y;
            e.dx = m.to.x - mouseAt.x;
            e.dy = m.to.y - mouseAt.y;
            input.handle(e);
            mouseAt = m.to;
            m.done = true;
        }
        for (Move& w : wheels) {
            if (w.done || now < w.time) continue;
            platform::Event e;
            e.type = platform::EventType::MouseWheel;
            e.wheelX = w.to.x;
            e.wheelY = w.to.y;
            input.handle(e);
            w.done = true;
        }
        scripts.setSimulatedTime(now);
        scripts.setScreen({static_cast<float>(options.screenWidth), static_cast<float>(options.screenHeight)}, 1.0f,
                          mouseAt);
        const float dt = static_cast<float>(kStep);
        // Game UI (D-107): laid out, then the simulated clicks (pressed one frame, released the next).
        {
            const math::vec2 screen{static_cast<float>(options.screenWidth), static_cast<float>(options.screenHeight)};
            scene::updateUi(scene, screen);
            scene::UiInput ui;
            for (Click& c : clicks) {
                if (c.stage == 2 || now < c.time) continue;
                if (c.at.x < 0.0f) // an element: its center
                    for (const scene::EntityId e : scene.all())
                        if (scene.name(e) == c.target)
                            if (const scene::UiRect* r = scene.get<scene::UiRect>(e)) {
                                c.at = scene::uiShownCenter(*r);
                                break;
                            }
                if (c.at.x < 0.0f) {
                    log::warn("--click: no UI element named '{}'", c.target);
                    c.stage = 2;
                    continue;
                }
                ui.pointerInside = true;
                ui.pointer = c.at;
                ui.down = c.stage == 0;
                ui.pressed = c.stage == 0;
                ui.released = c.stage == 1;
                ++c.stage;
                break; // one at a time
            }
            scene::readUiKeys(input, pad, ui); // --hold tab@1, down@1.2, enter@1.4 ...
            const scene::UiFrame uiFrame = scene::updateUiInput(scene, ui);
            if (uiFrame.usedKeys) scene::consumeUiKeys(input, uiFrame.typing);
            scripts.queueUiEvents(uiFrame.events);
        }
        const float gameDt = scripts.runFrame(dt, simulation); // game time: scaled, 0 while paused (D-175)
        scene.update(gameDt, true);                          // sprite clocks, rotators and particles
        if (quit) {
            ++frame;
            break;
        }
        scene::updateUi(scene, {static_cast<float>(options.screenWidth), static_cast<float>(options.screenHeight)});
        if (restart) { // game.restart(): back to the scene as it was loaded
            restart = false;
            ++restarts;
            csharp.detach();
            cpp.detach();
            scripts.shutdown(true);
            simulation.stop(scene);
            scene = initialScene;
            start();
        }
    }
    now = static_cast<double>(frame) * kStep;

    if (const scripting::StreamingStats st = scripts.streamingStats(); st.loaded > 0) // D-288
        log::info("World streaming: {} cells in, {} out, the longest frame of it {:.2f} ms", st.loaded, st.unloaded, st.longestMs);
    // The report.
    std::string watches;
    for (const std::string& w : options.watch) {
        if (!watches.empty()) watches += ",\n";
        watches += "    " + jsonString(w) + ": " + evaluateWatch(scripts, scene, w);
    }
    csharp.detach();
    cpp.detach();
    scripts.shutdown();
    simulation.stop(scene);
    Logger::get().removeSink(capture.get());

    usize errors = 0, warnings = 0;
    std::string logJson;
    for (const Capture::Item& item : capture->entries()) {
        const LogEntry& e = item.entry;
        errors += e.level == LogLevel::Error ? item.count : 0;
        warnings += e.level == LogLevel::Warn ? item.count : 0;
        if (!logJson.empty()) logJson += ",\n";
        logJson += std::format("    {{\"time\": {:.4f}, \"level\": \"{}\", \"message\": {}", item.time, levelName(e.level),
                               jsonString(e.message));
        if (item.count > 1) logJson += std::format(", \"count\": {}", item.count);
        if (e.diagnostic) {
            const Diagnostic& d = *e.diagnostic;
            logJson += std::format(", \"diagnostic\": {{\"file\": {}, \"line\": {}, \"column\": {}, \"severity\": \"{}\", "
                                   "\"code\": {}, \"message\": {}}}",
                                   jsonString(d.file), d.line, d.column, toString(d.severity), jsonString(d.code),
                                   jsonString(d.message));
        }
        logJson += "}";
    }
    const std::string report = std::format(
        "{{\n  \"format\": \"ayana-playtest\",\n  \"version\": 1,\n  \"project\": {},\n  \"scene\": {},\n"
        "  \"seed\": {},\n  \"step\": {:.9g},\n  \"frames\": {},\n  \"seconds\": {:.4f},\n  \"exit\": \"{}\",\n"
        "  \"restarts\": {},\n  \"errors\": {},\n  \"warnings\": {},\n  \"watch\": {{\n{}\n  }},\n  \"log\": [\n{}\n  ]\n}}\n",
        jsonString(project->name), jsonString(sceneAsset), options.seed, kStep, frame, now, quit ? "quit" : "max-seconds", restarts, errors, warnings,
        watches, logJson);
    if (!options.reportFile.empty()) {
        std::ofstream f(options.reportFile, std::ios::binary);
        f << report;
        if (!f) {
            std::fprintf(stderr, "Can't write %s\n", options.reportFile.c_str());
            return 2;
        }
    }
    if (options.reportToStdout) {
        std::fwrite(report.data(), 1, report.size(), stdout);
        std::fflush(stdout);
    }
    return errors ? 1 : 0;
}

} // namespace ayana::runtime
