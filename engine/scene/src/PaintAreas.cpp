#include "ayana/scene/PaintAreas.h"

#include "ayana/scene/Terrain.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace ayana::scene {

namespace {

// A number from where a cell is and what's asked: the same every time, and unlike its neighbors'.
u64 mix(u64 v) {
    v += 0x9E3779B97F4A7C15ull;
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
    return v ^ (v >> 31);
}
u64 hashOf(i32 x, i32 y, u64 what) { return mix(mix(mix(static_cast<u64>(static_cast<u32>(x))) ^ static_cast<u32>(y)) ^ what); }
float unit(u64 h) { return static_cast<float>(h >> 40) / static_cast<float>(1ull << 24); } // 0 to 1

TileLayer* layerNamed(Tilemap& map, std::string_view name) {
    for (TileLayer& l : map.layers)
        if (l.name == name) return &l;
    return nullptr;
}

TileLayer& layerFor(Tilemap& map, std::string_view name, bool hidden) {
    if (TileLayer* l = layerNamed(map, name)) return *l;
    TileLayer l;
    l.name = std::string(name);
    l.visible = !hidden;
    map.layers.push_back(std::move(l));
    return map.layers.back();
}

} // namespace

std::optional<AreaRule> parseAreaRule(std::string_view line, std::string& error) {
    std::istringstream in{std::string(line)};
    in.imbue(std::locale::classic());
    std::string kind;
    AreaRule r;
    if (!(in >> kind >> std::quoted(r.layer)) || r.layer.empty()) {
        error = std::format("'{}': a rule is a kind (terrain, scatter, edge, top, solid) and a layer", line);
        return std::nullopt;
    }
    if (kind == "terrain") {
        r.kind = AreaRule::Kind::Terrain;
        std::getline(in >> std::ws, r.terrain);
        if (r.terrain.empty()) {
            error = std::format("'{}': which terrain?", line);
            return std::nullopt;
        }
        return r;
    }
    if (kind == "solid") {
        r.kind = AreaRule::Kind::Solid;
        return r;
    }
    if (kind != "scatter" && kind != "edge" && kind != "top") {
        error = std::format("'{}': '{}' isn't a kind of rule (terrain, scatter, edge, top, solid)", line, kind);
        return std::nullopt;
    }
    r.kind = kind == "scatter" ? AreaRule::Kind::Scatter : kind == "edge" ? AreaRule::Kind::Edge : AreaRule::Kind::Top;
    std::string word;
    while (in >> word) {
        if (word == "chance" || word == "spacing" || word == "inside") {
            float value = 0.0f;
            if (!(in >> value) || value < 0.0f) {
                error = std::format("'{}': {} needs a number of 0 or more", line, word);
                return std::nullopt;
            }
            if (word == "chance") r.chance = std::min(value, 1.0f);
            else if (word == "spacing") r.spacing = std::min(static_cast<i32>(value), 16);
            else r.inside = std::min(static_cast<i32>(value), 16);
            continue;
        }
        i32 tile = -1;
        const auto [end, ec] = std::from_chars(word.data(), word.data() + word.size(), tile);
        if (ec != std::errc{} || end != word.data() + word.size() || tile < 0) {
            error = std::format("'{}': '{}' isn't a tile number", line, word);
            return std::nullopt;
        }
        r.tiles.push_back(tile);
    }
    if (r.tiles.empty()) {
        error = std::format("'{}': which tiles?", line);
        return std::nullopt;
    }
    return r;
}

std::string areaRuleText(const AreaRule& r) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    constexpr const char* kKinds[] = {"terrain", "scatter", "edge", "top", "solid"};
    out << kKinds[static_cast<usize>(r.kind)] << ' ';
    if (r.layer.find_first_of(" \t\"\\") != std::string::npos) out << std::quoted(r.layer);
    else out << r.layer;
    if (r.kind == AreaRule::Kind::Terrain) out << ' ' << r.terrain;
    if (r.kind == AreaRule::Kind::Terrain || r.kind == AreaRule::Kind::Solid) return out.str();
    for (const i32 t : r.tiles) out << ' ' << t;
    if (r.chance < 1.0f) out << " chance " << r.chance;
    if (r.spacing > 0) out << " spacing " << r.spacing;
    if (r.inside > 0 && r.kind == AreaRule::Kind::Scatter) out << " inside " << r.inside;
    return out.str();
}

