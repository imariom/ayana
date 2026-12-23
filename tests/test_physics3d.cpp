// 3D physics in a scene (TODO 2.8): what bodies and colliders do, what scripts hear of, and queries.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/Animation3D.h>
#include <ayana/scene/Physics3D.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::vec3;
using scene::ColliderShape3D;
using scene::EntityId;
using Kind = scene::PhysicsEvent::Kind;

namespace {

struct World {
    scene::Scene scene;
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    std::vector<std::pair<Kind, std::string>> events; // "a b"

    World() { settings.interpolate = false; }
    EntityId add(const char* name, vec3 at, scene::Collider3D collider, std::optional<physics::BodyType> body = std::nullopt) {
        const EntityId e = scene.create(name);
        scene.transform(e).position = at;
        scene.set(e, collider);
        if (body) scene.set(e, scene::RigidBody3D{.type = *body});
        return e;
    }
    EntityId floor(float top = 0.0f) { return add("Floor", {0, top - 0.5f, 0}, {.size = {40, 1, 40}}); }
    void start() { physics->start(scene, settings); }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60.0f)); ++i) step();
    }
    void step(float dt = 1.0f / 60.0f) {
        physics->syncActive(scene);
        physics->step(scene, dt);
        physics->eachEvent([&](const scene::PhysicsEvent& e) { events.emplace_back(e.kind, scene.name(e.a) + " " + scene.name(e.b)); });
    }
    vec3 at(EntityId e) { return scene.worldMatrix(e).cols[3].xyz(); }
    usize count(Kind kind) const {
        usize n = 0;
        for (const auto& [k, names] : events) n += k == kind;
        return n;
    }
};

constexpr auto kDynamic = physics::BodyType::Dynamic;
constexpr auto kKinematic = physics::BodyType::Kinematic;

} // namespace

