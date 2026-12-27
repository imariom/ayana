#include "ayana/scene/MapImport.h"

#include "ayana/assets/AssetDatabase.h"
#include "ayana/core/Files.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Prefab.h"
#include "ayana/scene/Tilemap.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>

namespace ayana::scene {
namespace {

using assets::MapFile;
using assets::MapLayer;
using assets::MapObject;
using math::vec2;
using math::vec3;

static_assert(TileLayer::kFlipX == assets::kTileFlipX && TileLayer::kFlipY == assets::kTileFlipY && TileLayer::kTurned == assets::kTileTurned);

// The same for the same text on every computer.
Guid guidOf(std::string_view text) {
    const auto hash = [&](u64 h) {
        for (const char c : text) h = (h ^ static_cast<u8>(c)) * 0x100000001b3ull;
        h = (h ^ (h >> 33)) * 0xff51afd7ed558ccdull;
        return h ^ (h >> 33);
    };
    return {hash(0xcbf29ce484222325ull), hash(0x84222325cbf29ce4ull) | 1};
}

class Builder {
public:
    Builder(const MapFile& map, const assets::MapImport& settings, std::string folder, const assets::AssetDatabase* assets, PrefabLibrary* prefabs,
            std::vector<std::string>& warnings)
        : m_map(map), m_settings(settings), m_folder(std::move(folder)), m_assets(assets), m_prefabs(prefabs), m_warnings(warnings),
          m_unit(settings.pixelsPerUnit > 0.0f ? settings.pixelsPerUnit : static_cast<float>(map.tileWidth)) {
        slant();
        if (m_slanted.on && settings.pixelsPerUnit <= 0.0f) m_unit = m_slanted.cell;
    }

    Scene build(const std::string& name) {
        m_scene = Scene(name);
        const EntityId root = m_scene.create(name, kNoEntity, guidOf("root"));
        for (const assets::MapLevel& level : m_map.levels) {
            EntityId parent = root;
            if (m_map.ldtk) {
                parent = m_scene.create(level.name.empty() ? "Level" : level.name, root, guid("level", level.id));
                if (parent == kNoEntity) continue;
                m_scene.transform(parent).position = place(level.position);
                m_scene.info(parent).active = level.shown;
            }
            m_level = level.id;
            addLevel(level, parent);
        }
        return std::move(m_scene);
    }

private:
    vec3 place(vec2 px) const { return {px.x / m_unit, (0.0f - px.y) / m_unit, 0.0f}; } // y goes up here; never -0
    Guid guid(std::string_view what, std::string_view id) { // two with one id: the file was edited by hand
        std::string key = std::format("{}/{}/{}", what, m_level, id);
        for (int n = 2; !m_used.insert(key).second; ++n) key = std::format("{}/{}/{}/{}", what, m_level, id, n);
        return guidOf(key);
    }
    void warn(std::string what) {
        if (std::ranges::find(m_warnings, what) == m_warnings.end()) m_warnings.push_back(std::move(what));
    }

    // Its path in Assets.
    std::string picture(const std::string& path) {
        if (path.empty()) return {};
        std::string full = std::filesystem::path(m_folder + path).lexically_normal().generic_string();
        if (full.starts_with("../") || std::filesystem::path(path).is_absolute()) warn(std::format("its picture {} isn't in the project: copy it into Assets, beside the map", path));
        else if (m_assets && !m_assets->find(full)) warn(std::format("its picture {} isn't in the project", full));
        return full;
    }

