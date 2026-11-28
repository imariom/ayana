#include <ayana/scene/Tilemap.h>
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
    scene.get(level)->tilemap = tm;

    const EntityId parent = scene.create("Group");
    scene.get(parent)->transform.position = {1.0f, 0.0f, -4.0f};
    const EntityId box = scene.create("Box", parent);
    scene.get(box)->transform.position = {0.0f, 3.0f, 0.0f};
    scene.get(box)->rigidBody2D = RigidBody2D{};
    scene.get(box)->collider2D = Collider2D{}; // 1 x 1

    PhysicsSystem2D physics;
    physics.start(scene, {0.0f, -10.0f});
    REQUIRE(physics.running());
    CHECK(physics.entityOf(scene.get(box)->rigidBody2D->body) == box);
    for (int i = 0; i < 180; ++i) physics.step(scene, 1.0f / 60.0f);
    const math::mat4 w = scene.worldMatrix(box);
    CHECK(w.cols[3].y == doctest::Approx(0.5f).epsilon(0.02)); // resting on the tiles
    CHECK(w.cols[3].x == doctest::Approx(1.0f).epsilon(0.01)); // under its parent's x
    CHECK(w.cols[3].z == doctest::Approx(-4.0f));             // z untouched
    CHECK(scene.get(box)->transform.position.y == doctest::Approx(0.5f).epsilon(0.02)); // local
    physics.stop(scene);
    CHECK_FALSE(physics.running());
    CHECK_FALSE(scene.get(box)->rigidBody2D->body.valid());
}

TEST_CASE("disabled colliders and bodies create no physics shapes") {
    using namespace ayana::scene;
    Scene s;
    const EntityId a = s.create("A");
    s.get(a)->collider2D = Collider2D{};
    s.get(a)->collider2D->enabled = false;
    const EntityId b = s.create("B");
    s.get(b)->collider2D = Collider2D{};
    s.get(b)->rigidBody2D = RigidBody2D{};
    s.get(b)->rigidBody2D->enabled = false; // collider only: static
    PhysicsSystem2D physics;
    physics.start(s);
    CHECK_FALSE(physics.bodyOf(a).valid());
    REQUIRE(physics.bodyOf(b).valid());
    CHECK((physics.world()->type(physics.bodyOf(b)) == ayana::physics::BodyType::Static));
}
