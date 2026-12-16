#pragma once

#include "ayana/core/Types.h"
#include "ayana/reflect/Annotations.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

// One layer of a tilemap: a sparse grid of tile indices, so levels can grow
// in any direction without resizing. Cell (x, y) covers world units
// [x, x+1) x [y, y+1) relative to the tilemap entity.
//
// Reflection covers the layer settings; the cells are a private map that the
// scene file reads and writes itself.
AYANA_STRUCT()
class TileLayer {
public:
    static constexpr i32 kEmpty = -1;

    std::string name = "Layer";
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "Project Settings lists the layers, from back to front; empty is Default")
    std::string sortingLayer; // a layer of the project's, by name (D-214)
    i32 order = 0;       // draw order within it (higher draws on top); sorted by Y, each tile by its bottom edge
    bool visible = true;
    bool collision = false; // solid for 2D physics
    bool castsShadows = false; // blocks Light 2D shadows (D-141)

    i32 get(i32 x, i32 y) const;
    void set(i32 x, i32 y, i32 tile); // kEmpty erases
    void erase(i32 x, i32 y) { set(x, y, kEmpty); }
    void clear() { m_cells.clear(); }
    usize size() const { return m_cells.size(); }

    // Calls fn(x, y, tile) for every non-empty cell (unspecified order).
    void forEach(const std::function<void(i32, i32, i32)>& fn) const;
    // Settings and cells (undo compares layers with this; reflection can't see the cells).
    bool operator==(const TileLayer&) const = default;
    // Inclusive bounds of the non-empty cells; false if the layer is empty.
    bool bounds(i32& minX, i32& minY, i32& maxX, i32& maxY) const;

    // Fills the rectangle between two corner cells (inclusive, any order).
    void fillRect(i32 x0, i32 y0, i32 x1, i32 y1, i32 tile);
    // Replaces the 4-connected region of cells equal to the one at (x, y).
    // Empty space is unbounded, so the fill stays inside the layer's bounds
    // grown by `margin` cells. Returns the number of cells changed.
    usize floodFill(i32 x, i32 y, i32 tile, i32 margin = 1);

private:
    static u64 key(i32 x, i32 y) { return (u64{static_cast<u32>(x)} << 32) | static_cast<u32>(y); }
    AYANA_IGNORE()
    std::unordered_map<u64, i32> m_cells;
};

// Axis-aligned block of cells, inclusive.
struct CellRect {
    i32 x0, y0, x1, y1;
};

// Merges a layer's cells into few rectangles for physics: horizontal runs per
// row, then runs with the same x-span on consecutive rows are joined. Fewer
// shapes also means fewer seams between neighbouring boxes.
std::vector<CellRect> mergeCells(const TileLayer& layer);

// The edges around a layer's cells as closed loops of corners, in cells (D-216): counter-clockwise around each group of
// cells, clockwise around each hole. Straight runs are one edge. Cells that only touch at a corner get loops of their own.
struct CellCorner {
    i32 x, y;
    bool operator==(const CellCorner&) const = default;
};
std::vector<std::vector<CellCorner>> outlineCells(const TileLayer& layer);

// A grid of tiles drawn from one tileset texture (a sprite sheet of
// columns x rows cells, indexed row-major from the top-left).
AYANA_COMPONENT(Category = "Rendering", Icon = "grid-2x2")
struct Tilemap {
    bool enabled = true;
    AYANA_FIELD(Asset = Texture)
    std::string tileset;          // texture asset path
    i32 columns = 8;
    i32 rows = 4;
    std::vector<TileLayer> layers;
    AYANA_FIELD(Hidden)
    i32 activeLayer = 0;          // layer the editor paints into

    TileLayer* active() {
        return activeLayer >= 0 && activeLayer < static_cast<i32>(layers.size()) ? &layers[static_cast<usize>(activeLayer)]
                                                                                 : nullptr;
    }
    i32 tileCount() const { return columns * rows; }
};

} // namespace ayana::scene
