#include "ayana/scene/Terrain.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <set>

namespace ayana::scene {

using assets::TerrainTile;
using assets::TileTerrain;

namespace {

// In the order of the bits: right, then counter-clockwise.
constexpr std::array<std::pair<i32, i32>, 8> kAround = {{{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}}};
constexpr u8 kSides = 0b01010101;

u32 mix(i32 x, i32 y) {
    u32 h = static_cast<u32>(x) * 0x9E3779B1u ^ static_cast<u32>(y) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    return h ^ (h >> 13);
}

} // namespace

TerrainLibrary::Entry* TerrainLibrary::entry(const std::string& tileset) {
    const assets::AssetInfo* asset = m_database && !tileset.empty() ? m_database->find(tileset) : nullptr;
    if (!asset) return nullptr;
    const auto [it, added] = m_entries.try_emplace(tileset);
    Entry& e = it->second;
    if (added || e.revision != asset->revision || e.settings != asset->settings) {
        e.revision = asset->revision;
        e.settings = asset->settings;
        assets::TextureImport settings = assets::TextureImport::from(asset->settings);
        e.terrains = std::move(settings.terrains);
        e.areas = std::move(settings.areas);
    }
    return &e;
}

const std::vector<TileTerrain>& TerrainLibrary::of(const std::string& tileset) {
    static const std::vector<TileTerrain> kNone;
    const Entry* e = entry(tileset);
    return e ? e->terrains : kNone;
}

const std::vector<assets::TileArea>& TerrainLibrary::areas(const std::string& tileset) {
    static const std::vector<assets::TileArea> kNone;
    const Entry* e = entry(tileset);
    return e ? e->areas : kNone;
}

i32 terrainOf(std::span<const TileTerrain> terrains, i32 tile) {
    tile = TileLayer::plain(tile); // a mirrored one is the same ground
    if (tile < 0) return -1;
    for (usize i = 0; i < terrains.size(); ++i)
        if (std::ranges::any_of(terrains[i].tiles, [tile](const TerrainTile& t) { return t.tile == tile; })) return static_cast<i32>(i);
    return -1;
}

u8 visibleNeighbors(u8 neighbors) {
    for (int corner = 1; corner < 8; corner += 2) {
        const u8 both = static_cast<u8>((1u << (corner - 1)) | (1u << ((corner + 1) % 8)));
        if ((neighbors & both) != both) neighbors = static_cast<u8>(neighbors & ~(1u << corner));
    }
    return neighbors;
}

u8 terrainNeighbors(const TileLayer& layer, std::span<const TileTerrain> terrains, i32 terrain, i32 x, i32 y) {
    u8 bits = 0;
    for (usize i = 0; i < kAround.size(); ++i)
        if (terrainOf(terrains, layer.get(x + kAround[i].first, y + kAround[i].second)) == terrain) bits |= static_cast<u8>(1u << i);
    return bits;
}

i32 terrainTile(const TileTerrain& terrain, u8 neighbors, i32 x, i32 y, i32 current) {
    const u8 wanted = visibleNeighbors(neighbors);
    int best = std::numeric_limits<int>::max();
    std::vector<i32> fits;
    for (const TerrainTile& t : terrain.tiles) {
        const u8 has = visibleNeighbors(t.neighbors), wrong = wanted ^ has;
        // An edge drawn inside the terrain looks worse than one missing at its border.
        const int cost = std::popcount(static_cast<u8>(wanted & ~has & kSides)) * 16 + std::popcount(static_cast<u8>(has & ~wanted & kSides)) * 10 +
                         std::popcount(static_cast<u8>(wrong & ~kSides));
        if (cost > best) continue;
        if (cost < best) fits.clear();
        best = cost;
        fits.push_back(t.tile);
    }
    if (fits.empty()) return TileLayer::kEmpty;
    if (best > 0) return fits.front(); // none is right: always the same one, not a mix of wrong ones
    if (std::ranges::find(fits, current) != fits.end()) return current;
    return fits[mix(x, y) % fits.size()];
}

void paintTerrain(TileLayer& layer, std::span<const TileTerrain> terrains, i32 terrain,
                  std::span<const std::pair<i32, i32>> cells) {
    const bool erase = terrain < 0 || terrain >= static_cast<i32>(terrains.size());
    if (!erase && terrains[static_cast<usize>(terrain)].tiles.empty()) return;
    std::set<std::pair<i32, i32>> fresh, around;
    for (const auto& [x, y] : cells) {
        const i32 was = terrainOf(terrains, layer.get(x, y));
        if (erase) layer.erase(x, y);
        else if (was != terrain) {
            layer.set(x, y, terrains[static_cast<usize>(terrain)].tiles.front().tile); // chosen below
            fresh.insert({x, y});
        }
        around.insert({x, y});
        for (const auto& [dx, dy] : kAround) around.insert({x + dx, y + dy});
    }
    for (const auto& [x, y] : around) {
        const i32 tile = layer.get(x, y), kind = terrainOf(terrains, tile);
        if (kind < 0) continue;
        const i32 current = fresh.contains({x, y}) ? TileLayer::kEmpty : tile;
        layer.set(x, y, terrainTile(terrains[static_cast<usize>(kind)], terrainNeighbors(layer, terrains, kind, x, y), x, y, current));
    }
}

} // namespace ayana::scene