    void addLevel(const assets::MapLevel& level, EntityId parent) {
        // Layers that sit the same way share a Tilemap.
        struct Key {
            float x, y, sx, sy, wide, high;
            auto operator<=>(const Key&) const = default;
        };
        std::map<Key, EntityId> maps;
        i32 order = 0;
        for (const MapLayer& layer : level.layers) {
            order += 10; // room between them for the game's own
            const bool moves = layer.scroll.x != 1.0f || layer.scroll.y != 1.0f;
            if (layer.kind == MapLayer::Kind::Tiles) {
                const Key key{layer.offset.x, layer.offset.y, layer.scroll.x, layer.scroll.y, static_cast<float>(layer.cellWidth), static_cast<float>(layer.cellHeight)};
                auto it = maps.find(key);
                if (it == maps.end()) {
                    const EntityId e = m_scene.create(maps.empty() ? "Tiles" : layer.name, parent, guid("tiles", layer.id));
                    if (e == kNoEntity) continue;
                    m_scene.transform(e).position = place(layer.offset);
                    m_scene.transform(e).scale = {key.wide / m_unit, key.high / m_unit, 1.0f};
                    Tilemap tiles;
                    if (const Slanted& s = m_slanted; s.on) {
                        m_scene.transform(e).position = m_scene.transform(e).position + place({s.origin.x * s.cell, -s.origin.y * s.cell});
                        m_scene.transform(e).scale = {s.cell / m_unit, s.cell / m_unit, 1.0f};
                        tiles.grid = s.grid.shape;
                        tiles.cellHeight = s.grid.height;
                    }
                    tiles.columns = tiles.rows = 1;
                    m_scene.set(e, std::move(tiles));
                    if (moves) scrolls(e, layer);
                    it = maps.emplace(key, e).first;
                }
                addTiles(*m_scene.get<Tilemap>(it->second), layer, order);
                continue;
            }
            if (layer.kind == MapLayer::Kind::Objects && layer.objects.empty()) continue;
            const EntityId e = m_scene.create(layer.name, parent, guid("layer", layer.id));
            if (e == kNoEntity) continue;
            m_scene.transform(e).position = place(layer.offset);
            m_scene.info(e).active = layer.visible;
            if (moves) scrolls(e, layer);
            if (layer.kind == MapLayer::Kind::Image) {
                SpriteRenderer sprite;
                sprite.texture = picture(layer.image);
                sprite.pixelsPerUnit = m_unit;
                sprite.order = order;
                sprite.color.w = layer.opacity;
                m_scene.set(e, std::move(sprite));
                m_scene.transform(e).position = m_scene.transform(e).position + place(layer.imageSize * 0.5f);
                continue;
            }
            for (const MapObject& o : layer.objects) addObject(o, layer, e, order);
        }
    }

    void scrolls(EntityId e, const MapLayer& layer) {
        Parallax2D p;
        p.scroll = layer.scroll;
        m_scene.set(e, p);
    }

    // Tiled's isometric, staggered and hexagonal maps as a grid of ours (D-377), whose rows go up and are numbered another way.
    struct Slanted {
        bool on = false;
        TileGrid grid;
        float cell = 1.0f;   // pixels of the file to a cell's width
        vec2 origin{};       // of the Tilemap, in cells, y up
        vec2 offset{};       // of the pictures: a cell of the file can be larger than its hexagon
    };
    void slant() {
        using assets::MapShape;
        if (m_map.shape == MapShape::Orthogonal) return;
        const float w = static_cast<float>(m_map.tileWidth), h = static_cast<float>(m_map.tileHeight), side = static_cast<float>(m_map.hexSide);
        Slanted& s = m_slanted;
        s.on = true;
        s.cell = w;
        float high = h;
        TileGridShape shape = TileGridShape::Isometric;
        // Hexagons fit together when three quarters of one are as far as the next line is.
        if (m_map.shape == MapShape::Hexagonal && m_map.staggerX) {
            shape = TileGridShape::HexagonalFlat;
            s.cell = (w + side) * 0.5f / 0.75f;
        } else if (m_map.shape == MapShape::Hexagonal) {
            shape = TileGridShape::Hexagonal;
            high = (h + side) * 0.5f / 0.75f;
        }
        s.grid = TileGrid::of(shape, high / s.cell);
        s.offset = {(1.0f - w / s.cell) * 0.5f, (s.grid.height - h / s.cell) * 0.5f};
        // The file's first cell is one of ours that's moved as it is.
        const Cell first = shape == TileGridShape::Hexagonal && !m_map.staggerEven ? Cell{0, 0} : Cell{0, -1};
        s.origin = middle(0, 0) - s.grid.center(first.x, first.y);
    }
    vec2 middle(i32 x, i32 y) const { // of a cell of the file, in ours
        const vec2 corner = m_map.cellCorner(x, y);
        return {(corner.x + static_cast<float>(m_map.tileWidth) * 0.5f) / m_slanted.cell, -(corner.y + static_cast<float>(m_map.tileHeight) * 0.5f) / m_slanted.cell};
    }
    Cell cellOf(i32 x, i32 y) const {
        if (m_slanted.on) return m_slanted.grid.at(middle(x, y) - m_slanted.origin);
        return {x, -1 - y}; // rows go up here
    }

