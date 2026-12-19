// Destruction (TODO 4.18, D-293): a shape cut into Voronoi pieces that fill it; a wall that breaks where it's hit, its
// pieces falling and settling while the rest stands; breaking by script; dust. No GPU.
#include <ayana/scene/Fracture.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Physics3D.h>
#include <doctest/doctest.h>

#include <cmath>
#include <memory>

using namespace ayana;
using math::vec3;
using scene::EntityId;

namespace {
std::vector<vec3> cube(vec3 half) {
    std::vector<vec3> out;
    for (int k = 0; k < 8; ++k) out.push_back({(k & 1) ? half.x : -half.x, (k & 2) ? half.y : -half.y, (k & 4) ? half.z : -half.z});
    return out;
}

struct World {
    scene::Scene scene;
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    World() { settings.interpolate = false; }
    EntityId add(const char* name, vec3 at, vec3 scale, scene::Collider3D collider, std::optional<physics::BodyType> body = std::nullopt) {
        const EntityId e = scene.create(name);
        scene.transform(e).position = at;
        scene.transform(e).scale = scale;
        scene.set(e, collider);
        scene.set(e, scene::MeshRenderer{});
        if (body) scene.set(e, scene::RigidBody3D{.type = *body});
        return e;
    }
    void start() { physics->start(scene, settings); }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60.0f)); ++i) {
            physics->syncActive(scene);
            physics->step(scene, 1.0f / 60.0f);
        }
    }
    const scene::Breakable& of(EntityId e) { return *scene.get<scene::Breakable>(e); }
    usize loose(EntityId e) {
        usize n = 0;
        for (const auto& p : of(e).state) n += p.loose;
        return n;
    }
};
} // namespace

TEST_CASE("destruction: a shape's pieces are convex, many, and fill it exactly") {
    const scene::Fracture f = scene::fracture(cube({2, 1.5f, 0.15f}), 24, 7);
    CHECK(f.pieces.size() >= 20);
    CHECK(f.volume == doctest::Approx(4.0f * 3.0f * 0.3f).epsilon(0.01));
    for (const scene::FracturePiece& p : f.pieces) {
        CHECK(p.volume > 0.0f);
        CHECK(p.points.size() >= 4);
        CHECK(p.mesh.indices.size() % 3 == 0);
        CHECK(std::abs(p.center.x) <= 2.0f);
    }
    const scene::Fracture again = scene::fracture(cube({2, 1.5f, 0.15f}), 24, 7);
    REQUIRE(again.pieces.size() == f.pieces.size());
    CHECK(math::length(again.pieces[3].center - f.pieces[3].center) < 1e-6f); // the same seed, the same pieces
}

TEST_CASE("destruction: a wall breaks where a ball hits it; the pieces fall and settle, the rest stands") {
    World w;
    REQUIRE(w.physics);
    w.add("Floor", {0, -0.5f, 0}, {40, 1, 40}, {});
    const EntityId wall = w.add("Wall", {0, 1.5f, 0}, {4, 3, 0.3f}, {});
    w.scene.set(wall, scene::Breakable{.pieces = 30, .strength = 4.0f, .reach = 0.9f});
    const EntityId ball = w.add("Ball", {-1.0f, 1.0f, -3.0f}, {0.4f, 0.4f, 0.4f}, {.shape = scene::ColliderShape3D::Sphere, .radius = 0.5f}, physics::BodyType::Dynamic);
    w.scene.get<scene::RigidBody3D>(ball)->gravityScale = 0.0f;
    w.start();
    w.run(0.2f);
    CHECK_FALSE(w.of(wall).broken);
    w.physics->setVelocity(w.scene, ball, {0, 0, 12});
    w.run(1.0f);
    REQUIRE(w.of(wall).broken);
    const usize loose = w.loose(wall);
    CHECK(loose >= 2);
    CHECK(loose < w.of(wall).state.size()); // not all of it
    w.run(4.0f);
    const auto centerOf = [&](usize k) { return math::transformPoint(w.of(wall).state[k].place, w.of(wall).fracture->pieces[k].center); };
    std::vector<vec3> settled;
    usize fell = 0;
    for (usize k = 0; k < w.of(wall).state.size(); ++k) {
        const auto& p = w.of(wall).state[k];
        const vec3 at = centerOf(k);
        settled.push_back(at);
        if (p.loose) {
            fell += at.y < p.origin.y - 0.1f;
            CHECK(at.y > -0.2f); // onto the floor, not through it
        } else {
            CHECK(math::length(at - p.origin) < 1e-3f); // stood where it was
        }
    }
    CHECK(fell * 2 >= loose); // most fell (some low ones were on the floor, or on what stands, already)
    w.run(1.0f);
    for (usize k = 0; k < settled.size(); ++k) CHECK(math::length(centerOf(k) - settled[k]) < 0.05f); // and lie still
    // The loose ones came from near where the ball hit, on its left side.
    float x = 0.0f;
    for (const auto& p : w.of(wall).state)
        if (p.loose) x += p.origin.x;
    CHECK(x / static_cast<float>(loose) < 0.0f);
}

TEST_CASE("destruction: a script breaks it at a point; a slow touch doesn't; dust is asked for") {
    World w;
    REQUIRE(w.physics);
    w.add("Floor", {0, -0.5f, 0}, {40, 1, 40}, {});
    const EntityId dust = w.scene.create("Dust");
    w.scene.set(dust, scene::ParticleEmitter3D{});
    const EntityId crate = w.add("Crate", {0, 0.5f, 0}, {1, 1, 1}, {}, physics::BodyType::Dynamic);
    w.scene.set(crate, scene::Breakable{.pieces = 12, .strength = 6.0f, .dust = dust, .dustAmount = 200});
    w.start();
    w.run(1.0f); // it lands: not hard enough to break
    CHECK_FALSE(w.of(crate).broken);
    REQUIRE(w.physics->breakAt(w.scene, crate, {0, 1.0f, 0}, {0, 2, 0}));
    CHECK(w.of(crate).broken);
    CHECK(w.loose(crate) == w.of(crate).state.size()); // a body that moves comes apart whole
    CHECK(w.scene.get<scene::ParticleEmitter3D>(dust)->pending == 200);
    CHECK(math::length(w.scene.worldMatrix(dust).cols[3].xyz() - vec3{0, 1.0f, 0}) < 1e-4f); // where it broke
    w.run(3.0f);
    for (usize k = 0; k < w.of(crate).state.size(); ++k)
        CHECK(math::transformPoint(w.of(crate).state[k].place, w.of(crate).fracture->pieces[k].center).y > -0.2f);
}
