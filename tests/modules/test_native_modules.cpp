// C++ gameplay modules end to end (D-060): write a project with Source/, build it with CMake against the staged
// SDK, load it, run its behaviours on a scene through the ScriptSystem. Leaves the project in
// build/test-projects/CppBasics for the headless player test (playtest_cpp).

#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/Api.h>
#include <ayana/scripting/NativeModule.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
namespace fs = std::filesystem;

namespace {

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

const char* kCMake = R"(cmake_minimum_required(VERSION 3.28)
project(Game CXX)
find_package(AyanaModule REQUIRED)
ayana_add_module(Game)
)";

const char* kSpinner = R"(#include <ayana/module/Module.h>

using namespace ayana::module;

struct Spinner : Behaviour {
    float speed = 90.0f;
    bool loud = false;
    std::string label = "spin";
    Vec3 offset{1, 2, 3};
    int updates = 0;

    void onStart() override {
        engine::print("Spinner start: " + entity.name() + " speed " + std::to_string(static_cast<int>(speed)) + " label " +
                      label);
    }
    void onUpdate(float dt) override {
        entity.set_rotation(entity.rotation() + speed * dt);
        if (++updates == 3) entity.set_tag("spun");
    }
};
AYANA_BEHAVIOUR(Spinner, AYANA_PROPERTY_RANGE(Spinner, speed, 0, 360), AYANA_PROPERTY(Spinner, loud), AYANA_PROPERTY(Spinner, label),
                AYANA_PROPERTY(Spinner, offset));
)";

const char* kGameplay = R"(#include <ayana/module/Module.h>

using namespace ayana::module;

struct Spawner : Behaviour {
    void onStart() override {
        if (auto t = scene::find("Template")) {
            auto copy = scene::spawn(*t, Vec3{5, 0, 0});
            engine::print("spawned " + (copy ? copy->name() : std::string("nothing")));
        }
    }
};
AYANA_BEHAVIOUR(Spawner);

struct SelfDestruct : Behaviour {
    int frames = 0;
    void onUpdate(float) override {
        if (++frames == 2) entity.destroy();
    }
};
AYANA_BEHAVIOUR(SelfDestruct);

struct NoSprite : Behaviour {
    void onUpdate(float) override { entity.play(0, 4); } // no Sprite Renderer: an engine error
};
AYANA_BEHAVIOUR(NoSprite);

struct Thrower : Behaviour {
    void onUpdate(float) override { throw std::runtime_error("boom from C++"); }
};
AYANA_BEHAVIOUR(Thrower);
)";

struct LogCapture {
    std::shared_ptr<LogRingBuffer> ring = std::make_shared<LogRingBuffer>(512);
    LogCapture() { Logger::get().addSink(ring); }
    ~LogCapture() { Logger::get().removeSink(ring.get()); }
    int count(std::string_view text) const {
        std::vector<LogEntry> got;
        ring->copySince(0, got);
        int n = 0;
        for (const LogEntry& e : got) n += e.message.find(text) != std::string::npos;
        return n;
    }
};

// The events scripts reported since the last take(), as "Name event" joined by ", ".
std::string takeEvents(const std::shared_ptr<LogRingBuffer>& ring, u64& seen) {
    std::vector<LogEntry> entries;
    seen = ring->copySince(seen, entries);
    std::string out;
    for (const LogEntry& e : entries) {
        const auto at = e.message.find("@ ");
        if (at == std::string::npos) continue;
        if (!out.empty()) out += ", ";
        out += e.message.substr(at + 2);
    }
    return out;
}

} // namespace

