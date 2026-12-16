// Faults a game or a scene can contain must never take the process down (polish phase 2, step 2.1). Each of these
// used to crash or freeze it: docs/milestones/scripting-design.md, S1 to S3.
#include <ayana/core/Log.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <map>
#include <string>

using namespace ayana;
using namespace ayana::scene;

namespace {

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

EntityId body(Scene& s, const char* name, Collider2D collider = {}) {
    const EntityId id = s.create(name);
    s.set(id, RigidBody2D{});
    s.set(id, collider);
    return id;
}

bool finite(const math::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

void simulate(Scene& s) {
    PhysicsSystem2D physics;
    physics.start(s);
    for (int i = 0; i < 30; ++i) physics.step(s, 1.0f / 60.0f);
    physics.stop(s);
}

struct Warnings {
    std::shared_ptr<LogRingBuffer> ring = std::make_shared<LogRingBuffer>(256);
    Warnings() { Logger::get().addSink(ring); }
    ~Warnings() { Logger::get().removeSink(ring.get()); }
    bool mention(std::string_view text) const {
        std::vector<LogEntry> entries;
        ring->copySince(0, entries);
        for (const LogEntry& e : entries)
            if (e.message.find(text) != std::string::npos) return true;
        return false;
    }
};

} // namespace

TEST_CASE("physics: sizes and values that Box2D rejects don't crash, and the object is named") {
    registerReflection();
    const auto with = [](auto change) {
        Collider2D c;
        change(c);
        return c;
    };
    Scene s;
    body(s, "Zero box", with([](Collider2D& c) { c.size = {0, 0}; }));
    body(s, "Negative circle", with([](Collider2D& c) { c.shape = ColliderShape2D::Circle; c.radius = -1.0f; }));
    body(s, "NaN circle", with([](Collider2D& c) { c.shape = ColliderShape2D::Circle; c.radius = kNan; }));
    body(s, "Flat capsule", with([](Collider2D& c) { c.shape = ColliderShape2D::Capsule; c.size = {0, 0}; }));
    body(s, "Bad offset", with([](Collider2D& c) { c.offset = {kInf, 0}; }));
    body(s, "Bad material", with([](Collider2D& c) { c.density = -1.0f; c.friction = kNan; c.restitution = -2.0f; }));
    const EntityId flat = body(s, "Scale zero");
    s.transform(flat).scale = {0, 0, 1};
    const EntityId lost = body(s, "NaN position");
    s.transform(lost).position = {kNan, 0, 0};
    const EntityId drag = body(s, "Bad damping");
    s.get<RigidBody2D>(drag)->linearDamping = -3.0f;
    s.get<RigidBody2D>(drag)->gravityScale = kInf;
    // A dynamic child of a parent with scale zero: the parent's transform can't be inverted.
    const EntityId parent = s.create("Zero parent");
    s.transform(parent).scale = {0, 0, 0};
    const EntityId child = body(s, "Child of zero");
    s.setParent(child, parent, kNoEntity, false);
    const EntityId fine = body(s, "Fine");

    Warnings warnings;
    simulate(s);
    CHECK(s.transform(fine).position.y < -0.5f); // the rest of the world carried on
    for (const EntityId id : s.all()) {
        CAPTURE(s.name(id));
        if (id != lost) CHECK(finite(s.transform(id).position));
    }
    CHECK(warnings.mention("NaN position"));
    CHECK(warnings.mention("Zero box"));
    CHECK(warnings.mention("Scale zero"));
}

TEST_CASE("physics: invalid values handed to a running world are ignored") {
    physics::World2D world;
    physics::BodyDef def;
    def.type = physics::BodyType::Dynamic;
    const physics::BodyId b = world.createBody(def);
    world.addCircle(b, 0.5f, {0, 0}, {});
    world.setTransform(b, {kNan, 0}, 0.0f);
    world.setTransform(b, {0, 0}, kInf);
    world.setVelocity(b, {kInf, 0});
    world.applyImpulse(b, {0, kNan});
    world.setGravity({kNan, kNan});
    CHECK_FALSE(world.raycast({kNan, 0}, {1, 1}));
    world.step(0.1f);
    CHECK(std::isfinite(world.position(b).x));
    CHECK(std::isfinite(world.velocity(b).y));
    CHECK(std::isfinite(world.gravity().y));
}

TEST_CASE("scripts: a value that isn't a number is a script error, and changes nothing") {
    registerReflection();
    Scene s;
    const EntityId id = body(s, "A");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    for (const char* line :
         {"scene.find('A').position = vec(0/0, 0, 0)", "scene.find('A').local_position = vec(0, 1/0, 0)",
          "scene.find('A').rotation = 0/0", "scene.find('A').rotation_3d = vec(0, 0/0, 0)",
          "scene.find('A'):look_at(vec(1/0, 0, 0))", "scene.find('A'):look_at(vec(1, 0, 0), vec(0, 0/0, 0))",
          "scene.find('A').scale = vec(-1/0, 1, 1)",
          "scene.find('A').velocity = vec(0/0, 0, 0)", "scene.find('A'):apply_impulse(vec(1/0, 0, 0))",
          "physics.raycast(vec(0/0, 0, 0), vec(1, 1, 0))", "scene.spawn(scene.find('A'), vec(0/0, 0, 0))"}) {
        CAPTURE(line);
        const auto r = lua.execute(line);
        CHECK_FALSE(r.ok);
        CHECK(r.text.find("not a finite number") != std::string::npos);
    }
    CHECK(finite(s.transform(id).position));
    CHECK(finite(s.transform(id).scale));
    CHECK(s.size() == 1);
    // Written through a component, it still can't reach physics.
    CHECK(lua.execute("scene.find('A').Collider2D.radius = 0/0").ok);
    physics.step(s, 0.1f);
}

TEST_CASE("scripts: 3D rotation, directions and look_at (D-228)") {
    registerReflection();
    Scene s;
    const EntityId parent = s.create("Parent");
    s.transform(parent).rotation = math::quat::fromEuler({0.3f, 1.2f, -0.4f});
    s.transform(parent).scale = {2.0f, 2.0f, 2.0f};
    const EntityId id = s.create("A", parent);
    PhysicsSystem2D physics;
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    const auto point = [&](math::vec3 local) { return math::rotate(s.worldRotation(id), local); };
    const auto is = [](math::vec3 a, math::vec3 b) { return math::length(a - b) < 1e-3f; };

    REQUIRE(lua.execute("scene.find('A').rotation_3d = vec(20, 40, 10)").ok);
    CHECK(math::nearlyEqualRotation(s.worldRotation(id),
                                    math::quat::fromEuler({math::radians(20.0f), math::radians(40.0f), math::radians(10.0f)})));
    REQUIRE(lua.execute("scene.find('A').rotation = 70").ok);
    CHECK(math::nearlyEqualRotation(s.worldRotation(id),
                                    math::quat::fromEuler({math::radians(20.0f), math::radians(40.0f), math::radians(70.0f)})));

    REQUIRE(lua.execute("scene.find('A').position = vec(1, 2, 3)").ok);
    REQUIRE(lua.execute("scene.find('A'):look_at(vec(4, 6, 3))").ok);
    CHECK(is(point({0, 0, -1}), {0.6f, 0.8f, 0.0f}));
    CHECK(is(point({0, 1, 0}), {-0.8f, 0.6f, 0.0f})); // its top as near to Y as it can be
    const auto r = lua.execute("local a = scene.find('A') assert(vector.magnitude(a.forward - vec(0.6, 0.8, 0)) < 0.001 and "
                               "vector.magnitude(a.up - vec(-0.8, 0.6, 0)) < 0.001 and vector.magnitude(a.right - vec(0, 0, 1)) < 0.001)");
    CAPTURE(r.text);
    CHECK(r.ok);
    REQUIRE(lua.execute("scene.find('A'):look_at(vec(1, 9, 3))").ok); // straight up
    CHECK(is(point({0, 0, -1}), {0.0f, 1.0f, 0.0f}));
    REQUIRE(lua.execute("scene.find('A'):look_at(vec(1, 2, -8), vec(-3, 0, 0))").ok);
    CHECK(is(point({0, 0, -1}), {0.0f, 0.0f, -1.0f}));
    CHECK(is(point({0, 1, 0}), {-1.0f, 0.0f, 0.0f}));
    const math::quat before = s.worldRotation(id);
    REQUIRE(lua.execute("local a = scene.find('A') a:look_at(a.position)").ok);
    CHECK(math::nearlyEqualRotation(s.worldRotation(id), before));
    CHECK_FALSE(lua.execute("scene.find('A'):look_at(vec(0, 0, 0), vec(0, 0, 0))").ok);
}

TEST_CASE("scripts: spawns that never end stop with an error") {
    registerReflection();
    const auto run = [](const char* source) {
        Scene s;
        const EntityId templ = s.create("Template");
        s.info(templ).active = false;
        addScript(s, templ, ScriptLanguage::Lua, "bomb.lua");
        addScript(s, s.create("Starter"), ScriptLanguage::Lua, "bomb.lua");
        scripting::ScriptSystem lua;
        Warnings warnings;
        lua.init(s, nullptr, nullptr, [source](const std::string&) -> std::optional<std::string> { return source; });
        lua.startScripts();
        lua.update(1.0f / 60.0f);
        CHECK(warnings.mention("spawn"));
        return s.size();
    };
    // Each copy spawns another from on_start: stopped by the nesting limit.
    CHECK(run("function on_start(self) scene.spawn(scene.find('Template')) end") < 80);
    // Each spawns two: stopped by the number of spawns from on_start in one frame.
    CHECK(run("function on_start(self) for i = 1, 2 do pcall(scene.spawn, scene.find('Template')) end "
              "scene.spawn(scene.find('Template')) end") < 3000);
}

// S12: nothing stopped a script from taking all the machine's memory.
TEST_CASE("scripts: Lua memory is capped; the script that needs more is paused and its memory freed") {
    registerReflection();
    std::map<std::string, std::string> files{
        {"hog.lua", "kept = {} function on_update() for i = 1, 1000 do kept[#kept + 1] = string.rep('x', 1048576) .. #kept end end"},
        {"neighbour.lua", "frames = 0 function on_update(self) frames = frames + 1 local t = {} for i = 1, 100 do t[i] = tostring(i) end end"},
        {"giant.lua", "local s = string.rep('x', 400000000)"},
    };
    Scene s;
    const EntityId hog = s.create("Hog"), neighbour = s.create("Neighbour");
    addScript(s, hog, ScriptLanguage::Lua, "hog.lua");
    addScript(s, neighbour, ScriptLanguage::Lua, "neighbour.lua");
    addScript(s, s.create("Giant"), ScriptLanguage::Lua, "giant.lua");
    scripting::ScriptSystem lua;
    lua.setLuaMemoryLimit(32u << 20);
    Warnings warnings;
    lua.init(s, nullptr, nullptr, [&files](const std::string& path) -> std::optional<std::string> { return files.at(path); });
    lua.startScripts(); // one allocation far over the limit, while a file loads
    CHECK(warnings.mention("out of memory: Lua scripts may use 32 MB"));
    CHECK(warnings.mention("giant.lua is paused"));
    for (int i = 0; i < 5; ++i) lua.update(1.0f / 60.0f);
    CHECK(warnings.mention("hog.lua is paused"));
    CHECK(lua.luaMemory() < (8u << 20)); // freed
    CHECK(lua.scriptVariableJson(neighbour, "frames").text == "5"); // the others never noticed
    CHECK_FALSE(warnings.mention("neighbour.lua is paused"));
    CHECK(lua.execute("scene.find('Hog'):script('hog')").text == "nil");

    // The Console runs into the same limit, and carries on.
    const auto r = lua.execute("local t = {} while true do t[#t + 1] = string.rep('y', 1048576) .. #t end");
    CHECK_FALSE(r.ok);
    CHECK(r.text.find("out of memory") != std::string::npos);
    CHECK(lua.execute("1 + 1").text == "2");
    CHECK(lua.luaMemory() < (8u << 20));

    // Fix the file: the script starts again from nothing.
    files["hog.lua"] = "function on_enable(self) self.tag = 'enabled' end function on_start(self) self.tag = self.tag .. ' started' end";
    CHECK(lua.reload("hog.lua").ok());
    CHECK(s.info(hog).tag == "enabled started");
    lua.update(1.0f / 60.0f);
    CHECK(lua.scriptVariableJson(neighbour, "frames").text == "6");
}

TEST_CASE("scripts: running out of memory inside a spawn doesn't take the engine down") {
    registerReflection();
    Scene s;
    const EntityId templ = s.create("Template");
    s.info(templ).active = false;
    addScript(s, templ, ScriptLanguage::Lua, "heavy.lua");
    addScript(s, s.create("Spawner"), ScriptLanguage::Lua, "spawner.lua");
    scripting::ScriptSystem lua;
    lua.setLuaMemoryLimit(8u << 20);
    Warnings warnings;
    lua.init(s, nullptr, nullptr, [](const std::string& path) -> std::optional<std::string> {
        if (path == "heavy.lua")
            return "held = {} function on_start() for i = 1, 3 do held[#held + 1] = string.rep('z', 1048576) .. i end end";
        return "function on_update() scene.spawn(scene.find('Template')) end";
    });
    lua.startScripts();
    // Each copy keeps 3 MB: the third runs out in the middle of its spawn, and the ones after it find room.
    for (int i = 0; i < 20; ++i) lua.update(1.0f / 60.0f);
    CHECK(warnings.mention("out of memory"));
    CHECK(lua.execute("1 + 1").text == "2");
    CHECK(lua.luaMemory() <= (9u << 20));
}

// S12: game.restart() as a game starts restarted it every frame, for ever, without a word.
TEST_CASE("scripts: a restart loop stops with an error; restarts that play a while are fine") {
    registerReflection();
    const auto run = [](const char* source, int frames) {
        Scene s;
        addScript(s, s.create("Game"), ScriptLanguage::Lua, "game.lua");
        const Scene initial = s;
        scripting::ScriptSystem lua;
        PhysicsSystem2D physics;
        bool restart = false;
        int restarts = 0;
        auto ring = std::make_shared<LogRingBuffer>(4096);
        Logger::get().addSink(ring);
        const auto start = [&] {
            physics.start(s);
            lua.init(s, &physics, nullptr, [source](const std::string&) -> std::optional<std::string> { return source; });
            lua.setRestartHandler([&restart] { restart = true; });
            lua.startScripts();
        };
        start();
        for (int i = 0; i < frames; ++i) {
            lua.runFrame(1.0f / 60.0f, physics);
            if (!restart) continue;
            restart = false;
            ++restarts;
            lua.shutdown();
            physics.stop(s);
            s = initial;
            start();
        }
        std::vector<LogEntry> entries;
        ring->copySince(0, entries);
        Logger::get().removeSink(ring.get());
        int errors = 0;
        for (const LogEntry& e : entries)
            errors += e.level == LogLevel::Error && e.message.find("game.restart()") != std::string::npos;
        return std::pair{restarts, errors};
    };
    CHECK(run("function on_start() game.restart() end", 100) == std::pair{10, 1});
    CHECK(run("function on_update() game.restart() end", 100) == std::pair{10, 1});
    // Every half second, twenty times: a game that restarts, not a loop.
    CHECK(run("local n = 0 function on_update() n = n + 1 if n == 30 then game.restart() end end", 610) ==
          std::pair{20, 0});
}
