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