TEST_CASE("C++ modules: build, describe, run, spawn, destroy, errors") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppBasics";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    write(project / "Source" / "Spinner.cpp", kSpinner);
    write(project / "Source" / "Gameplay" / "Gameplay.cpp", kGameplay);
    REQUIRE(scripting::hasNativeModule(project));
    CHECK(scripting::nativeModuleStale(project));

    const scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    CHECK_FALSE(scripting::nativeModuleStale(project));
    MESSAGE("C++ module build: " << build.milliseconds << " ms");

    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);
    scripting::BehaviourRuntime& rt = module.runtime();
    const scripting::ScriptClass* spinner = rt.findClass("Spinner");
    REQUIRE(spinner);
    CHECK(rt.findClass("Spawner"));
    CHECK(rt.classes().size() == 5);
    REQUIRE(spinner->properties.size() == 4);
    CHECK(spinner->find("speed")->number == 90.0);
    CHECK(spinner->find("speed")->max == 360.0);
    CHECK_FALSE(spinner->find("offset")->hasRange());
    CHECK((spinner->find("loud")->type == scene::ScriptValueType::Bool));
    CHECK(spinner->find("label")->text == "spin");
    CHECK(spinner->find("offset")->vector.y == 2.0f);

    scene::Scene s{"Main"};
    const scene::EntityId wheel = s.create("Wheel");
    scene::ScriptEntry ns = scene::makeScript(scene::ScriptLanguage::Cpp, "Spinner");
    scene::ScriptProperty speed;
    speed.name = "speed";
    speed.number = 180.0;
    scene::ScriptProperty label;
    label.name = "label";
    label.type = scene::ScriptValueType::String;
    label.text = "fast";
    ns.properties = {speed, label};
    scene::addScript(s, wheel, ns);
    const scene::EntityId templ = s.create("Template");
    s.info(templ).active = false;
    scene::addScript(s, templ, scene::ScriptLanguage::Cpp, "SelfDestruct");
    scene::addScript(s, s.create("SpawnPoint"), scene::ScriptLanguage::Cpp, "Spawner");
    scene::addScript(s, s.create("NoSprite"), scene::ScriptLanguage::Cpp, "NoSprite");
    scene::addScript(s, s.create("Thrower"), scene::ScriptLanguage::Cpp, "Thrower");

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(rt.attach(lua, error), error);
    lua.startScripts();
    CHECK(log.count("Spinner start: Wheel speed 180 label fast") == 1);
    CHECK(log.count("spawned Template") == 1);
    CHECK(rt.instanceCount() == 5);

    for (int i = 0; i < 3; ++i) lua.update(0.5f);
    CHECK(s.info(wheel).tag == "spun");
    CHECK(std::abs(scripting::api::entity_rotation(lua.context(), wheel) - (270.0f - 360.0f)) < 0.01f);
    // The Inspector's side of a running script (D-317).
    const auto live = [&](std::string_view name) {
        for (const scene::ScriptProperty& p : lua.scriptProperties(wheel, s.get<scene::Scripts>(wheel)->entries[0].id))
            if (p.name == name) return p.number;
        return -1.0;
    };
    CHECK(live("speed") == 180.0);
    speed.number = 45.0;
    lua.setScriptProperties(wheel, s.get<scene::Scripts>(wheel)->entries[0].id, std::span(&speed, 1));
    CHECK(live("speed") == 45.0);
    CHECK(rt.instanceCount() == 4); // the copy destroyed itself
    CHECK(s.size() == 5);
    // Each failing script reported once, then paused.
    CHECK(log.count("has no Sprite Renderer") == 1);
    CHECK(log.count("boom from C++ (in Thrower on 'Thrower'") == 1);

    rt.detach();
    CHECK(rt.instanceCount() == 0);
    lua.shutdown();
    module.unload();
    CHECK_FALSE(module.loaded());

    // The project and its scene for the headless player test.
    assets::Project p;
    p.name = "CppBasics";
    p.root = project;
    p.startScene = "Scenes/Main.scene";
    REQUIRE(assets::saveProject(p));
    scene::Scene main{"Main"};
    scene::addScript(main, main.create("Wheel"), ns);
    fs::create_directories(project / "Assets" / "Scenes");
    REQUIRE_MESSAGE(scene::saveSceneFile(main, project / "Assets" / "Scenes" / "Main.scene", &error), error);
}

