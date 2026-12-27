#include <doctest/doctest.h>

#include <ayana/scene/Pathfinding.h>
#include <ayana/scene/Tilemap.h>

#include <cmath>
#include <map>
#include <queue>
#include <set>

using namespace ayana;
using namespace ayana::scene;
using math::vec2;

namespace {
const TileGridShape kShapes[] = {TileGridShape::Square, TileGridShape::Isometric, TileGridShape::Hexagonal, TileGridShape::HexagonalFlat};

float area(const std::vector<vec2>& p) {
    float sum = 0.0f;
    for (usize i = 0; i < p.size(); ++i) {
        const vec2 a = p[i], b = p[(i + 1) % p.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum * 0.5f;
}
std::vector<vec2> points(const TileGrid& grid, const std::vector<CellCorner>& corners) {
    std::vector<vec2> out;
    for (const CellCorner c : corners) out.push_back(grid.point(c));
    return out;
}
} // namespace

TEST_CASE("tile grid: a cell is where its points are") {
    for (const TileGridShape shape : kShapes)
        for (const float height : {0.0f, 0.8f}) {
            const TileGrid grid = TileGrid::of(shape, height);
            CAPTURE(static_cast<int>(shape));
            CAPTURE(grid.height);
            for (i32 y = -5; y <= 5; ++y)
                for (i32 x = -5; x <= 5; ++x) {
                    const vec2 middle = grid.center(x, y);
                    CHECK((grid.at(middle) == Cell{x, y}));
                    const std::vector<vec2> around = points(grid, grid.corners(x, y));
                    CHECK(area(around) > 0.0f); // counter-clockwise
                    vec2 mean{};
                    for (const vec2 p : around) {
                        mean = mean + p * (1.0f / static_cast<float>(around.size()));
                        CHECK((grid.at(middle + (p - middle) * 0.97f) == Cell{x, y})); // up to its corners
                    }
                    CHECK(std::abs(mean.x - middle.x) < 1e-4f);
                    CHECK(std::abs(mean.y - middle.y) < 1e-4f);
                }
        }
}

TEST_CASE("tile grid: neighbors share a side, and steps count the distance") {
    for (const TileGridShape shape : kShapes) {
        const TileGrid grid = TileGrid::of(shape, 0.0f);
        CAPTURE(static_cast<int>(shape));
        for (const Cell from : {Cell{0, 0}, Cell{1, 1}, Cell{-3, 2}, Cell{-2, -3}}) {
            float before = -10.0f;
            for (i32 side = 0; side < grid.sides(); ++side) {
                const Cell next = grid.neighbor(from, side);
                CHECK((grid.neighbor(next, side + grid.sides() / 2) == from));
                int shared = 0;
                for (const CellCorner a : grid.corners(from.x, from.y))
                    for (const CellCorner b : grid.corners(next.x, next.y)) shared += a == b;
                CHECK(shared == 2);
                const vec2 way = grid.center(next.x, next.y) - grid.center(from.x, from.y);
                float angle = std::atan2(way.y, way.x);
                if (side > 0 && angle < before) angle += 2.0f * math::kPi;
                CHECK(angle > before); // counter-clockwise
                CHECK(angle - before < (side == 0 ? 100.0f : math::kPi));
                before = angle;
            }
            // Walking out from the cell reaches every other in as many steps as `distance` says.
            std::map<std::pair<i32, i32>, i32> steps{{{from.x, from.y}, 0}};
            std::queue<Cell> open;
            open.push(from);
            while (!open.empty()) {
                const Cell c = open.front();
                open.pop();
                const i32 n = steps[{c.x, c.y}];
                CHECK(grid.distance(from, c) == n);
                CHECK(grid.distance(c, from) == n);
                if (n == 5) continue;
                for (i32 side = 0; side < grid.sides(); ++side)
                    if (const Cell next = grid.neighbor(c, side); steps.try_emplace({next.x, next.y}, n + 1).second) open.push(next);
            }
        }
    }
}

TEST_CASE("tile grid: outlines and shapes cover the cells, holes left out") {
    for (const TileGridShape shape : kShapes) {
        const TileGrid grid = TileGrid::of(shape, 0.0f);
        CAPTURE(static_cast<int>(shape));
        TileLayer layer;
        layer.fillRect(-2, -2, 3, 2, 0);
        layer.erase(0, 0); // a hole
        layer.set(9, 9, 0); // and an island
        const float one = area(points(grid, grid.corners(0, 0))), all = one * static_cast<float>(layer.size());
        const auto loops = outlineCells(layer, grid);
        CHECK(loops.size() == 3);
        float outlined = 0.0f;
        int holes = 0;
        for (const auto& loop : loops) {
            const float a = area(points(grid, loop));
            outlined += a;
            holes += a < 0.0f;
        }
        CHECK(outlined == doctest::Approx(all).epsilon(0.001));
        CHECK(holes == 1);
        float covered = 0.0f, inside = 0.0f;
        for (const auto& s : cellShapes(layer, grid)) covered += area(s);
        for (const auto& s : cellShapes(layer, grid, 0.1f)) {
            inside += area(s);
            for (const vec2 p : s) CHECK(layer.get(grid.at(p).x, grid.at(p).y) == 0);
        }
        CHECK(covered == doctest::Approx(all).epsilon(0.001));
        CHECK(inside < covered);
        CHECK(inside > covered * 0.4f);
    }
}

TEST_CASE("tile grid: the cells in a view, and the order they're drawn in") {
    for (const TileGridShape shape : kShapes) {
        const TileGrid grid = TileGrid::of(shape, 0.0f);
        CAPTURE(static_cast<int>(shape));
        const vec2 low{-3.3f, 1.2f}, high{6.1f, 4.9f};
        const CellRect in = grid.cellsIn(low, high);
        for (float y = low.y; y <= high.y; y += 0.13f)
            for (float x = low.x; x <= high.x; x += 0.13f) {
                const Cell c = grid.at({x, y});
                CHECK((c.x >= in.x0 && c.x <= in.x1 && c.y >= in.y0 && c.y <= in.y1));
            }
        // A farther line is higher up.
        for (i32 y = -3; y <= 3; ++y)
            for (i32 x = -3; x <= 3; ++x)
                for (i32 side = 0; side < grid.sides(); ++side) {
                    const Cell n = grid.neighbor({x, y}, side);
                    const float rise = grid.center(n.x, n.y).y - grid.center(x, y).y;
                    const i32 farther = grid.line(n.x, n.y) - grid.line(x, y);
                    CHECK((rise > 1e-4f) == (farther > 0));
                    CHECK(grid.lineY(grid.line(n.x, n.y)) - grid.lineY(grid.line(x, y)) == doctest::Approx(rise));
                }
    }
}

TEST_CASE("tile grid: far cells and strange numbers are safe") {
    for (const TileGridShape shape : kShapes) {
        const TileGrid grid = TileGrid::of(shape, std::nanf(""));
        CHECK(grid.height == TileGrid::usualHeight(shape));
        for (const float v : {1e30f, -1e30f, std::nanf(""), INFINITY}) (void)grid.cellsIn({v, v}, {v, 0.0f});
        TileLayer layer;
        layer.set(2'000'000'000, -2'000'000'000, 1);
        (void)outlineCells(layer, grid);
        (void)cellShapes(layer, grid);
        CHECK(grid.distance({-2'000'000'000, 0}, {2'000'000'000, 5}) == 2'147'483'647);
    }
}

TEST_CASE("tile grid: a way across hexagons goes from side to side") {
    Tilemap map;
    map.grid = TileGridShape::Hexagonal;
    TileLayer walls;
    walls.collision = true;
    for (i32 y = -3; y <= 3; ++y) walls.set(2, y, 0); // a wall, with a way around its ends
    map.layers.push_back(walls);
    const auto blocked = [&](i32 x, i32 y) { return tileBlocked(map, x, y); };
    const Cell from{0, 0}, to{4, 0};
    const std::vector<Cell> path = findPath(blocked, from, to, tilemapPathOptions(map, from, to, true));
    REQUIRE(path.size() > 5);
    for (usize i = 0; i + 1 < path.size(); ++i) {
        CHECK(map.cells().distance(path[i], path[i + 1]) == 1);
        CHECK_FALSE(blocked(path[i + 1].x, path[i + 1].y));
    }
    // In the open it's as long as the distance.
    const std::vector<Cell> open = findPath([](i32, i32) { return false; }, {-3, 4}, {5, -2}, tilemapPathOptions(map, {-3, 4}, {5, -2}, true));
    CHECK(static_cast<i32>(open.size()) == map.cells().distance({-3, 4}, {5, -2}) + 1);
}

TEST_CASE("tile grid: a fill goes to the six neighbors") {
    const TileGrid grid = TileGrid::of(TileGridShape::Hexagonal, 0.0f);
    TileLayer layer;
    for (i32 side = 0; side < 6; ++side) {
        const Cell c = grid.neighbor({0, 0}, side);
        layer.set(c.x, c.y, 1);
    }
    CHECK(layer.floodFill(0, 0, 2, 3, grid) == 1); // closed in on all sides
    const Cell gap = grid.neighbor({0, 0}, 1);
    layer.erase(gap.x, gap.y);
    layer.erase(0, 0);
    CHECK(layer.floodFill(0, 0, 2, 3, grid) > 10);
}
