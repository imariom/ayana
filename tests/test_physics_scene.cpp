// Physics as games use it: PhysicsSystem2D on a scene, and the script API (polish phase 4, D-129).
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/Shadows2D.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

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

TEST_CASE("Continuous: a fast small object doesn't pass through a thin moving one (F7)") {
    for (const bool continuous : {false, true}) {
        CAPTURE(continuous);
        Scene s;
        const EntityId wall = boxAt(s, "Door", {5.0f, 0.0f}, {0.1f, 4.0f});
        s.set<RigidBody2D>(wall);
        s.get<RigidBody2D>(wall)->gravityScale = 0.0f;
        const EntityId ball = s.create("Arrow");
        Collider2D c;
        c.shape = ColliderShape2D::Circle;
        c.radius = 0.1f;
        s.set(ball, c);
        s.set<RigidBody2D>(ball);
        s.get<RigidBody2D>(ball)->gravityScale = 0.0f;
        s.get<RigidBody2D>(ball)->continuous = continuous;
        PhysicsSystem2D p;
        p.start(s, {0.0f, 0.0f});
        p.world()->setVelocity(s.get<RigidBody2D>(ball)->body, {300.0f, 0.0f});
        run(p, s, 30);
        if (continuous) CHECK(at(s, ball).x < at(s, wall).x); // it hit the door (and pushed it)
        else CHECK(at(s, ball).x > at(s, wall).x);   // what it fixes: straight through
    }
}