TEST_CASE("C++ modules: compile errors are located") {
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppBroken";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    write(project / "Source" / "Broken.cpp",
          "#include <ayana/module/Module.h>\nstruct Broken : ayana::module::Behaviour {\n    void onUpdate(float) override { undeclared(); }\n};\n");
    const scripting::BuildResult build = scripting::buildNativeModule(project);
    CHECK_FALSE(build.ok);
    REQUIRE_FALSE(build.diagnostics.empty());
    const Diagnostic* d = nullptr;
    for (const Diagnostic& x : build.diagnostics)
        if (x.severity == DiagnosticSeverity::Error) d = &x;
    REQUIRE(d);
    CHECK(d->file.find("Broken.cpp") != std::string::npos);
    CHECK(d->line == 3);
}

TEST_CASE("C++ modules: a project copied to another folder still builds (polish 6.3)") {
    // Library/ goes along with a copied or moved project, and its build folder was configured for the old place.
    const fs::path original = fs::path(AYANA_TEST_PROJECTS) / "CppMoved";
    const fs::path copy = fs::path(AYANA_TEST_PROJECTS) / "CppMovedCopy";
    fs::remove_all(original);
    fs::remove_all(copy);
    write(original / "Source" / "CMakeLists.txt", kCMake);
    write(original / "Source" / "Mover.cpp",
          "#include <ayana/module/Module.h>\nstruct Mover : ayana::module::Behaviour {};\nAYANA_BEHAVIOUR(Mover);\n");
    REQUIRE_MESSAGE(scripting::buildNativeModule(original).ok, "the original builds");
    fs::copy(original, copy, fs::copy_options::recursive);
    write(copy / "Source" / "Mover.cpp", "#include <ayana/module/Module.h>\nstruct Mover : ayana::module::Behaviour {\n"
                                         "    int moved = 1;\n};\nAYANA_BEHAVIOUR(Mover);\n");
    const scripting::BuildResult build = scripting::buildNativeModule(copy);
    CHECK_MESSAGE(build.ok, build.output);
    CHECK_FALSE(scripting::nativeModuleStale(copy));
    fs::remove_all(original);
    fs::remove_all(copy);
}

