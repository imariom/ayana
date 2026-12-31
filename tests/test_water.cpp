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

TEST_CASE("water: foam where something stands in it, and left behind what moves; none unless it's asked for (D-443)") {
    scene::Scene s;
    const EntityId lake = s.create("Lake");
    s.set(lake, scene::Water3D{.size = {8, 8}, .resolution = 65});
    const EntityId post = s.create("Post"); // a unit wide, through the surface
    s.transform(post).position = {2, 0, 0};
    s.set(post, scene::Collider3D{});
    const EntityId stone = s.create("Stone"); // under water: no foam
    s.transform(stone).position = {-2, -1.5f, 2};
    s.set(stone, scene::Collider3D{});
    const EntityId boat = s.create("Boat");
    s.transform(boat).position = {-3, 0, -2};
    s.set(boat, scene::Collider3D{});
    render::RenderWorld world;
    s.buildRenderWorld(world);
    REQUIRE(world.cloths.size() == 1);
    CHECK(world.cloths[0].foam == 0.0f);
    CHECK(world.cloths[0].foamAt.empty());

    s.get<scene::Water3D>(lake)->foam = 0.8f;
    s.get<scene::Water3D>(lake)->foamWidth = 1.0f;
    const auto seen = [&](float x, float z) {
        const auto i = static_cast<usize>(std::lround((x + 4) * 8)), j = static_cast<usize>(std::lround((z + 4) * 8));
        return world.cloths[0].foamAt[j * 65 + i];
    };
    const auto look = [&] {
        world.clear();
        s.buildRenderWorld(world);
        REQUIRE(world.cloths[0].foamAt.size() == 65 * 65);
    };
    look(); // before it runs, in the editor, the shores are there already
    CHECK(world.cloths[0].foam == doctest::Approx(0.8f));
    CHECK(seen(2, 0).y == 1.0f);
    CHECK(seen(2, 1).y == doctest::Approx(0.5f).epsilon(0.15)); // half a unit from the post's side
    CHECK(seen(2, 2).y == 0.0f);
    CHECK(seen(-2, 2).y == 0.0f);
    CHECK(seen(2, 0).x == 0.0f);

    for (int i = 0; i < 60; ++i) s.update(1.0f / 60.0f);
    look();
    CHECK(seen(-1, -2).x == 0.0f); // nothing has moved
    for (int i = 0; i < 90; ++i) { // the boat crosses, two units a second
        s.transform(boat).position.x += 2.0f / 60.0f;
        s.update(1.0f / 60.0f);
    }
    look();
    CHECK(seen(-1, -2).x > 0.4f);
    CHECK(seen(-2.5f, -2).x < seen(-1, -2).x); // older further back
    CHECK(seen(3, 3).x < 0.05f);
    const float before = seen(-1, -2).x;
    for (int i = 0; i < 180; ++i) s.update(1.0f / 60.0f);
    look();
    CHECK(seen(-1, -2).x < before * 0.3f); // Foam Time later it's all but gone
}