    void addTiles(Tilemap& tiles, const MapLayer& layer, i32 order) {
        // Names of values say more than the layer's: "Collisions" can have walls and ladders.
        const auto names = m_map.valueNames.find(layer.name);
        const bool byValue = !layer.solid && !layer.values.empty() && names != m_map.valueNames.end() &&
                             std::ranges::any_of(names->second, [&](const auto& n) { return m_settings.isSolid(n.second); });
        const bool all = !byValue && layer.solid.value_or(m_settings.isSolid(layer.name));
        // A layer here has one tileset and one tile in a cell: more take layers of their own, on top.
        const usize first = tiles.layers.size();
        struct Made {
            i32 tileset;
            usize depth;
        };
        std::vector<Made> made;
        std::map<std::pair<i32, i32>, usize> filled; // how many tiles a cell has
        for (const assets::MapCell& c : layer.cells) {
            usize& depth = filled[{c.x, c.y}];
            usize at = 0;
            while (at < made.size() && !(made[at].tileset == c.tileset && made[at].depth >= depth)) ++at;
            if (at == made.size()) {
                if (made.size() >= 64) {
                    warn(std::format("layer '{}' has too many tiles on one cell: some are left out", layer.name));
                    continue;
                }
                made.push_back({c.tileset, made.size()});
                const assets::MapTileset& set = m_map.tilesets[static_cast<usize>(c.tileset)];
                TileLayer l;
                l.name = freeName(tiles, layer.name);
                l.order = order + static_cast<i32>(std::min<usize>(at, 9));
                l.visible = layer.visible;
                l.tileset = picture(set.image);
                l.columns = set.columns;
                l.rows = set.rows;
                l.tileWidth = set.tileWidth;
                l.tileHeight = set.tileHeight;
                l.margin = set.margin;
                l.spacing = set.spacing;
                l.collision = all;
                l.opacity = layer.opacity;
                const float wide = m_slanted.on ? m_slanted.cell : static_cast<float>(layer.cellWidth), high = m_slanted.on ? m_slanted.cell : static_cast<float>(layer.cellHeight);
                l.tileSize = {static_cast<float>(set.tileWidth) / wide, static_cast<float>(set.tileHeight) / high};
                l.tileOffset = {set.offset.x / wide, -set.offset.y / high};
                if (m_slanted.on) l.tileOffset = l.tileOffset + m_slanted.offset;
                tiles.layers.push_back(std::move(l));
            }
            depth = made[at].depth + 1;
            const Cell to = cellOf(c.x, c.y);
            tiles.layers[first + at].set(to.x, to.y, c.tile);
        }
        // What's solid without being drawn as a layer of its own.
        TileLayer solid;
        for (const auto& [x, y] : layer.solidCells) solid.set(cellOf(x, y).x, cellOf(x, y).y, 0);
        for (const auto& [value, cells] : layer.values) {
            bool on = all;
            if (byValue)
                if (const auto name = names->second.find(value); name != names->second.end()) on = m_settings.isSolid(name->second);
            if (on)
                for (const auto& [x, y] : cells) solid.set(cellOf(x, y).x, cellOf(x, y).y, 0);
        }
        if (solid.size() > 0 && !(all && layer.values.empty() && !layer.cells.empty())) {
            solid.name = freeName(tiles, layer.name + " Solid");
            solid.collision = true;
            solid.visible = false;
            solid.order = order;
            tiles.layers.push_back(std::move(solid));
        }
    }
    static std::string freeName(const Tilemap& tiles, const std::string& name) {
        const auto taken = [&](const std::string& n) { return std::ranges::any_of(tiles.layers, [&](const TileLayer& l) { return l.name == n; }); };
        std::string free = name;
        for (int n = 2; taken(free); ++n) free = std::format("{} {}", name, n);
        return free;
    }