TEST_CASE("a kinematic platform moved by position carries its rider (F6)") {
    Scene s;
    const EntityId platform = boxAt(s, "Platform", {0.0f, 0.0f}, {4.0f, 0.5f});
    s.set<RigidBody2D>(platform);
    s.get<RigidBody2D>(platform)->type = physics::BodyType::Kinematic;
    const EntityId rider = boxAt(s, "Rider", {0.0f, 0.75f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(rider);
    PhysicsSystem2D p;
    p.start(s, {0.0f, -20.0f});
    run(p, s, 30);
    for (const float hz : {60.0f, 144.0f, 30.0f}) { // one, several or no steps a frame
        CAPTURE(hz);
        const float startPlatform = at(s, platform).x, startRider = at(s, rider).x;
        for (int i = 0; i < static_cast<int>(hz); ++i) { // one second at 2 units/s, as a script does it
            s.transform(platform).position.x += 2.0f / hz;
            p.syncTransform(s, platform);
            p.syncActive(s);
            p.step(s, 1.0f / hz);
            if (i == static_cast<int>(hz) / 2) { // between frames, a script reads how fast it moves (D-136)
                // At 144 Hz a step covers two or three frames' moves: 1.67 or 2.5 units/s, 2 on average.
                const float v = p.world()->velocity(s.get<RigidBody2D>(platform)->body).x;
                CHECK(v > 1.6f);
                CHECK(v < 2.6f);
            }
        }
        run(p, s, 2); // the last target reached
        CHECK(at(s, platform).x - startPlatform == doctest::Approx(2.0f).epsilon(0.02));
        CHECK(at(s, rider).x - startRider == doctest::Approx(2.0f).epsilon(0.1));
        CHECK(p.world()->velocity(s.get<RigidBody2D>(platform)->body).x == doctest::Approx(0.0f)); // stops
    }
    // A jump far away is a teleport, not a fling.
    s.transform(platform).position.x = 100.0f;
    p.syncTransform(s, platform);
    CHECK(p.world()->position(s.get<RigidBody2D>(platform)->body).x == doctest::Approx(100.0f));
}

TEST_CASE("one-way platforms: up through from below, land on top (D-134)") {
    const auto setup = [](Scene& s, float angleDegrees) {
        const EntityId platform = boxAt(s, "Ledge", {0.0f, 3.0f}, {4.0f, 0.3f});
        s.get<Collider2D>(platform)->oneWay = true;
        s.transform(platform).rotation = math::quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(angleDegrees));
        const EntityId hero = boxAt(s, "Hero", {0.0f, 0.5f}, {1.0f, 1.0f});
        s.set<RigidBody2D>(hero);
        boxAt(s, "Ground", {0.0f, -0.5f}, {20.0f, 1.0f});
        return hero;
    };
    {
        Scene s;
        const EntityId hero = setup(s, 0.0f);
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        run(p, s, 10);
        p.world()->setVelocity(s.get<RigidBody2D>(hero)->body, {0.0f, 14.0f}); // jump: peaks about 4.9 up
        run(p, s, 180);
        CHECK(at(s, hero).y == doctest::Approx(3.65f).epsilon(0.02)); // through, then standing on the ledge
    }
    {
        Scene s; // upside down: solid from below, open from above
        const EntityId hero = setup(s, 180.0f);
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        run(p, s, 10);
        p.world()->setVelocity(s.get<RigidBody2D>(hero)->body, {0.0f, 14.0f});
        run(p, s, 180);
        CHECK(at(s, hero).y == doctest::Approx(0.5f).epsilon(0.02)); // bumped its head, back on the ground
    }
    {
        Scene s; // walking into its side
        const EntityId hero = setup(s, 0.0f);
        s.transform(hero).position = {-4.0f, 3.0f, 0.0f};
        s.get<RigidBody2D>(hero)->gravityScale = 0.0f;
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        p.world()->setVelocity(s.get<RigidBody2D>(hero)->body, {5.0f, 0.0f});
        run(p, s, 120);
        CHECK(at(s, hero).x > 2.0f); // straight through
    }
}

// Behaviour that was already right when phase 4 started (physics-design.md, "fine"), kept from changing.
TEST_CASE("guards: stacking, triggers and kinematic bodies, sliding over tile seams") {
    SUBCASE("a stack of 12 crates stands") {
        Scene s;
        boxAt(s, "Ground", {0.0f, -0.5f}, {20.0f, 1.0f});
        std::vector<EntityId> stack;
        for (int i = 0; i < 12; ++i) {
            stack.push_back(boxAt(s, "Crate", {0.0f, 0.5f + static_cast<float>(i)}, {1.0f, 1.0f}));
            s.set<RigidBody2D>(stack.back());
            s.get<RigidBody2D>(stack.back())->fixedRotation = false;
        }
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        run(p, s, 600);
        CHECK(std::abs(at(s, stack.back()).x) < 0.05f);
        CHECK(at(s, stack.back()).y == doctest::Approx(11.5f).epsilon(0.01));
    }
    SUBCASE("a kinematic body crossing a trigger enters it once") {
        Scene s;
        const EntityId zone = boxAt(s, "Zone", {0.0f, 0.0f}, {2.0f, 2.0f});
        s.get<Collider2D>(zone)->sensor = true;
        const EntityId k = boxAt(s, "Kinematic", {-5.0f, 0.0f}, {1.0f, 1.0f});
        s.set<RigidBody2D>(k);
        s.get<RigidBody2D>(k)->type = physics::BodyType::Kinematic;
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        int entered = 0;
        for (int i = 0; i < 120; ++i) {
            p.world()->setVelocity(s.get<RigidBody2D>(k)->body, {5.0f, 0.0f});
            p.step(s, 1.0f / 60.0f);
            for (const auto& ev : p.world()->sensorEvents()) entered += ev.begin;
        }
        CHECK(entered == 1);
    }
    SUBCASE("a box slides over a floor of separate boxes without catching on the seams") {
        Scene s;
        for (int i = 0; i < 10; ++i) boxAt(s, "Tile", {static_cast<float>(i), -0.5f}, {1.0f, 1.0f});
        const EntityId b = boxAt(s, "Slider", {0.5f, 0.5f}, {1.0f, 1.0f});
        s.set<RigidBody2D>(b);
        s.get<Collider2D>(b)->friction = 0.0f;
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        run(p, s, 10);
        p.world()->setVelocity(s.get<RigidBody2D>(b)->body, {4.0f, 0.0f});
        float slowest = 1e9f, highest = 0.0f;
        for (int i = 0; i < 90; ++i) {
            p.step(s, 1.0f / 60.0f);
            slowest = std::min(slowest, p.world()->velocity(s.get<RigidBody2D>(b)->body).x);
            highest = std::max(highest, at(s, b).y);
        }
        CHECK(slowest > 3.9f);
        CHECK(highest < 0.52f);
    }
}

// Step cost (polish 4.7, D-136). Skipped in normal runs; measured in Release:
//   ayana_tests -tc="physics benchmark*" --no-skip
// AYANA_BENCH_EMBERWOOD can name another copy of Emberwood's Village.scene (the committed one, say).
TEST_CASE("physics benchmark: step cost" * doctest::skip()) {
    using clock = std::chrono::steady_clock;
    const auto measure = [](const char* what, Scene& s, int frames) {
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        std::vector<double> ms;
        ms.reserve(static_cast<std::size_t>(frames));
        for (int i = 0; i < frames; ++i) {
            const auto t0 = clock::now();
            p.syncActive(s);
            p.step(s, 1.0f / 60.0f);
            ms.push_back(std::chrono::duration<double, std::milli>(clock::now() - t0).count());
        }
        const auto avg = [&](std::size_t from, std::size_t to) {
            double sum = 0.0;
            for (std::size_t i = from; i < to; ++i) sum += ms[i];
            return sum / static_cast<double>(to - from);
        };
        const std::size_t n = ms.size();
        std::vector<double> sorted = ms;
        std::sort(sorted.begin(), sorted.end());
        std::printf("%-28s bodies %4zu  first second %.3f ms  last second %.3f ms  p99 %.3f ms  max %.3f ms\n", what,
                    p.world()->bodyCount(), avg(0, 60), avg(n - 60, n), sorted[n * 99 / 100], sorted.back());
    };

    { // 1,000 boxes dropped in a 40 x 25 grid onto the ground: they fall, pile up and settle (600 frames)
        Scene s;
        boxAt(s, "Ground", {0.0f, -0.5f}, {80.0f, 1.0f});
        for (int i = 0; i < 1000; ++i) {
            const EntityId e = boxAt(s, "Box", {static_cast<float>(i % 40) * 0.8f - 16.0f, 1.0f + static_cast<float>(i / 40) * 0.8f}, {0.5f, 0.5f});
            s.set<RigidBody2D>(e);
            s.get<RigidBody2D>(e)->fixedRotation = false;
        }
        measure("1,000 boxes", s, 600);
    }
    { // Emberwood's village: its tilemap, colliders and bodies, without the scripts (600 frames)
        const char* env = std::getenv("AYANA_BENCH_EMBERWOOD");
        const std::filesystem::path path =
            env ? std::filesystem::path(env) : std::filesystem::path(AYANA_SOURCE_DIR) / "samples/emberwood/Assets/Scenes/Village.scene";
        std::string error;
        std::optional<Scene> s = loadSceneFile(path, &error);
        REQUIRE_MESSAGE(s, error);
        measure("Emberwood village", *s, 600);
    }
}

TEST_CASE("joints wait for their bodies, follow changes, break; materials apply and change live (M3-G step 15)") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B");
    for (const EntityId e : {a, b}) {
        s.set<RigidBody2D>(e, {.type = physics::BodyType::Dynamic, .gravityScale = 0.0f});
        s.set<Collider2D>(e, {});
    }
    s.transform(b).position = {3.0f, 0.0f, 0.0f};
    s.info(b).active = false;
    s.set<Joint2D>(a, {.kind = physics::JointKind::Distance, .connected = b});
    PhysicsSettings2D settings;
    settings.materials = {{"Ice", 0.0f, 0.0f, 4.0f}};
    PhysicsSystem2D physics;
    physics.start(s, settings);
    CHECK_FALSE(s.get<Joint2D>(a)->joint.valid()); // B is off: no body to hold
    s.info(b).active = true;
    physics.syncActive(s);
    REQUIRE(s.get<Joint2D>(a)->joint.valid());
    CHECK(physics.world()->jointLength(s.get<Joint2D>(a)->joint) == doctest::Approx(3.0f)); // Auto Length
    const physics::JointId first = s.get<Joint2D>(a)->joint;
    s.get<Joint2D>(a)->autoLength = false;
    s.get<Joint2D>(a)->length = 1.0f;
    physics.syncActive(s); // a change: made again
    CHECK(s.get<Joint2D>(a)->joint != first);
    for (int i = 0; i < 120; ++i) physics.step(s, physics::World2D::kFixedStep);
    CHECK(physics.world()->jointLength(s.get<Joint2D>(a)->joint) == doctest::Approx(1.0f).epsilon(0.02));

    // A material by name: its density, here 4 times the collider's own.
    const float mass = physics.world()->mass(s.get<RigidBody2D>(b)->body);
    s.get<Collider2D>(b)->material = "Ice";
    physics.syncActive(s);
    CHECK(physics.world()->mass(s.get<RigidBody2D>(b)->body) == doctest::Approx(mass * 4.0f));
    s.get<Collider2D>(b)->material = "Missing"; // unknown: the collider's own values
    physics.syncActive(s);
    CHECK(physics.world()->mass(s.get<RigidBody2D>(b)->body) == doctest::Approx(mass));

    // Pulled harder than its break force: it breaks and switches itself off.
    s.get<Joint2D>(a)->breakForce = 0.001f;
    physics.syncActive(s);
    s.get<RigidBody2D>(b)->gravityScale = 1.0f;
    physics.syncActive(s);
    for (int i = 0; i < 5; ++i) physics.step(s, physics::World2D::kFixedStep);
    CHECK_FALSE(s.get<Joint2D>(a)->enabled);
    CHECK_FALSE(s.get<Joint2D>(a)->joint.valid());
    physics.stop(s);
}

