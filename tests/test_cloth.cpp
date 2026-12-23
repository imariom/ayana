// Cloth (TODO 4.17, D-292): Jolt soft bodies that hang from their objects, follow them, catch on colliders and on moving
// bodies, and blow in the wind. No GPU.
#include <ayana/scene/ClothShape.h>
#include <ayana/scene/Physics3D.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

using namespace ayana;
using math::quat;
using math::vec3;
using scene::EntityId;

namespace {
struct World {
    scene::Scene scene;
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    World() { settings.interpolate = false; }
    EntityId add(const char* name, vec3 at, scene::Collider3D collider, std::optional<physics::BodyType> body = std::nullopt) {
        const EntityId e = scene.create(name);
        scene.transform(e).position = at;
        scene.set(e, collider);
        if (body) scene.set(e, scene::RigidBody3D{.type = *body, .gravityScale = 0.0f});
        return e;
    }
    EntityId cloth(vec3 at, scene::Cloth c, quat turn = {}) {
        const EntityId e = scene.create("Cloth");
        scene.transform(e).position = at;
        scene.transform(e).rotation = turn;
        scene.set(e, c);
        return e;
    }
    void start() { physics->start(scene, settings); }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60.0f)); ++i) step();
    }
    void step() {
        physics->syncActive(scene);
        physics->step(scene, 1.0f / 60.0f);
    }
    const scene::Cloth& of(EntityId e) { return *scene.get<scene::Cloth>(e); }
    vec3 point(EntityId e, u32 column, u32 row) { return of(e).points.at(usize{row} * of(e).columns + column); }
    // The average of a row.
    vec3 row(EntityId e, u32 r) {
        vec3 sum{};
        for (u32 i = 0; i < of(e).columns; ++i) sum = sum + point(e, i, r);
        return sum * (1.0f / static_cast<float>(of(e).columns));
    }
};
const quat kLevel = quat::fromAxisAngle({1, 0, 0}, math::kPi / 2); // sticking out along -Z instead of hanging
} // namespace

TEST_CASE("cloth: it falls and hangs from its top edge, which stays where its object is") {
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1, 1.2f}, .columns = 8, .rows = 10}, kLevel);
    w.start();
    w.run(5.0f);
    REQUIRE(w.of(c).points.size() == 80);
    CHECK(w.row(c, 9).y < 3.0f - 1.0f); // hanging, nearly its whole length below
    CHECK(std::abs(w.row(c, 9).z) < 0.3f); // and nearly still, under where it hangs from
    for (u32 i = 0; i < 8; ++i) { // the pinned edge didn't move
        const vec3 rest = math::transformPoint(w.scene.worldMatrix(c), scene::clothRestPoint(w.of(c), i, 0));
        CHECK(math::length(w.point(c, i, 0) - rest) < 1e-3f);
    }
}

TEST_CASE("cloth: it follows its object as it moves") {
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1, 1}, .columns = 6, .rows = 6});
    w.start();
    w.run(0.5f);
    for (int i = 0; i < 60; ++i) { // two units to the side, over a second
        w.scene.transform(c).position.x += 2.0f / 60.0f;
        w.step();
    }
    CHECK(w.row(c, 0).x == doctest::Approx(2.0f).epsilon(0.01));
    w.run(3.0f);
    CHECK(w.row(c, 5).x == doctest::Approx(2.0f).epsilon(0.1)); // and the rest came along
}

TEST_CASE("cloth: it drapes over a box instead of falling through it") {
    World w;
    REQUIRE(w.physics);
    w.add("Box", {0, 1.0f, -0.8f}, {.size = {2, 1, 0.8f}}); // top at 1.5, from z -1.2 to -0.4
    const EntityId c = w.cloth({0, 2.0f, 0}, {.size = {1, 1.6f}, .columns = 8, .rows = 14, .thickness = 0.02f}, kLevel);
    w.start();
    w.run(3.0f);
    int over = 0;
    for (const vec3 p : w.of(c).points)
        if (p.z < -0.45f && p.z > -1.15f && std::abs(p.x) < 0.95f) {
            ++over;
            CHECK(p.y > 1.5f - 0.03f); // on it, not in it
        }
    CHECK(over > 0);
    CHECK(w.row(c, 13).y < 1.4f); // what's beyond the box hangs down past its edge
}

TEST_CASE("cloth: the wind blows it out") {
    World w;
    REQUIRE(w.physics);
    const EntityId calm = w.cloth({-3, 3, 0}, {.size = {1, 1.2f}, .columns = 6, .rows = 8});
    const EntityId windy = w.cloth({3, 3, 0}, {.size = {1, 1.2f}, .columns = 6, .rows = 8, .wind = {0, 0, 4}, .gusts = 0.0f});
    w.start();
    w.run(3.0f);
    CHECK(std::abs(w.row(calm, 7).z) < 0.05f);
    CHECK(w.row(windy, 7).z > 0.3f); // downwind
    CHECK(w.row(windy, 7).y > w.row(calm, 7).y); // lifted
}

TEST_CASE("cloth: a body moving through it pushes it aside") { // as big as a character's: it meets the points, not the faces between
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1.2f, 1.2f}, .columns = 8, .rows = 8});
    const EntityId ball = w.add("Ball", {0, 2.4f, -1.0f}, {.shape = scene::ColliderShape3D::Sphere, .radius = 0.4f}, physics::BodyType::Kinematic);
    w.start();
    w.run(0.5f);
    w.physics->setVelocity(w.scene, ball, {0, 0, 1.5f});
    w.run(1.0f); // the ball goes from z -1 to 0.5, through where the cloth hangs
    float furthest = -1e9f;
    for (u32 i = 0; i < 8; ++i) furthest = std::max(furthest, w.point(c, i, 4).z);
    CHECK(furthest > 0.3f); // where it went, the cloth went ahead of it
}
