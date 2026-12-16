#include <ayana/scene/Tilemap.h>
#include <ayana/scene/Pathfinding.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <utility>
#include <vector>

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

TEST_CASE("a stamp paints a block, repeats from its origin, and leaves what's under its empty cells") {
    TileLayer layer;
    layer.set(0, 1, 9);
    const TileStamp tree{2, 2, {1, 2, TileLayer::kEmpty, 4}}; // 1 2 below, nothing and 4 above
    layer.paint(0, 0, 1, 1, tree, 0, 0);
    CHECK(layer.get(0, 0) == 1);
    CHECK(layer.get(1, 0) == 2);
    CHECK(layer.get(0, 1) == 9);
    CHECK(layer.get(1, 1) == 4);
    CHECK(tree.at(-1, -1) == 4); // the same pattern on the other side of the origin
    CHECK(tree.at(-2, 2) == 1);
    layer.paint(5, 3, -3, -2, TileStamp{2, 1, {5, 6}}, 1, 0); // corners in any order
    for (i32 x = -3; x <= 5; ++x) CHECK(layer.get(x, 3) == (x % 2 == 0 ? 6 : 5));

    const TileStamp copy = layer.copy(1, 3, 0, 4);
    CHECK(copy == TileStamp{2, 2, {6, 5, TileLayer::kEmpty, TileLayer::kEmpty}});
    TileLayer other;
    other.paint(10, 10, 11, 11, copy, 10, 10);
    CHECK(other.size() == 2);
    CHECK(other.get(10, 10) == 6);
}