TEST_CASE("polygon colliders: scaled, changed while running, kept in files, and they cast shadows (D-212)") {
    registerReflection();
    Scene s;
    const EntityId ramp = s.create("Ramp");
    s.transform(ramp).scale = {2.0f, 1.0f, 1.0f};
    Collider2D slope;
    slope.shape = ColliderShape2D::Polygon;
    slope.points = {{-2.0f, 0.0f}, {2.0f, 0.0f}, {-2.0f, 2.0f}}; // down to the right
    s.set(ramp, slope);
    const EntityId ball = s.create("Ball");
    s.transform(ball).position = {-2.0f, 3.0f, 0.0f};
    Collider2D round;
    round.shape = ColliderShape2D::Circle;
    round.radius = 0.25f;
    s.set(ball, round);
    RigidBody2D free;
    free.fixedRotation = false; // it rolls
    s.set(ball, free);

    std::string error;
    const std::optional<Scene> read = readScene(writeScene(s), &error);
    REQUIRE_MESSAGE(read, error);
    const Scene& loaded = *read;
    bool found = false;
    for (const EntityId e : loaded.all())
        if (const Collider2D* c = loaded.get<Collider2D>(e); c && loaded.name(e) == "Ramp")
            found = c->shape == ColliderShape2D::Polygon && c->points == slope.points;
    CHECK(found);

    PhysicsSystem2D physics;
    physics.start(s, {0.0f, -20.0f});
    run(physics, s, 40);
    const math::vec3 at = s.transform(ball).position;
    CHECK(at.x > -1.9f); // it rolls down
    CHECK(at.y > 0.5f);  // and on the slope: y = 1 - x / 4, as wide as the object's scale makes it
    CHECK(at.y == doctest::Approx(1.0f - at.x * 0.25f + 0.2577f).epsilon(0.05));

    // Corners moved during Play: the ramp is far below now.
    s.get<Collider2D>(ramp)->points = {{-2.0f, -10.0f}, {2.0f, -10.0f}, {-2.0f, -9.0f}};
    run(physics, s, 30);
    CHECK(s.transform(ball).position.y < at.y - 1.0f);
    physics.stop(s);

    const ShadowOutline shadow = shadowOutline(ShadowCaster2D{}, &slope, s.worldMatrix(ramp));
    REQUIRE(shadow.points.size() == 3);
    CHECK(shadow.points[0].x == -4.0f);
}

