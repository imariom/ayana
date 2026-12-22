// C# gameplay scripts end to end (D-057): write a project with .cs files, build it with dotnet, load it, run its
// Behaviours on a scene through the ScriptSystem. Leaves the project in build/test-projects/CSharpBasics for the
// headless player test (playtest_csharp).

#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>
#include <ayana/dotnet/CSharpScripts.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/ScriptList.h>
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
    [Range(0, 360)] public float Speed = 90;
    public bool Loud;
    public string Label = "spin";
    public Vector3 Offset = new(1, 2, 3);
    [Expose] int hidden = 7;
    [Hide] public float NotShown;
    [Range(0, 9)] public int Updates;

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

public class Sparker : Behaviour
{
    public override void OnStart()
    {
        var sparks = new ParticleEmitter2D(Entity);
        sparks.Space = ParticleSpace.World;
        sparks.Emitting = false;
        Entity.Emit(5);
        Engine.Print($"sparks {Entity.ParticleCount()}");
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
    CHECK_FALSE(spinner->find("hidden")->hasRange());
    CHECK(spinner->find("Speed")->max == 360.0); // [Range]
    CHECK(spinner->find("Speed")->step == 0.0);
    CHECK(spinner->find("Updates")->step == 1.0); // an int: whole numbers

    // A scene with scripts; the Inspector overrode Speed and Label on the spinner.
    scene::Scene s{"Main"};
    const scene::EntityId wheel = s.create("Wheel");
    scene::ScriptEntry cs = scene::makeScript(scene::ScriptLanguage::CSharp, "Spinner");
    scene::ScriptProperty speed;
    speed.name = "Speed";
    speed.number = 180.0;
    scene::ScriptProperty label;
    label.name = "Label";
    label.type = scene::ScriptValueType::String;
    label.text = "fast";
    cs.properties = {speed, label};
    scene::addScript(s, wheel, cs);
    const scene::EntityId templ = s.create("Template");
    s.info(templ).active = false;
    scene::addScript(s, templ, scene::ScriptLanguage::CSharp, "SelfDestruct");
    const scene::EntityId spawner = s.create("SpawnPoint");
    scene::addScript(s, spawner, scene::ScriptLanguage::CSharp, "Spawner");
    const scene::EntityId crasher = s.create("Crasher");
    scene::addScript(s, crasher, scene::ScriptLanguage::CSharp, "Crasher");
    const scene::EntityId sparks = s.create("Sparks"); // particles from C# (D-088)
    s.set(sparks, scene::ParticleEmitter2D{});
    scene::addScript(s, sparks, scene::ScriptLanguage::CSharp, "Sparker");

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
    lua.startScripts();
    CHECK(log.find("Spinner start: Wheel speed 180 label fast loud False hidden 7"));
    CHECK(log.find("spawned Template"));
    CHECK(log.find("sparks 5"));
    CHECK((s.get<scene::ParticleEmitter2D>(sparks)->space == scene::ParticleEmitter2D::ParticleSpace::World));
    CHECK(csharp.instanceCount() == 5); // Wheel, SpawnPoint, Crasher, Sparks, the spawned copy (not the template)

    for (int i = 0; i < 3; ++i) lua.update(0.5f);
    CHECK(s.info(wheel).tag == "spun");
    // 180 degrees/s for 1.5 s: Rotation is world degrees around Z.
    lua.context();
    CHECK(std::abs(scripting::api::entity_rotation(lua.context(), wheel) - (270.0f - 360.0f)) < 0.01f);
    // The Inspector's side of a running script (D-317).
    const auto live = [&](std::string_view name) {
        for (const scene::ScriptProperty& p : lua.scriptProperties(wheel, s.get<scene::Scripts>(wheel)->entries[0].id))
            if (p.name == name) return p.number;
        return -1.0;
    };
    CHECK(live("Speed") == 180.0);
    speed.number = 45.0;
    lua.setScriptProperties(wheel, s.get<scene::Scripts>(wheel)->entries[0].id, std::span(&speed, 1));
    CHECK(live("Speed") == 45.0);
    // The copy destroyed itself on its second update; its instance went with it.
    CHECK(csharp.instanceCount() == 4);
    CHECK(s.size() == 5);

    // The crasher's NullReferenceException: reported at its file and line, then paused.
    const LogEntry* crash = log.find("NullReferenceException");
    REQUIRE(crash);
    REQUIRE(crash->diagnostic);
    CHECK(crash->diagnostic->file.find("Spawner.cs") != std::string::npos);
    CHECK(crash->diagnostic->line == 43); // Engine.Print(nothing!.Length...)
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
    scene::addScript(main, w, cs);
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

TEST_CASE("C# hot reload: state kept, new code runs, old code unloaded") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpReload";
    fs::remove_all(project);
    const fs::path file = project / "Assets" / "Scripts" / "Counter.cs";
    write(file, R"(using Ayana;
public enum Mode { Slow, Fast }
public class Counter : Behaviour
{
    public int Count;
    float total;
    public Mode Mode = Mode.Fast;
    public static int Statics;
    public override void OnStart() => Engine.Print("Counter start");
    public override void OnUpdate(float dt)
    {
        Count += 1;
        total += dt;
        Statics++;
        Entity.Tag = $"v1 {Count}";
    }
}
public class Gone : Behaviour { }
public class Crash : Behaviour
{
    public override void OnUpdate(float dt) => throw new System.Exception("v1 bug");
}
)");
    dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);