TEST_CASE("C++ hot reload: state kept, new code runs, old build unloaded") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppReload";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    const fs::path file = project / "Source" / "Counter.cpp";
    write(file, R"(#include <ayana/module/Module.h>
#include <cstdio>
using namespace ayana::module;
static int statics = 0;
struct Counter : Behaviour {
    int count = 0;
    float total = 0;
    std::string label = "plain";
    void onStart() override { engine::print("Counter start"); }
    void onUpdate(float dt) override {
        ++count;
        total += dt;
        ++statics;
        entity.set_tag("v1 " + std::to_string(count));
    }
};
AYANA_BEHAVIOUR(Counter, AYANA_PROPERTY(Counter, label), AYANA_STATE(Counter, count), AYANA_STATE(Counter, total));
struct Gone : Behaviour {};
AYANA_BEHAVIOUR(Gone);
struct Crash : Behaviour {
    void onUpdate(float) override { throw std::runtime_error("v1 bug"); }
};
AYANA_BEHAVIOUR(Crash);
)");
    scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);

    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);
    CHECK_FALSE(module.runtime().findClass("Counter")->find("count")); // AYANA_STATE: not an Inspector property
    CHECK(module.runtime().findClass("Counter")->find("label"));

    scene::Scene s{"Main"};
    const scene::EntityId counter = s.create("Counter");
    scene::ScriptEntry ns = scene::makeScript(scene::ScriptLanguage::Cpp, "Counter");
    scene::ScriptProperty label;
    label.name = "label";
    label.type = scene::ScriptValueType::String;
    label.text = "fast";
    ns.properties = {label};
    scene::addScript(s, counter, ns);
    scene::addScript(s, s.create("Gone"), scene::ScriptLanguage::Cpp, "Gone");
    const scene::EntityId crash = s.create("Crash");
    scene::addScript(s, crash, scene::ScriptLanguage::Cpp, "Crash");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE(module.runtime().attach(lua, error));
    lua.startScripts();
    for (int i = 0; i < 3; ++i) lua.update(0.1f);
    CHECK(s.info(counter).tag == "v1 3");
    CHECK(log.count("v1 bug") == 1);
    const fs::path firstCopy = module.loadedCopy();

    write(file, R"(#include <ayana/module/Module.h>
#include <cstdio>
using namespace ayana::module;
static int statics = 0;
struct Counter : Behaviour {
    int count = 0;
    float total = 0;
    std::string label = "plain";
    std::string added = "new";
    void onStart() override { engine::print("Counter start"); }
    void onUpdate(float) override {
        count += 10;
        ++statics;
        char t[16];
        std::snprintf(t, sizeof(t), "%.1f", static_cast<double>(total));
        entity.set_tag("v2 " + std::to_string(count) + " " + label + " " + added + " " + std::to_string(statics) + " " + t);
    }
};
AYANA_BEHAVIOUR(Counter, AYANA_PROPERTY(Counter, label), AYANA_STATE(Counter, count), AYANA_STATE(Counter, total),
                AYANA_STATE(Counter, added));
struct Crash : Behaviour {
    void onUpdate(float) override { entity.set_name("fixed"); }
};
AYANA_BEHAVIOUR(Crash);
)");
    build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    MESSAGE("C++ rebuild: " << build.milliseconds << " ms");
    scripting::BehaviourRuntime::ReloadStats stats;
    REQUIRE_MESSAGE(module.reload(project, error, &stats), error);
    CHECK(stats.kept == 2);
    CHECK(stats.dropped == 1); // Gone
    CHECK(log.count("'Gone' is gone from the module") == 1);
    lua.update(0.1f);
    // count kept (3 + 10), the override kept, the new field's initializer, statics start over, total kept.
    CHECK(s.info(counter).tag == "v2 13 fast new 1 0.3");
    CHECK(s.name(crash) == "fixed"); // runs again with the fix
    CHECK(log.count("Counter start") == 1); // no onStart on reload
    CHECK_FALSE(fs::exists(firstCopy));     // the old build was unloaded and its copy deleted
    CHECK(module.runtime().instanceCount() == 2);

    // A build that can't load (here: missing) leaves the running one in place.
    fs::remove(scripting::nativeModuleLibrary(project));
    CHECK_FALSE(module.reload(project, error, &stats));
    CHECK(error.find("keeps running") != std::string::npos);
    CHECK(module.runtime().instanceCount() == 2);
    lua.update(0.1f);
    CHECK(s.info(counter).tag == "v2 23 fast new 2 0.3");

    module.runtime().detach();
    lua.shutdown();
}
TEST_CASE("C++ modules: the lifecycle (activation, enabling, fixed and late updates, destroying)") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppLifecycle";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    write(project / "Source" / "Life.cpp", R"(#include <ayana/module/Module.h>
using namespace ayana::module;
struct Life : Behaviour {
    std::string who;
    void say(const std::string& what) { engine::print("@ " + who + " " + what); }
    void onEnable() override { who = entity.name(); say("enable"); }
    void onStart() override { say("start"); }
    void onUpdate(float) override { say("update"); }
    void onFixedUpdate(float step) override {
        char t[32];
        std::snprintf(t, sizeof(t), "fixed %.4f", static_cast<double>(step));
        say(t);
    }
    void onLateUpdate(float) override { say("late"); }
    void onDisable() override { say("disable"); }
    void onDestroy() override { say("destroy"); }
};
AYANA_BEHAVIOUR(Life);
)");
    const scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);

    scene::Scene s{"Main"};
    const auto add = [&s](const char* name, bool active) {
        const scene::EntityId id = s.create(name);
        s.info(id).active = active;
        scene::addScript(s, id, scene::ScriptLanguage::Cpp, "Life");
        return id;
    };
    const scene::EntityId a = add("A", true);
    const scene::EntityId sleeper = add("Sleeper", false);
    const scene::EntityId plain = s.create("Plain");
    scene::PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(module.runtime().attach(lua, error), error);
    u64 seen = 0;
    takeEvents(log.ring, seen);
    lua.startScripts();
    CHECK(takeEvents(log.ring, seen) == "A enable, A start");
    const auto frame = [&](float dt = 1.0f / 60.0f) {
        lua.runFrame(dt, physics);
        return takeEvents(log.ring, seen);
    };
    CHECK(frame() == "A update, A fixed 0.0167, A late");
    CHECK(frame(2.0f / 60.0f) == "A update, A fixed 0.0167, A fixed 0.0167, A late");
    // Activated during Play, in Hierarchy order from then on.
    s.info(sleeper).active = true;
    CHECK(frame() == "Sleeper enable, Sleeper start, A update, Sleeper update, A fixed 0.0167, "
                     "Sleeper fixed 0.0167, A late, Sleeper late");
    s.info(sleeper).active = false;
    CHECK(frame() == "Sleeper disable, A update, A fixed 0.0167, A late");
    s.get<scene::Scripts>(a)->entries[0].enabled = false;
    CHECK(frame() == "A disable");
    s.info(sleeper).active = true; // on again: enabled, not started again
    CHECK(frame() == "Sleeper enable, Sleeper update, Sleeper fixed 0.0167, Sleeper late");
    // Added during Play, then removed.
    scene::addScript(s, plain, scene::ScriptLanguage::Cpp, "Life");
    CHECK(frame().starts_with("Plain enable, Plain start, "));
    s.remove<scene::Scripts>(plain);
    CHECK(frame().starts_with("Plain disable, Plain destroy, "));
    // Destroyed: told, whether on or off. Stop tells nothing.
    scripting::api::entity_destroy(lua.context(), sleeper);
    scripting::api::entity_destroy(lua.context(), a);
    const std::string last = frame();
    CHECK(last.find("Sleeper disable, Sleeper destroy") != std::string::npos);
    CHECK(last.find("A destroy") != std::string::npos);
    CHECK(module.runtime().instanceCount() == 0);
    scene::addScript(s, plain, scene::ScriptLanguage::Cpp, "Life");
    frame();
    module.runtime().detach();
    lua.shutdown();
    CHECK(takeEvents(log.ring, seen).empty());
}

