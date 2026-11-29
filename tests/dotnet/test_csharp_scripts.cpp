// C# gameplay scripts end to end (D-057): write a project with .cs files, build it with dotnet, load it, run its
// Behaviours on a scene through the ScriptSystem. Leaves the project in build/test-projects/CSharpBasics for the
// headless player test (playtest_csharp).

#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>
#include <ayana/dotnet/CSharpScripts.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/Api.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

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

const char* kSpinner = R"(using Ayana;
using System.Numerics;

public class Spinner : Behaviour
{
    public float Speed = 90;
    public bool Loud;
    public string Label = "spin";
    public Vector3 Offset = new(1, 2, 3);
    [Expose] int hidden = 7;
    [Hide] public float NotShown;
    public int Updates;

    public override void OnStart()
    {
        Engine.Print($"Spinner start: {Name} speed {Speed} label {Label} loud {Loud} hidden {hidden}");
    }

    public override void OnUpdate(float dt)
    {
        Entity.Rotation += Speed * dt;
        Updates++;
        if (Updates == 3) Entity.Tag = "spun";
    }
}
)";

const char* kSpawner = R"(using Ayana;
using System.Numerics;

public class Spawner : Behaviour
{
    public override void OnStart()
    {
        var template = Scene.Find("Template");
        if (template is Entity t)
        {
            var copy = Scene.Spawn(t, new Vector3(5, 0, 0));
            Engine.Print($"spawned {copy?.Name}");
        }
    }
}

public class SelfDestruct : Behaviour
{
    int frames;
    public override void OnUpdate(float dt)
    {
        if (++frames == 2) Entity.Destroy();
    }
}

public class Crasher : Behaviour
{
    public override void OnUpdate(float dt)
    {
        string? nothing = null;
        Engine.Print(nothing!.Length.ToString());
    }
}
)";

struct LogCapture {
    std::shared_ptr<LogRingBuffer> ring = std::make_shared<LogRingBuffer>(512);
    LogCapture() { Logger::get().addSink(ring); }
    ~LogCapture() { Logger::get().removeSink(ring.get()); }
    std::vector<LogEntry> entries() const {
        std::vector<LogEntry> out;
        ring->copySince(0, out);
        return out;
    }
    const LogEntry* find(std::string_view text) const {
        static std::vector<LogEntry> cache;
        cache = entries();
        for (const LogEntry& e : cache)
            if (e.message.find(text) != std::string::npos) return &e;
        return nullptr;
    }
};

} // namespace