TEST_CASE("Character Controller 2D: walks, jumps, rides a platform and meets triggers, from a script (D-215)") {
    Scene s;
    boxAt(s, "Ground", {0.0f, -0.5f}, {40.0f, 1.0f});
    const EntityId platform = boxAt(s, "Platform", {8.0f, 0.1f}, {4.0f, 0.2f}); // low enough to step onto
    s.set<RigidBody2D>(platform);
    s.get<RigidBody2D>(platform)->type = physics::BodyType::Kinematic;
    const EntityId coin = boxAt(s, "Coin", {3.0f, 0.5f}, {0.5f, 0.5f});
    s.get<Collider2D>(coin)->sensor = true;
    const EntityId hero = s.create("Hero");
    s.transform(hero).position = {0.0f, 2.0f, 0.0f};
    {
        Collider2D c;
        c.shape = ColliderShape2D::Capsule;
        c.size = {0.6f, 1.4f};
        s.set(hero, c);
        s.set<RigidBody2D>(hero); // Dynamic, as it comes: the controller has the say
        s.set<CharacterController2D>(hero);
    }
    PhysicsSystem2D physics;
    PhysicsSettings2D settings;
    settings.interpolate = false; // the exact positions
    physics.start(s, settings);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    int coins = 0;
    const auto run = [&](int steps) {
        for (int i = 0; i < steps; ++i) {
            physics.syncActive(s);
            physics.step(s, physics::World2D::kFixedStep * 1.0001f);
            for (const physics::SensorEvent& e : physics.world()->sensorEvents())
                coins += e.begin && physics.entityOf(e.sensor) == coin && physics.entityOf(e.visitor) == hero;
        }
    };
    const auto& c = *s.get<CharacterController2D>(hero);
    const auto x = [&] { return s.transform(hero).position.x; };
    run(60);
    CHECK(c.onGround);
    CHECK(c.ground == s.find(s.guid(s.all()[0])));
    CHECK(s.transform(hero).position.y == doctest::Approx(0.71f).epsilon(0.01));
    CHECK(lua.execute("scene.find('Hero').velocity = vec(6, 0, 0)").ok);
    run(30);
    CHECK(x() == doctest::Approx(3.0f).epsilon(0.02));
    CHECK(coins == 1);
    CHECK(lua.execute("scene.find('Hero').velocity.x").text == "6");
    run(50); // up onto the platform, and stop
    CHECK(c.ground == platform);
    CHECK(lua.execute("scene.find('Hero').CharacterController2D.velocity = vec(0, 0, 0)").ok);
    CHECK(lua.execute("scene.find('Hero').CharacterController2D.onGround").text == "true");
    run(1);
    const float offset = x() - s.transform(platform).position.x;
    physics.world()->setVelocity(physics.bodyOf(platform), {-2.0f, 1.0f});
    run(60);
    CHECK(x() - s.transform(platform).position.x == doctest::Approx(offset).epsilon(0.01));
    CHECK(c.onGround);
    s.get<CharacterController2D>(hero)->velocity.y = 8.0f;
    run(5);
    CHECK_FALSE(c.onGround);
    // Put somewhere else, it's there at once.
    s.transform(hero).position = {-10.0f, 3.0f, 0.0f};
    run(1);
    CHECK(x() < -9.8f);
    // Switched off in the air, it stops there; without its collider too.
    s.get<RigidBody2D>(hero)->type = physics::BodyType::Kinematic;
    const auto stays = [&] {
        run(2);
        const float y = s.transform(hero).position.y;
        run(10);
        return s.transform(hero).position.y == y;
    };
    s.get<CharacterController2D>(hero)->enabled = false;
    CHECK(stays());
    s.get<CharacterController2D>(hero)->enabled = true;
    run(5);
    CHECK_FALSE(c.onGround);
    s.remove<Collider2D>(hero);
    CHECK(stays());
}