    const assets::AssetInfo* prefabOf(const MapObject& o) const {
        if (!m_assets) return nullptr;
        for (const assets::MapProperty& p : o.properties)
            if (p.name == "prefab" && !p.text.empty()) return m_assets->find(p.text);
        if (o.kind.empty()) return nullptr;
        const assets::AssetInfo* found = nullptr;
        for (const assets::AssetInfo* a : m_assets->all())
            if (a->extension == "prefab" && a->name == o.kind && (!found || a->path < found->path)) found = a;
        return found;
    }

    void addObject(const MapObject& o, const MapLayer& layer, EntityId parent, i32 order) {
        const Guid id = guid("object", o.id);
        const std::string name = !o.name.empty() ? o.name : !o.kind.empty() ? o.kind : std::string("Object");
        EntityId e = kNoEntity;
        if (const assets::AssetInfo* a = prefabOf(o); a && m_prefabs) {
            std::string why;
            if (const Scene* prefab = m_prefabs->get(a->path, &why)) {
                e = instantiatePrefab(m_scene, *prefab, a->path, parent, id);
                if (e != kNoEntity) {
                    m_scene.info(e).name = name;
                    pass(o, e);
                }
            } else warn(std::format("{}: {}", a->path, why));
        }
        const bool mine = e == kNoEntity;
        if (mine) e = m_scene.create(name, parent, id);
        if (e == kNoEntity) return;
        Transform& t = m_scene.transform(e);
        t.position = place(o.position);
        const auto [flipX, turn] = pose(o);
        t.rotation = math::quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, turn);
        if (!o.visible) m_scene.info(e).active = false;
        if (!mine) return;
        m_scene.info(e).tag = o.kind;
        if (o.tileset >= 0) {
            const assets::MapTileset& set = m_map.tilesets[static_cast<usize>(o.tileset)];
            SpriteRenderer sprite;
            sprite.texture = picture(set.image);
            sprite.columns = set.columns;
            sprite.rows = set.rows;
            sprite.firstFrame = o.tile & assets::kTileIndex;
            sprite.flipX = flipX;
            sprite.pixelsPerUnit = m_unit;
            sprite.order = order;
            sprite.color.w = layer.opacity;
            if (set.margin > 0 || set.spacing > 0) warn(std::format("the pictures of objects from {} can be off: it has gaps between its tiles", set.image));
            m_scene.set(e, std::move(sprite));
            t.scale = {std::max(o.size.x, 1.0f) / static_cast<float>(set.tileWidth), std::max(o.size.y, 1.0f) / static_cast<float>(set.tileHeight), 1.0f};
            return;
        }
        if (o.shape == MapObject::Shape::Point || o.shape == MapObject::Shape::Line || (o.points.empty() && (o.size.x <= 0.0f || o.size.y <= 0.0f))) return;
        Collider2D c;
        c.sensor = !layer.solid.value_or(m_settings.isSolid(layer.name)); // an area to walk into
        c.size = o.size * (1.0f / m_unit);
        if (o.shape == MapObject::Shape::Ellipse && o.size.x == o.size.y) {
            c.shape = ColliderShape2D::Circle;
            c.radius = c.size.x * 0.5f;
        } else if (o.shape == MapObject::Shape::Ellipse) {
            c.shape = ColliderShape2D::Polygon;
            for (int i = 0; i < 16; ++i) {
                const float a = math::kTwoPi * static_cast<float>(i) / 16.0f;
                c.points.push_back({std::cos(a) * c.size.x * 0.5f, std::sin(a) * c.size.y * 0.5f});
            }
        } else if (o.shape == MapObject::Shape::Polygon) {
            if (o.points.size() < 3) return;
            c.shape = ColliderShape2D::Polygon;
            for (const vec2 p : o.points) c.points.push_back({p.x / m_unit, -p.y / m_unit});
        }
        m_scene.set(e, std::move(c));
    }

