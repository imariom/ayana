// The script lifecycle (polish phase 2.3, D-094): which callbacks run, when and in what order, including for
// objects activated and scripts added during Play (docs/milestones/scripting-design.md, S7 and S8).
#include <ayana/core/Log.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {

constexpr float kFrame = 1.0f / 60.0f;

// What the scripts reported since the last take(), as "Name event" joined by ", ".
struct Events {
    std::shared_ptr<LogRingBuffer> ring = std::make_shared<LogRingBuffer>(4096);
    u64 seen = 0;
    Events() { Logger::get().addSink(ring); }
    ~Events() { Logger::get().removeSink(ring.get()); }
    std::string take() {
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
};

const char* kLife = R"(
local name
local function say(what) print("@ " .. name .. " " .. what) end
function on_enable(self) name = self.name say("enable") end
function on_start(self) say("start") end
function on_update(self, dt) say("update") end
function on_fixed_update(self, step) say(string.format("fixed %.4f", step)) end
function on_late_update(self, dt) say("late") end
function on_disable(self) say("disable") end
function on_destroy(self) say("destroy") end
function on_trigger_enter(self, other) say("trigger " .. other.name) end
)";

struct Game {
    Scene scene;
    PhysicsSystem2D physics;
    scripting::ScriptSystem lua;
    Events events;
    std::map<std::string, std::string> files{{"life.lua", kLife}};

    Game() { registerReflection(); }
    EntityId add(const char* name, const char* script = "life.lua", bool active = true) {
        const EntityId id = scene.create(name);
        scene.info(id).active = active;
        if (script) addScript(scene, id, ScriptLanguage::Lua, script);
        return id;
    }
    void play() {
        physics.start(scene);
        lua.init(scene, &physics, nullptr, [this](const std::string& path) -> std::optional<std::string> {
            const auto it = files.find(path);
            if (it == files.end()) return std::nullopt;
            return it->second;
        });
        lua.startScripts();
    }
    std::string frame(float dt = kFrame) {
        lua.runFrame(dt, physics);
        return events.take();
    }
    void console(const std::string& source) { REQUIRE_MESSAGE(lua.execute(source).ok, lua.execute(source).text); }
};

} // namespace

TEST_CASE("lifecycle: enable and start, then each frame update, fixed steps, late update") {
    Game g;
    g.add("A");
    g.add("B");
    g.play();
    CHECK(g.events.take() == "A enable, B enable, A start, B start");
    CHECK(g.frame() == "A update, B update, A fixed 0.0167, B fixed 0.0167, A late, B late");
    // A longer frame runs more fixed steps of the same size; a very short one, none.
    CHECK(g.frame(2 * kFrame) ==
          "A update, B update, A fixed 0.0167, B fixed 0.0167, A fixed 0.0167, B fixed 0.0167, A late, B late");
    CHECK(g.frame(kFrame / 4) == "A update, B update, A late, B late");
}

TEST_CASE("lifecycle: an object activated during Play starts its script; off and on again enables, never restarts") {
    Game g;
    const EntityId sleeper = g.add("Sleeper", "life.lua", false);
    g.play();
    CHECK(g.events.take().empty());
    CHECK(g.frame().empty());
    g.scene.info(sleeper).active = true;
    CHECK(g.frame() == "Sleeper enable, Sleeper start, Sleeper update, Sleeper fixed 0.0167, Sleeper late");
    g.scene.info(sleeper).active = false;
    CHECK(g.frame() == "Sleeper disable");
    CHECK(g.frame().empty());
    g.scene.info(sleeper).active = true;
    CHECK(g.frame() == "Sleeper enable, Sleeper update, Sleeper fixed 0.0167, Sleeper late");
    // The script's own switch does the same.
    g.scene.get<Scripts>(sleeper)->entries[0].enabled = false;
    CHECK(g.frame() == "Sleeper disable");
    g.scene.get<Scripts>(sleeper)->entries[0].enabled = true;
    CHECK(g.frame() == "Sleeper enable, Sleeper update, Sleeper fixed 0.0167, Sleeper late");
    // A parent's switch too.
    const EntityId parent = g.scene.create("Parent");
    g.scene.setParent(sleeper, parent);
    g.scene.info(parent).active = false;
    CHECK(g.frame() == "Sleeper disable");
}

