// Physics as games use it: PhysicsSystem2D on a scene, and the script API (polish phase 4, D-129).
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <string>

using namespace ayana;
using namespace ayana::scene;

namespace {
EntityId boxAt(Scene& s, const char* name, math::vec2 pos, math::vec2 size, i32 layer = 0) {
    const EntityId e = s.create(name);
    s.transform(e).position = {pos.x, pos.y, 0.0f};
    Collider2D c;
    c.size = size;
    s.set(e, c);
    s.info(e).layer = layer;
    return e;
}
} // namespace

TEST_CASE("a ground check doesn't count triggers or the player itself (F1, F2)") {
    Scene s;
    const EntityId player = boxAt(s, "Player", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(player);
    const EntityId coin = boxAt(s, "Coin", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.get<Collider2D>(coin)->sensor = true;
    const EntityId ground = boxAt(s, "Ground", {0.0f, -2.0f}, {10.0f, 1.0f}, 2);

    PhysicsSettings2D settings;
    settings.gravity = {0.0f, 0.0f};
    settings.layerNames[2] = "Ground";
    PhysicsSystem2D physics;
    physics.start(s, settings);

    // The samples' ground check: a short ray down from inside the player, standing in a coin.
    CHECK_FALSE(physics.raycast({0.0f, 0.0f}, {0.0f, -0.6f}, 0xFFFF, false, player));
    const auto hit = physics.raycast({0.0f, 0.0f}, {0.0f, -10.0f}, 0xFFFF, false, player);
    REQUIRE(hit);
    CHECK(hit->entity == ground);
    CHECK(hit->point.y == doctest::Approx(-1.5f));
    CHECK(physics.layerBit("Ground") == (1u << 2));
    CHECK(physics.layerBit("Nope") == 0);

    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    CHECK(lua.execute("physics.raycast(vec(0, 1.5, 0), vec(0, -10, 0), scene.find('Player')).entity.name").text == "Ground");
    CHECK(lua.execute("physics.raycast(vec(0, 1.5, 0), vec(0, -10, 0), scene.find('Player'), -1, true).entity.name").text ==
          "Coin");
    CHECK(lua.execute("physics.raycast(vec(0, 0, 0), vec(0, -10, 0), nil, physics.layer('Ground')).entity.name").text ==
          "Ground");
    CHECK(lua.execute("physics.raycast(vec(0, -1.2, 0), vec(0, -10, 0), nil, physics.layer('Default'))").text == "nil");
    const auto missing = lua.execute("physics.layer('Water')");
    CHECK_FALSE(missing.ok);
    CHECK(missing.text.find("no collision layer called 'Water'") != std::string::npos);
}

TEST_CASE("overlap checks list objects nearest first (F10)") {
    Scene s;
    boxAt(s, "Far", {3.0f, 0.0f}, {1.0f, 1.0f});
    boxAt(s, "Near", {1.0f, 0.0f}, {1.0f, 1.0f});
    const EntityId zone = boxAt(s, "Zone", {0.0f, 0.0f}, {1.0f, 1.0f});
    s.get<Collider2D>(zone)->sensor = true;
    PhysicsSystem2D physics;
    physics.start(s, {0.0f, 0.0f});

    const auto found = physics.overlapCircle({0.0f, 0.0f}, 3.0f);
    REQUIRE(found.size() == 2);
    CHECK(s.name(found[0]) == "Near");
    CHECK(s.name(found[1]) == "Far");
    CHECK(physics.overlapCircle({0.0f, 0.0f}, 3.0f, 0xFFFF, true).size() == 3);
    CHECK(physics.overlapBox({1.0f, 0.0f}, {1.2f, 1.2f}, 0.0f).size() == 1);

    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    CHECK(lua.execute("#physics.overlap_circle(vec(0, 0, 0), 3)").text == "2");
    CHECK(lua.execute("physics.overlap_circle(vec(0, 0, 0), 3)[1].name").text == "Near");
    CHECK(lua.execute("#physics.overlap_box(vec(2, 0, 0), vec(4, 1), 0, scene.find('Near'))").text == "1");
    CHECK(lua.execute("#physics.overlap_box(vec(0, 0, 0), vec(0.8, 0.8), 0, nil, -1, true)").text == "1");
    CHECK_FALSE(lua.execute("physics.overlap_circle(vec(0/0, 0, 0), 1)").ok);
}

namespace {
math::vec2 at(Scene& s, EntityId e) {
    const math::mat4 w = s.worldMatrix(e);
    return {w.cols[3].x, w.cols[3].y};
}
void run(PhysicsSystem2D& p, Scene& s, int frames) {
    for (int i = 0; i < frames; ++i) {
        p.syncActive(s); // as the game loop does before each step
        p.step(s, 1.0f / 60.0f);
    }
}
} // namespace

TEST_CASE("a layer changed during Play takes effect (F3)") {
    Scene s;
    boxAt(s, "Ground", {0.0f, -0.5f}, {20.0f, 1.0f});
    const EntityId box = boxAt(s, "Box", {0.0f, 2.0f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(box);
    physics::LayerMasks layers = physics::allLayersCollide();
    layers[0] = static_cast<u16>(~(1u << 1));
    layers[1] = static_cast<u16>(~1u); // layers 0 and 1 don't collide
    PhysicsSystem2D p;
    p.start(s, {0.0f, -20.0f}, layers);
    run(p, s, 60);
    CHECK(at(s, box).y == doctest::Approx(0.5f).epsilon(0.02)); // on the ground
    s.info(box).layer = 1;
    run(p, s, 60);
    CHECK(at(s, box).y < -1.0f); // falls through
}

TEST_CASE("Rigidbody 2D and Collider 2D changes during Play take effect, in place (F4)") {
    Scene s;
    boxAt(s, "Ground", {0.0f, -0.5f}, {20.0f, 1.0f});
    const EntityId box = boxAt(s, "Box", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(box);
    PhysicsSystem2D p;
    p.start(s, {0.0f, -20.0f});
    run(p, s, 30);
    const physics::BodyId body = s.get<RigidBody2D>(box)->body;

    SUBCASE("size: new shapes on the same body") {
        s.get<Collider2D>(box)->size = {3.0f, 3.0f};
        run(p, s, 60);
        CHECK(at(s, box).y == doctest::Approx(1.5f).epsilon(0.02));
        CHECK(s.get<RigidBody2D>(box)->body == body);
    }
    SUBCASE("gravity scale and type, without collision events") {
        p.world()->setVelocity(body, {0.0f, 10.0f});
        s.get<RigidBody2D>(box)->gravityScale = 0.0f;
        int events = 0;
        for (int i = 0; i < 30; ++i) {
            run(p, s, 1);
            events += static_cast<int>(p.world()->contactEvents().size());
        }
        CHECK(events == 1); // leaving the ground, and nothing from the change itself
        CHECK(p.world()->velocity(body).y == doctest::Approx(10.0f));
        s.get<RigidBody2D>(box)->type = physics::BodyType::Static;
        run(p, s, 1);
        CHECK((p.world()->type(body) == physics::BodyType::Static));
        CHECK(s.get<RigidBody2D>(box)->body == body);
    }
    SUBCASE("trigger: rebuilt, keeping the velocity") {
        s.get<Collider2D>(box)->sensor = true;
        s.get<RigidBody2D>(box)->gravityScale = 0.0f;
        p.world()->setVelocity(body, {0.0f, -3.0f});
        run(p, s, 60);
        CHECK(at(s, box).y < -2.0f); // through the ground at its own speed
    }
    SUBCASE("removing the Rigidbody 2D leaves a static collider") {
        s.remove<RigidBody2D>(box);
        run(p, s, 1);
        REQUIRE(p.bodyOf(box).valid());
        CHECK((p.world()->type(p.bodyOf(box)) == physics::BodyType::Static));
    }
}

TEST_CASE("a collider added during Play to an object that had none gets a body") {
    Scene s;
    const EntityId e = s.create("Late");
    PhysicsSystem2D p;
    p.start(s, {0.0f, 0.0f});
    run(p, s, 1);
    CHECK_FALSE(p.bodyOf(e).valid());
    s.set<Collider2D>(e);
    run(p, s, 1);
    CHECK(p.bodyOf(e).valid());
}

TEST_CASE("moving a resting body wakes it (F5)") {
    Scene s;
    boxAt(s, "Ground", {0.0f, -0.5f}, {20.0f, 1.0f});
    const EntityId box = boxAt(s, "Box", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(box);
    PhysicsSystem2D p;
    p.start(s, {0.0f, -20.0f});
    run(p, s, 240); // asleep
    s.transform(box).position.y = 5.0f; // a script respawning it
    p.syncTransform(s, box);
    run(p, s, 60);
    CHECK(at(s, box).y < 1.0f);
}

TEST_CASE("objects moved in the editor during Play move their bodies") {
    Scene s;
    const EntityId wall = boxAt(s, "Wall", {5.0f, 0.0f}, {1.0f, 4.0f});
    const EntityId crate = boxAt(s, "Crate", {0.0f, 0.0f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(crate);
    PhysicsSystem2D p;
    p.start(s, {0.0f, 0.0f});
    run(p, s, 5);
    s.transform(wall).position.x = 10.0f; // the Inspector, a gizmo or undo
    s.transform(crate).position.x = -3.0f;
    run(p, s, 1);
    CHECK(p.world()->position(p.bodyOf(wall)).x == doctest::Approx(10.0f));
    CHECK(at(s, crate).x == doctest::Approx(-3.0f));
    CHECK(p.raycast({0.0f, 0.0f}, {20.0f, 0.0f})->point.x == doctest::Approx(9.5f));
}

TEST_CASE("gravity comes from the project, and scripts can change it (F9)") {
    assets::Project project;
    project.gravity = {0.0f, -5.0f};
    project.layerNames[3] = "Water";
    const PhysicsSettings2D settings = PhysicsSettings2D::from(project);
    CHECK(settings.gravity == math::vec2{0.0f, -5.0f});
    CHECK(settings.layerNames[3] == "Water");

    Scene s;
    boxAt(s, "Ground", {0.0f, -0.5f}, {20.0f, 1.0f});
    const EntityId box = boxAt(s, "Box", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(box);
    PhysicsSystem2D p;
    p.start(s, settings);
    CHECK(p.world()->gravity() == math::vec2{0.0f, -5.0f});
    run(p, s, 240); // resting, asleep

    scripting::ScriptSystem lua;
    lua.init(s, &p, nullptr, {});
    CHECK(lua.execute("physics.gravity().y").text == "-5");
    REQUIRE(lua.execute("physics.set_gravity(vec(0, 10, 0))").ok);
    run(p, s, 30);
    CHECK(at(s, box).y > 1.5f); // the resting box woke and fell upward
    CHECK_FALSE(lua.execute("physics.set_gravity(vec(0, 1/0, 0))").ok);
    CHECK(p.world()->gravity() == math::vec2{0.0f, 10.0f});
}

namespace {
// Per-frame movement of a body moving at 6 units/s, drawn at `hz`.
struct Motion {
    float minStep = 1e9f, maxStep = 0.0f;
    int still = 0;
};
Motion motionAt(float hz, bool interpolate, bool everywhere = true) {
    Scene s;
    const EntityId e = boxAt(s, "Mover", {0.0f, 0.0f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(e);
    s.get<RigidBody2D>(e)->gravityScale = 0.0f;
    s.get<RigidBody2D>(e)->interpolate = interpolate;
    PhysicsSettings2D settings;
    settings.interpolate = everywhere;
    PhysicsSystem2D p;
    p.start(s, settings);
    p.world()->setVelocity(s.get<RigidBody2D>(e)->body, {6.0f, 0.0f});
    for (int i = 0; i < 10; ++i) p.step(s, 1.0f / hz); // past the first step
    Motion m;
    float last = at(s, e).x;
    for (int i = 0; i < static_cast<int>(hz); ++i) {
        p.step(s, 1.0f / hz);
        const float d = at(s, e).x - last;
        last = at(s, e).x;
        m.minStep = std::min(m.minStep, d);
        m.maxStep = std::max(m.maxStep, d);
        m.still += d < 1e-6f;
    }
    return m;
}
} // namespace

TEST_CASE("moving bodies are drawn smoothly between steps on fast screens (F8, D-133)") {
    for (const float hz : {120.0f, 144.0f, 240.0f}) {
        CAPTURE(hz);
        const Motion smooth = motionAt(hz, true);
        CHECK(smooth.still == 0);
        CHECK(smooth.minStep == doctest::Approx(6.0f / hz).epsilon(0.05));
        CHECK(smooth.maxStep == doctest::Approx(6.0f / hz).epsilon(0.05));
        const Motion exact = motionAt(hz, false); // the body's switch off: step positions, as before
        CHECK(exact.still > 0);
        CHECK(motionAt(hz, true, false).still > 0); // off for the whole world (the headless player)
    }
}

TEST_CASE("a teleported body isn't blended from where it was") {
    Scene s;
    const EntityId e = boxAt(s, "Hero", {0.0f, 0.0f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(e);
    s.get<RigidBody2D>(e)->gravityScale = 0.0f;
    PhysicsSystem2D p;
    p.start(s, {0.0f, 0.0f});
    p.world()->setVelocity(s.get<RigidBody2D>(e)->body, {6.0f, 0.0f});
    for (int i = 0; i < 20; ++i) p.step(s, 1.0f / 144.0f);
    s.transform(e).position = {100.0f, 0.0f, 0.0f}; // a respawn
    p.syncTransform(s, e);
    p.step(s, 1.0f / 144.0f);
    CHECK(at(s, e).x == doctest::Approx(100.0f).epsilon(0.001)); // not somewhere between 1 and 100
    CHECK(p.world()->position(s.get<RigidBody2D>(e)->body).x >= at(s, e).x);
}