i32 areaAt(const Tilemap& map, i32 x, i32 y) {
    for (const TileLayer& l : map.layers)
        if (l.name == kAreasLayer) return l.get(x, y);
    return -1;
}

std::vector<usize> paintArea(Tilemap& map, std::span<const assets::TileArea> areas, const TerrainsOf& terrains, i32 area,
                             std::span<const std::pair<i32, i32>> cells, std::vector<std::string>* errors) {
    if (cells.empty() || area >= static_cast<i32>(areas.size())) return {};
    // The rules, read once: by area, with a number each for their draws.
    std::vector<std::vector<AreaRule>> rules(areas.size());
    for (usize a = 0; a < areas.size(); ++a)
        for (const std::string& line : areas[a].rules) {
            std::string error;
            if (std::optional<AreaRule> r = parseAreaRule(line, error)) rules[a].push_back(std::move(*r));
            else if (errors) errors->push_back(std::format("{}: {}", areas[a].name, error));
        }
    // Layers first, so the pointers below hold: the hidden one with the areas, and each one a rule names.
    layerFor(map, kAreasLayer, true);
    for (const auto& list : rules)
        for (const AreaRule& r : list) layerFor(map, r.layer, false);
    const auto indexOf = [&](const TileLayer* l) { return static_cast<usize>(l - map.layers.data()); };
    TileLayer& areaLayer = *layerNamed(map, kAreasLayer);
    std::set<usize> changed;

    std::vector<std::pair<i32, i32>> moved; // the cells whose area changes
    for (const auto& [x, y] : cells)
        if (areaLayer.get(x, y) != area) moved.push_back({x, y});
    if (moved.empty()) return {};
    for (const auto& [x, y] : moved) areaLayer.set(x, y, area);
    changed.insert(indexOf(&areaLayer));

    // Terrains: each moved cell takes its area's terrain on each layer a rule paints one on, or gives up one a rule made.
    std::map<std::string, std::set<std::string>> terrainNames; // by layer: the terrains rules paint there
    for (const auto& list : rules)
        for (const AreaRule& r : list)
            if (r.kind == AreaRule::Kind::Terrain) terrainNames[r.layer].insert(r.terrain);
    for (const auto& [layerName, names] : terrainNames) {
        TileLayer& layer = *layerNamed(map, layerName);
        const std::vector<assets::TileTerrain>& list = terrains(map.tilesetOf(layer).texture);
        const auto terrainIndex = [&](const std::string& name) {
            for (usize i = 0; i < list.size(); ++i)
                if (list[i].name == name) return static_cast<i32>(i);
            return -1;
        };
        std::map<i32, std::vector<std::pair<i32, i32>>> byTerrain; // -1: emptied
        for (const auto& [x, y] : moved) {
            i32 want = -1;
            if (area >= 0)
                for (const AreaRule& r : rules[static_cast<usize>(area)])
                    if (r.kind == AreaRule::Kind::Terrain && r.layer == layerName) want = terrainIndex(r.terrain);
            if (want < 0) { // give up only a terrain the rules made
                const i32 had = terrainOf(list, layer.get(x, y));
                if (had < 0 || !names.contains(list[static_cast<usize>(had)].name)) continue;
            }
            byTerrain[want].push_back({x, y});
        }
        for (const auto& [terrain, group] : byTerrain) {
            if (terrain < 0 && group.empty()) continue;
            paintTerrain(layer, list, terrain, group);
            changed.insert(indexOf(&layer));
        }
        for (const auto& list2 : rules)
            for (const AreaRule& r : list2)
                if (r.kind == AreaRule::Kind::Terrain && r.layer == layerName && terrainIndex(r.terrain) < 0 && errors)
                    errors->push_back(std::format("the tileset of layer {} has no terrain '{}'", layerName, r.terrain));
    }

    // Decorations: around the moved cells, as far as a change can reach, the tiles rules place are taken away and placed again.
    i32 reach = 1;
    std::map<std::string, std::set<i32>> made; // by layer: the tiles rules place there
    for (const auto& list : rules)
        for (const AreaRule& r : list)
            if (r.kind == AreaRule::Kind::Scatter || r.kind == AreaRule::Kind::Edge || r.kind == AreaRule::Kind::Top) {
                reach = std::max(reach, 2 + r.spacing + r.inside);
                made[r.layer].insert(r.tiles.begin(), r.tiles.end());
            }
    if (!made.empty()) {
        i32 x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
        for (const auto& [x, y] : moved) {
            x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        }
        x0 -= reach, y0 -= reach, x1 += reach, y1 += reach;
        const auto areaOf = [&](i32 x, i32 y) { return areaLayer.get(x, y); };
        const auto edge = [&](i32 x, i32 y, i32 a) {
            for (i32 dy = -1; dy <= 1; ++dy)
                for (i32 dx = -1; dx <= 1; ++dx)
                    if ((dx || dy) && areaOf(x + dx, y + dy) != a) return true;
            return false;
        };
        const auto inside = [&](i32 x, i32 y, i32 a, i32 depth) { // every cell within `depth` is the area
            for (i32 dy = -depth; dy <= depth; ++dy)
                for (i32 dx = -depth; dx <= depth; ++dx)
                    if (areaOf(x + dx, y + dy) != a) return false;
            return true;
        };
        // Whether rule k of area a would put something on the cell, before spacing.
        const auto wants = [&](i32 x, i32 y, i32 a, usize k) {
            if (a < 0) return false;
            const AreaRule& r = rules[static_cast<usize>(a)][k];
            if (r.kind == AreaRule::Kind::Top) // just above the area: the ground's surface, seen from the side
                return areaOf(x, y) != a && areaOf(x, y - 1) == a && unit(hashOf(x, y, k * 3 + 1)) < r.chance;
            if (areaOf(x, y) != a) return false;
            const bool onEdge = edge(x, y, a);
            if (r.kind == AreaRule::Kind::Edge ? !onEdge : onEdge || !inside(x, y, a, r.inside)) return false;
            return unit(hashOf(x, y, k * 3 + 1)) < r.chance;
        };
        for (const auto& [layerName, tiles] : made) {
            TileLayer& layer = *layerNamed(map, layerName);
            bool any = false;
            for (i32 y = y0; y <= y1; ++y)
                for (i32 x = x0; x <= x1; ++x)
                    if (tiles.contains(layer.get(x, y))) {
                        layer.erase(x, y);
                        any = true;
                    }
            for (i32 y = y0; y <= y1; ++y)
                for (i32 x = x0; x <= x1; ++x) {
                    if (layer.get(x, y) != TileLayer::kEmpty) continue;
                    // The cell's own area's rules, then those of the area below it (top).
                    const i32 own = areaOf(x, y), below = areaOf(x, y - 1);
                    bool placed = false;
                    for (const i32 a : {own, below != own ? below : -1}) {
                        if (a < 0 || placed) continue;
                        for (usize k = 0; k < rules[static_cast<usize>(a)].size(); ++k) {
                            const AreaRule& r = rules[static_cast<usize>(a)][k];
                            if ((r.kind != AreaRule::Kind::Scatter && r.kind != AreaRule::Kind::Edge && r.kind != AreaRule::Kind::Top) || r.layer != layerName ||
                                !wants(x, y, a, k))
                                continue;
                            // Spacing: of the cells close together that want this, the one that draws highest.
                            const u64 mine = hashOf(x, y, k * 3 + 2);
                            bool best = true;
                            for (i32 dy = -r.spacing; dy <= r.spacing && best; ++dy)
                                for (i32 dx = -r.spacing; dx <= r.spacing && best; ++dx)
                                    if ((dx || dy) && wants(x + dx, y + dy, a, k) && hashOf(x + dx, y + dy, k * 3 + 2) > mine) best = false;
                            if (!best) continue;
                            layer.set(x, y, r.tiles[hashOf(x, y, k * 3 + 3) % r.tiles.size()]);
                            any = placed = true;
                            break;
                        }
                    }
                }
            if (any) changed.insert(indexOf(&layer));
        }
    }
    // What's solid.
    for (const auto& list : rules)
        for (const AreaRule& r : list)
            if (r.kind == AreaRule::Kind::Solid) {
                TileLayer& l = *layerNamed(map, r.layer);
                if (!l.collision) {
                    l.collision = true;
                    changed.insert(indexOf(&l));
                }
            }
    return {changed.begin(), changed.end()};
}

} // namespace ayana::scene
