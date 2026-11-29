// C++ gameplay modules end to end (D-060): write a project with Source/, build it with CMake against the staged
// SDK, load it, run its behaviours on a scene through the ScriptSystem. Leaves the project in
// build/test-projects/CppBasics for the headless player test (playtest_cpp).

#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>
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
AYANA_BEHAVIOUR(Spinner, AYANA_PROPERTY(Spinner, speed), AYANA_PROPERTY(Spinner, loud), AYANA_PROPERTY(Spinner, label),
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
    CHECK((spinner->find("loud")->type == scene::ScriptValueType::Bool));
    CHECK(spinner->find("label")->text == "spin");
    CHECK(spinner->find("offset")->vector.y == 2.0f);

    scene::Scene s{"Main"};
    const scene::EntityId wheel = s.create("Wheel");
    scene::NativeScript ns{"Spinner", true, {}};
    scene::ScriptProperty speed;
    speed.name = "speed";
    speed.number = 180.0;
    scene::ScriptProperty label;
    label.name = "label";
    label.type = scene::ScriptValueType::String;
    label.text = "fast";
    ns.properties = {speed, label};
    s.set(wheel, ns);
    const scene::EntityId templ = s.create("Template");
    s.info(templ).active = false;
    s.set(templ, scene::NativeScript{"SelfDestruct", true, {}});
    s.set(s.create("SpawnPoint"), scene::NativeScript{"Spawner", true, {}});
    s.set(s.create("NoSprite"), scene::NativeScript{"NoSprite", true, {}});
    s.set(s.create("Thrower"), scene::NativeScript{"Thrower", true, {}});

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
    main.set(main.create("Wheel"), ns);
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
