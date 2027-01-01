#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/scene/TileGrid.h"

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

// A block of tiles to paint with (D-221), row by row from the bottom left. An empty cell in it paints nothing.
struct TileStamp {
    i32 width = 1, height = 1;
    std::vector<i32> tiles{0};
    i32 at(i32 x, i32 y) const; // repeats without end: (0, 0) is its bottom left tile, and so is (width, 0)
    bool operator==(const TileStamp&) const = default;
};

// One layer of a tilemap: a sparse grid of tile indices, so levels can grow
// in any direction without resizing. The tilemap's grid says where a cell is
// (TileGrid): a square one covers [x, x+1) x [y, y+1) relative to the entity.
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
    AYANA_FIELD(Asset = Texture, DisplayName = "Normal Map", Tooltip = "2D lighting: which way each pixel of this layer's own tileset faces, laid out as it is")
    std::string normalMap; // D-458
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
    math::vec2 tileSize{1.0f, 1.0f}; // of cells as wide as they're tall: 1 x 0.5 covers an isometric one
    AYANA_FIELD(Advanced, DisplayName = "Tile Offset", Step = 0.1, Tooltip = "Moves the pictures, not the cells: for blocks whose top is the cell")
    math::vec2 tileOffset{0.0f, 0.0f};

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
    static constexpr i32 kLines = kChunk * 2; // the most lines (TileGrid::line) that a block's cells are on
    struct DrawnChunk {
        i32 x, y; // its first cell
        const std::shared_ptr<const render::SpriteChunk>& sprites; // from the farthest line to the nearest
        i32 line;                                                  // the farthest; the next one is 1 less
        std::span<const u16, kLines + 1> lines;                    // where each starts in it, and the end
    };
    // Calls fn for the blocks that have a cell in `in`, the farther ones first. A block's sprites are made the first
    // time, and again after one of its cells, the tileset or the grid changed.
    void drawChunks(const render::CachedTexture& sheet, const Tileset& tiles, const TileGrid& grid, const CellRect& in,
                    const std::function<void(const DrawnChunk&)>& fn) const;
    // Inclusive bounds of the non-empty cells; false if the layer is empty.
    bool bounds(i32& minX, i32& minY, i32& maxX, i32& maxY) const;

    // Fills the rectangle between two corner cells (inclusive, any order).
    void fillRect(i32 x0, i32 y0, i32 x1, i32 y1, i32 tile);
    // Replaces the region of cells equal to the one at (x, y), side to side.
    // Empty space is unbounded, so the fill stays inside the layer's bounds
    // grown by `around` cells. Returns the number of cells changed.
    usize floodFill(i32 x, i32 y, i32 tile, i32 around = 1, const TileGrid& grid = {});
    // The cells that would change: the region of (x, y), inside the same bounds.
    std::vector<std::pair<i32, i32>> connected(i32 x, i32 y, i32 around = 1, const TileGrid& grid = {}) const;
    // The same, for cells whose tile is `like` the clicked one.
    std::vector<std::pair<i32, i32>> connected(i32 x, i32 y, i32 around, const std::function<bool(i32 tile)>& like, const TileGrid& grid = {}) const;

    // Paints the rectangle between two corner cells with the stamp, repeated. Its bottom left tile goes to (originX,
    // originY), wherever that is, so that strokes with the same origin join up.
    void paint(i32 x0, i32 y0, i32 x1, i32 y1, const TileStamp& stamp, i32 originX, i32 originY);
    // The tiles between two corner cells.
    TileStamp copy(i32 x0, i32 y0, i32 x1, i32 y1) const;

private:
    static u64 key(i32 x, i32 y) { return (u64{static_cast<u32>(x)} << 32) | static_cast<u32>(y); }
    struct Drawn { // a chunk's sprites, and what they were made for
        std::shared_ptr<const render::SpriteChunk> sprites;
        std::array<u16, kLines + 1> lines{};
        math::vec4 region{};
        std::array<i32, 6> sheet{}; // columns, rows, tile size, margin and spacing
        TileGridShape shape = TileGridShape::Square;
        float cellHeight = 1.0f;
        math::vec2 size{}, offset{};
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

// A grid of tiles drawn from a tileset. A layer can have one of its own.
AYANA_COMPONENT(Category = "Rendering", Icon = "grid-2x2",
                Tooltip = "A grid of tiles to paint 2D levels with. Pick a tileset, then paint in the Scene view.")
struct Tilemap {
    bool enabled = true;
    AYANA_FIELD(Asset = Texture)
    std::string tileset;          // texture asset path
    AYANA_FIELD(Advanced, Asset = Texture, DisplayName = "Normal Map", Tooltip = "2D lighting: which way each pixel of the tileset faces, laid out as it is. Its import settings say it holds a normal map")
    std::string normalMap;        // D-458
    i32 columns = 8;
    i32 rows = 4;
    AYANA_FIELD(Tooltip = "The shape of a cell. Hexagonal has a point on top, Hexagonal Flat a side")
    TileGridShape grid = TileGridShape::Square;
    AYANA_FIELD(DisplayName = "Cell Height", Min = 0, Step = 0.05, Tooltip = "Of a cell that's 1 wide. 0 is the usual: 0.5 for isometric, a regular hexagon's")
    float cellHeight = 0.0f; // not for square cells
    std::vector<TileLayer> layers;
    AYANA_FIELD(Hidden)
    i32 activeLayer = 0;          // layer the editor paints into

    TileGrid cells() const { return TileGrid::of(grid, cellHeight); }
    TileLayer* active() {
        return activeLayer >= 0 && activeLayer < static_cast<i32>(layers.size()) ? &layers[static_cast<usize>(activeLayer)]
                                                                                 : nullptr;
    }
    const std::string& normalMapOf(const TileLayer& layer) const { return layer.tileset.empty() ? normalMap : layer.normalMap; }
    Tileset tilesetOf(const TileLayer& layer) const { // what its tiles are numbers in
        return layer.tileset.empty() ? Tileset{tileset, columns, rows} : Tileset{layer.tileset, layer.columns, layer.rows, layer.tileWidth, layer.tileHeight, layer.margin, layer.spacing};
    }
};

// Inclusive bounds of the cells in a map's visible layers; false if they're all empty.
bool tileBounds(const Tilemap& map, CellRect& out);
// The same as a rectangle in the map's own space: left, bottom, right, top.
bool tileExtent(const Tilemap& map, math::vec4& out);

} // namespace ayana::scene