TEST_CASE("a tilted object keeps its tilt: set from code and with a body (D-228)") {
    const auto degreesOf = [](const Scene& s, EntityId id) {
        const math::vec3 e = math::toEuler(s.worldRotation(id));
        return math::vec3{math::degrees(e.x), math::degrees(e.y), math::degrees(e.z)};
    };
    const auto tilt = [](float x, float y, float z) {
        return math::quat::fromEuler({math::radians(x), math::radians(y), math::radians(z)});
    };
    SUBCASE("the angle alone, under a tilted and scaled parent too") {
        Scene s;
        const EntityId parent = s.create("Parent");
        s.transform(parent).rotation = tilt(10.0f, 20.0f, 30.0f);
        s.transform(parent).scale = {2.0f, 2.0f, 2.0f};
        const EntityId child = s.create("Child", parent);
        s.transform(child).rotation = tilt(-25.0f, 40.0f, 5.0f);
        const math::vec3 before = degreesOf(s, child);
        for (const float angle : {75.0f, -160.0f, 0.0f}) {
            s.setWorldPose2D(child, {3.0f, 4.0f}, math::radians(angle));
            const math::vec3 now = degreesOf(s, child);
            CHECK(now.x == doctest::Approx(before.x).epsilon(0.001));
            CHECK(now.y == doctest::Approx(before.y).epsilon(0.001));
            CHECK(std::fabs(now.z - angle) < 0.01f);
            CHECK(std::fabs(math::degrees(s.worldAngle2D(child)) - angle) < 0.01f);
            CHECK(at(s, child).x == doctest::Approx(3.0f));
            CHECK(at(s, child).y == doctest::Approx(4.0f));
        }
    }
    SUBCASE("lying flat, the same angle again and again is the same rotation") {
        Scene s;
        const EntityId e = s.create("Plate");
        s.transform(e).rotation = tilt(90.0f, 0.0f, 0.0f);
        for (int i = 0; i < 100; ++i) s.setWorldPose2D(e, {}, math::radians(45.0f));
        CHECK(math::nearlyEqualRotation(s.transform(e).rotation, tilt(90.0f, 0.0f, 45.0f), 1e-4f));
    }
    SUBCASE("a flat object turns exactly as before, under a mirrored parent as well") {
        Scene s;
        const EntityId parent = s.create("Parent");
        s.transform(parent).scale = {-1.0f, 1.0f, 1.0f};
        const EntityId child = s.create("Child", parent);
        s.setWorldPose2D(child, {}, 0.5f);
        const math::quat q = math::quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, 0.5f - math::kPi);
        CHECK(math::nearlyEqualRotation(s.transform(child).rotation, q, 1e-5f));
        CHECK(s.transform(child).rotation.x == 0.0f);
        CHECK(s.transform(child).rotation.y == 0.0f);
    }
    SUBCASE("a spinning body, for a minute") {
        Scene s;
        const EntityId e = boxAt(s, "Box", {0.0f, 0.0f}, {1.0f, 1.0f});
        s.set<RigidBody2D>(e).fixedRotation = false;
        s.get<RigidBody2D>(e)->interpolate = false; // the object is exactly where its body is
        s.transform(e).rotation = tilt(30.0f, -50.0f, 10.0f);
        PhysicsSystem2D p;
        p.start(s, {0.0f, 0.0f});
        CHECK(math::degrees(p.world()->angle(s.get<RigidBody2D>(e)->body)) == doctest::Approx(10.0f).epsilon(0.02)); // Box2D rounds it
        p.world()->setAngularVelocity(s.get<RigidBody2D>(e)->body, 2.0f);
        run(p, s, 3600);
        const math::vec3 now = degreesOf(s, e);
        CHECK(now.x == doctest::Approx(30.0f).epsilon(0.002));
        CHECK(now.y == doctest::Approx(-50.0f).epsilon(0.002));
        const float turn = p.world()->angle(s.get<RigidBody2D>(e)->body) - s.worldAngle2D(e);
        CHECK(std::fabs(std::remainder(turn, 2.0f * math::kPi)) < 0.001f);
        CHECK(std::fabs(now.z - 10.0f) > 1.0f); // it did turn
    }
}

