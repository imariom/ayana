#pragma once

// Maps made in LDtk (https://ldtk.io/json) and Tiled (https://doc.mapeditor.org/en/stable/reference/tmx-map-format), read
// into one form (TODO 6.3, D-376). scene/MapImport.h makes objects of it.

#include "ayana/assets/Import.h"
#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets {

bool isMapFile(std::string_view extension);     // "ldtk", "tmx", "tmj": placed in scenes, as prefabs are
bool isMapPartFile(std::string_view extension); // "ldtkl", "tsx", "tsj", "tx", "tj": what those files refer to

struct MapProperty {
    std::string name;
    enum class Kind : u8 { Number, Bool, Text } kind = Kind::Text;
    double number = 0.0;
    bool flag = false;
    std::string text;
};

// All positions and sizes are in pixels, y down, as in the file.
struct MapObject {
    enum class Shape : u8 { Rect, Point, Ellipse, Polygon, Line, Tile };
    std::string id;   // unique in the file, and the same after it's edited
    std::string name;
    std::string kind; // Tiled's class, LDtk's entity
    Shape shape = Shape::Rect;
    math::vec2 position{}; // its middle; of a Polygon and a Line, where `points` start from
    math::vec2 size{};
    float rotation = 0.0f; // degrees, clockwise
    std::vector<math::vec2> points;
    i32 tileset = -1; // of its picture: Shape::Tile, or an LDtk entity with one
    i32 tile = 0;     // with TileLayer's flags
    bool visible = true;
    std::vector<MapProperty> properties;
};

struct MapCell {
    i32 x = 0, y = 0;
    i32 tileset = 0;
    i32 tile = 0; // with the flags below
};
// A tile that's mirrored or turned, as TileLayer keeps it: turned along its main diagonal first, then the others.
inline constexpr i32 kTileFlipX = 1 << 28, kTileFlipY = 1 << 29, kTileTurned = 1 << 30, kTileIndex = kTileFlipX - 1;

struct MapLayer {
    std::string id, name;
    enum class Kind : u8 { Tiles, Objects, Image } kind = Kind::Tiles;
    bool visible = true;
    float opacity = 1.0f;
    math::vec2 offset{};
    math::vec2 scroll{1.0f, 1.0f};    // of the camera's movement, 1 as the level
    i32 cellWidth = 16, cellHeight = 16;
    std::vector<MapCell> cells;       // a cell can be there more than once: the later one is on top
    std::optional<bool> solid;        // what the file says
    std::vector<std::pair<i32, i32>> solidCells; // solid whatever is drawn there
    std::map<i32, std::vector<std::pair<i32, i32>>> values; // LDtk's IntGrid
    std::vector<MapObject> objects;
    std::string image;                // Image: from the map's folder
    math::vec2 imageSize{};
};

struct MapTileset {
    std::string image; // from the map's folder
    i32 tileWidth = 16, tileHeight = 16, margin = 0, spacing = 0;
    math::vec2 offset{}; // of the tiles from their cells, y down
    i32 columns = 1, rows = 1;
    math::vec2 imageSize{};
};

struct MapLevel {
    std::string id, name;
    math::vec2 position{};
    bool shown = true; // LDtk: false at another depth than 0, where it can lie over others
    std::vector<MapLayer> layers; // from the back to the front
};

// Tiled's kinds of maps. Staggered is isometric with the cells numbered in rows; both it and Hexagonal move every second
// row, or column with staggerX, by half a cell.
enum class MapShape : u8 { Orthogonal, Isometric, Staggered, Hexagonal };

struct MapFile {
    bool ldtk = false;
    i32 tileWidth = 16, tileHeight = 16;
    MapShape shape = MapShape::Orthogonal;
    bool staggerX = false, staggerEven = false; // the columns are moved, not the rows; the even ones
    i32 hexSide = 0;                            // pixels of a hexagon's side that lies along the moved axis
    // The top left of the rectangle around a cell, in pixels.
    math::vec2 cellCorner(i32 x, i32 y) const;
    std::vector<MapTileset> tilesets;
    std::vector<MapLevel> levels;
    std::map<std::string, std::map<i32, std::string>> valueNames; // LDtk's IntGrid: by layer and value
    std::vector<std::string> warnings;
};

// `text`: the map file's. `read` gives the text of a file it refers to, by its path from the map's folder.
std::optional<MapFile> readMapFile(std::string_view text, std::string_view extension,
                                   const std::function<std::optional<std::string>(const std::string&)>& read, std::string* error = nullptr);

// How to bring a map in, from its .meta file.
struct MapImport {
    std::string solid = kSolid;  // map.solid: names of layers, and of LDtk's IntGrid values, separated by commas
    float pixelsPerUnit = 0.0f;  // map.pixels_per_unit; 0: a tile is a unit
    static constexpr const char* kSolid = "Collision, Collisions, Solid, Walls";
    bool isSolid(std::string_view name) const;
    bool operator==(const MapImport&) const = default;

    static MapImport from(const ImportSettings& settings);
    void store(ImportSettings& settings) const;
};

} // namespace ayana::assets
