#pragma once

// Rule-based level painting (TODO 4.6, D-283): paint what an area is, such as a forest, and its rules make the tiles,
// the decorations and what's solid. A tileset's areas are kept in its import settings, as its terrains (D-222), a rule
// a line:
//
//   terrain Ground Grass                         on layer Ground, the terrain Grass: tiles that fit each cell
//   scatter Decor 12 13 14 chance 0.25 spacing 2 inside 1
//                                                on layer Decor one of these tiles, on a cell in 4 (chance), never two
//                                                within 2 cells (spacing), with at least 1 cell of the area between it and the outside (inside)
//   edge Decor 30 31 chance 0.5                  on the area's edge cells
//   top Decor 16 17 chance 0.4 spacing 1         on the cell just above the area, for a side view: flowers on the ground
//   solid Decor                                  that layer's tiles collide
//
// A layer with spaces in its name goes in quotes: scatter "Layer 4" 12.
//
// Which area each cell is lives in a hidden layer of the map, "Areas". The result depends only on which cells are
// which area: chance and choice come from where a cell is, and spacing keeps, of the cells close together, the one
// that draws highest. So painting the same area again gives the same level.

#include "ayana/assets/Import.h"
#include "ayana/scene/Tilemap.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::scene {

struct AreaRule {
    enum class Kind : u8 { Terrain, Scatter, Edge, Top, Solid } kind = Kind::Terrain;
    std::string layer;
    std::string terrain;    // Terrain
    std::vector<i32> tiles; // Scatter, Edge, Top
    float chance = 1.0f;
    i32 spacing = 0;
    i32 inside = 0; // Scatter
};
// One rule line; nullopt with `error` saying what's wrong.
std::optional<AreaRule> parseAreaRule(std::string_view line, std::string& error);
std::string areaRuleText(const AreaRule& rule); // the line it's read from

inline constexpr std::string_view kAreasLayer = "Areas";
// The area a cell is (an index into the tileset's areas), or -1.
i32 areaAt(const Tilemap& map, i32 x, i32 y);

// The terrains of a tileset (TerrainLibrary::of).
using TerrainsOf = std::function<const std::vector<assets::TileTerrain>&(const std::string& tileset)>;
// Makes the cells area `area` of `areas` (-1: no area: what its rules made goes), then runs the rules over them and the
// cells around them that they change. Layers a rule names are made when missing. Rules that can't be read are left out,
// a line each in `errors`. Returns the indices of the layers whose cells changed.
std::vector<usize> paintArea(Tilemap& map, std::span<const assets::TileArea> areas, const TerrainsOf& terrains, i32 area,
                             std::span<const std::pair<i32, i32>> cells, std::vector<std::string>* errors = nullptr);

} // namespace ayana::scene