TEST_CASE("3D physics: every shape falls and comes to rest on what's under it") {
    World w;
    REQUIRE(w.physics);
    w.floor();
    const EntityId box = w.add("Box", {-6, 3, 0}, {.size = {1, 1, 1}}, kDynamic);
    const EntityId ball = w.add("Ball", {-3, 3, 0}, {.shape = ColliderShape3D::Sphere, .radius = 0.5f}, kDynamic);
    const EntityId pill = w.add("Pill", {0, 3, 0}, {.shape = ColliderShape3D::Capsule, .radius = 0.4f, .height = 2.0f}, kDynamic);
    w.scene.get<scene::RigidBody3D>(pill)->fixedRotation = true; // stays upright
    const EntityId hull = w.add("Hull", {3, 3, 0}, {.shape = ColliderShape3D::Convex}, kDynamic);
    w.scene.set(hull, scene::MeshRenderer{}); // the cube it shows
    const EntityId big = w.add("Big", {6, 4, 0}, {.size = {1, 1, 1}}, kDynamic);
    w.scene.transform(big).scale = {2, 3, 2};
    w.start();
    w.run(4.0f);
    CHECK(w.at(box).y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(w.at(ball).y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(w.at(pill).y == doctest::Approx(1.0f).epsilon(0.05));
    CHECK(w.at(hull).y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(w.at(big).y == doctest::Approx(1.5f).epsilon(0.05));
    CHECK(w.physics->mass(box) == doctest::Approx(1.0f).epsilon(0.02));
    CHECK(w.physics->mass(big) == doctest::Approx(12.0f).epsilon(0.02));
    CHECK(math::length(w.physics->velocity(w.scene, box)) < 0.01f);
    CHECK(w.count(Kind::CollisionEnter) == 5);
    CHECK(w.count(Kind::CollisionExit) == 0); // they fell asleep there, which isn't parting
}

TEST_CASE("3D physics: a ball rolls down a mesh and stays on it") {
    World w;
    REQUIRE(w.physics);
    assets::AssetDatabase database;
    REQUIRE(database.open(std::filesystem::path(AYANA_SOURCE_DIR) / "samples/Sandbox/Assets"));
    w.settings.assets = &database;
    w.floor(-5.0f);
    const EntityId rock = w.add("Rock", {0, 0, 0}, {.shape = ColliderShape3D::Mesh, .model = "Models/rock.glb"});
    w.scene.transform(rock).scale = {4, 4, 4};
    const EntityId ball = w.add("Ball", {0.3f, 4, 0}, {.shape = ColliderShape3D::Sphere, .radius = 0.3f}, kDynamic);
    w.start();
    w.run(0.9f);
    CHECK(w.count(Kind::CollisionEnter) == 1); // on the rock: many triangles, one event
    w.run(5.0f);
    CHECK(w.at(ball).y == doctest::Approx(-4.7f).epsilon(0.05)); // off it, on the floor
    CHECK(math::length(vec3{w.at(ball).x, 0, w.at(ball).z}) > 1.0f);
}

TEST_CASE("3D physics: triggers report who comes and goes, layers decide who meets") {
    World w;
    REQUIRE(w.physics);
    w.settings.layers[0] = static_cast<u16>(~(1u << 3)); // Default doesn't meet layer 3, nor it Default
    w.settings.layers[3] = static_cast<u16>(~1u);
    w.floor();
    w.add("Gate", {0, 2, 0}, {.size = {2, 0.5f, 2}, .sensor = true});
    const EntityId ball = w.add("Ball", {0, 4, 0}, {.shape = ColliderShape3D::Sphere}, kDynamic);
    const EntityId ghost = w.add("Ghost", {3, 2, 0}, {}, kDynamic);
    w.scene.info(ghost).layer = 3;
    w.start();
    w.run(2.0f);
    REQUIRE(w.events.size() == 3);
    CHECK(w.events[0] == std::pair{Kind::TriggerEnter, std::string("Gate Ball")});
    CHECK(w.events[1] == std::pair{Kind::TriggerExit, std::string("Gate Ball")});
    CHECK(w.events[2].first == Kind::CollisionEnter);
    CHECK(w.at(ball).y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(w.at(ghost).y < -5.0f); // fell through the floor
    // Resting on the floor, then pushed off it: that's when they part.
    w.physics->applyImpulse(ball, {0, 1.5f, 0});
    w.run(0.2f);
    CHECK(w.events.back().first == Kind::CollisionExit);
    // What goes while it's touched parts from it.
    w.run(2.0f);
    w.events.clear();
    w.scene.info(w.scene.find(w.scene.guid(w.scene.all().front()))).active = false; // the floor
    w.run(0.5f);
    CHECK(w.count(Kind::CollisionExit) == 1);
    CHECK(w.at(ball).y < 0.3f); // and it woke up and falls
}

TEST_CASE("3D physics: a platform moved by a script carries what's on it") {
    World w;
    REQUIRE(w.physics);
    const EntityId platform = w.add("Platform", {0, 0, 0}, {.size = {4, 0.5f, 4}, .friction = 1.0f}, kKinematic);
    const EntityId crate = w.add("Crate", {0, 0.8f, 0}, {.friction = 1.0f}, kDynamic);
    w.start();
    w.run(0.5f);
    for (int i = 0; i < 180; ++i) {
        w.scene.transform(platform).position.x += 0.02f;
        w.step();
    }
    CHECK(w.at(platform).x == doctest::Approx(3.6f).epsilon(0.01));
    CHECK(w.at(crate).x > 3.2f);
    CHECK(w.at(crate).y == doctest::Approx(0.75f).epsilon(0.05));
    w.run(0.5f); // not moved any more: it stands still
    CHECK(w.at(platform).x == doctest::Approx(3.6f).epsilon(0.01));
    CHECK(w.at(crate).x == doctest::Approx(3.6f).epsilon(0.1));
}

TEST_CASE("3D physics: pushes, turns, and settings changed while it runs") {
    World w;
    REQUIRE(w.physics);
    w.settings.gravity = {0, 0, 0};
    const EntityId a = w.add("A", {0, 0, 0}, {}, kDynamic);
    w.scene.get<scene::RigidBody3D>(a)->mass = 2.0f;
    w.scene.get<scene::RigidBody3D>(a)->linearDamping = 0.0f;
    w.start();
    w.step();
    CHECK(w.physics->mass(a) == doctest::Approx(2.0f));
    w.physics->applyImpulse(a, {4, 0, 0});
    CHECK(w.physics->velocity(w.scene, a).x == doctest::Approx(2.0f));
    w.run(1.0f);
    CHECK(w.at(a).x == doctest::Approx(2.0f).epsilon(0.02));
    w.physics->setAngularVelocity(a, {0, 1, 0});
    w.run(1.0f);
    CHECK(math::toEuler(w.scene.worldRotation(a)).y == doctest::Approx(1.0f).epsilon(0.06));
    w.physics->applyForce(a, {0, 120, 0}); // one step of it: 120 / 2 / 60
    w.step();
    CHECK(w.physics->velocity(w.scene, a).y == doctest::Approx(1.0f).epsilon(0.02));
    // Changed in the Inspector: a new size keeps how it moves; it's put elsewhere at once.
    w.scene.get<scene::Collider3D>(a)->size = {2, 2, 2};
    w.step();
    CHECK(w.physics->velocity(w.scene, a).y == doctest::Approx(1.0f).epsilon(0.02));
    w.scene.transform(a).position = {50, 0, 0};
    w.step();
    CHECK(w.at(a).x == doctest::Approx(50.0f).epsilon(0.01));
    w.scene.remove<scene::RigidBody3D>(a); // now it's only in the way
    w.run(0.2f);
    const vec3 still = w.at(a);
    w.run(0.5f);
    CHECK(w.at(a) == still);
    CHECK_FALSE(w.physics->hasBody(a));
}

TEST_CASE("3D physics: rays, spheres and boxes find what's there") {
    World w;
    REQUIRE(w.physics);
    w.floor();
    const EntityId box = w.add("Box", {0, 1, 0}, {.size = {2, 2, 2}});
    const EntityId gate = w.add("Gate", {0, 1, 4}, {.sensor = true});
    const EntityId ball = w.add("Ball", {5, 1, 0}, {.shape = ColliderShape3D::Sphere, .radius = 1.0f});
    w.scene.info(ball).layer = 2;
    w.start();
    const auto front = w.physics->raycast({0, 1, 10}, {0, 1, -10});
    REQUIRE(front);
    CHECK(front->entity == box);
    CHECK(front->point.z == doctest::Approx(1.0f));
    CHECK(front->normal.z == doctest::Approx(1.0f));
    CHECK(front->fraction == doctest::Approx(0.45f));
    CHECK(w.physics->raycast({0, 1, 10}, {0, 1, -10}, {.triggers = true})->entity == gate);
    CHECK_FALSE(w.physics->raycast({0, 1, 10}, {0, 1, -10}, {.ignore = box}));
    CHECK(w.physics->raycast({5, 5, 0}, {5, -5, 0})->entity == ball);
    CHECK(w.scene.name(w.physics->raycast({5, 5, 0}, {5, -5, 0}, {.layers = 1})->entity) == "Floor");
    // A ray passes beside the box; a sphere doesn't.
    CHECK_FALSE(w.physics->raycast({1.3f, 1, 10}, {1.3f, 1, -10}));
    const auto fat = w.physics->castSphere({1.3f, 1, 10}, {1.3f, 1, -10}, 0.5f);
    REQUIRE(fat);
    CHECK(fat->entity == box);
    CHECK(fat->normal.z > 0.5f);
    CHECK(w.physics->overlapSphere({0, 1, 0}, 0.5f) == std::vector{box});
    const std::vector<EntityId> near = w.physics->overlapBox({3, 1, 0}, {5, 1, 1}, {});
    CHECK(near == std::vector{ball, box}); // the nearest first
    CHECK(w.physics->overlapBox({3, 1, 0}, {5, 1, 1}, math::quat::fromEuler({0, math::kHalfPi, 0})).empty()); // turned, it's between them
}

TEST_CASE("3D physics: objects that can't work say so, and nothing breaks") {
    World w;
    REQUIRE(w.physics);
    w.floor();
    w.add("Flat", {0, 2, 0}, {.size = {0, 1, 1}}, kDynamic);
    w.add("Nowhere", {NAN, 0, 0}, {}, kDynamic);
    w.add("No mesh", {3, 2, 0}, {.shape = ColliderShape3D::Mesh, .model = "gone.glb"});
    w.add("Heavy mesh", {5, 2, 0}, {.shape = ColliderShape3D::Mesh}, kDynamic);
    const EntityId bare = w.scene.create("Bare");
    w.scene.set(bare, scene::RigidBody3D{});
    const EntityId parent = w.scene.create("Parent");
    w.scene.transform(parent).scale = {0, 0, 0};
    const EntityId child = w.add("Child", {1, 1, 1}, {}, kDynamic);
    w.scene.setParent(child, parent, scene::kNoEntity, false);
    w.start();
    w.run(1.0f);
    CHECK(w.at(bare).y < -3.0f); // falls: it has nothing to land with
    w.scene.destroy(bare);
    w.step();
    w.physics->stop(w.scene);
    CHECK_FALSE(w.physics->running());
    w.start(); // again
    w.run(0.1f);
}

TEST_CASE("3D physics: the same run gives the same result") {
    const auto run = [] {
        World w;
        w.floor();
        std::vector<EntityId> all;
        for (int i = 0; i < 40; ++i)
            all.push_back(w.add("Box", {std::sin(static_cast<float>(i)) * 0.7f, 1.0f + static_cast<float>(i) * 1.1f, std::cos(static_cast<float>(i) * 2.0f) * 0.7f},
                                {.shape = i % 3 ? ColliderShape3D::Box : ColliderShape3D::Sphere}, kDynamic));
        w.start();
        w.run(4.0f);
        std::vector<vec3> out;
        for (const EntityId e : all) out.push_back(w.at(e));
        return out;
    };
    if (!scene::createPhysics3D()) return;
    CHECK(run() == run());
}

namespace {
struct Walker : World {
    EntityId hero;
    explicit Walker(vec3 at = {0, 0, 0}) {
        hero = add("Hero", at, {.shape = ColliderShape3D::Capsule, .radius = 0.3f, .height = 1.8f, .offset = {0, 0.9f, 0}});
        scene.set<scene::CharacterController3D>(hero);
    }
    scene::CharacterController3D& character() { return *scene.get<scene::CharacterController3D>(hero); }
    // Walks at a speed for some seconds, as a script does: setting it every step, leaving the rest to gravity.
    void walk(vec3 speed, float seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60.0f)); ++i) {
            character().velocity.x = speed.x;
            character().velocity.z = speed.z;
            step();
        }
    }
    vec3 feet() { return at(hero); }
    EntityId ramp(float degrees, float along) { // up towards +x, its lower edge at x = along
        const EntityId e = add("Ramp", {}, {.size = {12, 1, 6}});
        const float a = math::radians(degrees);
        scene.transform(e).rotation = math::quat::fromAxisAngle({0, 0, 1}, a);
        scene.transform(e).position = vec3{along, 0, 0} + vec3{std::cos(a) * 6 + std::sin(a) * 0.5f, std::sin(a) * 6 - std::cos(a) * 0.5f, 0};
        return e;
    }
};
} // namespace

TEST_CASE("3D characters: fall, land, walk, jump and stop at walls") {
    Walker w({0, 2, 0});
    REQUIRE(w.physics);
    const EntityId floor = w.floor();
    w.add("Wall", {5, 1, 0}, {.size = {1, 4, 10}});
    w.start();
    CHECK_FALSE(w.character().onGround);
    w.run(1.0f);
    CHECK(w.character().onGround);
    CHECK(w.character().ground == floor);
    CHECK(w.feet().y == doctest::Approx(0.0f).epsilon(0.03));
    CHECK(w.character().velocity == vec3{});
    w.walk({3, 0, 0}, 1.0f);
    CHECK(w.feet().x == doctest::Approx(3.0f).epsilon(0.02));
    CHECK(w.feet().y == doctest::Approx(0.0f).epsilon(0.03));
    CHECK_FALSE(w.character().onWall);
    w.walk({3, 0, 2}, 1.0f); // along the wall once it's there
    CHECK(w.feet().x == doctest::Approx(4.2f).epsilon(0.02));
    CHECK(w.feet().z == doctest::Approx(2.0f).epsilon(0.05));
    CHECK(w.character().onWall);
    CHECK(std::abs(w.character().velocity.x) < 0.01f);
    CHECK(w.character().velocity.z == doctest::Approx(2.0f).epsilon(0.02));
    // A jump: 5 units a second up, 1.27 high.
    w.character().velocity = {0, 5, 0};
    float top = 0.0f;
    for (int i = 0; i < 90; ++i) {
        w.step();
        top = std::max(top, w.feet().y);
        if (i == 10) CHECK_FALSE(w.character().onGround);
    }
    CHECK(top == doctest::Approx(1.23f).epsilon(0.06));
    CHECK(w.character().onGround);
}

TEST_CASE("3D characters: climb gentle slopes and steps, not steep or high ones") {
    for (const float degrees : {20.0f, 40.0f, 60.0f}) {
        Walker w;
        REQUIRE(w.physics);
        w.floor();
        w.ramp(degrees, 2.0f);
        w.start();
        w.run(0.2f);
        w.walk({3, 0, 0}, 2.5f);
        INFO(degrees, " degrees: at ", w.feet().x, ", ", w.feet().y);
        if (degrees < 50.0f) {
            CHECK(w.character().onGround);
            CHECK(w.feet().y > 1.0f);
            const float y = w.feet().y;
            w.walk({0, 0, 0}, 1.0f); // it doesn't slide
            CHECK(w.feet().y == doctest::Approx(y).epsilon(0.01));
            CHECK(std::acos(w.character().groundNormal.y) == doctest::Approx(math::radians(degrees)).epsilon(0.03));
            w.walk({-3, 0, 0}, 0.5f); // down it stays on it, and doesn't hop
            CHECK(w.character().onGround);
        } else {
            CHECK(w.feet().y < 0.5f);
        }
    }
    for (const float height : {0.25f, 0.5f}) {
        Walker w;
        w.floor();
        for (int i = 0; i < 5; ++i) w.add("Stair", {2.0f + static_cast<float>(i) * 0.5f + 5.0f, height * (static_cast<float>(i) + 0.5f), 0}, {.size = {10, height, 4}});
        w.start();
        w.run(0.2f);
        w.walk({2, 0, 0}, 3.0f);
        INFO("stairs of ", height, ": at ", w.feet().x, ", ", w.feet().y);
        if (height < 0.35f) CHECK(w.feet().y == doctest::Approx(1.25f).epsilon(0.03));
        else CHECK(w.feet().y < 0.1f);
        if (height > 0.35f) continue;
        float highest = 0.0f, airborne = 0.0f; // and back down: from step to step, not falling
        for (int i = 0; i < 150; ++i) {
            w.character().velocity.x = -2.0f;
            w.step();
            if (!w.character().onGround) airborne += 1.0f / 60.0f;
            highest = std::max(highest, w.feet().y);
        }
        CHECK(airborne < 0.15f);
        CHECK(w.feet().y == doctest::Approx(0.0f).epsilon(0.03));
    }
}

TEST_CASE("3D characters: ride platforms, push crates, and don't get pushed") {
    Walker w({0, 0.25f, 0});
    REQUIRE(w.physics);
    w.floor(-3.0f);
    const EntityId platform = w.add("Platform", {0, 0, 0}, {.size = {4, 0.5f, 4}}, kKinematic);
    w.start();
    w.run(0.3f);
    for (int i = 0; i < 120; ++i) { // sideways, then up, then down
        w.scene.transform(platform).position += i < 60 ? vec3{0.03f, 0, 0} : vec3{0, i < 90 ? 0.03f : -0.03f, 0};
        w.step();
        if (i == 89) CHECK(w.feet().y == doctest::Approx(1.15f).epsilon(0.05));
    }
    CHECK(w.feet().x == doctest::Approx(1.8f).epsilon(0.03));
    CHECK(w.feet().y == doctest::Approx(0.25f).epsilon(0.1));
    CHECK(w.character().ground == platform);
    CHECK(math::length(w.character().velocity) < 0.01f); // relative to it, it stands still

    Walker p;
    p.floor();
    const EntityId light = p.add("Light", {2, 0.5f, 0}, {.friction = 0.3f}, kDynamic);
    const EntityId heavy = p.add("Heavy", {-2, 0.5f, 0}, {}, kDynamic);
    p.scene.get<scene::RigidBody3D>(light)->mass = 5.0f;
    p.scene.get<scene::RigidBody3D>(heavy)->mass = 5000.0f;
    p.start();
    p.run(0.2f);
    p.walk({2, 0, 0}, 2.0f);
    CHECK(p.at(light).x > 2.8f);
    p.walk({-2, 0, 0}, 4.0f);
    CHECK(p.at(heavy).x == doctest::Approx(-2.0f).epsilon(0.02));
    const float x = p.feet().x;
    const EntityId ball = p.add("Ball", {x, 1.0f, 4}, {.shape = ColliderShape3D::Sphere, .radius = 0.4f}, kDynamic);
    p.step();
    p.physics->setVelocity(p.scene, ball, {0, 0, -12});
    p.run(1.0f);
    CHECK(std::abs(p.feet().z) < 0.1f);
}

TEST_CASE("3D characters: triggers see them, teleports and ceilings work, and flying has no ground") {
    Walker w;
    REQUIRE(w.physics);
    w.floor();
    w.add("Gate", {3, 1, 0}, {.size = {1, 2, 2}, .sensor = true});
    w.add("Roof", {10, 2.6f, 0}, {.size = {3, 0.5f, 3}});
    w.start();
    w.walk({3, 0, 0}, 2.0f);
    REQUIRE(w.events.size() == 2);
    CHECK(w.events[0] == std::pair{Kind::TriggerEnter, std::string("Gate Hero")});
    CHECK(w.events[1].first == Kind::TriggerExit);
    w.scene.transform(w.hero).position = {10, 0, 0};
    w.walk({0, 0, 0}, 0.2f);
    CHECK(w.feet().x == doctest::Approx(10.0f).epsilon(0.01));
    CHECK(w.character().onGround);
    w.physics->setVelocity(w.scene, w.hero, {0, 8, 0});
    bool bumped = false;
    for (int i = 0; i < 60; ++i) {
        w.step();
        bumped |= w.character().onCeiling;
        CHECK(w.feet().y < 0.6f);
    }
    CHECK(bumped);
    CHECK(w.character().onGround);
    w.character().gravityScale = 0.0f;
    w.scene.transform(w.hero).position = {-5, 3, 0};
    w.walk({1, 0, 0}, 1.0f);
    CHECK(w.feet().y == doctest::Approx(3.0f).epsilon(0.01));
    CHECK_FALSE(w.character().onGround);
    w.scene.get<scene::CharacterController3D>(w.hero)->enabled = false; // only a wall now
    const vec3 still = w.feet();
    w.run(0.5f);
    CHECK(w.feet() == still);
}

TEST_CASE("3D physics: an animated figure puts its feet on steps and slopes") {
    World w;
    REQUIRE(w.physics);
    assets::AssetDatabase db;
    REQUIRE(db.open(std::filesystem::path(AYANA_SOURCE_DIR) / "samples/LostGate/Assets/Models")); // the explorer, 1.25 high
    scene::AnimatorSystem3D animators;
    animators.setAssets(&db);
    animators.setPhysics(w.physics.get());
    w.floor();
    const EntityId step = w.add("Step", {1.0f, 0.1f, 0}, {.size = {2, 0.2f, 2}}); // under its left boot only: that's at +X
    const EntityId man = w.scene.create("Man");
    scene::MeshRenderer mesh;
    mesh.model = "explorer.glb";
    w.scene.set(man, mesh);
    w.scene.set<scene::Animator3D>(man, {.clip = "Idle", .speed = 0.0f});
    w.start();
    w.step();
    const scene::Rig& rig = *animators.rig("explorer.glb");
    const auto joint = [&](const char* name) { return (w.scene.worldMatrix(man) * w.scene.get<scene::Animator3D>(man)->nodes[static_cast<usize>(rig.node(name))]).cols[3].xyz(); };
    const auto settle = [&] { for (int i = 0; i < 90; ++i) animators.update(w.scene, 1.0f / 60.0f); };
    settle();
    const vec3 left = joint("Foot Left"), right = joint("Foot Right"), hips = joint("Hips");
    w.scene.set<scene::FootPlacement>(man, {.leftFoot = "Foot Left", .rightFoot = "Foot Right"});
    settle();
    CHECK(joint("Foot Left").y == doctest::Approx(left.y + 0.2f).epsilon(0.02));
    CHECK(joint("Foot Right").y == doctest::Approx(right.y).epsilon(0.02));
    CHECK(joint("Hips").y == doctest::Approx(hips.y));
    CHECK(joint("Knee Left").z > joint("Knee Right").z + 0.02f); // it bends to the front

    // Standing on the step, the other foot reaches down, and the hips come along.
    w.scene.transform(man).position.y = 0.2f;
    settle();
    CHECK(joint("Foot Left").y == doctest::Approx(left.y + 0.2f).epsilon(0.02));
    CHECK(joint("Foot Right").y == doctest::Approx(right.y).epsilon(0.02));
    CHECK(joint("Hips").y == doctest::Approx(hips.y).epsilon(0.02));

    // On a slope that rises ahead, both boots turn with it.
    w.scene.destroy(step);
    w.scene.transform(man).position.y = 0.0f;
    const EntityId ramp = w.add("Ramp", {0, -0.5f, 0}, {.size = {4, 1, 4}});
    w.scene.transform(ramp).rotation = math::quat::fromEuler({math::radians(-20.0f), 0, 0});
    w.scene.destroy(w.scene.find(w.scene.guid(w.scene.all().front()))); // the floor
    w.step();
    settle();
    const scene::Animator3D& a = *w.scene.get<scene::Animator3D>(man);
    const vec3 toe = math::normalize(math::transformDir(a.nodes[static_cast<usize>(rig.node("Foot Left"))], {0, 0, 1}));
    CHECK(toe.y == doctest::Approx(std::sin(math::radians(20.0f))).epsilon(0.25));

    // In the air they hang as the clip says; and its weight takes it away.
    w.scene.get<scene::FootPlacement>(man)->weight = 0.0f;
    settle();
    CHECK(joint("Foot Left").y == doctest::Approx(left.y).epsilon(0.01));
}

// --- Joints and locked axes (TODO 5.13, D-364) ---

using scene::Joint3D;
using scene::JointKind3D;

TEST_CASE("3D joints: each kind lets a body go where it should, and nowhere else") {
    World w;
    REQUIRE(w.physics);
    const scene::Collider3D cube{.size = {0.4f, 0.4f, 0.4f}};
    const auto hang = [&](const char* name, float x, Joint3D joint) { // beside its anchor, one unit away along x
        const EntityId e = w.add(name, {x, 5, 0}, cube, kDynamic);
        w.scene.set(e, joint);
        return e;
    };
    const EntityId fixed = hang("Fixed", 0, {.kind = JointKind3D::Fixed, .anchor = {-1, 0, 0}});
    const EntityId ball = hang("Ball", 10, {.kind = JointKind3D::Ball, .anchor = {-1, 0, 0}});
    const EntityId hinge = hang("Hinge", 20, {.kind = JointKind3D::Hinge, .anchor = {-1, 0, 0}, .axis = {0, 0, 1}});
    const EntityId shut = hang("Shut", 30, {.kind = JointKind3D::Hinge, .anchor = {-1, 0, 0}, .axis = {0, 0, 1}, .useLimits = true, .lowerAngle = -30, .upperAngle = 10});
    const EntityId slider = hang("Slider", 40, {.kind = JointKind3D::Slider, .axis = {0, 1, 0}, .useLimits = true, .lowerMove = -2, .upperMove = 1});
    const EntityId rod = hang("Rod", 50, {.kind = JointKind3D::Distance, .connectedAnchor = {-1, 0, 0}});
    const EntityId spring = hang("Spring", 60, {.kind = JointKind3D::Spring, .connectedAnchor = {0, 1, 0}, .frequency = 1.0f, .dampingRatio = 1.0f});
    const EntityId rope = hang("Rope", 70, {.kind = JointKind3D::Rope, .connectedAnchor = {0, 1, 0}, .autoLength = false, .length = 2.0f});
    const EntityId cone = hang("Cone", 80, {.kind = JointKind3D::Ball, .anchor = {-1, 0, 0}, .axis = {1, 0, 0}, .useLimits = true, .upperAngle = 25});
    w.start();
    float ballOff = 0, hingeOff = 0, rodOff = 0, lowest = 5;
    for (int i = 0; i < 240; ++i) {
        w.step();
        ballOff = std::max(ballOff, std::abs(math::length(w.at(ball) - vec3{9, 5, 0}) - 1.0f));
        hingeOff = std::max(hingeOff, std::abs(math::length(w.at(hinge) - vec3{19, 5, 0}) - 1.0f));
        rodOff = std::max(rodOff, std::abs(math::length(w.at(rod) - vec3{49, 5, 0}) - 1.0f));
        lowest = std::min(lowest, w.at(ball).y);
    }
    CHECK(math::length(w.at(fixed) - vec3{0, 5, 0}) < 0.02f);
    CHECK(ballOff < 0.03f);
    CHECK(hingeOff < 0.03f);
    CHECK(rodOff < 0.03f);
    CHECK(lowest < 4.1f); // it did swing
    CHECK(math::degrees(w.physics->jointAngle(shut)) == doctest::Approx(-30).epsilon(0.05));
    CHECK(w.at(shut).y == doctest::Approx(5 - std::sin(math::radians(30.0f))).epsilon(0.02));
    CHECK(w.at(slider).y == doctest::Approx(3).epsilon(0.02));
    CHECK(std::abs(w.at(slider).x - 40) < 0.01f);
    CHECK(w.physics->jointLength(slider) == doctest::Approx(-2).epsilon(0.03));
    CHECK(w.physics->jointLength(rod) == doctest::Approx(1).epsilon(0.03));
    // A spring of one cycle a second gives g / (2 pi)^2 under its load.
    CHECK(5 - w.at(spring).y == doctest::Approx(9.81f / (math::kTwoPi * math::kTwoPi)).epsilon(0.05));
    CHECK(w.at(rope).y == doctest::Approx(4).epsilon(0.02)); // two below the place one above it
    CHECK(5 - w.at(cone).y == doctest::Approx(std::sin(math::radians(25.0f))).epsilon(0.1));
}

TEST_CASE("3D joints: motors, springing back, and changes while it moves") {
    World w;
    REQUIRE(w.physics);
    w.settings.gravity = {0, 0, 0};
    const EntityId wheel = w.add("Wheel", {0, 0, 0}, {.size = {1, 1, 0.2f}}, kDynamic);
    w.scene.set(wheel, Joint3D{.kind = JointKind3D::Hinge, .axis = {0, 0, 1}, .useMotor = true, .motorSpeed = 90});
    const EntityId lift = w.add("Lift", {5, 0, 0}, {.size = {1, 0.2f, 1}}, kDynamic);
    w.scene.set(lift, Joint3D{.kind = JointKind3D::Slider, .useLimits = true, .lowerMove = 0, .upperMove = 3, .useMotor = true, .motorSpeed = 1});
    const EntityId door = w.add("Door", {10, 0, 0}, {.size = {1, 2, 0.1f}}, kDynamic);
    w.scene.set(door, Joint3D{.kind = JointKind3D::Hinge, .anchor = {-0.5f, 0, 0}, .springBack = true, .frequency = 1.0f, .dampingRatio = 0.8f});
    w.start();
    w.step();
    w.physics->applyImpulse(door, {0, 0, -0.4f});
    float widest = 0;
    for (int i = 0; i < 60; ++i) {
        w.step();
        widest = std::max(widest, std::abs(math::degrees(w.physics->jointAngle(door))));
    }
    CHECK(math::degrees(w.physics->jointAngle(wheel)) == doctest::Approx(90).epsilon(0.05)); // counterclockwise about +Z, as math has it
    CHECK(w.at(lift).y == doctest::Approx(1).epsilon(0.06));
    CHECK(widest > 10);
    w.run(3);
    CHECK(std::abs(math::degrees(w.physics->jointAngle(door))) < 2.0f); // it goes to sleep when it hardly moves
    CHECK(w.at(lift).y == doctest::Approx(3).epsilon(0.02)); // held at its end
    // Turned around while it's there: it goes on from where it is.
    w.scene.get<Joint3D>(lift)->motorSpeed = -1;
    w.run(1);
    CHECK(w.at(lift).y == doctest::Approx(2).epsilon(0.05));
    CHECK(w.physics->jointLength(lift) == doctest::Approx(2).epsilon(0.05));
    // Gone with its component, and back.
    w.scene.get<Joint3D>(lift)->enabled = false;
    w.physics->setGravity({0, -10, 0});
    w.run(1);
    CHECK(w.at(lift).y < -1.0f);
}

TEST_CASE("3D joints: a chain between two bodies, that parts when it's pulled too hard") {
    World w;
    REQUIRE(w.physics);
    const EntityId beam = w.add("Beam", {0, 10, 0}, {.size = {2, 0.2f, 2}});
    std::vector<EntityId> links;
    for (int i = 0; i < 6; ++i) {
        links.push_back(w.add("Link", {0, 9.65f - 0.5f * static_cast<float>(i), 0}, {.shape = ColliderShape3D::Capsule, .radius = 0.1f, .height = 0.56f}, kDynamic));
        w.scene.get<scene::RigidBody3D>(links.back())->mass = 1;
        w.scene.set(links.back(), Joint3D{.kind = JointKind3D::Ball, .connected = i ? links[static_cast<usize>(i) - 1] : beam, .anchor = {0, 0.25f, 0}, .breakForce = 80});
    }
    w.start();
    w.run(3);
    CHECK(w.at(links.back()).y == doctest::Approx(7.15f).epsilon(0.02)); // six kilograms hold; links overlap, and don't push each other away
    w.physics->applyForce(links.back(), {0, -300, 0});
    w.step();
    usize broken = 0;
    for (const EntityId e : links) broken += !w.scene.get<Joint3D>(e)->enabled;
    CHECK(broken >= 1);
    w.run(2);
    CHECK(w.at(links.back()).y < 0);
}

TEST_CASE("3D joints: joined bodies pass through each other, unless they shall collide") {
    for (const bool collide : {false, true}) {
        CAPTURE(collide);
        World w;
        REQUIRE(w.physics);
        const EntityId post = w.add("Post", {0, 0, 0}, {.size = {1, 1, 1}});
        const EntityId box = w.add("Box", {0, 3, 0}, {.size = {0.5f, 0.5f, 0.5f}}, kDynamic);
        w.scene.set(box, Joint3D{.kind = JointKind3D::Rope, .connected = post, .autoLength = false, .length = 5, .collideConnected = collide});
        w.start();
        w.run(3);
        if (collide) CHECK(w.at(box).y == doctest::Approx(0.75f).epsilon(0.05));
        else CHECK(w.at(box).y == doctest::Approx(-5).epsilon(0.05));
        w.scene.remove<Joint3D>(box);
        w.scene.transform(box).position = {0, 2, 0};
        w.run(2);
        CHECK(w.at(box).y == doctest::Approx(0.75f).epsilon(0.05)); // apart again, they meet
    }
}

TEST_CASE("3D joints: what they hang on can go, change or be nothing") {
    World w;
    REQUIRE(w.physics);
    const EntityId hook = w.add("Hook", {0, 5, 0}, {.size = {0.2f, 0.2f, 0.2f}});
    const EntityId box = w.add("Box", {0, 4, 0}, {.size = {0.5f, 0.5f, 0.5f}}, kDynamic);
    w.scene.set(box, Joint3D{.kind = JointKind3D::Ball, .connected = hook, .anchor = {0, 1, 0}});
    const EntityId bare = w.scene.create("Bare"); // no body, no collider
    w.scene.set(bare, Joint3D{});
    const EntityId still = w.add("Still", {9, 0, 0}, {}); // two that don't move
    w.scene.set(still, Joint3D{.connected = hook});
    const EntityId self = w.add("Self", {12, 0, 0}, {}, kKinematic);
    w.scene.set(self, Joint3D{.connected = self});
    w.start();
    w.run(1);
    CHECK(w.at(box).y == doctest::Approx(4).epsilon(0.01));
    w.scene.get<scene::RigidBody3D>(box)->mass = 7; // its body is made again: the joint too
    w.run(1);
    CHECK(w.at(box).y == doctest::Approx(4).epsilon(0.01));
    w.scene.transform(hook).position = {1, 5, 0}; // a static one that's moved takes it along
    w.run(5);
    CHECK(math::length(w.at(box) - vec3{1, 5, 0}) == doctest::Approx(1).epsilon(0.03));
    w.scene.destroy(hook);
    w.run(1);
    CHECK(w.at(box).y < 1);
    w.physics->stop(w.scene);
    w.physics->start(w.scene, w.settings);
    w.run(0.1f);
}

TEST_CASE("3D physics: a body's axes are locked one by one") {
    World w;
    REQUIRE(w.physics);
    w.floor();
    const auto pushed = [&](const char* name, float x, scene::RigidBody3D body) {
        const EntityId e = w.add(name, {x, 0.5f, 0}, {.size = {1, 1, 1}, .friction = 0.0f}, kDynamic);
        w.scene.set(e, body);
        return e;
    };
    const EntityId side = pushed("Side", 0, {.lockZ = true, .lockTurnX = true, .lockTurnY = true});
    const EntityId hover = pushed("Hover", 6, {.lockY = true});
    w.scene.transform(hover).position.y = 3;
    const EntityId stone = pushed("Stone", 12, {.fixedRotation = true, .lockX = true, .lockY = true, .lockZ = true});
    w.scene.transform(stone).position.y = 3;
    w.start();
    for (const EntityId e : {side, hover, stone}) {
        w.physics->applyImpulse(e, {1, 0, 1}, w.at(e) + vec3{0.2f, 0.3f, -0.1f});
    }
    w.run(1);
    CHECK(w.at(side).x > 0.5f);
    CHECK(w.at(side).z == doctest::Approx(0));
    CHECK(std::abs(w.physics->angularVelocity(side).x) + std::abs(w.physics->angularVelocity(side).y) < 1e-4f);
    CHECK(w.at(hover).y == doctest::Approx(3));
    CHECK(w.at(hover).z > 0.5f);
    CHECK(math::length(w.at(stone) - vec3{12, 3, 0}) < 1e-4f);
    w.scene.get<scene::RigidBody3D>(hover)->lockY = false; // while it moves
    w.run(2);
    CHECK(w.at(hover).y < 1);
}

TEST_CASE("3D joints: cost" * doctest::skip()) { // on the reference Mac, in Release: --no-skip
    for (const bool joined : {false, true}) {
        World w;
        REQUIRE(w.physics);
        w.settings.gravity = {0, joined ? -9.81f : 0.0f, 0};
        for (int c = 0; c < 100; ++c) {
            EntityId above = w.add("Beam", {static_cast<float>(c), 10, 0}, {.size = {0.5f, 0.2f, 0.5f}});
            for (int i = 0; i < 10; ++i) {
                const EntityId link = w.add("Link", {static_cast<float>(c), 9.65f - 0.5f * static_cast<float>(i), 0}, {.shape = ColliderShape3D::Capsule, .radius = 0.1f, .height = 0.4f}, kDynamic);
                if (joined) w.scene.set(link, Joint3D{.kind = JointKind3D::Ball, .connected = above, .anchor = {0, 0.25f, 0}});
                above = link;
            }
        }
        w.start();
        double ms = 0;
        for (int i = 0; i < 120; ++i) {
            for (const EntityId e : w.scene.all())
                if (w.physics->hasBody(e)) w.physics->applyForce(e, {0.2f, 0, 0}); // none falls asleep
            const auto from = std::chrono::steady_clock::now();
            w.step();
            ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        }
        std::printf("a thousand bodies, %s: %.2f ms a step\n", joined ? "joined in chains" : "loose", ms / 120);
    }
}