TEST_CASE("C++ modules: several scripts on one object, in list order with Lua, kept apart through a hot reload") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppList";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    const auto source = [](const char* version) {
        return std::string(R"(#include <ayana/module/Module.h>
using namespace ayana::module;
struct Mark : Behaviour {
    std::string tag = "?";
    int count = 0;
    void say(const std::string& what) { engine::print("@ " + tag + " " + what); }
    void onEnable() override { say("enable"); }
    void onStart() override { say("start"); }
    void onUpdate(float) override { say(")") + version + R"( " + std::to_string(++count)); }
    void onDisable() override { say("disable"); }
    void onDestroy() override { say("destroy"); }
};
AYANA_BEHAVIOUR(Mark, AYANA_PROPERTY(Mark, tag), AYANA_STATE(Mark, count));
)";
    };
    write(project / "Source" / "Mark.cpp", source("v1"));
    scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);

    scene::Scene s{"Main"};
    const scene::EntityId object = s.create("Object");
    const auto mark = [&](const char* tag) {
        scene::ScriptEntry e = scene::makeScript(scene::ScriptLanguage::Cpp, "Mark");
        e.properties = {{.name = "tag", .type = scene::ScriptValueType::String, .text = tag}};
        return scene::addScript(s, object, e).id;
    };
    const Guid first = mark("first");
    scene::addScript(s, object, scene::ScriptLanguage::Lua, "between.lua");
    const Guid second = mark("second");

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) {
        return std::optional<std::string>("function on_enable() print('@ lua enable') end "
                                          "function on_start() print('@ lua start') end "
                                          "function on_update() print('@ lua') end");
    });
    REQUIRE_MESSAGE(module.runtime().attach(lua, error), error);
    u64 seen = 0;
    takeEvents(log.ring, seen);
    lua.startScripts();
    CHECK(takeEvents(log.ring, seen) ==
          "first enable, lua enable, second enable, first start, lua start, second start");
    const auto frame = [&] {
        lua.update(0.1f);
        return takeEvents(log.ring, seen);
    };
    CHECK(frame() == "first v1 1, lua, second v1 1");
    CHECK(scene::moveScript(*s.get<scene::Scripts>(object), second, 0));
    CHECK(frame() == "second v1 2, first v1 2, lua");

    write(project / "Source" / "Mark.cpp", source("v2"));
    build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    scripting::BehaviourRuntime::ReloadStats stats;
    REQUIRE_MESSAGE(module.reload(project, error, &stats), error);
    CHECK(stats.kept == 2);
    takeEvents(log.ring, seen);
    CHECK(frame() == "second v2 3, first v2 3, lua"); // each kept its own, in the same places

    CHECK(scene::removeScript(s, object, first));
    CHECK(frame() == "first disable, first destroy, second v2 4, lua");
    CHECK(module.runtime().instanceCount() == 1);
    module.runtime().detach();
    CHECK(lua.instanceCount() == 1); // the Lua script goes on without the module
    CHECK(frame() == "lua");
    lua.shutdown();
}