TEST_CASE("C# scripts: build, describe, run, spawn, destroy, errors") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpBasics";
    fs::remove_all(project);
    write(project / "Assets" / "Scripts" / "Spinner.cs", kSpinner);
    write(project / "Assets" / "Scripts" / "Gameplay" / "Spawner.cs", kSpawner);
    REQUIRE(dotnet::hasCSharpScripts(project));
    CHECK(dotnet::gameAssemblyStale(project, AYANA_MANAGED_DIR));

    const dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    CHECK(fs::exists(dotnet::gameAssembly(project)));
    CHECK_FALSE(dotnet::gameAssemblyStale(project, AYANA_MANAGED_DIR));
    MESSAGE("C# build: " << build.milliseconds << " ms");

    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);

    // Classes and their properties (public fields, [Expose], not [Hide] / non-supported types).
    const dotnet::ScriptClass* spinner = csharp.findClass("Spinner");
    REQUIRE(spinner);
    CHECK(csharp.findClass("Spawner"));
    CHECK(csharp.findClass("SelfDestruct"));
    std::vector<std::string> names;
    for (const scene::ScriptProperty& p : spinner->properties) names.push_back(p.name);
    CHECK(names == std::vector<std::string>{"Speed", "Loud", "Label", "Offset", "hidden", "Updates"});
    CHECK(spinner->find("Speed")->number == 90.0);
    CHECK((spinner->find("Loud")->type == scene::ScriptValueType::Bool));
    CHECK(spinner->find("Label")->text == "spin");
    CHECK(spinner->find("Offset")->vector.z == 3.0f);
    CHECK(spinner->find("hidden")->number == 7.0);

    // A scene with scripts; the Inspector overrode Speed and Label on the spinner.
    scene::Scene s{"Main"};
    const scene::EntityId wheel = s.create("Wheel");
    scene::CSharpScript cs{"Spinner", true, {}};
    scene::ScriptProperty speed;
    speed.name = "Speed";
    speed.number = 180.0;
    scene::ScriptProperty label;
    label.name = "Label";
    label.type = scene::ScriptValueType::String;
    label.text = "fast";
    cs.properties = {speed, label};
    s.set(wheel, cs);
    const scene::EntityId templ = s.create("Template");
    s.info(templ).active = false;
    s.set(templ, scene::CSharpScript{"SelfDestruct", true, {}});
    const scene::EntityId spawner = s.create("SpawnPoint");
    s.set(spawner, scene::CSharpScript{"Spawner", true, {}});
    const scene::EntityId crasher = s.create("Crasher");
    s.set(crasher, scene::CSharpScript{"Crasher", true, {}});

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
    lua.startScripts();
    CHECK(log.find("Spinner start: Wheel speed 180 label fast loud False hidden 7"));
    CHECK(log.find("spawned Template"));
    CHECK(csharp.instanceCount() == 4); // Wheel, SpawnPoint, Crasher, the spawned copy (the template is inactive)

    for (int i = 0; i < 3; ++i) lua.update(0.5f);
    CHECK(s.info(wheel).tag == "spun");
    // 180 degrees/s for 1.5 s: Rotation is world degrees around Z.
    lua.context();
    CHECK(std::abs(scripting::api::entity_rotation(lua.context(), wheel) - (270.0f - 360.0f)) < 0.01f);
    // The copy destroyed itself on its second update; its instance went with it.
    CHECK(csharp.instanceCount() == 3);
    CHECK(s.size() == 4);

    // The crasher's NullReferenceException: reported at its file and line, then paused.
    const LogEntry* crash = log.find("NullReferenceException");
    REQUIRE(crash);
    REQUIRE(crash->diagnostic);
    CHECK(crash->diagnostic->file.find("Spawner.cs") != std::string::npos);
    CHECK(crash->diagnostic->line == 31); // Engine.Print(nothing!.Length...)
    int crashes = 0;
    for (const LogEntry& e : log.entries()) crashes += e.message.find("NullReferenceException") != std::string::npos;
    CHECK(crashes == 1); // paused after the first

    csharp.detach();
    CHECK(csharp.instanceCount() == 0);
    lua.shutdown();

    // Save the project and its scene for the headless player test.
    assets::Project p;
    p.name = "CSharpBasics";
    p.root = project;
    p.startScene = "Scenes/Main.scene";
    REQUIRE(assets::saveProject(p));
    scene::Scene main{"Main"};
    const scene::EntityId w = main.create("Wheel");
    main.set(w, cs);
    fs::create_directories(project / "Assets" / "Scenes");
    REQUIRE_MESSAGE(scene::saveSceneFile(main, project / "Assets" / "Scenes" / "Main.scene", &error), error);
}

TEST_CASE("C# scripts: compile errors are located") {
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpBroken";
    fs::remove_all(project);
    write(project / "Assets" / "Scripts" / "Broken.cs", "using Ayana;\npublic class Broken : Behaviour\n{\n    int x = 1\n}\n");
    const dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    CHECK_FALSE(build.ok);
    REQUIRE_FALSE(build.diagnostics.empty());
    const Diagnostic& d = build.diagnostics.front();
    CHECK(d.file.find("Broken.cs") != std::string::npos);
    CHECK(d.line == 4);
    CHECK(d.code == "CS1002"); // ; expected
    CHECK((d.severity == DiagnosticSeverity::Error));
}