TEST_CASE("lifecycle: an object activated from on_start starts before the first update") {
    Game g;
    g.files["waker.lua"] = "function on_start(self) scene.find('Sleeper').active = true end";
    // scene.find sees inactive objects.
    g.add("Waker", "waker.lua");
    g.add("Sleeper", "life.lua", false);
    g.play();
    CHECK(g.frame().starts_with("Sleeper enable, Sleeper start, Sleeper update"));
}

TEST_CASE("lifecycle: scripts added, swapped and removed during Play") {
    Game g;
    g.files["other.lua"] = "function on_start(self) print('@ ' .. self.name .. ' other start') end";
    const EntityId plain = g.add("Plain", nullptr);
    g.play();
    const Guid script = addScript(g.scene, plain, ScriptLanguage::Lua, "life.lua").id;
    CHECK(g.frame() == "Plain enable, Plain start, Plain update, Plain fixed 0.0167, Plain late");
    // Another file: the old script goes, the new one starts.
    g.scene.get<Scripts>(plain)->entries[0].path = "other.lua";
    CHECK(g.frame() == "Plain disable, Plain destroy, Plain other start");
    g.scene.get<Scripts>(plain)->entries[0].path = "life.lua";
    CHECK(g.frame().starts_with("Plain enable, Plain start"));
    CHECK(removeScript(g.scene, plain, script));
    CHECK(g.frame() == "Plain disable, Plain destroy");
    CHECK(g.lua.instanceCount() == 0);
}

TEST_CASE("lifecycle: a destroyed object's script is disabled and destroyed; Stop destroys nothing") {
    Game g;
    g.add("Doomed");
    const EntityId off = g.add("Off");
    g.add("Never", "life.lua", false);
    g.play();
    g.frame();
    g.scene.info(off).active = false;
    g.frame();
    // A script that was on once is told; one that never ran isn't.
    g.console("scene.find('Doomed'):destroy() scene.find('Off'):destroy() scene.find('Never'):destroy()");
    CHECK(g.events.take() == "Doomed disable, Doomed destroy, Off destroy");
    CHECK(g.scene.size() == 0);
    g.add("Survivor");
    g.frame();
    g.lua.shutdown();
    CHECK(g.events.take().empty());
}

TEST_CASE("lifecycle: destroying from on_destroy, spawning from on_disable") {
    Game g;
    g.files["chain.lua"] = R"(
        function on_destroy(self) local n = scene.find('Next') if n then n:destroy() end end
        function on_disable(self) local t = scene.find('Template') if t and self.name == 'First' then scene.spawn(t) end end
    )";
    g.add("First", "chain.lua");
    g.add("Next", "life.lua");
    g.add("Template", "life.lua", false);
    g.play();
    g.events.take();
    g.console("scene.find('First'):destroy()");
    const std::string events = g.events.take();
    CHECK(events.find("Next destroy") != std::string::npos);
    CHECK(events.find("Template (1) start") != std::string::npos);
    CHECK(g.frame().find("Template (1) update") != std::string::npos);
}

TEST_CASE("lifecycle: a spawned copy is enabled and started at once") {
    Game g;
    g.add("Template", "life.lua", false);
    g.play();
    g.console("scene.spawn(scene.find('Template'))");
    CHECK(g.events.take() == "Template (1) enable, Template (1) start");
}

