// A lake (TODO 4.19, D-294): a height field whose waves spread from where something goes in, and die down; what was in
// it from the start makes none. No GPU.
#include <ayana/render/RenderWorld.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace ayana;
using math::vec3;
using scene::EntityId;

namespace {
float at(const scene::Water3D& w, u32 i, u32 j) { return w.heights[usize{j} * w.grid + i]; }
float roughest(const scene::Water3D& w) {
    float most = 0.0f;
    for (const float h : w.heights) most = std::max(most, std::abs(h));
    return most;
}
} // namespace

TEST_CASE("water: still until something goes in; waves spread from there and die down; drawn see-through") {
    scene::Scene s;
    const EntityId lake = s.create("Lake");
    s.set(lake, scene::Water3D{.size = {8, 8}, .resolution = 65, .waveSpeed = 3.0f, .damping = 0.6f});
    const EntityId bed = s.create("Bed"); // in the water from the start: no waves
    s.transform(bed).position = {0, -1.0f, 0};
    s.transform(bed).scale = {8, 1, 8};
    s.set(bed, scene::Collider3D{});
    const EntityId ball = s.create("Ball");
    s.transform(ball).position = {0, 2, 0};
    s.set(ball, scene::Collider3D{.shape = scene::ColliderShape3D::Sphere, .radius = 0.5f});
    for (int i = 0; i < 60; ++i) s.update(1.0f / 60.0f);
    const scene::Water3D& w = *s.get<scene::Water3D>(lake);
    REQUIRE(w.grid == 65);
    CHECK(roughest(w) < 1e-6f);

    for (int i = 0; i < 20; ++i) { // the ball drops in, to below the surface
        s.transform(ball).position.y -= 0.1f;
        s.update(1.0f / 60.0f);
    }
    CHECK(at(w, 32, 32) < -0.05f); // pushed down where it went in
    const float middle = roughest(w);
    s.update(0.5f);
    for (int i = 0; i < 30; ++i) s.update(1.0f / 60.0f);
    // Half a second on, the waves have reached further out: a quarter of the way to the edge, the water moves.
    float ring = 0.0f;
    for (u32 i = 44; i < 50; ++i) ring = std::max(ring, std::abs(at(w, i, 32)));
    CHECK(ring > 0.002f); // still before the ball: it came from there
    for (int i = 0; i < 600; ++i) s.update(1.0f / 60.0f);
    CHECK(roughest(w) < middle * 0.1f); // and they die down

    render::RenderWorld world;
    s.buildRenderWorld(world);
    REQUIRE(world.cloths.size() == 1);
    CHECK(world.cloths[0].columns == 65);
    CHECK(world.cloths[0].opacity < 1.0f);
}
