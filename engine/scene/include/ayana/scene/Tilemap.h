#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"

#include <array>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::render {
struct CachedTexture;
struct SpriteChunk;
} // namespace ayana::render

namespace ayana::scene {

// A tileset texture: a sheet of columns x rows tiles, numbered row by row from the top left.
struct Tileset {
    const std::string& texture; // asset path
    i32 columns, rows;
    i32 tileWidth = 0, tileHeight = 0, margin = 0, spacing = 0; // pixels; no size: columns and rows divide the picture
    i32 count() const { return columns * rows; }
    math::vec4 uv(i32 tile, u32 width, u32 height) const; // of a picture this large: left, top, right, bottom
};

// Axis-aligned block of cells, inclusive.
struct CellRect {
    i32 x0, y0, x1, y1;
};

// A block of tiles to paint with (D-221), row by row from the bottom left. An empty cell in it paints nothing.
struct TileStamp {
    i32 width = 1, height = 1;
    std::vector<i32> tiles{0};
    i32 at(i32 x, i32 y) const; // repeats without end: (0, 0) is its bottom left tile, and so is (width, 0)
    bool operator==(const TileStamp&) const = default;
};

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
    // A cell can hold a mirrored or turned tile (D-376): its number with these added. Turned along its diagonal first.
    static constexpr i32 kFlipX = 1 << 28, kFlipY = 1 << 29, kTurned = 1 << 30;
    static constexpr i32 plain(i32 tile) { return tile < 0 ? kEmpty : tile & (kFlipX - 1); } // the tile alone

    std::string name = "Layer";
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "Project Settings lists the layers, from back to front; empty is Default")
    std::string sortingLayer; // a layer of the project's, by name (D-214)
    i32 order = 0;       // draw order within it (higher draws on top); sorted by Y, each tile by its bottom edge
    bool visible = true;
    bool collision = false; // solid for 2D physics
    bool castsShadows = false; // blocks Light 2D shadows (D-141)
    AYANA_FIELD(Min = 0, Max = 1)
    float opacity = 1.0f;
    AYANA_FIELD(Asset = Texture, Tooltip = "This layer's own; empty is the tilemap's")
    std::string tileset; // texture asset path, with the grid below (D-217)
    i32 columns = 8;
    i32 rows = 4;
    // For a picture with gaps (D-376), in pixels. Without a tile size, columns and rows divide the whole picture.
    AYANA_FIELD(Advanced, DisplayName = "Tile Width", Min = 0, Tooltip = "In the picture's pixels; 0 divides it evenly")
    i32 tileWidth = 0;
    AYANA_FIELD(Advanced, DisplayName = "Tile Height", Min = 0)
    i32 tileHeight = 0;
    AYANA_FIELD(Advanced, Min = 0, Tooltip = "Pixels around all the tiles")
    i32 margin = 0;
    AYANA_FIELD(Advanced, Min = 0, Tooltip = "Pixels between two tiles")
    i32 spacing = 0;
    AYANA_FIELD(Advanced, DisplayName = "Tile Size", Min = 0.01, Step = 0.5, Tooltip = "In cells, from the cell's bottom left: 1 x 2 for tiles that are twice as tall")
    math::vec2 tileSize{1.0f, 1.0f};

    i32 get(i32 x, i32 y) const;
    void set(i32 x, i32 y, i32 tile); // kEmpty erases
    void erase(i32 x, i32 y) { set(x, y, kEmpty); }
    void clear() {
        m_chunks.clear();
        m_size = 0;
    }
    usize size() const { return m_size; }

    // Calls fn(x, y, tile) for every non-empty cell (unspecified order).
    void forEach(const std::function<void(i32, i32, i32)>& fn) const;
    // Settings and cells (undo compares layers with this; reflection can't see the cells).
    bool operator==(const TileLayer& other) const;

    // The layer's cells in blocks of kChunk x kChunk, for drawing (D-217).
    static constexpr i32 kChunk = 32;
    struct DrawnChunk {
        i32 x, y; // its first cell
        const std::shared_ptr<const render::SpriteChunk>& sprites; // row by row from the bottom, in cells
        std::span<const u16, kChunk + 1> rows;                     // where each row starts in it, and the end
    };
    // Calls fn for the blocks with tiles of the sheet's across x down cells that have a cell in x0..x1, y0..y1. A
    // block's sprites are made the first time and again after one of its cells, or the tileset, changed.
    void drawChunks(const render::CachedTexture& sheet, const Tileset& tiles, const CellRect& in,
                    const std::function<void(const DrawnChunk&)>& fn) const;
    // Inclusive bounds of the non-empty cells; false if the layer is empty.
    bool bounds(i32& minX, i32& minY, i32& maxX, i32& maxY) const;

    // Fills the rectangle between two corner cells (inclusive, any order).
    void fillRect(i32 x0, i32 y0, i32 x1, i32 y1, i32 tile);
    // Replaces the 4-connected region of cells equal to the one at (x, y).
    // Empty space is unbounded, so the fill stays inside the layer's bounds
    // grown by `around` cells. Returns the number of cells changed.
    usize floodFill(i32 x, i32 y, i32 tile, i32 around = 1);
    // The cells that would change: the 4-connected region of (x, y), inside the same bounds.
    std::vector<std::pair<i32, i32>> connected(i32 x, i32 y, i32 around = 1) const;
    // The same, for cells whose tile is `like` the clicked one.
    std::vector<std::pair<i32, i32>> connected(i32 x, i32 y, i32 around, const std::function<bool(i32 tile)>& like) const;

    // Paints the rectangle between two corner cells with the stamp, repeated. Its bottom left tile goes to (originX,
    // originY), wherever that is, so that strokes with the same origin join up.
    void paint(i32 x0, i32 y0, i32 x1, i32 y1, const TileStamp& stamp, i32 originX, i32 originY);
    // The tiles between two corner cells.
    TileStamp copy(i32 x0, i32 y0, i32 x1, i32 y1) const;

private:
    static u64 key(i32 x, i32 y) { return (u64{static_cast<u32>(x)} << 32) | static_cast<u32>(y); }
    struct Drawn { // a chunk's sprites, and what they were made for
        std::shared_ptr<const render::SpriteChunk> sprites;
        std::array<u16, kChunk + 1> rows{};
        math::vec4 region{};
        std::array<i32, 6> grid{}; // columns, rows, tile size, margin and spacing
        math::vec2 size{};
        float opacity = 1.0f;
    };
    struct Chunk {
        Chunk() { cells.fill(kEmpty); }
        std::array<i32, kChunk * kChunk> cells; // row by row from the bottom
        i32 count = 0;                          // of them that aren't empty
        mutable Drawn drawn;                    // no sprites: to be made
    };
    AYANA_IGNORE()
    std::unordered_map<u64, Chunk> m_chunks; // by the cell's x and y / kChunk
    AYANA_IGNORE()
    usize m_size = 0;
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

// A grid of tiles drawn from a tileset. A layer can have one of its own.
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
    Tileset tilesetOf(const TileLayer& layer) const { // what its tiles are numbers in
        return layer.tileset.empty() ? Tileset{tileset, columns, rows} : Tileset{layer.tileset, layer.columns, layer.rows, layer.tileWidth, layer.tileHeight, layer.margin, layer.spacing};
    }
};

// Inclusive bounds of the cells in a map's visible layers; false if they're all empty.
bool tileBounds(const Tilemap& map, CellRect& out);

} // namespace ayana::scene