    // How a mirrored or turned picture is shown: mirrored across, and a turn.
    static std::pair<bool, float> pose(const MapObject& o) {
        const float turn = -o.rotation * math::kPi / 180.0f; // clockwise in the file
        if (o.tileset < 0) return {false, turn};
        const bool x = (o.tile & assets::kTileFlipX) != 0, y = (o.tile & assets::kTileFlipY) != 0;
        return {x != y, y ? turn + math::kPi : turn}; // upside down is mirrored across and turned half
    }

    // Its values, to the scripts of the prefab that ask for one with that name.
    void pass(const MapObject& o, EntityId e) {
        Scripts* scripts = m_scene.get<Scripts>(e);
        if (!scripts) return;
        for (const assets::MapProperty& p : o.properties) {
            if (p.name == "prefab" || p.name == "collision") continue;
            ScriptProperty value;
            value.name = p.name;
            value.type = p.kind == assets::MapProperty::Kind::Number ? ScriptValueType::Number : p.kind == assets::MapProperty::Kind::Bool ? ScriptValueType::Bool : ScriptValueType::String;
            value.number = p.number;
            value.flag = p.flag;
            value.text = p.text;
            for (ScriptEntry& s : scripts->entries) {
                const auto it = std::ranges::find(s.properties, value.name, &ScriptProperty::name);
                if (it == s.properties.end()) s.properties.push_back(value);
                else *it = value;
            }
        }
    }

    const MapFile& m_map;
    const assets::MapImport& m_settings;
    std::string m_folder; // the map's, in Assets, with a slash at its end
    const assets::AssetDatabase* m_assets;
    PrefabLibrary* m_prefabs;
    std::vector<std::string>& m_warnings;
    float m_unit; // pixels
    Scene m_scene;
    std::string m_level;
    std::set<std::string> m_used;
    Slanted m_slanted;
};

} // namespace

std::optional<Scene> importMap(const std::filesystem::path& file, std::string* error, const assets::AssetDatabase* assets,
                               std::vector<std::string>& warnings, PrefabLibrary* prefabs) {
    const std::optional<std::string> text = readTextFile(file);
    if (!text) {
        if (error) *error = "can't open " + file.string();
        return std::nullopt;
    }
    std::string extension = file.extension().string();
    if (extension.starts_with('.')) extension.erase(0, 1);
    std::ranges::transform(extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    const auto read = [&](const std::string& path) { return readTextFile(file.parent_path() / path); };
    const std::optional<MapFile> map = assets::readMapFile(*text, extension, read, error);
    if (!map) return std::nullopt;
    warnings.insert(warnings.end(), map->warnings.begin(), map->warnings.end());
    assets::MapImport settings;
    std::string folder;
    if (assets && assets->isOpen()) {
        std::error_code ec;
        const std::string path = std::filesystem::relative(file, assets->root(), ec).generic_string();
        if (const assets::AssetInfo* a = assets->find(path)) settings = assets::MapImport::from(a->settings);
        if (const usize slash = path.find_last_of('/'); slash != std::string::npos) folder = path.substr(0, slash + 1);
    }
    return Builder(*map, settings, folder, assets, prefabs, warnings).build(file.stem().string());
}

} // namespace ayana::scene
