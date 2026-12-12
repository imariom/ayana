// Polish 5.4 (D-141): 2D shadow casters and the CPU-built 1D shadow map rows.
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/Shadows2D.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace ayana;
using namespace ayana::scene;
using math::vec2;

namespace {

constexpr usize kDirs = render::kShadowDirections;

std::vector<float> rowFor(vec2 center, float radius, const std::vector<ShadowOutline>& casters) {
    std::vector<float> row(kDirs);
    buildShadowRow(center, radius, casters, row);
    return row;
}

float at(const std::vector<float>& row, float degrees) { // the row's value in a direction
    float u = degrees / 360.0f;
    u -= std::floor(u);
    return row[std::min(kDirs - 1, static_cast<usize>(u * kDirs))];
}

ShadowOutline box(vec2 min, vec2 max) {
    ShadowCaster2D c;
    c.useCollider = false;
    c.size = max - min;
    c.offset = (min + max) * 0.5f;
    return shadowOutline(c, nullptr, math::mat4::identity());
}

} // namespace

TEST_CASE("shadows 2D: a box blocks the right directions, from halfway through it (its far half is dark)") {
    // A box from x 2 to 4, y -1 to 1; the light at the origin, radius 10.
    const std::vector<ShadowOutline> casters{box({2, -1}, {4, 1})};
    const auto row = rowFor({0, 0}, 10.0f, casters);
    CHECK(at(row, 0.0f) == doctest::Approx(0.3f).epsilon(0.01)); // enters at 2, leaves at 4: dark from 3
    CHECK(at(row, 90.0f) == 1.0f);
    CHECK(at(row, 180.0f) == 1.0f);
    // The box spans atan(1/2) = 26.6 degrees either side of the axis, at the near face.
    CHECK(at(row, 20.0f) < 1.0f);
    CHECK(at(row, 30.0f) == 1.0f);
    CHECK(at(row, -20.0f) < 1.0f);
    // What a pixel gets: lit in front of the box and on its near half, dark on its far half and behind it.
    CHECK(shadowLight(row, 0.0f, 0.15f, 0.0f) == 1.0f);
    CHECK(shadowLight(row, 0.0f, 0.25f, 0.0f) == 1.0f); // inside, near half
    CHECK(shadowLight(row, 0.0f, 0.35f, 0.0f) == 0.0f); // inside, far half
    CHECK(shadowLight(row, 0.0f, 0.8f, 0.0f) == 0.0f);
    CHECK(shadowLight(row, math::radians(90.0f), 0.8f, 0.0f) == 1.0f);
    // Softness blurs the edge far from the caster, not near it.
    const float edge = math::radians(26.0f);
    CHECK(shadowLight(row, edge, 0.95f, 1.0f) > 0.0f);
    CHECK(shadowLight(row, edge, 0.95f, 1.0f) < 1.0f);
    // Out of reach: nothing.
    CHECK(at(rowFor({0, 0}, 1.5f, casters), 0.0f) == 1.0f);
}

TEST_CASE("shadows 2D: polygons, circles, capsules, rotation and scale") {
    ShadowCaster2D tri;
    tri.useCollider = false;
    tri.shape = ShadowShape2D::Polygon;
    tri.points = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.0f, 0.5f}};
    // Placed at (0, 3), scaled 2: corners (-1, 2), (1, 2), (0, 4).
    math::mat4 w = math::mat4::identity();
    w.cols[0].x = 2.0f;
    w.cols[1].y = 2.0f;
    w.cols[3] = {0.0f, 3.0f, 0.0f, 1.0f};
    const ShadowOutline o = shadowOutline(tri, nullptr, w);
    REQUIRE(o.points.size() == 3);
    CHECK(o.points[2].y == doctest::Approx(4.0f));
    const auto row = rowFor({0, 0}, 8.0f, {o});
    CHECK(at(row, 90.0f) == doctest::Approx(3.0f / 8.0f).epsilon(0.02)); // in at 2, out at 4
    CHECK(at(row, 0.0f) == 1.0f);
    // Fewer than three points is no shape.
    tri.points.pop_back();
    CHECK(shadowOutline(tri, nullptr, w).points.empty());

    ShadowCaster2D round;
    round.useCollider = false;
    round.shape = ShadowShape2D::Circle;
    round.radius = 1.0f;
    round.offset = {5.0f, 0.0f};
    const ShadowOutline c = shadowOutline(round, nullptr, math::mat4::identity());
    CHECK(c.min.x == doctest::Approx(4.0f).epsilon(0.01));
    CHECK(at(rowFor({0, 0}, 10.0f, {c}), 0.0f) == doctest::Approx(0.5f).epsilon(0.02));

    // A turned box: a quarter turn makes a 4 x 1 box 1 x 4.
    ShadowCaster2D plank;
    plank.useCollider = false;
    plank.size = {4.0f, 1.0f};
    const math::mat4 turned = math::trs({0, 0, 0}, math::quat::fromAxisAngle({0, 0, 1}, math::radians(90.0f)),
                                                  {1, 1, 1});
    const ShadowOutline p = shadowOutline(plank, nullptr, turned);
    CHECK(p.max.y - p.min.y == doctest::Approx(4.0f).epsilon(0.01));

    // Use Collider takes the collider's shape.
    Collider2D col;
    col.shape = ColliderShape2D::Capsule;
    col.size = {1.0f, 3.0f};
    ShadowCaster2D follows;
    const ShadowOutline cap = shadowOutline(follows, &col, math::mat4::identity());
    CHECK(cap.max.y == doctest::Approx(1.5f).epsilon(0.01));
    CHECK(cap.max.x == doctest::Approx(0.5f).epsilon(0.01));
}

