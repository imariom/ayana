#pragma once

// Terrains (TODO 1.10, D-222): tiles that choose themselves. A tileset's terrain says which of a tile's neighbors are
// the same terrain; painting one picks the tile that fits each cell, and fits the cells around it again.

#include "ayana/assets/AssetDatabase.h"
#include "ayana/scene/Tilemap.h"

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::scene {

// The tileset's terrains, from its import settings. Read once, and again when they change.
class TerrainLibrary {
public:
    void init(const assets::AssetDatabase* database) { m_database = database; }
    const std::vector<assets::TileTerrain>& of(const std::string& tileset);
    const std::vector<assets::TileArea>& areas(const std::string& tileset); // its areas' rules (D-283)

private:
    struct Entry {
        u64 revision = 0;
        assets::ImportSettings settings;
        std::vector<assets::TileTerrain> terrains;
        std::vector<assets::TileArea> areas;
    };
    Entry* entry(const std::string& tileset);
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, Entry> m_entries;
};

// The terrain a tile belongs to (the first that has it), or -1.
i32 terrainOf(std::span<const assets::TileTerrain> terrains, i32 tile);

// Corners count only between two sides that do: a corner tile alone can't show one.
u8 visibleNeighbors(u8 neighbors);

// The neighbors of a cell that are the same terrain (assets::TerrainNeighbor bits).
u8 terrainNeighbors(const TileLayer& layer, std::span<const assets::TileTerrain> terrains, i32 terrain, i32 x, i32 y);

// The terrain's tile for a cell with these neighbors: the one that says the same, else the closest: sides before corners,
// and rather an edge missing at the border than one inside the terrain.
// Among equals, the one the cell has, or one by where the cell is, always the same. -1 for a terrain without tiles.
i32 terrainTile(const assets::TileTerrain& terrain, u8 neighbors, i32 x, i32 y, i32 current = TileLayer::kEmpty);

// Makes the cells this terrain (-1: empties them), and picks tiles for them and for the terrains next to them.
void paintTerrain(TileLayer& layer, std::span<const assets::TileTerrain> terrains, i32 terrain,
                  std::span<const std::pair<i32, i32>> cells);

} // namespace ayana::scene