TEST_CASE("lifecycle: inactive objects don't collide; activated ones do") {
    Game g;
    const auto box = [&g](const char* name, math::vec3 at, bool sensor, const char* script, bool active) {
        const EntityId id = g.add(name, script, active);
        g.scene.transform(id).position = at;
        Collider2D c;
        c.size = {4, 1};
        c.sensor = sensor;
        g.scene.set(id, c);
        return id;
    };
    const EntityId floor = box("Floor", {0, -2, 0}, false, nullptr, true);
    const EntityId ball = box("Ball", {0, 0, 0}, false, nullptr, true);
    g.scene.set(ball, RigidBody2D{});
    g.play();
    for (int i = 0; i < 60; ++i) g.frame();
    CHECK(g.scene.transform(ball).position.y > -1.6f); // resting on the floor
    g.scene.info(floor).active = false;
    for (int i = 0; i < 30; ++i) g.frame();
    CHECK(g.scene.transform(ball).position.y < -2.5f); // fell through: the floor is gone

    // A trigger that starts inactive reports once it's activated.
    const EntityId zone = box("Zone", {20, 0, 0}, true, "life.lua", false);
    const EntityId visitor = box("Visitor", {20, 0, 0}, false, nullptr, true);
    g.scene.set(visitor, RigidBody2D{});
    g.scene.get<RigidBody2D>(visitor)->gravityScale = 0.0f;
    g.lua.runFrame(kFrame, g.physics); // bodies for what was created
    g.events.take();
    g.scene.info(zone).active = true;
    std::string events;
    for (int i = 0; i < 5; ++i) events += g.frame() + ", ";
    CHECK(events.find("Zone trigger Visitor") != std::string::npos);
}

TEST_CASE("lifecycle: several scripts on one object run in the list's order, each with its own state") {
    Game g;
    g.files["mark.lua"] = R"(
        properties = { tag = "?" }
        local count = 0
        local function say(what) print("@ " .. properties.tag .. " " .. what) end
        function on_enable() say("enable") end
        function on_start() say("start") end
        function on_update() count = count + 1 say("update " .. count) end
        function on_destroy() say("destroy") end
        function on_disable() say("disable") end
        seen = 1
    )";
    const auto mark = [&g](EntityId e, const char* tag) {
        ScriptEntry entry = makeScript(ScriptLanguage::Lua, "mark.lua");
        entry.properties = {{.name = "tag", .type = ScriptValueType::String, .text = tag}};
        return addScript(g.scene, e, entry).id;
    };
    const EntityId a = g.add("A", nullptr), b = g.add("B", nullptr);
    mark(b, "b"); // added first, but B comes after A in the Hierarchy
    const Guid one = mark(a, "one");
    const Guid two = mark(a, "two"); // the same file again
    g.play();
    CHECK(g.events.take() == "one enable, two enable, b enable, one start, two start, b start");
    CHECK(g.frame() == "one update 1, two update 1, b update 1");

    // Moved in the list: the new order, and nothing restarts.
    CHECK(moveScript(*g.scene.get<Scripts>(a), two, 0));
    CHECK(g.frame() == "two update 2, one update 2, b update 2");
    // Moved in the Hierarchy.
    CHECK(g.scene.setParent(b, ecs::Entity{}, a));
    CHECK(g.frame() == "b update 3, two update 3, one update 3");

    // One off, then removed: the others go on.
    g.scene.get<Scripts>(a)->entries[0].enabled = false;
    CHECK(g.frame() == "two disable, b update 4, one update 4");
    CHECK(removeScript(g.scene, a, two));
    CHECK(g.frame() == "two destroy, b update 5, one update 5");

    // A spawned copy gets its own, started in order.
    mark(a, "three");
    g.frame();
    g.console("scene.spawn(scene.find('A'))");
    CHECK(g.events.take() == "one enable, three enable, one start, three start");
    CHECK(g.frame() == "b update 7, one update 7, three update 2, one update 1, three update 1");
    CHECK(removeScript(g.scene, a, one));
    // Destroyed: each in the list's order.
    g.frame();
    g.console("scene.find('A'):destroy()");
    CHECK(g.events.take() == "three disable, three destroy");
}