TEST_CASE("C++ modules: scripts find, add and remove each other") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppFinding";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    write(project / "Source" / "Finding.cpp", R"(#include <ayana/module/Module.h>
#include <string>
using namespace ayana::module;

static void say(const std::string& what) { engine::print("@ " + what); }

struct Damageable {
    virtual ~Damageable() = default;
    virtual int damage(int amount) = 0;
};
struct Health : Behaviour, Damageable {
    int hp = 100;
    int damage(int amount) override { return hp -= amount; }
    void onEnable() override { say("health enable"); }
    void onStart() override { say("health start"); }
    void onDisable() override { say("health disable"); }
    void onDestroy() override { say("health destroy"); }
};
AYANA_BEHAVIOUR(Health, AYANA_PROPERTY(Health, hp));
struct Unregistered : Behaviour {};
struct Once : Behaviour {
    int ran = 0;
    void onUpdate(float) override {
        const bool first = entity.remove_script(this);
        const bool second = entity.remove_script(this);
        ++ran; // the object is still alive: it goes once this call is over
        say("once " + std::to_string(first) + " " + std::to_string(second) + " " + std::to_string(ran));
    }
    void onDisable() override { say("once disable"); }
    void onDestroy() override { say("once destroy"); }
};
AYANA_BEHAVIOUR(Once);
struct Bomb : Behaviour {
    void onStart() override { entity.add_script<Bomb>(); }
};
AYANA_BEHAVIOUR(Bomb);
struct Finder : Behaviour {
    void onStart() override {
        const Entity player = *scene::find("Player");
        Health* health = player.get_script<Health>();
        say("found " + std::to_string(health != nullptr));
        // By an interface the script implements, and every one of them.
        say("damaged " + std::to_string(player.get_script<Damageable>()->damage(30)));
        say("two " + std::to_string(player.get_scripts<Health>().size()) + " " +
            std::to_string(player.get_scripts<Health>()[0] == health) + " first " + std::to_string(health->hp));
        say("none " + std::to_string(entity.get_script<Health>() == nullptr));
        // Switched off, on an inactive object: found all the same.
        const Entity sleeper = *scene::find("Sleeper");
        say("sleeper " + std::to_string(sleeper.get_script<Health>()->damage(1)));
        Health* added = entity.add_script<Health>();
        say("added " + std::to_string(added != nullptr && added == entity.get_script<Health>()));
        // One call a line where order matters: C++ doesn't say which side of a + runs first.
        const bool removed = entity.remove_script(added);
        const bool gone = entity.get_script<Health>() == nullptr;
        say("removed " + std::to_string(removed) + " " + std::to_string(gone));
        say("not mine " + std::to_string(entity.remove_script(health)) + " " + std::to_string(entity.remove_script(nullptr)));
        try {
            entity.add_script<Unregistered>();
        } catch (const ScriptError& e) {
            say(e.what());
        }
    }
};
AYANA_BEHAVIOUR(Finder);
)");
    const scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);

    scene::Scene s{"Main"};
    const auto add = [&s](const char* name, std::initializer_list<const char*> classes, bool active = true) {
        const scene::EntityId id = s.create(name);
        s.info(id).active = active;
        for (const char* c : classes) scene::addScript(s, id, scene::ScriptLanguage::Cpp, c);
        return id;
    };
    add("Finder", {"Finder"});
    const scene::EntityId player = add("Player", {"Health", "Health"});
    scene::addScript(s, player, scene::ScriptLanguage::Lua, "Health");
    const scene::EntityId sleeper = add("Sleeper", {"Health"}, false);

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(module.runtime().attach(lua, error), error);
    u64 seen = 0;
    takeEvents(log.ring, seen);
    lua.startScripts();
    CHECK(takeEvents(log.ring, seen) ==
          "health enable, health enable, found 1, damaged 70, two 2 1 first 70, none 1, sleeper 99, "
          "health enable, health start, added 1, health disable, removed 1 1, not mine 0 0, "
          "add_script: the class isn't registered with AYANA_BEHAVIOUR, health start, health start, health destroy");
    s.info(sleeper).active = true;
    lua.update(0.1f);
    CHECK(takeEvents(log.ring, seen) == "health enable, health start");

    const scene::EntityId once = add("Once", {"Once"});
    lua.update(0.1f);
    CHECK(takeEvents(log.ring, seen) == "once disable, once 1 0 1, once destroy");
    CHECK_FALSE(s.has<scene::Scripts>(once));
    lua.update(0.1f);
    CHECK(takeEvents(log.ring, seen).empty());

    add("Bomb", {"Bomb"});
    lua.update(0.1f);
    CHECK(log.count("add_script: stopped after 32 add_script calls inside one another") >= 1);
    module.runtime().detach();
    lua.shutdown();
}

