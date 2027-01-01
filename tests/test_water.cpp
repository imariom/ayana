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

TEST_CASE("fluid: which colliders it meets: solid ones in its basin, not the walls around it, only when it's asked to (D-444)") {
    scene::Scene s;
    const EntityId water = s.create("Water");
    s.set(water, scene::Fluid{.basin = {2, 1, 2}, .spout = {0, 1.8f, 0}});
    const auto put = [&](const char* name, math::vec3 at, math::vec3 scale, scene::Collider3D c) {
        const EntityId e = s.create(name);
        s.transform(e).position = at;
        s.transform(e).scale = scale;
        s.set(e, c);
        return e;
    };
    put("Wall", {-1.1f, 0.5f, 0}, {0.2f, 1, 2}, {});     // the basin's own: it touches its edge
    put("Floor", {0, -0.1f, 0}, {2.4f, 0.2f, 2.4f}, {}); // and its floor
    put("Far", {5, 0, 0}, {1, 1, 1}, {});
    put("Trigger", {0, 0.5f, 0}, {1, 1, 1}, {.sensor = true});
    put("Mesh", {0, 0.5f, 0}, {1, 1, 1}, {.shape = scene::ColliderShape3D::Mesh});
    const EntityId crate = put("Crate", {0.5f, 0.3f, 0}, {0.4f, 0.2f, 0.6f}, {.offset = {0, 1, 0}});
    s.transform(crate).rotation = math::quat::fromAxisAngle({0, 0, 1}, math::radians(90.0f));
    const EntityId pill = put("Pill", {0, 0.4f, 0.5f}, {0.5f, 0.5f, 0.5f}, {.shape = scene::ColliderShape3D::Capsule, .radius = 0.4f, .height = 2.0f});
    s.update(1.0f / 60.0f); // it pours
    render::RenderWorld world;
    s.buildRenderWorld(world);
    REQUIRE(world.fluids.size() == 1);
    CHECK(world.fluids[0].solids.empty());
    s.get<scene::Fluid>(water)->colliders = true;
    world.clear();
    s.buildRenderWorld(world);
    REQUIRE(world.fluids[0].solids.size() == 2);
    const auto& met = world.fluids[0].solids;
    const auto& box = met[0].id == crate.bits() ? met[0] : met[1];
    const auto& round = met[0].id == crate.bits() ? met[1] : met[0];
    CHECK(box.id == crate.bits());
    CHECK(box.radius == 0.0f);
    CHECK(box.half.x == doctest::Approx(0.2f));
    CHECK(box.half.z == doctest::Approx(0.3f));
    // Turned a quarter round z, what's above it in its own space is on its left: its middle is 0.2 to the left of its place.
    const math::vec4 middle{0.3f, 0.3f, 0, 1};
    for (int a = 0; a < 3; ++a) CHECK(math::dot(box.toLocal[a], middle) == doctest::Approx(0.0f).epsilon(0.001));
    CHECK(round.id == pill.bits());
    CHECK(round.radius == doctest::Approx(0.2f));
    CHECK(round.half.y == doctest::Approx(0.3f)); // 1 from end to end, less its round ends
}