TEST_CASE("shadows 2D: a light inside a caster lights around it; tile layers cast when asked") {
    // A lamp inside a house: the house doesn't shadow it.
    const auto row = rowFor({0, 0}, 5.0f, {box({-1, -1}, {1, 1}), box({3, -1}, {4, 1})});
    CHECK(at(row, 90.0f) == 1.0f);
    CHECK(at(row, 0.0f) < 1.0f); // the other box still does

    registerReflection();
    Scene s;
    const EntityId map = s.create("Map");
    Tilemap tm;
    TileLayer ground;
    ground.fillRect(0, 0, 9, 1, 0);
    TileLayer decor;
    decor.set(3, 3, 0);
    tm.layers = {ground, decor};
    s.set(map, tm);
    CHECK(gatherShadowCasters(s).empty()); // off by default
    s.get<Tilemap>(map)->layers[0].castsShadows = true;
    const auto casters = gatherShadowCasters(s);
    REQUIRE(casters.size() == 1); // the merged rectangle
    CHECK(casters[0].max.x == doctest::Approx(10.0f));
    CHECK(casters[0].max.y == doctest::Approx(2.0f));

    // A light with Shadows gets a row in the render world; one without doesn't.
    const EntityId lamp = s.create("Lamp");
    Light2D light;
    light.radius = 6.0f;
    s.set(lamp, light);
    s.transform(lamp).position = {5.0f, 4.0f, 0.0f};
    render::RenderWorld world;
    s.buildRenderWorld(world);
    REQUIRE(world.lights2D.size() == 1);
    CHECK(world.lights2D[0].shadowRow == -1);
    CHECK(world.shadowMap2D.empty());
    s.get<Light2D>(lamp)->shadows = true;
    s.buildRenderWorld(world);
    CHECK(world.lights2D[0].shadowRow == 0);
    REQUIRE(world.shadowMap2D.size() == kDirs);
    // Straight down from (5, 4): the ground's top at y 2, its bottom at 0: dark from y 1, 3 units = 0.5.
    CHECK(at(world.shadowMap2D, 270.0f) == doctest::Approx(0.5f).epsilon(0.02));
    // A light whose circle misses the view gets no row.
    const math::vec4 view{100, 100, 110, 110};
    s.buildRenderWorld(world, nullptr, nullptr, &view);
    CHECK(world.lights2D[0].shadowRow == -1);

    // Saved and loaded.
    const EntityId wall = s.create("Wall");
    ShadowCaster2D caster;
    caster.shape = ShadowShape2D::Polygon;
    caster.points = {{0, 0}, {1, 0}, {0, 1}};
    s.set(wall, caster);
    const auto loaded = readScene(writeScene(s));
    REQUIRE(loaded);
    const ShadowCaster2D* back = loaded->get<ShadowCaster2D>(loaded->find(s.guid(wall)));
    REQUIRE(back);
    CHECK(back->points.size() == 3);
    CHECK(loaded->get<Light2D>(loaded->find(s.guid(lamp)))->shadows);
    CHECK(loaded->get<Tilemap>(loaded->find(s.guid(map)))->layers[0].castsShadows);
}

TEST_CASE("shadows 2D: a caster or light that isn't a finite number casts nothing (polish 6.1, S3)") {
    // A damaged scene file can hold NaN or infinity; angles of NaN have no direction (undefined behaviour before).
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    ShadowCaster2D c;
    c.useCollider = false;
    c.shape = ShadowShape2D::Polygon;
    c.points = {{2, -1}, {nan, -1}, {4, 1}};
    CHECK(shadowOutline(c, nullptr, math::mat4::identity()).points.empty());
    c.points = {{2, -1}, {4, -1}, {4, inf}};
    CHECK(shadowOutline(c, nullptr, math::mat4::identity()).points.empty());

    const std::vector<ShadowOutline> casters{box({2, -1}, {4, 1})};
    for (const vec2 center : {vec2{nan, 0}, vec2{0, inf}}) {
        const auto row = rowFor(center, 10.0f, casters);
        CHECK(std::ranges::all_of(row, [](float v) { return v == 1.0f; }));
    }
    CHECK(std::ranges::all_of(rowFor({0, 0}, nan, casters), [](float v) { return v == 1.0f; }));
}

TEST_CASE("shadows 2D: a tile at the edge of the grid casts its own small box (polish 6.2, Linux UBSan)") {
    // The far edge is the cell after the last one: x1 + 1 overflowed an int, wrapping to the other end of the
    // grid, so the shadow box spanned every cell from INT_MIN to INT_MAX.
    registerReflection();
    Scene s;
    const EntityId map = s.create("Map");
    Tilemap tm;
    TileLayer edge;
    constexpr i32 last = std::numeric_limits<i32>::max();
    edge.set(last, last, 0);
    edge.castsShadows = true;
    tm.layers = {edge};
    s.set(map, tm);
    const auto casters = gatherShadowCasters(s);
    REQUIRE(casters.size() == 1);
    CHECK(casters[0].min.x > 0.0f);
    CHECK(casters[0].min.y > 0.0f);
    CHECK(casters[0].max.x >= casters[0].min.x);
}