    dotnet::Host host;
    std::string error;
    REQUIRE(host.start(AYANA_MANAGED_DIR, error));
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);

    scene::Scene s{"Main"};
    const scene::EntityId counter = s.create("Counter");
    scene::addScript(s, counter, scene::ScriptLanguage::CSharp, "Counter");
    const scene::EntityId gone = s.create("Gone");
    scene::addScript(s, gone, scene::ScriptLanguage::CSharp, "Gone");
    const scene::EntityId crash = s.create("Crash");
    scene::addScript(s, crash, scene::ScriptLanguage::CSharp, "Crash");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE(csharp.attach(lua, error));
    lua.startScripts();
    for (int i = 0; i < 3; ++i) lua.update(0.1f);
    CHECK(s.info(counter).tag == "v1 3");
    CHECK(log.find("v1 bug")); // Crash is paused

    // Version 2: new behaviour, a new field, the enum reordered, Gone removed, Crash fixed.
    write(file, R"(using Ayana;
public enum Mode { Fast, Slow }
public class Counter : Behaviour
{
    public int Count;
    float total;
    public Mode Mode = Mode.Slow;
    public string Added = "new";
    public static int Statics;
    public override void OnStart() => Engine.Print("Counter start");
    public override void OnUpdate(float dt)
    {
        Count += 10;
        Statics++;
        Entity.Tag = $"v2 {Count} {Mode} {Added} {Statics} {total:0.0}";
    }
}
public class Crash : Behaviour
{
    public override void OnUpdate(float dt) => Entity.Name = "fixed";
}
)");
    build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    MESSAGE("C# rebuild: " << build.milliseconds << " ms");
    dotnet::CSharpScripts::ReloadStats stats;
    REQUIRE_MESSAGE(csharp.reloadGame(dotnet::gameAssembly(project), error, &stats), error);
    CHECK(stats.kept == 2);
    CHECK(stats.dropped == 1); // Gone
    CHECK_FALSE(csharp.findClass("Gone"));
    lua.update(0.1f);
    // Count kept (3 + 10), Mode kept by name, the new field's initializer, statics start over, total kept.
    CHECK(s.info(counter).tag == "v2 13 Fast new 1 0.3");
    CHECK(s.name(crash) == "fixed"); // the paused script runs again with the fix
    int starts = 0;
    for (const LogEntry& e : log.entries()) starts += e.message == "Counter start";
    CHECK(starts == 1); // no OnStart on reload
    CHECK(csharp.oldContextsAlive() == 0); // the old code was unloaded

    csharp.detach();
    lua.shutdown();
}

