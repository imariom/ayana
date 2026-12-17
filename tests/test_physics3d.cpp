// 3D physics in a scene (TODO 2.8): what bodies and colliders do, what scripts hear of, and queries.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/Physics3D.h>
#include <doctest/doctest.h>

#include <cmath>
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