TEST_CASE("C++ modules: a UI button's On Click calls a method registered with AYANA_METHOD") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppUi";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    write(project / "Source" / "Menu.cpp", R"(#include <ayana/module/Module.h>
#include <string>
using namespace ayana::module;
struct Menu : Behaviour {
    int plays = 0;
    void play() {
        engine::print("@ play " + std::to_string(++plays));
        ui::set_text("Label", "played " + std::to_string(plays)); // the UI helper (polish 3.21)
        ui::set_value("Bar", static_cast<float>(plays) / 4.0f);
        if (plays == 2) engine::print("@ ui " + ui::text("Label") + " " + std::to_string(ui::value("Bar")).substr(0, 4));
    }
    void quit(Entity sender) { engine::print("@ quit from " + sender.name()); }
    void secret() {}
};
AYANA_BEHAVIOUR(Menu, AYANA_METHOD(Menu, play), AYANA_PROPERTY(Menu, plays), AYANA_METHOD(Menu, quit));
struct Plain : Behaviour {};
AYANA_BEHAVIOUR(Plain);
)");
    const scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);
    CHECK(module.runtime().findClass("Menu")->find("plays")); // properties and methods in any order

    scene::Scene s{"Main"};
    const scene::EntityId menu = s.create("Menu");
    scene::addScript(s, menu, scene::ScriptLanguage::Cpp, "Menu");
    scene::addScript(s, menu, scene::ScriptLanguage::Cpp, "Plain");
    const scene::EntityId canvas = s.create("Canvas");
    scene::UiCanvas c;
    c.scaleMode = scene::UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const auto button = [&](const char* name, float y, const char* method) {
        const scene::EntityId b = s.create(name, canvas);
        scene::UiRect r;
        r.anchorMin = r.anchorMax = r.pivot = {0, 0};
        r.position = {0, y};
        r.size = {100, 40};
        s.set(b, r);
        scene::UiButton ub;
        ub.onClick = {menu, method};
        s.set(b, ub);
    };
    button("Play", 0, "play");
    button("Quit", 100, "quit");
    button("Secret", 200, "secret");
    const scene::EntityId label = s.create("Label", canvas);
    s.set<scene::UiRect>(label);
    s.set<scene::UiText>(label);
    const scene::EntityId bar = s.create("Bar", canvas);
    s.set<scene::UiRect>(bar);
    s.set<scene::UiProgressBar>(bar);
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(module.runtime().attach(lua, error), error);
    lua.startScripts();
    scene::updateUi(s, {800, 600});
    const auto click = [&](float y) {
        scene::UiInput in;
        in.pointerInside = true;
        in.pointer = {50, y};
        in.down = in.pressed = true;
        scene::updateUiInput(s, in);
        in.down = in.pressed = false;
        in.released = true;
        lua.queueUiEvents(scene::updateUiInput(s, in).events);
        lua.update(0.1f);
    };
    u64 seen = 0;
    takeEvents(log.ring, seen);
    click(20);
    click(20);
    click(120);
    click(220);
    CHECK(takeEvents(log.ring, seen) == "play 1, play 2, ui played 2 0.50, quit from Quit");
    CHECK(s.get<scene::UiText>(label)->text == "played 2");
    CHECK(log.count("no script on 'Menu' has a method of that name") == 1); // not registered
    module.runtime().detach();
    lua.shutdown();
}