TEST_CASE("C# scripts: several on one object, in list order with Lua, kept apart through a hot reload") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpList";
    fs::remove_all(project);
    const auto source = [](const char* version) {
        return std::string(R"(using Ayana;
public class Mark : Behaviour
{
    public string Tag = "?";
    int count;
    void Say(string what) => Engine.Print($"@ {Tag} {what}");
    public override void OnEnable() => Say("enable");
    public override void OnStart() => Say("start");
    public override void OnUpdate(float dt) => Say($")") + version + R"( {++count}");
    public override void OnDisable() => Say("disable");
    public override void OnDestroy() => Say("destroy");
}
)";
    };
    const fs::path file = project / "Assets" / "Mark.cs";
    write(file, source("v1"));
    dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);

    scene::Scene s{"Main"};
    const scene::EntityId object = s.create("Object");
    const auto mark = [&](const char* tag) {
        scene::ScriptEntry e = scene::makeScript(scene::ScriptLanguage::CSharp, "Mark");
        e.properties = {{.name = "Tag", .type = scene::ScriptValueType::String, .text = tag}};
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
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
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

    write(file, source("v2"));
    build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::CSharpScripts::ReloadStats stats;
    REQUIRE_MESSAGE(csharp.reloadGame(dotnet::gameAssembly(project), error, &stats), error);
    CHECK(stats.kept == 2);
    takeEvents(log.ring, seen);
    CHECK(frame() == "second v2 3, first v2 3, lua"); // each kept its own, in the same places

    CHECK(scene::removeScript(s, object, first));
    CHECK(frame() == "first disable, first destroy, second v2 4, lua");
    CHECK(csharp.instanceCount() == 1);
    csharp.detach();
    CHECK(lua.instanceCount() == 1); // the Lua script goes on without C#
    CHECK(frame() == "lua");
    lua.shutdown();
}

