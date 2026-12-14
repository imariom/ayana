// ayana-player --headless (D-055). See Headless.h.

#include "Headless.h"

#include "DebuggerWait.h"
#include "CSharpGame.h"
#include "CppGame.h"

#include <ayana/scene/Ui.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>
#include <ayana/core/Types.h>
#include <ayana/platform/Event.h>
#include <ayana/platform/InputState.h>
#include <ayana/render/Camera2D.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/Api.h>
#include <ayana/scripting/SaveData.h>
#include <ayana/scripting/ScriptSystem.h>

#include <cmath>
#include <cstdio>
#include <cctype>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace ayana::runtime {

namespace {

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

struct Hold {
    platform::Key key;
    double start = 0.0, end = 1e30;
    bool down = false;
};

std::optional<Hold> parseHold(std::string_view spec) {
    const usize at = spec.find('@');
    if (at == std::string_view::npos) return std::nullopt;
    const std::optional<platform::Key> key = scripting::api::keyFromName(spec.substr(0, at));
    if (!key) return std::nullopt;
    Hold h{*key};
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
            log::error("--hold {}: expected KEY@START[-END] (seconds), e.g. d@0.5-2", spec);
            return 2;
        }
    }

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
    if (!project || !assetDb.open(project->assetsDir())) {
        log::error("No project at {}", options.projectPath);
        return 2;
    }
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

    scene::PhysicsSystem2D physics;
    platform::InputState input;
    scripting::ScriptSystem scripts;
    CSharpGame csharp;
    csharp.load(project->root, options.buildScripts, static_cast<CSharpGame::Mode>(options.csharpMode));
    CppGame cpp;
    cpp.load(project->root, options.buildScripts);
    auto loader = [&assetDb](const std::string& path) -> std::optional<std::string> {
        std::ifstream f(assetDb.absolutePath(path), std::ios::binary);
        if (!f) return std::nullopt;
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    bool restart = false;
    bool quit = false; // game.quit(): the playtest ends there ("exit": "quit")
    int restarts = 0;
    auto start = [&] {
        scene::PhysicsSettings2D settings = scene::PhysicsSettings2D::from(*project);
        settings.interpolate = false; // reports read where the bodies are (D-133)
        physics.start(scene, settings);
        scripts.init(scene, &physics, &input, loader, nullptr); // no audio
        csharp.attach(scripts);
        cpp.attach(scripts);
        scripts.setRestartHandler([&restart] { restart = true; });
        scripts.setQuitHandler([&quit] { quit = true; });
        scripts.setSaveFolder(options.saveDir.empty() ? scripting::SaveData::projectFolder(project->root)
                                                      : std::filesystem::path(options.saveDir));
        scripts.setSimulatedTime(now);
        scripts.seedRandom(options.seed);
        const auto viewSize = [&] {
            render::Camera2D camera;
            if (scene.mainCamera2D(camera, kViewHeight)) {
                const float ppu = camera.screenPixelsPerUnit(1.0f);
                scripts.setViewSize({kViewWidth / ppu, kViewHeight / ppu});
            }
        };
        viewSize();
        scripts.setSceneLoader(
            [&assetDb](const std::string& path, std::string& error) {
                return scene::loadSceneFile(assetDb.absolutePath(path), &error, &assetDb);
            },
            sceneAsset);
        scripts.setSceneChangedHandler(viewSize);
        if (options.waitForDebugger && restarts == 0)
            waitForDebugger([&csharp] { return csharp.debuggerAttached(); }, options.debuggerTimeout);
        scripts.startScripts();
    };
    log::info("Playtest: {} for {} s (seed {})", sceneAsset, options.maxSeconds, options.seed);
    start();

    const u64 frames = static_cast<u64>(std::llround(options.maxSeconds / kStep));
    u64 frame = 0;
    for (; frame < frames; ++frame) {
        now = static_cast<double>(frame) * kStep;
        input.beginFrame();
        for (Hold& h : holds) {
            const bool want = now >= h.start && now < h.end;
            if (want == h.down) continue;
            platform::Event e;
            e.type = want ? platform::EventType::KeyDown : platform::EventType::KeyUp;
            e.key = h.key;
            input.handle(e);
            h.down = want;
        }
        scripts.setSimulatedTime(now);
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
                                c.at = {r->screenRect.x + r->screenRect.z * 0.5f, r->screenRect.y + r->screenRect.w * 0.5f};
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
        const float gameDt = scripts.runFrame(dt, physics); // game time: scaled, 0 while paused (D-175)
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
            scripts.shutdown();
            physics.stop(scene);
            scene = initialScene;
            start();
        }
    }
    now = static_cast<double>(frame) * kStep;

    // The report.
    std::string watches;
    for (const std::string& w : options.watch) {
        if (!watches.empty()) watches += ",\n";
        watches += "    " + jsonString(w) + ": " + evaluateWatch(scripts, scene, w);
    }
    csharp.detach();
    cpp.detach();
    scripts.shutdown();
    physics.stop(scene);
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
