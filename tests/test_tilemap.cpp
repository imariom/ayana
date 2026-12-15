#include <ayana/scene/Tilemap.h>
#include <ayana/scene/Pathfinding.h>
#include <doctest/doctest.h>

using namespace ayana;
using namespace ayana::scene;

TEST_CASE("tile layer stores sparse cells, including negative coordinates") {
    TileLayer layer;
    CHECK(layer.get(0, 0) == TileLayer::kEmpty);
    layer.set(-5, 7, 3);
    layer.set(1000000, -1000000, 9);
    CHECK(layer.get(-5, 7) == 3);
    CHECK(layer.get(1000000, -1000000) == 9);
    CHECK(layer.size() == 2);
    layer.erase(-5, 7);
    CHECK(layer.get(-5, 7) == TileLayer::kEmpty);
    CHECK(layer.size() == 1);
    layer.set(2, 2, TileLayer::kEmpty); // erasing an empty cell is a no-op
    CHECK(layer.size() == 1);
}

TEST_CASE("bounds cover every cell") {
    TileLayer layer;
    i32 a, b, c, d;
    CHECK_FALSE(layer.bounds(a, b, c, d));
    layer.set(-2, 4, 1);
    layer.set(3, -1, 1);
    REQUIRE(layer.bounds(a, b, c, d));
    CHECK(a == -2);
    CHECK(b == -1);
    CHECK(c == 3);
    CHECK(d == 4);
}

TEST_CASE("fillRect fills an inclusive rectangle given in any corner order") {
    TileLayer layer;
    layer.fillRect(3, 2, 0, 0, 5);
    CHECK(layer.size() == 12);
    CHECK(layer.get(0, 0) == 5);
    CHECK(layer.get(3, 2) == 5);
    CHECK(layer.get(4, 2) == TileLayer::kEmpty);
    layer.fillRect(1, 1, 2, 1, TileLayer::kEmpty); // erase a strip
    CHECK(layer.size() == 10);
}

TEST_CASE("floodFill replaces the connected region only") {
    TileLayer layer;
    layer.fillRect(0, 0, 4, 0, 1); // a row of 1s
    layer.set(2, 1, 1);            // connected above the middle
    layer.set(6, 0, 1);            // separate island
    CHECK(layer.floodFill(0, 0, 2) == 6);
    CHECK(layer.get(4, 0) == 2);
    CHECK(layer.get(2, 1) == 2);
    CHECK(layer.get(6, 0) == 1);   // not connected
    CHECK(layer.floodFill(0, 0, 2) == 0); // same tile: nothing to do
}

TEST_CASE("floodFill in empty space stays inside the grown bounds") {
    TileLayer layer;
    layer.fillRect(0, 0, 2, 2, 7); // 3x3 block, bounds 0..2
    // Filling empty space around it: bounds grown by 1 -> 5x5 = 25 cells, 9 occupied -> 16.
    CHECK(layer.floodFill(-1, -1, 3) == 16);
    CHECK(layer.get(-1, 3) == 3);
    CHECK(layer.get(-2, 0) == TileLayer::kEmpty); // outside the margin
    TileLayer empty;
    CHECK(empty.floodFill(10, 10, 1) == 9); // a lone 3x3 around the click
}

TEST_CASE("mergeCells joins runs and stacks of equal span") {
    TileLayer layer;
    layer.fillRect(0, 0, 9, 2, 1); // 10 x 3 block -> one rectangle
    layer.fillRect(20, 0, 21, 0, 1); // separate run
    layer.set(0, 5, 1);              // lone cell
    const auto rects = mergeCells(layer);
    REQUIRE(rects.size() == 3);
    usize cells = 0;
    for (const CellRect& r : rects) cells += static_cast<usize>((r.x1 - r.x0 + 1) * (r.y1 - r.y0 + 1));
    CHECK(cells == layer.size());
    CHECK(rects[0].x0 == 0);
    CHECK(rects[0].x1 == 9);
    CHECK(rects[0].y0 == 0);
    CHECK(rects[0].y1 == 2);
}

TEST_CASE("mergeCells keeps different spans separate") {
    TileLayer layer;
    layer.fillRect(0, 0, 5, 0, 1); // wide bottom row
    layer.fillRect(2, 1, 3, 1, 1); // narrower row above
    const auto rects = mergeCells(layer);
    CHECK(rects.size() == 2);
}