TEST_CASE("C# scripts: scripts find, add and remove each other, and references follow a hot reload") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpFinding";
    fs::remove_all(project);
    const auto source = [](const char* version) {
        return std::string(R"(using System.Collections.Generic;
using Ayana;

public static class Out { public static void Say(string what) => Engine.Print($"@ {what}"); }
public interface IDamageable { int Damage(int amount); }
public class Health : Behaviour, IDamageable
{
    public int Hp = 100;
    public int Damage(int amount) => Hp -= amount;
    public override void OnEnable() => Out.Say("health enable");
    public override void OnStart() => Out.Say("health start");
    public override void OnDisable() => Out.Say("health disable");
    public override void OnDestroy() => Out.Say("health destroy");
}
public class Once : Behaviour
{
    public override void OnUpdate(float dt) => Out.Say($"once {Entity.RemoveScript(this)} {Entity.RemoveScript(this)}");
    public override void OnDisable() => Out.Say("once disable");
    public override void OnDestroy() => Out.Say("once destroy");
}
public class Bomb : Behaviour { public override void OnStart() => Entity.AddScript<Bomb>(); }
public class Picky : Behaviour { public Picky() => throw new System.InvalidOperationException("no thanks"); }
public class Keeper : Behaviour
{
    public int Swings { get; private set; } // kept in a field the compiler makes
    Health? health;            // cached in OnStart, which a hot reload doesn't run again
    IDamageable? anything;
    Behaviour? gone;
    public override void OnStart()
    {
        Entity player = Scene.Find("Player")!.Value;
        health = player.GetScript<Health>();
        Out.Say($"found {health != null} {player.TryGetScript(out Health? same) && same == health}");
        anything = player.GetScript<IDamageable>();
        Out.Say($"damaged {anything!.Damage(30)} {player.GetScripts<Health>().Count} {player.GetScripts<Behaviour>().Count}");
        Out.Say($"none {Entity.GetScript<Health>() == null} {Entity.TryGetScript(out Health? _)}");
        Out.Say($"sleeper {Scene.Find("Sleeper")!.Value.GetScript<Health>()!.Damage(1)}");
        Health added = Entity.AddScript<Health>()!;
        Out.Say($"added {added == Entity.GetScript<Health>()}");
        gone = added;
        Out.Say($"removed {Entity.RemoveScript(added)} {Entity.GetScript<Health>() == null}");
        Out.Say($"not mine {Entity.RemoveScript(health!)}");
        Out.Say($"picky {Entity.AddScript<Picky>() == null}");
    }
    public override void OnUpdate(float dt) =>
        Out.Say($")") + version + R"( {health?.Damage(1)} {anything?.Damage(1)} {gone != null} {health == Scene.Find("Player")!.Value.GetScript<Health>()} {++Swings}");
}
)";
    };
    const fs::path file = project / "Assets" / "Finding.cs";
    write(file, source("v1"));
    dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);

    scene::Scene s{"Main"};
    const auto add = [&s](const char* name, std::initializer_list<const char*> classes, bool active = true) {
        const scene::EntityId id = s.create(name);
        s.info(id).active = active;
        for (const char* c : classes) scene::addScript(s, id, scene::ScriptLanguage::CSharp, c);
        return id;
    };
    const scene::EntityId keeper = add("Keeper", {"Keeper"});
    const scene::EntityId player = add("Player", {"Health", "Health"});
    scene::addScript(s, player, scene::ScriptLanguage::Lua, "Health");
    const scene::EntityId sleeper = add("Sleeper", {"Health"}, false);

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
    u64 seen = 0;
    takeEvents(log.ring, seen);
    lua.startScripts();
    CHECK(takeEvents(log.ring, seen) ==
          "health enable, health enable, found True True, damaged 70 2 2, none True False, sleeper 99, "
          "health enable, health start, added True, health disable, removed True True, not mine False, "
          "picky True, health start, health start, health destroy");
    CHECK(s.get<scene::Scripts>(keeper)->entries.size() == 1); // the one that threw isn't left on the list
    s.info(sleeper).active = true;
    lua.update(0.1f);
    CHECK(takeEvents(log.ring, seen) == "health enable, health start, v1 69 68 True True 1");

    write(file, source("v2"));
    build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::CSharpScripts::ReloadStats stats;
    REQUIRE_MESSAGE(csharp.reloadGame(dotnet::gameAssembly(project), error, &stats), error);
    takeEvents(log.ring, seen);
    lua.update(0.1f);
    // The references point at the new objects (their Hp came along); the one to a removed script is null.
    CHECK(takeEvents(log.ring, seen) == "v2 67 66 False True 2");
    CHECK(csharp.oldContextsAlive() == 0); // nothing holds on to the old code

    const scene::EntityId once = add("Once", {"Once"});
    s.remove<scene::Scripts>(keeper);
    lua.update(0.1f);
    CHECK(takeEvents(log.ring, seen) == "once disable, once True False, once destroy");
    CHECK_FALSE(s.has<scene::Scripts>(once));
    add("Bomb", {"Bomb"});
    lua.update(0.1f);
    int stopped = 0;
    for (const LogEntry& e : log.entries())
        stopped += e.message.find("add_script: stopped after 32 add_script calls") != std::string::npos;
    CHECK(stopped >= 1);
    csharp.detach();
    lua.shutdown();
}

