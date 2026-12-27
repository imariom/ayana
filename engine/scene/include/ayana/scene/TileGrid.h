#pragma once

// The shape of a tilemap's cells (D-377), and everything that depends on it: where a cell is, which cell is at a point,
// which ones touch, and what's drawn first. All in the tilemap's own space, where a cell is 1 wide.
//
// Square: cell (x, y) covers x to x + 1 and y to y + 1.
// Isometric: diamonds. x goes down to the right and y up to the right, a square grid seen from a corner, as in Tiled.
// Hexagonal: a point on top; odd rows are half a cell to the right.
// HexagonalFlat: a side on top; odd columns are half a cell up.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"

#include <array>
#include <vector>

namespace ayana::scene {

class TileLayer;

struct Cell {
    i32 x = 0, y = 0;
    friend bool operator==(Cell a, Cell b) = default;
};

// Axis-aligned block of cells, inclusive.
struct CellRect {
    i32 x0, y0, x1, y1;
};

// A corner of cells, in whole steps of the grid: TileGrid::point has its place.
struct CellCorner {
    i32 x, y;
    bool operator==(const CellCorner&) const = default;
};

AYANA_ENUM()
enum class TileGridShape : u8 { Square, Isometric, Hexagonal, HexagonalFlat };

struct TileGrid {
    TileGridShape shape = TileGridShape::Square;
    float height = 1.0f; // of a cell

    // `height` 0 is the usual one: 0.5 for isometric, and that of a regular hexagon.
    static TileGrid of(TileGridShape shape, float height);
    static float usualHeight(TileGridShape shape);
    bool square() const { return shape == TileGridShape::Square; }
    bool hexagonal() const { return shape == TileGridShape::Hexagonal || shape == TileGridShape::HexagonalFlat; }

    math::vec2 center(i32 x, i32 y) const;
    Cell at(math::vec2 point) const;
    math::vec2 point(CellCorner corner) const;
    std::vector<CellCorner> corners(i32 x, i32 y) const; // counter-clockwise
    // The cells that touch at a side, counter-clockwise from the right (isometric: from down to the right).
    i32 sides() const { return hexagonal() ? 6 : 4; }
    Cell neighbor(Cell cell, i32 side) const;
    i32 distance(Cell a, Cell b) const; // in steps from side to side

    // Every cell that shows between two points, and more where the grid is slanted.
    CellRect cellsIn(math::vec2 low, math::vec2 high) const;

    // Cells are drawn from the farthest line to the nearest. A larger number is farther.
    i32 line(i32 x, i32 y) const;
    float lineY(i32 line) const; // what a line sorts by among sprites (D-214): a square's bottom edge, or a cell's middle
};

// The edges around a layer's cells as closed loops of corners (D-216): counter-clockwise around each group of cells,
// clockwise around each hole. Straight runs of a square or isometric grid are one edge. Cells that only touch at a corner
// get loops of their own.
std::vector<std::vector<CellCorner>> outlineCells(const TileLayer& layer, const TileGrid& grid = {});

// Few convex shapes that cover a layer's cells, counter-clockwise, each made smaller by `inset`.
std::vector<std::vector<math::vec2>> cellShapes(const TileLayer& layer, const TileGrid& grid, float inset = 0.0f);

} // namespace ayana::scene