TEST_CASE("C++ modules: timers and events, across languages and through a hot reload (M3-G step 4)") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CppCallbacks";
    fs::remove_all(project);
    write(project / "Source" / "CMakeLists.txt", kCMake);
    const auto source = [](const char* version) {
        return std::string(R"(#include <ayana/module/Module.h>
using namespace ayana::module;
struct Talker : Behaviour {
    void onStart() override {
        events::on("from lua", [](const Value& v) {
            engine::print(std::string("@ )") + version + R"( got ") + v.as_string());
            events::emit("from cpp", v.as_number() + 1); // a string: as_number() is 0
        });
        events::on("boom", [] { throw std::runtime_error("handler failed"); });
        timer::every(0.1, [] { engine::print("@ )" + version + R"( tick"); });
    }
};
AYANA_BEHAVIOUR(Talker);
)";
    };
    write(project / "Source" / "Talker.cpp", source("v1"));
    scripting::BuildResult build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    scripting::NativeModule module;
    std::string error;
    REQUIRE_MESSAGE(module.load(project, error), error);

    scene::Scene s{"Main"};
    scene::addScript(s, s.create("Cpp"), scene::ScriptLanguage::Cpp, "Talker");
    scene::addScript(s, s.create("Lua"), scene::ScriptLanguage::Lua, "lua.lua");
    scene::PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem scripts;
    scripts.init(s, &physics, nullptr, [](const std::string&) {
        return std::optional<std::string>(
            "events.on('from cpp', function(v) print(`@ lua got {v}`) end) "
            "function on_update() if game.frame() == 1 then print(`@ ran {events.emit('from lua', 'hi')}`) end end");
    });
    REQUIRE_MESSAGE(module.runtime().attach(scripts, error), error);
    u64 seen = 0;
    scripts.startScripts();
    takeEvents(log.ring, seen);
    const auto frame = [&] {
        scripts.runFrame(0.1f, physics);
        return takeEvents(log.ring, seen);
    };
    // Timers first, then on_update: Lua emits to C++, whose handler emits back to Lua, inside the same call.
    CHECK(frame() == "v1 tick, v1 got hi, lua got 1, ran 1");
    CHECK(frame() == "v1 tick");

    // A handler that throws pauses its script, like any callback; the emitter goes on.
    CHECK(scripts.execute("events.emit('boom')").text == "1");
    CHECK(log.count("handler failed") == 1);
    CHECK(frame().empty()); // paused: its timer is skipped

    // A rebuilt module's code can't run the old build's functions: they are dropped, with a warning.
    write(project / "Source" / "Talker.cpp", source("v2"));
    build = scripting::buildNativeModule(project);
    REQUIRE_MESSAGE(build.ok, build.output);
    REQUIRE_MESSAGE(module.reload(project, error), error);
    CHECK(log.count("were dropped by the reload") == 1);
    CHECK(scripts.execute("events.emit('from lua', 'again')").text == "0");
    CHECK(frame().empty());

    module.runtime().detach();
    scripts.shutdown();
}