// S11: passing text to the engine made garbage on every call, for the game to collect later.
TEST_CASE("C# scripts: passing text to the engine, and running scripts, make no garbage") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpGarbage";
    fs::remove_all(project);
    write(project / "Assets" / "Garbage.cs", R"(using System;
using Ayana;

public class Garbage : Behaviour
{
    // Longer than the stack buffer, with characters of every UTF-8 length.
    static readonly string Long = string.Concat(System.Linq.Enumerable.Repeat("a é € 𝄞 ", 100));
    long before;
    int frames;

    void Calls()
    {
        Input.Down("space");
        Input.Pressed("a");
        Input.Axis("horizontal");
        Entity.Has("SpriteRenderer");
        _ = Entity.SpriteRenderer;
        Scene.Find("Nobody");
        Scene.FindTag("Nothing");
        Entity.Tag = "busy";
        Entity.Tag = Long;
    }

    public override void OnStart()
    {
        for (int i = 0; i < 100; ++i) Calls(); // warm up: the JIT, and the pool for long text
        long start = GC.GetAllocatedBytesForCurrentThread();
        for (int i = 0; i < 1000; ++i) Calls();
        long bytes = GC.GetAllocatedBytesForCurrentThread() - start;
        Engine.Print($"@ calls {bytes}");
        Engine.Print($"@ arrived {Entity.Tag == Long}");
    }

    public override void OnUpdate(float dt) => Input.Down("space");

    // From one late update to the next: a whole frame of the runtime calling scripts.
    public override void OnLateUpdate(float dt)
    {
        long now = GC.GetAllocatedBytesForCurrentThread();
        if (++frames > 100 && frames <= 110) Engine.Print($"@ frame {now - before}");
        before = GC.GetAllocatedBytesForCurrentThread();
    }
}
public class Other : Behaviour
{
    public override void OnUpdate(float dt) => Entity.Has("Light");
}
)");
    const dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);
    scene::Scene s{"Main"};
    const scene::EntityId e = s.create("Object");
    scene::addScript(s, e, scene::ScriptLanguage::CSharp, "Garbage");
    // Lua in between: C# is called twice per phase.
    scene::addScript(s, e, scene::ScriptLanguage::Lua, "quiet.lua");
    scene::addScript(s, e, scene::ScriptLanguage::CSharp, "Other");
    scene::PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, [](const std::string&) { return std::optional<std::string>("function on_update() end"); });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
    u64 seen = 0;
    takeEvents(log.ring, seen);
    lua.startScripts();
    CHECK(takeEvents(log.ring, seen) == "calls 0, arrived True");
    for (int i = 0; i < 110; ++i) lua.runFrame(1.0f / 60.0f, physics);
    std::string quiet;
    for (int i = 0; i < 10; ++i) quiet += (i ? ", " : "") + std::string("frame 0");
    CHECK(takeEvents(log.ring, seen) == quiet);
    csharp.detach();
    lua.shutdown();
}

