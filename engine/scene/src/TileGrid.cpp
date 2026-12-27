#include "ayana/scene/TileGrid.h"

#include "ayana/scene/Tilemap.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>

namespace ayana::scene {

using math::vec2;

namespace {
constexpr float kRoot3 = 1.73205081f;

i32 whole(float v) { // the grid's edge is far enough, and a float is no int beyond it
    const float f = std::floor(v);
    if (!(f > -1.0e9f)) return -1'000'000'000; // also NaN
    return f > 1.0e9f ? 1'000'000'000 : static_cast<i32>(f);
}

// Offset cells as steps along two axes of the hexagons, where distance is easy.
std::array<i64, 2> axial(TileGridShape shape, Cell c) {
    if (shape == TileGridShape::Hexagonal) return {i64{c.x} - ((i64{c.y} - (c.y & 1)) / 2), c.y};
    return {c.x, i64{c.y} - ((i64{c.x} - (c.x & 1)) / 2)};
}
} // namespace

float TileGrid::usualHeight(TileGridShape shape) {
    switch (shape) {
    case TileGridShape::Square: break;
    case TileGridShape::Isometric: return 0.5f;
    case TileGridShape::Hexagonal: return 2.0f / kRoot3;
    case TileGridShape::HexagonalFlat: return kRoot3 / 2.0f;
    }
    return 1.0f;
}

TileGrid TileGrid::of(TileGridShape shape, float height) {
    const bool own = shape != TileGridShape::Square && std::isfinite(height) && height > 0.0f;
    return {shape, own ? std::clamp(height, 0.01f, 100.0f) : usualHeight(shape)};
}

vec2 TileGrid::center(i32 x, i32 y) const {
    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
    switch (shape) {
    case TileGridShape::Square: break;
    case TileGridShape::Isometric: return {(fx + fy + 1.0f) * 0.5f, (fy - fx) * 0.5f * height};
    case TileGridShape::Hexagonal: return {fx + (y & 1 ? 1.0f : 0.5f), (fy * 0.75f + 0.5f) * height};
    case TileGridShape::HexagonalFlat: return {fx * 0.75f + 0.5f, (fy + (x & 1 ? 1.0f : 0.5f)) * height};
    }
    return {fx + 0.5f, fy + 0.5f};
}

Cell TileGrid::at(vec2 p) const {
    if (square()) return {whole(p.x), whole(p.y)};
    if (shape == TileGridShape::Isometric) return {whole(p.x - p.y / height), whole(p.x + p.y / height)};
    // The nearest middle, with the hexagons made regular; it's in one of three lines of cells.
    const bool flat = shape == TileGridShape::HexagonalFlat;
    const float regular = usualHeight(shape) / height;
    const i32 near = whole(flat ? p.x / 0.75f : p.y / (0.75f * height));
    Cell best{};
    float least = 0.0f;
    for (i32 i = near - 1; i <= near + 1; ++i) {
        const float shift = i & 1 ? 0.5f : 0.0f;
        const Cell c = flat ? Cell{i, whole(p.y / height - shift)} : Cell{whole(p.x - shift), i};
        const vec2 d = center(c.x, c.y) - p;
        const float far = d.x * d.x + d.y * d.y * regular * regular;
        if (i == near - 1 || far < least) {
            best = c;
            least = far;
        }
    }
    return best;
}

vec2 TileGrid::point(CellCorner c) const {
    const float x = static_cast<float>(c.x), y = static_cast<float>(c.y);
    switch (shape) {
    case TileGridShape::Square: break;
    case TileGridShape::Isometric: return {(x + y) * 0.5f, (y - x) * 0.5f * height};
    case TileGridShape::Hexagonal: return {x * 0.5f, y * 0.25f * height};
    case TileGridShape::HexagonalFlat: return {x * 0.25f, y * 0.5f * height};
    }
    return {x, y};
}

std::vector<CellCorner> TileGrid::corners(i32 x, i32 y) const {
    if (hexagonal()) { // three steps to a cell
        x = std::clamp(x, -500'000'000, 500'000'000);
        y = std::clamp(y, -500'000'000, 500'000'000);
    }
    if (shape == TileGridShape::Hexagonal) {
        const i32 a = 2 * x + (y & 1), b = 3 * y;
        return {{a + 1, b}, {a + 2, b + 1}, {a + 2, b + 3}, {a + 1, b + 4}, {a, b + 3}, {a, b + 1}};
    }
    if (shape == TileGridShape::HexagonalFlat) {
        const i32 a = 3 * x, b = 2 * y + (x & 1);
        return {{a, b + 1}, {a + 1, b}, {a + 3, b}, {a + 4, b + 1}, {a + 3, b + 2}, {a + 1, b + 2}};
    }
    return {{x, y}, {x + 1, y}, {x + 1, y + 1}, {x, y + 1}};
}

Cell TileGrid::neighbor(Cell c, i32 side) const {
    side = ((side % sides()) + sides()) % sides();
    if (shape == TileGridShape::Hexagonal) { // right, up right, up left, left, down left, down right
        constexpr i32 kX[6] = {1, 0, -1, -1, -1, 0}, kY[6] = {0, 1, 1, 0, -1, -1};
        return {c.x + kX[side] + (kY[side] != 0 ? c.y & 1 : 0), c.y + kY[side]};
    }
    if (shape == TileGridShape::HexagonalFlat) { // up right, up, up left, down left, down, down right
        constexpr i32 kX[6] = {1, 0, -1, -1, 0, 1}, kY[6] = {0, 1, 0, -1, -1, -1};
        return {c.x + kX[side], c.y + kY[side] + (kX[side] != 0 ? c.x & 1 : 0)};
    }
    constexpr i32 kX[4] = {1, 0, -1, 0}, kY[4] = {0, 1, 0, -1};
    return {c.x + kX[side], c.y + kY[side]};
}

i32 TileGrid::distance(Cell a, Cell b) const {
    constexpr i64 kMost = 2'147'483'647;
    if (!hexagonal()) return static_cast<i32>(std::min(kMost, std::abs(i64{a.x} - b.x) + std::abs(i64{a.y} - b.y)));
    const auto p = axial(shape, a), q = axial(shape, b);
    const i64 u = p[0] - q[0], v = p[1] - q[1];
    return static_cast<i32>(std::min(kMost, (std::abs(u) + std::abs(v) + std::abs(u + v)) / 2));
}

CellRect TileGrid::cellsIn(vec2 low, vec2 high) const {
    const Cell corners[4] = {at(low), at({high.x, low.y}), at(high), at({low.x, high.y})};
    CellRect r{corners[0].x, corners[0].y, corners[0].x, corners[0].y};
    for (const Cell c : corners) r = {std::min(r.x0, c.x), std::min(r.y0, c.y), std::max(r.x1, c.x), std::max(r.y1, c.y)};
    return {r.x0 - 1, r.y0 - 1, r.x1 + 1, r.y1 + 1};
}

i32 TileGrid::line(i32 x, i32 y) const {
    return shape == TileGridShape::Isometric ? y - x : shape == TileGridShape::HexagonalFlat ? 2 * y + (x & 1) : y;
}

float TileGrid::lineY(i32 line) const {
    const float l = static_cast<float>(line);
    switch (shape) {
    case TileGridShape::Square: break;
    case TileGridShape::Isometric: return l * 0.5f * height;
    case TileGridShape::Hexagonal: return (l * 0.75f + 0.5f) * height;
    case TileGridShape::HexagonalFlat: return (l * 0.5f + 0.5f) * height;
    }
    return l;
}

namespace {
// Around hexagons three cells meet at a corner, so at most one edge of the outline starts there.
std::vector<std::vector<CellCorner>> outlineHexagons(const TileLayer& layer, const TileGrid& grid) {
    using Corner = std::pair<i32, i32>;
    std::set<std::pair<Corner, Corner>> edges;
    layer.forEach([&](i32 x, i32 y, i32) {
        const std::vector<CellCorner> c = grid.corners(x, y);
        for (usize i = 0; i < c.size(); ++i) {
            const Corner a{c[i].x, c[i].y}, b{c[(i + 1) % c.size()].x, c[(i + 1) % c.size()].y};
            if (edges.erase({b, a}) == 0) edges.insert({a, b}); // two cells share it: it's inside
        }
    });
    std::map<Corner, Corner> next(edges.begin(), edges.end());
    std::vector<std::vector<CellCorner>> loops;
    while (!next.empty()) {
        std::vector<CellCorner> loop;
        for (auto it = next.begin(); it != next.end();) {
            loop.push_back({it->first.first, it->first.second});
            const Corner to = it->second;
            next.erase(it);
            it = next.find(to);
        }
        loops.push_back(std::move(loop));
    }
    return loops;
}
} // namespace

std::vector<std::vector<CellCorner>> outlineSquares(const TileLayer& layer); // Tilemap.cpp

std::vector<std::vector<CellCorner>> outlineCells(const TileLayer& layer, const TileGrid& grid) {
    return grid.hexagonal() ? outlineHexagons(layer, grid) : outlineSquares(layer); // an isometric grid is a slanted square one
}

std::vector<std::vector<vec2>> cellShapes(const TileLayer& layer, const TileGrid& grid, float inset) {
    std::vector<std::vector<vec2>> out;
    if (grid.hexagonal()) {
        const float smaller = std::max(0.0f, 1.0f - 2.0f * inset / std::min(1.0f, grid.height));
        layer.forEach([&](i32 x, i32 y, i32) {
            const vec2 middle = grid.center(x, y);
            std::vector<vec2> shape;
            for (const CellCorner c : grid.corners(x, y)) shape.push_back(middle + (grid.point(c) - middle) * smaller);
            out.push_back(std::move(shape));
        });
        return out;
    }
    const bool slanted = !grid.square();
    if (slanted) inset /= std::min(1.0f, grid.height); // between its sides a diamond is thinner than a cell is wide
    for (const CellRect& r : mergeCells(layer)) {
        // The cell after the last one, in float: x1 + 1 overflows an int at the grid's edge.
        const float x0 = static_cast<float>(r.x0) + inset, y0 = static_cast<float>(r.y0) + inset;
        const float x1 = static_cast<float>(r.x1) + 1.0f - inset, y1 = static_cast<float>(r.y1) + 1.0f - inset;
        std::vector<vec2> shape{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        if (slanted)
            for (vec2& p : shape) p = {(p.x + p.y) * 0.5f, (p.y - p.x) * 0.5f * grid.height};
        out.push_back(std::move(shape));
    }
    return out;
}

} // namespace ayana::scene