TEST_CASE("the ground of an isometric or hexagonal tilemap is as its cells are (D-377)") {
    for (const TileGridShape shape : {TileGridShape::Isometric, TileGridShape::Hexagonal, TileGridShape::HexagonalFlat}) {
        CAPTURE(static_cast<int>(shape));
        Scene s;
        const EntityId e = s.create("Map");
        s.transform(e).scale = {2.0f, 2.0f, 1.0f};
        Tilemap map;
        map.grid = shape;
        const TileGrid grid = map.cells();
        TileLayer layer;
        layer.collision = true;
        layer.fillRect(-1, -1, 1, 1, 0);
        layer.erase(0, 0); // a ring around an empty cell
        map.layers.push_back(layer);
        s.set(e, map);
        const auto world = [&](i32 x, i32 y) { return grid.center(x, y) * 2.0f; };
        const EntityId ball = s.create("Ball"); // in the hole, where it stays however it's pulled
        s.transform(ball).position = {world(0, 0).x, world(0, 0).y, 0.0f};
        Collider2D c;
        c.shape = ColliderShape2D::Circle;
        c.radius = 0.15f;
        s.set(ball, c);
        s.set<RigidBody2D>(ball);
        PhysicsSystem2D p;
        p.start(s, {0.0f, -20.0f});
        run(p, s, 120);
        CHECK((grid.at(at(s, ball) * 0.5f) == Cell{0, 0}));
        CHECK(at(s, ball).y < world(0, 0).y - 0.05f); // it fell to the bottom of it
        // A ray from the middle of the hole meets the side of each neighbor.
        for (i32 side = 0; side < grid.sides(); ++side) {
            const Cell n = grid.neighbor({0, 0}, side);
            if (layer.get(n.x, n.y) < 0) continue; // a corner of the block isn't always beside its middle
            const auto hit = p.raycast(world(0, 0), world(n.x, n.y), 0xFFFF, false, ball);
            REQUIRE(hit);
            const math::vec2 half = (world(0, 0) + world(n.x, n.y)) * 0.5f;
            CHECK(hit->entity == e);
            CHECK(math::length(hit->point - half) < 0.02f);
        }
    }
}