TEST_CASE("C# scripts: a UI button's On Click calls a public method, with or without the sender") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpUi";
    fs::remove_all(project);
    write(project / "Assets" / "Menu.cs", R"(using Ayana;
public class Menu : Behaviour
{
    public int Plays;
    public void Play()
    {
        Plays++;
        UI.SetText("Label", $"played {Plays}"); // the UI helper (polish 3.21)
        UI.SetValue("Bar", Plays / 4f);
    }
    public void Quit(Entity sender) => Engine.Print($"@ quit from {sender.Name} {UI.GetText("Label")} {UI.Value("Bar")}");
    void Hidden() { }
}
)");
    const dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);
    scene::Scene s{"Main"};
    const scene::EntityId menu = s.create("Menu");
    scene::addScript(s, menu, scene::ScriptLanguage::CSharp, "Menu");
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
    button("Play", 0, "Play");
    button("Quit", 100, "Quit");
    button("Nope", 200, "Hidden");
    const scene::EntityId label = s.create("Label", canvas);
    s.set<scene::UiRect>(label);
    s.set<scene::UiText>(label);
    const scene::EntityId bar = s.create("Bar", canvas);
    s.set<scene::UiRect>(bar);
    s.set<scene::UiProgressBar>(bar);
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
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
    CHECK(takeEvents(log.ring, seen) == "quit from Quit played 2 0.5");
    CHECK(s.get<scene::UiText>(label)->text == "played 2");
    CHECK(s.get<scene::UiProgressBar>(bar)->value == doctest::Approx(0.5f));
    int warned = 0;
    for (const LogEntry& e : log.entries()) warned += e.message.find("no script on 'Menu' has a method of that name") != std::string::npos;
    CHECK(warned == 1); // a private method isn't callable
    // Plays went up twice: read it through a hot reload's state capture would be overkill; ask the script.
    write(project / "Assets" / "Menu.cs", R"(using Ayana;
public class Menu : Behaviour
{
    public int Plays;
    public void Play() => Plays++;
    public void Quit(Entity sender) => Engine.Print($"@ plays {Plays}");
}
)");
    REQUIRE(dotnet::buildGame(project, AYANA_MANAGED_DIR).ok);
    REQUIRE_MESSAGE(csharp.reloadGame(dotnet::gameAssembly(project), error), error);
    click(120);
    CHECK(takeEvents(log.ring, seen) == "plays 2");
    csharp.detach();
    lua.shutdown();
}