#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>

TEST_CASE("physics system drops a body onto a collision tile layer and writes the pose back") {
    Scene scene("Test");
    const EntityId level = scene.create("Level");
    Tilemap tm;
    TileLayer ground;
    ground.collision = true;
    ground.fillRect(-5, -1, 5, -1, 0); // top surface at y = 0
    tm.layers.push_back(ground);
    scene.set(level, tm);

    const EntityId parent = scene.create("Group");
    scene.transform(parent).position = {1.0f, 0.0f, -4.0f};
    const EntityId box = scene.create("Box", parent);
    scene.transform(box).position = {0.0f, 3.0f, 0.0f};
    scene.set<RigidBody2D>(box);
    scene.set<Collider2D>(box); // 1 x 1

    PhysicsSystem2D physics;
    physics.start(scene, {0.0f, -10.0f});
    REQUIRE(physics.running());
    CHECK(physics.entityOf(scene.get<RigidBody2D>(box)->body) == box);
    for (int i = 0; i < 180; ++i) physics.step(scene, 1.0f / 60.0f);
    const math::mat4 w = scene.worldMatrix(box);
    CHECK(w.cols[3].y == doctest::Approx(0.5f).epsilon(0.02)); // resting on the tiles
    CHECK(w.cols[3].x == doctest::Approx(1.0f).epsilon(0.01)); // under its parent's x
    CHECK(w.cols[3].z == doctest::Approx(-4.0f));             // z untouched
    CHECK(scene.transform(box).position.y == doctest::Approx(0.5f).epsilon(0.02)); // local
    physics.stop(scene);
    CHECK_FALSE(physics.running());
    CHECK_FALSE(scene.get<RigidBody2D>(box)->body.valid());
}

TEST_CASE("disabled colliders and bodies create no physics shapes") {
    using namespace ayana::scene;
    Scene s;
    const EntityId a = s.create("A");
    s.set<Collider2D>(a);
    s.get<Collider2D>(a)->enabled = false;
    const EntityId b = s.create("B");
    s.set<Collider2D>(b);
    s.set<RigidBody2D>(b);
    s.get<RigidBody2D>(b)->enabled = false; // collider only: static
    PhysicsSystem2D physics;
    physics.start(s);
    CHECK_FALSE(physics.bodyOf(a).valid());
    REQUIRE(physics.bodyOf(b).valid());
    CHECK((physics.world()->type(physics.bodyOf(b)) == ayana::physics::BodyType::Static));
}

TEST_CASE("pathfinding: shortest ways, no corner cutting, walled-off goals end (M3-G step 17)") {
    using ayana::scene::Cell;
    using ayana::scene::findPath;
    const auto open = [](ayana::i32, ayana::i32) { return false; };
    CHECK(findPath(open, {0, 0}, {3, 3}).size() == 4);                      // three diagonal steps
    CHECK(findPath(open, {0, 0}, {3, 3}, {.diagonal = false}).size() == 7); // six straight ones
    CHECK(findPath(open, {2, 2}, {2, 2}) == std::vector<Cell>{{2, 2}});
    // Two blocked cells touching at a corner: a diagonal between them isn't taken.
    const auto corner = [](ayana::i32 x, ayana::i32 y) { return (x == 1 && y == 0) || (x == 0 && y == 1); };
    const auto squeezed = findPath(corner, {0, 0}, {1, 1});
    REQUIRE_FALSE(squeezed.empty());
    CHECK(squeezed.size() > 2); // around them, not between
    // A goal inside a closed ring: no way, and the search stops at the box's edge.
    const auto ring = [](ayana::i32 x, ayana::i32 y) { return std::max(std::abs(x), std::abs(y)) == 3; };
    ayana::scene::PathOptions box;
    box.min = {-10, -10};
    box.max = {10, 10};
    CHECK(findPath(ring, {8, 8}, {0, 0}, box).empty());
    CHECK(findPath(ring, {8, 8}, {20, 20}, box).empty()); // outside the box
    CHECK(findPath(ring, {1, 1}, {0, 0}, box).size() == 2);
}
