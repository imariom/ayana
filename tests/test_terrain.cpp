// Terrains: tiles that choose themselves (TODO 1.10, D-222).
#include <ayana/assets/Import.h>
#include <ayana/scene/Terrain.h>
#include <ayana/scene/Tilemap.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <random>
#include <set>
#include <utility>
#include <vector>

using namespace ayana;
using namespace ayana::scene;
using assets::TerrainTile;
using assets::TileTerrain;

namespace {

// A 3 x 3 sheet: the corners, sides and middle of a patch, from its top left.
TileTerrain patch(const char* name, i32 first) {
    constexpr u8 kNeighbors[9] = {193, 241, 112, 199, 255, 124, 7, 31, 28};
    TileTerrain t{name, {}};
    for (i32 i = 0; i < 9; ++i) t.tiles.push_back({first + i, kNeighbors[i]});
    return t;
}

// A tile for each of the 47 arrangements that can be seen.
TileTerrain complete() {
    TileTerrain t{"All", {}};
    for (int n = 0; n < 256; ++n)
        if (visibleNeighbors(static_cast<u8>(n)) == n) t.tiles.push_back({static_cast<i32>(t.tiles.size()), static_cast<u8>(n)});
    return t;
}

using Cells = std::vector<std::pair<i32, i32>>;
Cells rect(i32 x0, i32 y0, i32 x1, i32 y1) {
    Cells c;
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) c.push_back({x, y});
    return c;
}

std::vector<std::vector<i32>> tilesOf(const TileLayer& layer, i32 x0, i32 y0, i32 x1, i32 y1) { // as seen: top row first
    std::vector<std::vector<i32>> rows;
    for (i32 y = y1; y >= y0; --y) {
        rows.emplace_back();
        for (i32 x = x0; x <= x1; ++x) rows.back().push_back(layer.get(x, y));
    }
    return rows;
}

} // namespace

TEST_CASE("terrain: a tileset keeps its terrains in the import settings, beside its sprites") {
    assets::TextureImport t;
    t.frames.push_back({.x = 1, .y = 2, .width = 3, .height = 4});
    t.terrains = {patch("Tall grass", 0), {"Water", {}}};
    assets::ImportSettings settings{{"some.future_key", "kept"}};
    t.store(settings);
    CHECK(assets::TextureImport::from(settings) == t);
    t.store(settings); // again: replaced, not added
    CHECK(assets::TextureImport::from(settings) == t);
    CHECK(settings.front().first == "some.future_key");
    for (const char* bad : {"", "0", "0 5", "7 1 1", "0 -1 3", "0 1 256", "0 1 -1", "x y z"}) {
        assets::ImportSettings damaged{{"texture.terrain", "Grass"}, {"texture.terrain_tile", bad}};
        CHECK(assets::TextureImport::from(damaged).terrains == std::vector<TileTerrain>{{"Grass", {}}});
    }
}

TEST_CASE("terrain: a painted patch gets its corners, sides and middle, and follows when it changes") {
    const std::vector<TileTerrain> terrains{patch("Grass", 10)};
    TileLayer layer;
    paintTerrain(layer, terrains, 0, rect(0, 0, 3, 2));
    CHECK(tilesOf(layer, 0, 0, 3, 2) == std::vector<std::vector<i32>>{{10, 11, 11, 12}, {13, 14, 14, 15}, {16, 17, 17, 18}});
    paintTerrain(layer, terrains, -1, rect(3, 0, 3, 2)); // a column off: the one before it is the edge now
    CHECK(tilesOf(layer, 0, 0, 3, 2) == std::vector<std::vector<i32>>{{10, 11, 12, -1}, {13, 14, 15, -1}, {16, 17, 18, -1}});
    layer.set(5, 5, 99); // a tile of no terrain is left alone, and isn't a neighbor
    paintTerrain(layer, terrains, 0, Cells{{4, 4}});
    CHECK(layer.get(5, 5) == 99);
    CHECK(terrainNeighbors(layer, terrains, 0, 4, 4) == 0);
}

