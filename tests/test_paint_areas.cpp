// Rule-based level painting (TODO 4.6, D-283): an area's rules make its tiles, decorations and what's solid.
#include <ayana/scene/PaintAreas.h>
#include <ayana/scene/Terrain.h>
#include <doctest/doctest.h>

#include <cstdlib>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {

// One terrain, Grass, of a single tile (1) that stands in for every arrangement.
const std::vector<assets::TileTerrain>& grass(const std::string&) {
    static const std::vector<assets::TileTerrain> kGrass{{"Grass", {{1, 0xFF}}}};
    return kGrass;
}

const std::vector<assets::TileArea> kAreas{{"Forest",
                                            {"terrain Ground Grass", "scatter Decor 10 11 chance 0.5 spacing 1 inside 1", "edge Decor 20 chance 0.6",
                                             "solid Decor"}}};

std::vector<std::pair<i32, i32>> rect(i32 x0, i32 y0, i32 x1, i32 y1) {
    std::vector<std::pair<i32, i32>> v;
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) v.push_back({x, y});
    return v;
}

const TileLayer& layer(const Tilemap& m, std::string_view name) {
    for (const TileLayer& l : m.layers)
        if (l.name == name) return l;
    FAIL("no layer " << std::string(name));
    return m.layers.front();
}

} // namespace

TEST_CASE("paint areas: rules are read a line each, and what's wrong is said") {
    std::string error;
    const auto scatter = parseAreaRule("scatter Decor 3 4 chance 0.25 spacing 2 inside 1", error);
    REQUIRE(scatter);
    CHECK(scatter->kind == AreaRule::Kind::Scatter);
    CHECK(scatter->tiles == std::vector<i32>{3, 4});
    CHECK(scatter->chance == doctest::Approx(0.25f));
    CHECK(scatter->spacing == 2);
    CHECK(scatter->inside == 1);
    const auto terrain = parseAreaRule("terrain Ground Tall Grass", error);
    REQUIRE(terrain);
    CHECK(terrain->terrain == "Tall Grass");
    CHECK(parseAreaRule("solid Walls", error)->kind == AreaRule::Kind::Solid);
    for (const char* bad : {"", "grow Decor 1", "scatter Decor", "scatter Decor x", "edge Decor 1 chance -1", "terrain Ground"}) {
        error.clear();
        CHECK_FALSE(parseAreaRule(bad, error));
        CHECK_FALSE(error.empty());
    }
}

TEST_CASE("paint areas: a rule is written as it's read, with a layer's spaces in quotes") {
    std::string error;
    for (const std::string line : {"terrain Ground Tall Grass", "scatter \"Layer 4\" 3 4 chance 0.25 spacing 2 inside 1", "edge Decor 7", "solid \"My Walls\""}) {
        const auto rule = parseAreaRule(line, error);
        REQUIRE(rule);
        CHECK(areaRuleText(*rule) == line);
    }
    CHECK(parseAreaRule("solid \"My Walls\"", error)->layer == "My Walls");
}

TEST_CASE("paint areas: a forest makes its ground, its trees inside and apart, its bushes on the edge, and solid trees") {
    Tilemap map;
    std::vector<std::string> errors;
    const std::vector<usize> changed = paintArea(map, kAreas, grass, 0, rect(0, 0, 11, 11), &errors);
    CHECK(errors.empty());
    CHECK_FALSE(changed.empty());
    const TileLayer& areas = layer(map, kAreasLayer);
    const TileLayer& ground = layer(map, "Ground");
    const TileLayer& decor = layer(map, "Decor");
    CHECK_FALSE(areas.visible); // only the painter sees it
    CHECK(decor.collision);
    CHECK(areaAt(map, 5, 5) == 0);
    CHECK(areaAt(map, 12, 5) == -1);
    CHECK(ground.size() == 144);
    i32 trees = 0, bushes = 0;
    decor.forEach([&](i32 x, i32 y, i32 tile) {
        const bool onEdge = x == 0 || y == 0 || x == 11 || y == 11;
        if (tile == 20) {
            ++bushes;
            CHECK(onEdge);
        } else {
            ++trees;
            CHECK((tile == 10 || tile == 11));
            CHECK_FALSE(onEdge); // inside 1: a cell of the forest between it and the outside
            CHECK(y >= 1);
            CHECK(y <= 10);
            for (i32 dy = -1; dy <= 1; ++dy) // spacing 1: no other tree around it
                for (i32 dx = -1; dx <= 1; ++dx)
                    if (dx || dy) CHECK((decor.get(x + dx, y + dy) != 10 && decor.get(x + dx, y + dy) != 11));
        }
    });
    CHECK(trees > 4);
    CHECK(bushes > 10);
}

TEST_CASE("paint areas: the same cells give the same level, whatever the order, and erasing takes back what rules made") {
    Tilemap once, halves;
    paintArea(once, kAreas, grass, 0, rect(0, 0, 15, 9));
    paintArea(halves, kAreas, grass, 0, rect(8, 0, 15, 9));
    paintArea(halves, kAreas, grass, 0, rect(0, 0, 7, 9));
    for (const char* name : {"Ground", "Decor"}) CHECK(layer(once, name) == layer(halves, name));

    // A tile placed by hand stays; the forest's own go with it.
    TileLayer* decor = nullptr;
    for (TileLayer& l : once.layers)
        if (l.name == "Decor") decor = &l;
    REQUIRE(decor);
    decor->set(30, 30, 99);
    paintArea(once, kAreas, grass, -1, rect(0, 0, 15, 9));
    CHECK(layer(once, "Ground").size() == 0);
    CHECK(decor->size() == 1);
    CHECK(decor->get(30, 30) == 99);
    CHECK(areaAt(once, 3, 3) == -1);
}

TEST_CASE("paint areas: top puts tiles on the ground's surface, for a side view") {
    const std::vector<assets::TileArea> meadow{{"Meadow", {"terrain Ground Grass", "top Decor 16 17 chance 1 spacing 1"}}};
    Tilemap map;
    paintArea(map, meadow, grass, 0, rect(0, 0, 9, 2)); // ground three cells deep, its surface at y = 2
    const TileLayer& decor = layer(map, "Decor");
    i32 flowers = 0;
    decor.forEach([&](i32 x, i32 y, i32 tile) {
        ++flowers;
        CHECK(y == 3); // on top of it, not in it
        CHECK((tile == 16 || tile == 17));
        CHECK(decor.get(x + 1, y) == TileLayer::kEmpty); // spacing 1
    });
    CHECK(flowers >= 3); // every other cell at most, and chance 1
    CHECK(flowers <= 5);
    std::string error;
    CHECK(parseAreaRule("top Decor 16 chance 0.5", error)->kind == AreaRule::Kind::Top);
}