TEST_CASE("connected finds the region a fill would change, without changing it") {
    TileLayer layer;
    layer.fillRect(0, 0, 2, 1, 1);
    layer.set(4, 0, 1);
    auto cells = layer.connected(1, 1);
    CHECK(cells.size() == 6);
    std::sort(cells.begin(), cells.end());
    CHECK(cells.front() == std::pair{0, 0});
    CHECK(cells.back() == std::pair{2, 1});
    CHECK(layer.size() == 7);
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

TEST_CASE("tile layer: its blocks agree with a plain map, whatever is set (D-217)") {
    std::mt19937 random(3);
    TileLayer layer;
    std::map<std::pair<i32, i32>, i32> plain;
    for (int i = 0; i < 20000; ++i) {
        const i32 x = static_cast<i32>(random() % 140) - 70, y = static_cast<i32>(random() % 140) - 70;
        const i32 tile = static_cast<i32>(random() % 4) - 2; // half of them erase
        layer.set(x, y, tile);
        if (tile < 0) plain.erase({x, y});
        else plain[{x, y}] = tile;
    }
    CHECK(layer.size() == plain.size());
    usize seen = 0;
    bool same = true;
    layer.forEach([&](i32 x, i32 y, i32 tile) {
        ++seen;
        const auto it = plain.find({x, y});
        same = same && it != plain.end() && it->second == tile;
    });
    CHECK(same);
    CHECK(seen == plain.size());
    TileLayer copy = layer;
    CHECK(copy == layer);
    copy.set(500, 500, 1);
    CHECK_FALSE(copy == layer);
    copy.erase(500, 500);
    CHECK(copy == layer);
    for (const auto& [at, tile] : plain) layer.erase(at.first, at.second);
    CHECK(layer.size() == 0);
    CHECK(layer == TileLayer{});
}

TEST_CASE("tile layer: its own tileset is compared, and saved with the scene (D-217)") {
    Scene s("Test");
    Tilemap tm;
    tm.tileset = "Textures/a.png";
    tm.layers.resize(2);
    tm.layers[1].tileset = "Textures/b.png";
    tm.layers[1].columns = 3;
    tm.layers[1].rows = 5;
    tm.layers[1].set(-40, 70, 14);
    CHECK(tm.tilesetOf(tm.layers[0]).texture == "Textures/a.png");
    CHECK(tm.tilesetOf(tm.layers[1]).count() == 15);
    TileLayer other = tm.layers[1];
    other.tileset = "Textures/c.png";
    CHECK_FALSE(other == tm.layers[1]); // undo sees the change
    s.set(s.create("Map"), tm);
    const auto loaded = readScene(writeScene(s));
    REQUIRE(loaded);
    CHECK(loaded->get<Tilemap>(loaded->all().front())->layers == tm.layers);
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

TEST_CASE("outlineCells: one loop around each group of cells, the other way round in a hole (D-216)") {
    using Loop = std::vector<CellCorner>;
    TileLayer layer;
    CHECK(outlineCells(layer).empty());
    layer.fillRect(-1, 0, 3, 1, 1);
    REQUIRE(outlineCells(layer).size() == 1);
    CHECK(outlineCells(layer)[0] == Loop{{-1, 0}, {4, 0}, {4, 2}, {-1, 2}});
    layer.set(0, 2, 1); // a bump on top
    CHECK(outlineCells(layer)[0] == Loop{{-1, 0}, {4, 0}, {4, 2}, {1, 2}, {1, 3}, {0, 3}, {0, 2}, {-1, 2}});

    TileLayer ring;
    ring.fillRect(0, 0, 2, 2, 1);
    ring.set(1, 1, -1);
    REQUIRE(outlineCells(ring).size() == 2);
    CHECK(outlineCells(ring)[1] == Loop{{1, 1}, {1, 2}, {2, 2}, {2, 1}});

    TileLayer corners; // touching at a corner only
    corners.set(0, 0, 1);
    corners.set(1, 1, 1);
    corners.set(2, 0, 1);
    REQUIRE(outlineCells(corners).size() == 3);
    for (const Loop& loop : outlineCells(corners)) CHECK(loop.size() == 4);
}

TEST_CASE("outlineCells: the loops hold exactly the cells, whatever they look like (D-216)") {
    std::mt19937 random(7);
    for (int round = 0; round < 200; ++round) {
        TileLayer layer;
        for (i32 y = 0; y < 8; ++y)
            for (i32 x = 0; x < 8; ++x)
                if (random() % 100 < 20 + static_cast<unsigned>(round % 7) * 10) layer.set(x, y, 1);
        i64 twice = 0; // the signed area: holes count against it
        for (const auto& loop : outlineCells(layer)) {
            CHECK(loop.size() >= 4);
            for (usize i = 0; i < loop.size(); ++i) {
                const CellCorner a = loop[i], b = loop[(i + 1) % loop.size()], c = loop[(i + 2) % loop.size()];
                CHECK((a.x == b.x) != (a.y == b.y));
                CHECK((a.x == b.x) != (b.x == c.x)); // turns at every corner
                twice += i64{a.x} * b.y - i64{b.x} * a.y;
            }
        }
        CHECK(twice == 2 * static_cast<i64>(layer.size()));
    }
}

TEST_CASE("tile ground has no seams: balls, capsules and boxes go along it without a bump (D-216)") {
    // The floor changes layer every few tiles. The wall's rows end in different places at the back, so as boxes it would
    // be one for each row.
    for (const bool wall : {false, true})
        for (const int kind : {0, 1, 2})
            for (const float speed : {3.0f, 10.0f, 30.0f, 60.0f}) {
                CAPTURE(wall);
                CAPTURE(kind);
                CAPTURE(speed);
                Scene scene("Test");
                Tilemap tm;
                tm.layers.resize(2);
                for (TileLayer& layer : tm.layers) layer.collision = true;
                for (i32 i = -5; i < 260; ++i)
                    if (wall) tm.layers[0].fillRect(-2 - (i & 1), -i, -1, -i, 1);
                    else tm.layers[static_cast<usize>((i / 3) & 1)].set(i, -1, 1);
                scene.set(scene.create("Level"), tm);
                const EntityId id = scene.create("Body");
                scene.transform(id).position = {0.5f, 0.5f, 0.0f};
                RigidBody2D rb;
                rb.fixedRotation = kind == 2;
                rb.interpolate = false;
                scene.set(id, rb);
                Collider2D c;
                c.shape = kind == 0 ? ColliderShape2D::Circle : kind == 1 ? ColliderShape2D::Capsule : ColliderShape2D::Box;
                c.radius = 0.5f;
                c.size = kind == 1 ? math::vec2{1.0f, 1.8f} : math::vec2{1.0f, 1.0f};
                if (kind == 1 && !wall) // lying down, so that it slides
                    scene.transform(id).rotation = math::quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, 1.5707963f);
                if (kind != 0) c.friction = 0.0f;
                scene.set(id, c);
                PhysicsSystem2D physics;
                PhysicsSettings2D settings;
                settings.gravity = wall ? math::vec2{-20.0f, 0.0f} : math::vec2{0.0f, -20.0f};
                physics.start(scene, settings);
                physics.world()->setVelocity(scene.get<RigidBody2D>(id)->body, wall ? math::vec2{0.0f, -speed} : math::vec2{speed, 0.0f});
                float bump = 0.0f, away = 0.0f;
                for (int i = 0; i < 240; ++i) {
                    physics.step(scene, physics::World2D::kFixedStep);
                    const math::vec2 v = physics.world()->velocity(scene.get<RigidBody2D>(id)->body);
                    const math::vec3 p = scene.transform(id).position;
                    bump = std::max(bump, wall ? v.x : v.y); // off the surface
                    away = std::max(away, std::abs((wall ? p.x : p.y) - 0.5f));
                }
                const math::vec2 v = physics.world()->velocity(scene.get<RigidBody2D>(id)->body);
                CHECK(bump < 0.01f);
                CHECK(away < 0.02f);
                if (kind != 0) CHECK((wall ? -v.y : v.x) == doctest::Approx(speed).epsilon(0.01)); // nothing slowed it
            }
}

TEST_CASE("tile ground is solid all through: for queries, and for what a new tile lands on (D-216)") {
    Scene scene("Test");
    const EntityId level = scene.create("Level");
    Tilemap tm;
    tm.layers.resize(1);
    tm.layers[0].collision = true;
    tm.layers[0].fillRect(-10, -4, 10, -1, 1);
    scene.set(level, tm);
    const EntityId crate = scene.create("Crate");
    scene.transform(crate).position = {0.5f, 0.4f, 0.0f};
    scene.set(crate, RigidBody2D{});
    Collider2D box;
    box.size = {0.8f, 0.8f};
    scene.set(crate, box);
    PhysicsSystem2D physics;
    physics.start(scene);
    CHECK(physics.world()->overlapCircle({5.5f, -2.5f}, 0.1f).size() == 1); // deep inside
    const auto hit = physics.world()->raycast({5.5f, 3.0f}, {5.5f, -3.0f});
    REQUIRE(hit);
    CHECK(hit->point.y == doctest::Approx(0.0f).epsilon(0.001));
    for (int i = 0; i < 30; ++i) physics.step(scene, physics::World2D::kFixedStep);
    CHECK(scene.transform(crate).position.y == doctest::Approx(0.4f).epsilon(0.05));
    // Ground where the crate is: it comes out on top.
    scene.get<Tilemap>(level)->layers[0].fillRect(-10, 0, 10, 0, 1);
    physics.rebuild(scene, level);
    for (int i = 0; i < 240; ++i) physics.step(scene, physics::World2D::kFixedStep);
    CHECK(scene.transform(crate).position.y == doctest::Approx(1.4f).epsilon(0.03));
}
