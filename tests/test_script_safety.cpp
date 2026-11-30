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
          "scene.find('A').rotation = 0/0", "scene.find('A').scale = vec(-1/0, 1, 1)",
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