TEST_CASE("C# scripts: faults are reported, not fatal (async, constructors, threads, spawning, bad numbers)") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpSafety";
    fs::remove_all(project);
    write(project / "Assets" / "Scripts" / "Faults.cs", R"(using Ayana;
using System;
using System.Numerics;
using System.Threading.Tasks;

public class AsyncBoom : Behaviour
{
    public override async void OnStart()
    {
        await Task.Yield();
        Engine.Print($"after await on {Name}");
        throw new InvalidOperationException("async boom");
    }
}

public class ThrowsAtOnce : Behaviour
{
    public override async void OnStart() => throw new InvalidOperationException("at once boom");
}

public class CtorBoom : Behaviour
{
    public CtorBoom() { throw new InvalidOperationException("ctor boom"); }
}

public class StaticBoom : Behaviour
{
    static StaticBoom() { throw new InvalidOperationException("static boom"); }
}

public class OtherThread : Behaviour
{
    public override void OnStart()
    {
        Task.Run(() => Entity.Name = "from another thread").ContinueWith(_ => { }).Wait();
    }
}

public class NotANumber : Behaviour
{
    public override void OnUpdate(float dt) => Position = new Vector3(0f / 0f, 0, 0);
}

public class Spawns : Behaviour
{
    public override void OnStart() { if (Scene.Find("Template") is Entity t) Scene.Spawn(t); }
}

public class Fine : Behaviour
{
    public override void OnUpdate(float dt) => Entity.Rotation += 90 * dt;
}
)");
    const dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);

    scene::Scene s{"Main"};
    const auto add = [&s](const char* name, const char* cls) {
        const scene::EntityId id = s.create(name);
        scene::addScript(s, id, scene::ScriptLanguage::CSharp, cls);
        return id;
    };
    for (const char* cls : {"AsyncBoom", "ThrowsAtOnce", "CtorBoom", "StaticBoom", "OtherThread", "NotANumber", "Spawns"})
        add(cls, cls);
    const scene::EntityId templ = add("Template", "Spawns");
    s.info(templ).active = false;
    const scene::EntityId fine = add("Fine", "Fine");

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
    lua.startScripts();
    for (int i = 0; i < 4; ++i) lua.update(0.25f);

    // Each is an error with its cause; where there's a line of game code, it points there.
    const auto errorAbout = [&log](const char* text) -> const LogEntry* {
        const LogEntry* e = log.find(text);
        CAPTURE(text);
        REQUIRE(e);
        CHECK((e->level == LogLevel::Error));
        return e;
    };
    CHECK(log.find("after await on AsyncBoom")); // await continues on the game's thread, where the engine works
    for (const char* text : {"async boom", "at once boom", "ctor boom", "static boom"}) {
        const LogEntry* e = errorAbout(text);
        REQUIRE(e->diagnostic);
        CHECK(e->diagnostic->file.find("Faults.cs") != std::string::npos);
        CHECK(e->diagnostic->line > 0);
    }
    errorAbout("another thread");
    // Errors from engine calls point at the game's line, not into the engine's generated code.
    for (const char* text : {"not a finite number", "spawn: stopped"}) {
        const LogEntry* e = errorAbout(text);
        REQUIRE(e->diagnostic);
        CHECK(e->diagnostic->file.find("Faults.cs") != std::string::npos);
        CHECK(e->diagnostic->line > 0);
    }
    CHECK(s.name(s.find(s.guid(fine))) == "Fine");
    CHECK(s.size() < 80);
    CHECK(std::isfinite(s.transform(fine).rotation.z));
    CHECK(std::abs(scripting::api::entity_rotation(lua.context(), fine) - 90.0f) < 0.01f);
    csharp.detach();
    lua.shutdown();
}
TEST_CASE("C# scripts: the lifecycle (activation, enabling, fixed and late updates, destroying)") {
    LogCapture log;
    scene::registerReflection();
    const fs::path project = fs::path(AYANA_TEST_PROJECTS) / "CSharpLifecycle";
    fs::remove_all(project);
    write(project / "Assets" / "Scripts" / "Life.cs", R"(using Ayana;
public class Life : Behaviour
{
    string who = "";
    void Say(string what) => Engine.Print($"@ {who} {what}");
    public override void OnEnable() { who = Name; Say("enable"); }
    public override void OnStart() => Say("start");
    public override void OnUpdate(float dt) => Say("update");
    public override void OnFixedUpdate(float step) => Say($"fixed {step:F4}");
    public override void OnLateUpdate(float dt) => Say("late");
    public override void OnDisable() => Say("disable");
    public override void OnDestroy() => Say("destroy");
}
)");
    const dotnet::BuildResult build = dotnet::buildGame(project, AYANA_MANAGED_DIR);
    REQUIRE_MESSAGE(build.ok, build.output);
    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    dotnet::CSharpScripts csharp(host);
    REQUIRE_MESSAGE(csharp.loadGame(dotnet::gameAssembly(project), error), error);

    scene::Scene s{"Main"};
    const auto add = [&s](const char* name, bool active) {
        const scene::EntityId id = s.create(name);
        s.info(id).active = active;
        scene::addScript(s, id, scene::ScriptLanguage::CSharp, "Life");
        return id;
    };
    const scene::EntityId a = add("A", true);
    const scene::EntityId sleeper = add("Sleeper", false);
    const scene::EntityId plain = s.create("Plain");
    scene::PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, [](const std::string&) { return std::nullopt; });
    REQUIRE_MESSAGE(csharp.attach(lua, error), error);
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
    scene::addScript(s, plain, scene::ScriptLanguage::CSharp, "Life");
    CHECK(frame().starts_with("Plain enable, Plain start, "));
    s.remove<scene::Scripts>(plain);
    CHECK(frame().starts_with("Plain disable, Plain destroy, "));
    // Destroyed: told, whether on or off. Stop tells nothing.
    scripting::api::entity_destroy(lua.context(), sleeper);
    scripting::api::entity_destroy(lua.context(), a);
    const std::string last = frame();
    CHECK(last.find("Sleeper disable, Sleeper destroy") != std::string::npos);
    CHECK(last.find("A destroy") != std::string::npos);
    CHECK(csharp.instanceCount() == 0);
    scene::addScript(s, plain, scene::ScriptLanguage::CSharp, "Life");
    frame();
    csharp.detach();
    lua.shutdown();
    CHECK(takeEvents(log.ring, seen).empty());
}