TEST_CASE("terrain: with a tile for everything, each cell gets the exact one, in whatever order it was painted") {
    const std::vector<TileTerrain> terrains{complete()};
    CHECK(terrains[0].tiles.size() == 47);
    std::mt19937 random(7);
    Cells cells = rect(0, 0, 11, 11);
    std::shuffle(cells.begin(), cells.end(), random);
    cells.resize(80);
    TileLayer one, together;
    for (const auto& c : cells) paintTerrain(one, terrains, 0, Cells{c});
    paintTerrain(together, terrains, 0, cells);
    CHECK(one == together);
    for (const auto& [x, y] : cells) {
        const i32 tile = one.get(x, y);
        REQUIRE(tile >= 0);
        CHECK(terrains[0].tiles[static_cast<usize>(tile)].neighbors == visibleNeighbors(terrainNeighbors(one, terrains, 0, x, y)));
    }
}

TEST_CASE("terrain: two terrains side by side each keep their own edge") {
    const std::vector<TileTerrain> terrains{patch("Grass", 0), patch("Sand", 9)};
    TileLayer layer;
    paintTerrain(layer, terrains, 0, rect(0, 0, 5, 2));
    paintTerrain(layer, terrains, 1, rect(3, 0, 5, 2));
    CHECK(tilesOf(layer, 0, 0, 5, 2) ==
          std::vector<std::vector<i32>>{{0, 1, 2, 9, 10, 11}, {3, 4, 5, 12, 13, 14}, {6, 7, 8, 15, 16, 17}});
    CHECK(terrainOf(terrains, layer.get(4, 1)) == 1);
    CHECK(terrainOf(terrains, 99) == -1);
}

TEST_CASE("terrain: tiles that say the same take turns, the same way each time, and one set by hand stays") {
    TileTerrain t = patch("Grass", 0);
    t.tiles.push_back({20, 255});
    t.tiles.push_back({21, 255});
    const std::vector<TileTerrain> terrains{t};
    TileLayer a, b;
    paintTerrain(a, terrains, 0, rect(0, 0, 20, 20));
    paintTerrain(b, terrains, 0, rect(0, 0, 20, 20));
    CHECK(a == b);
    std::set<i32> used;
    for (const auto& [x, y] : rect(1, 1, 19, 19)) used.insert(a.get(x, y));
    CHECK(used == std::set<i32>{4, 20, 21});
    for (const i32 mine : {4, 20, 21}) {
        a.set(10, 10, mine);
        paintTerrain(a, terrains, 0, rect(9, 9, 11, 11));
        CHECK(a.get(10, 10) == mine);
    }
    a.set(10, 10, 0); // a corner in the middle isn't right there
    paintTerrain(a, terrains, 0, Cells{{11, 11}});
    CHECK(a.get(10, 10) != 0);
}

TEST_CASE("terrain: the closest tile stands in when none is right") {
    TileTerrain sides{"Pipe", {}}; // the 16 arrangements of sides, without corners
    for (int n = 0; n < 16; ++n)
        sides.tiles.push_back({n, static_cast<u8>((n & 1) | (n & 2) << 1 | (n & 4) << 2 | (n & 8) << 3)});
    CHECK(terrainTile(sides, 255, 3, 3) == 15); // corners don't change which sides it has
    CHECK(terrainTile(sides, assets::kRight | assets::kUpRight, 0, 0) == 1);
    CHECK(terrainTile(TileTerrain{"Empty", {}}, 0, 0, 0) == TileLayer::kEmpty);
    // Grass with two corners over dirt, and no tiles for dirt's own sides: those are dirt, not a grassy corner.
    const std::vector<TileTerrain> ground{{"Ground", {{3, 193}, {4, 112}, {0, 241}, {1, 255}}}};
    TileLayer hill;
    paintTerrain(hill, ground, 0, rect(0, 0, 3, 2));
    std::vector<i32> tiles;
    for (i32 y = 2; y >= 0; --y)
        for (i32 x = 0; x <= 3; ++x) tiles.push_back(hill.get(x, y));
    CHECK(tiles == std::vector<i32>{3, 0, 0, 4, 1, 1, 1, 1, 1, 1, 1, 1});
    TileLayer layer;
    paintTerrain(layer, std::vector<TileTerrain>{{"Empty", {}}}, 0, Cells{{0, 0}});
    CHECK(layer.size() == 0);
}
