// LDtk and Tiled maps as prefabs (TODO 6.3, D-376).
#include "Damage.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/MapFile.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Pathfinding.h>
#include <ayana/scene/Prefab.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/Tilemap.h>
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace ayana;
using namespace ayana::scene;
namespace fs = std::filesystem;

namespace {

struct Project {
    fs::path root = fs::temp_directory_path() / ("ayana-maps-" + std::to_string(std::random_device{}()));
    assets::AssetDatabase db;
    Project() { fs::create_directories(root); }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;
    void write(const std::string& name, const std::string& text) {
        fs::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary) << text;
    }
    void open() {
        if (db.isOpen()) db.refresh();
        else REQUIRE(db.open(root));
    }
};

EntityId named(const Scene& s, std::string_view name) {
    for (const EntityId e : s.all())
        if (s.name(e) == name) return e;
    return kNoEntity;
}
math::vec3 placeOf(const Scene& s, EntityId e) { return s.worldMatrix(e).cols[3].xyz(); }
const TileLayer* layerOf(const Scene& s, std::string_view object, std::string_view layer) {
    const EntityId e = named(s, object);
    const Tilemap* t = e == kNoEntity ? nullptr : s.get<Tilemap>(e);
    if (t)
        for (const TileLayer& l : t->layers)
            if (l.name == layer) return &l;
    return nullptr;
}

// 3 x 2 cells of 16 pixels; tiles 1 to 8 are of `ground` and 9 up of `trees`, which is 16 x 32 with gaps.
const std::string kTsx = R"(<?xml version="1.0" encoding="UTF-8"?>
<!-- the ground --><tileset version="1.10" name="ground" tilewidth="16" tileheight="16" tilecount="8" columns="4">
 <image source="pictures/ground.png" width="64" height="32"/>
 <tile id="1"><objectgroup><object id="1" x="0" y="0" width="16" height="16"/></objectgroup></tile>
 <tile id="2"><objectgroup><object id="1" x="0" y="16"><polygon points="0,0 16,-16 16,0"/></object></objectgroup></tile>
</tileset>)";
std::string tmx(const std::string& data) {
    return R"(<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" width="3" height="2" tilewidth="16" tileheight="16" infinite="0">
 <tileset firstgid="1" source="ground.tsx"/>
 <tileset firstgid="9" name="trees" tilewidth="16" tileheight="32" spacing="2" margin="1" tilecount="2" columns="2"><image source="trees.png" width="36" height="34"/></tileset>
 <layer id="1" name="Ground" width="3" height="2">)" +
           data + R"(</layer>
 <group id="7" name="Far" offsetx="16" parallaxx="0.5"><layer id="2" name="Hills" width="3" height="2" opacity="0.5"><data encoding="csv">0,0,0,1,1,1</data></layer></group>
 <objectgroup id="3" name="Collision"><object id="4" x="16" y="8" width="32" height="16"/></objectgroup>
 <objectgroup id="5" name="Things">
  <object id="6" name="Door &amp; co" type="Exit" x="32" y="0" width="16" height="32"><properties><property name="level" type="int" value="2"/></properties></object>
  <object id="7" type="Coin" x="8" y="8"><properties><property name="worth" type="int" value="5"/><property name="gold" type="bool" value="true"/></properties><point/></object>
  <object id="8" name="Pine" gid="2147483657" x="0" y="32" width="16" height="32"/>
  <object id="9" name="Turned" x="16" y="16" width="16" height="8" rotation="90"/>
 </objectgroup>
</map>)";
}
// Row 1: tile 1, tile 2 mirrored across, tile 3. Row 2: a tree, nothing, tile 1 turned along its diagonal.
const std::string kCells = "<data encoding=\"csv\">1,2147483650,3,\n9,0,536870913</data>";

const std::string kCoin = R"(ayana-scene 2
name "Coin"
entity 00000000000000000000000000000a01 {
  EntityInfo { name "Coin" }
  Scripts { entries [ { id 00000000000000000000000000000a02 language Lua path "Coin.lua" properties [ { name "worth" type Number number 1 } ] } ] }
}
)";

} // namespace

TEST_CASE("a Tiled map: layers, tilesets, mirrored tiles, collision, objects and prefabs by their class") {
    Project p;
    p.write("Maps/level.tmx", tmx(kCells));
    p.write("Maps/ground.tsx", kTsx);
    p.write("Maps/pictures/ground.png", "");
    p.write("Maps/trees.png", "");
    p.write("Prefabs/Coin.prefab", kCoin);
    p.open();
    CHECK((p.db.find("Maps/level.tmx")->type == assets::AssetType::Prefab));
    CHECK((p.db.find("Maps/ground.tsx")->type == assets::AssetType::Data));
    std::string error;
    std::vector<std::string> warnings;
    const auto s = loadSceneFile(p.db.absolutePath("Maps/level.tmx"), &error, &p.db, &warnings);
    REQUIRE_MESSAGE(s, error);
    CHECK(warnings.size() == 1); // the Pine's sheet has gaps, which a sprite can't leave out

    const TileLayer* ground = layerOf(*s, "Tiles", "Ground");
    REQUIRE(ground);
    CHECK(ground->tileset == "Maps/pictures/ground.png");
    CHECK((ground->columns == 4 && ground->rows == 2));
    CHECK(ground->get(0, -1) == 0); // the first row is just below 0
    CHECK(ground->get(1, -1) == (1 | TileLayer::kFlipX));
    CHECK(ground->get(2, -2) == (0 | TileLayer::kTurned));
    CHECK(TileLayer::plain(ground->get(1, -1)) == 1);
    const TileLayer* trees = layerOf(*s, "Tiles", "Ground 2"); // the layer's other tileset
    REQUIRE(trees);
    CHECK(trees->get(0, -2) == 0);
    CHECK((trees->spacing == 2 && trees->margin == 1 && trees->tileWidth == 16 && trees->tileHeight == 32));
    CHECK(trees->tileSize.y == doctest::Approx(2.0f)); // twice as tall as a cell
    CHECK(trees->order > ground->order);

    const TileLayer* solid = layerOf(*s, "Tiles", "Ground Solid"); // tile 2 is solid all over
    REQUIRE(solid);
    CHECK((solid->collision && !solid->visible && solid->size() == 1 && solid->get(1, -1) != TileLayer::kEmpty));
    const EntityId slope = named(*s, "Shape"); // and tile 3 is a slope
    REQUIRE(slope != kNoEntity);
    CHECK((s->get<Collider2D>(slope)->shape == ColliderShape2D::Polygon && !s->get<Collider2D>(slope)->sensor && s->get<Collider2D>(slope)->points.size() == 3));
    CHECK(placeOf(*s, slope).x == doctest::Approx(2.0f));
    CHECK(placeOf(*s, slope).y == doctest::Approx(-1.0f));

    const EntityId hills = named(*s, "Hills"); // in a group that's moved and slower
    REQUIRE(hills != kNoEntity);
    CHECK(placeOf(*s, hills).x == doctest::Approx(1.0f));
    CHECK(s->get<Parallax2D>(hills)->scroll.x == doctest::Approx(0.5f));
    CHECK(s->get<Tilemap>(hills)->layers[0].opacity == doctest::Approx(0.5f));

    const EntityId wall = s->children(named(*s, "Collision")).front();
    CHECK((!s->get<Collider2D>(wall)->sensor && s->get<Collider2D>(wall)->size.x == doctest::Approx(2.0f)));
    CHECK(placeOf(*s, wall).x == doctest::Approx(2.0f));
    CHECK(placeOf(*s, wall).y == doctest::Approx(-1.0f));
    const EntityId door = named(*s, "Door & co");
    REQUIRE(door != kNoEntity);
    CHECK((s->get<Collider2D>(door)->sensor && s->info(door).tag == "Exit"));
    const EntityId turned = named(*s, "Turned"); // about its top left corner, clockwise
    CHECK(placeOf(*s, turned).x == doctest::Approx(0.75f));
    CHECK(placeOf(*s, turned).y == doctest::Approx(-1.5f));
    CHECK(s->worldAngle2D(turned) == doctest::Approx(-math::kHalfPi));
    const EntityId pine = named(*s, "Pine"); // a picture, by its bottom left corner
    const SpriteRenderer* sprite = s->get<SpriteRenderer>(pine);
    REQUIRE(sprite);
    CHECK((sprite->flipX && sprite->texture == "Maps/trees.png" && sprite->columns == 2 && sprite->firstFrame == 0));
    CHECK(placeOf(*s, pine).y == doctest::Approx(-1.0f));

    const EntityId coin = named(*s, "Coin"); // the prefab, with the map's values for its script
    REQUIRE(coin != kNoEntity);
    CHECK(placeOf(*s, coin).x == doctest::Approx(0.5f));
    const ScriptEntry& script = s->get<Scripts>(coin)->entries.front();
    CHECK(script.findProperty("worth")->number == 5.0);
    CHECK(script.findProperty("gold")->flag);
}

TEST_CASE("a Tiled map's tiles can be packed, and in JSON") {
    Project p;
    p.write("ground.tsx", kTsx);
    // 1, 2 mirrored, 3, 9, 0, 1 turned: as base64, zlib and gzip.
    const char* packed[] = {"<data encoding=\"base64\">AQAAAAIAAIADAAAACQAAAAAAAAABAAAg</data>",
                            "<data encoding=\"base64\" compression=\"zlib\">eJxjZGBgYGJgaGAG0pwMEMDIwKAAAAmYALE=</data>",
                            "<data encoding=\"base64\" compression=\"gzip\">H4sIAAAAAAAC/2NkYGBgYmBoYAbSnAwQwMjAoAAArdsVZRgAAAA=</data>"};
    for (const char* data : packed) {
        const auto map = assets::readMapFile(tmx(data), "tmx", [](const std::string&) { return std::optional<std::string>(kTsx); });
        REQUIRE(map);
        REQUIRE(map->levels.size() == 1);
        const auto& cells = map->levels[0].layers[0].cells;
        REQUIRE(cells.size() == 5);
        CHECK(cells[1].tile == (1 | assets::kTileFlipX));
        CHECK((cells[3].tileset == 1 && cells[3].tile == 0));
        CHECK(cells[4].tile == assets::kTileTurned);
    }
    std::string error;
    CHECK(!assets::readMapFile(tmx("<data encoding=\"base64\" compression=\"zstd\">AAAA</data>"), "tmx", [](const std::string&) { return std::optional<std::string>(kTsx); }, &error));
    CHECK(error.find("CSV") != std::string::npos); // it says what to do
    error.clear();
    CHECK(!assets::readMapFile(R"({"orientation": "round", "layers": []})", "tmj", {}, &error));
    CHECK(!error.empty());

    const auto json = assets::readMapFile(R"({"orientation":"orthogonal","tilewidth":8,"tileheight":8,"infinite":true,
        "tilesets":[{"firstgid":1,"name":"t","image":"t.png","imagewidth":16,"imageheight":16,"tilewidth":8,"tileheight":8,"columns":2,"tilecount":4}],
        "layers":[{"id":1,"type":"tilelayer","name":"Endless","chunks":[{"x":-16,"y":0,"width":2,"height":1,"data":[4,2]}],"properties":[{"name":"collision","type":"bool","value":true}]}]})", "tmj", {}, &error);
    REQUIRE_MESSAGE(json, error);
    const assets::MapLayer& l = json->levels[0].layers[0];
    CHECK((l.cells.size() == 2 && l.cells[0].x == -16 && l.cells[0].tile == 3 && l.solid.value_or(false)));
}

namespace {
const char* kLdtk = R"({"jsonVersion":"1.5.3","worldLayout":"Free","defaultGridSize":16,"externalLevels":false,
"defs":{"layers":[{"uid":1,"identifier":"Walls","type":"IntGrid","parallaxFactorX":0,"parallaxFactorY":0,"intGridValues":[{"value":1,"identifier":"walls"},{"value":2,"identifier":"ladder"}]},
                  {"uid":2,"identifier":"Entities","type":"Entities"},{"uid":3,"identifier":"Sky","type":"Tiles","parallaxFactorX":0.75,"parallaxFactorY":0}],
 "tilesets":[{"uid":10,"identifier":"T","relPath":"../Art/t.png","pxWid":64,"pxHei":32,"tileGridSize":16,"spacing":0,"padding":0}]},
"levels":[{"identifier":"Cave","iid":"aaa","worldX":0,"worldY":0,"worldDepth":0,"pxWid":32,"pxHei":32,"externalRelPath":null,"layerInstances":[
   {"__identifier":"Entities","__type":"Entities","__gridSize":16,"__cWid":2,"__cHei":2,"iid":"e1","layerDefUid":2,"visible":true,"__opacity":1,"entityInstances":[
      {"__identifier":"Coin","iid":"c1","__pivot":[0.5,1],"px":[8,32],"width":16,"height":16,"fieldInstances":[{"__identifier":"worth","__type":"Int","__value":7}]}]},
   {"__identifier":"Walls","__type":"IntGrid","__gridSize":16,"__cWid":2,"__cHei":2,"iid":"w1","layerDefUid":1,"visible":true,"__opacity":1,"__tilesetDefUid":10,"intGridCsv":[0,2,1,1],
      "autoLayerTiles":[{"px":[0,16],"src":[16,0],"f":0,"t":1},{"px":[16,16],"src":[32,16],"f":3,"t":6},{"px":[0,16],"src":[0,16],"f":0,"t":4},{"px":[8,16],"src":[0,0],"f":0,"t":0}],"gridTiles":[]},
   {"__identifier":"Sky","__type":"Tiles","__gridSize":32,"__cWid":1,"__cHei":1,"iid":"s1","layerDefUid":3,"visible":true,"__opacity":1,"__tilesetDefUid":10,"intGridCsv":[],"autoLayerTiles":[],
      "gridTiles":[{"px":[0,0],"src":[0,0],"f":0,"t":0}]}]},
 {"identifier":"Attic","iid":"bbb","worldX":32,"worldY":-32,"worldDepth":1,"pxWid":32,"pxHei":32,"layerInstances":[]}]})";
} // namespace

TEST_CASE("an LDtk project: levels, layers from the front, IntGrid collision, stacked and moved tiles, entities as prefabs") {
    Project p;
    p.write("Maps/world.ldtk", kLdtk);
    p.write("Art/t.png", "");
    p.write("Coin.prefab", kCoin);
    p.open();
    std::string error;
    std::vector<std::string> warnings;
    auto s = loadSceneFile(p.db.absolutePath("Maps/world.ldtk"), &error, &p.db, &warnings);
    REQUIRE_MESSAGE(s, error);
    CHECK(warnings.empty());
    const EntityId cave = named(*s, "Cave"), attic = named(*s, "Attic");
    REQUIRE((cave != kNoEntity && attic != kNoEntity));
    CHECK((placeOf(*s, attic).x == doctest::Approx(2.0f) && placeOf(*s, attic).y == doctest::Approx(2.0f)));
    CHECK((s->info(cave).active && !s->info(attic).active)); // another depth
    const TileLayer* walls = nullptr;
    const TileLayer* second = nullptr;
    const TileLayer* solid = nullptr;
    const TileLayer* between = nullptr;
    i32 sky = 0;
    for (const EntityId e : s->all())
        if (const Tilemap* t = s->get<Tilemap>(e))
            for (const TileLayer& l : t->layers) {
                if (l.name == "Walls") walls = &l;
                if (l.name == "Walls 2") second = &l;
                if (l.name == "Walls Solid") solid = &l;
                if (l.name == "Walls Between") {
                    between = &l;
                    CHECK(placeOf(*s, e).x == doctest::Approx(0.5f));
                }
                if (l.name == "Sky") {
                    sky = l.order;
                    CHECK(s->get<Parallax2D>(e)->scroll.x == doctest::Approx(0.25f));
                    CHECK(s->transform(e).scale.x == doctest::Approx(2.0f)); // cells twice as large
                }
            }
    REQUIRE((walls && second && solid && between));
    CHECK(walls->tileset == "Art/t.png");
    CHECK(walls->order > sky); // LDtk lists the front first
    CHECK(walls->get(0, -2) == 1);
    CHECK(walls->get(1, -2) == (6 | TileLayer::kFlipX | TileLayer::kFlipY));
    CHECK(second->get(0, -2) == 4); // on top of the first in the same cell
    CHECK((solid->size() == 2 && solid->get(0, -2) != TileLayer::kEmpty && solid->get(1, -1) == TileLayer::kEmpty)); // "walls", not "ladder"
    const EntityId coin = named(*s, "Coin");
    REQUIRE(coin != kNoEntity);
    CHECK((placeOf(*s, coin).x == doctest::Approx(0.5f) && placeOf(*s, coin).y == doctest::Approx(-1.5f)));
    CHECK(s->get<Scripts>(coin)->entries.front().findProperty("worth")->number == 7.0);

    // The settings: other names that are solid, and another size.
    assets::ImportSettings raw = p.db.find("Maps/world.ldtk")->settings;
    assets::MapImport settings;
    settings.solid = "Ladder";
    settings.pixelsPerUnit = 32.0f;
    settings.store(raw);
    CHECK(assets::MapImport::from(raw) == settings);
    p.write("Maps/world.ldtk.meta", assets::metaText(p.db.find("Maps/world.ldtk")->guid, raw));
    p.open();
    s = loadSceneFile(p.db.absolutePath("Maps/world.ldtk"), &error, &p.db);
    REQUIRE(s);
    CHECK(placeOf(*s, named(*s, "Attic")).x == doctest::Approx(1.0f));
    for (const EntityId e : s->all())
        if (const Tilemap* t = s->get<Tilemap>(e))
            for (const TileLayer& l : t->layers)
                if (l.name == "Walls Solid") CHECK((l.size() == 1 && l.get(1, -1) != TileLayer::kEmpty));
}

TEST_CASE("a map that's saved again updates its instances, which keep their own changes; it's never written over") {
    Project p;
    p.write("level.tmx", tmx(kCells));
    p.write("ground.tsx", kTsx);
    p.open();
    PrefabLibrary prefabs(&p.db);
    const Scene* first = prefabs.get("level.tmx");
    REQUIRE(first);
    Scene game;
    const EntityId root = instantiatePrefab(game, *first, "level.tmx", kNoEntity);
    const EntityId door = named(game, "Door & co");
    game.transform(door).position.x = 40.0f; // moved by hand
    const std::string file = tmx("<data encoding=\"csv\">0,0,8,0,0,0</data>");
    const Scene before = *first;
    p.write("level.tmx", file);
    p.open();
    const Scene* now = prefabs.get("level.tmx");
    REQUIRE(now);
    CHECK(updatePrefabInstances(game, "level.tmx", before, *now) == 1);
    CHECK(game.exists(root));
    CHECK(layerOf(game, "Tiles", "Ground")->get(2, -1) == 7);
    CHECK(layerOf(game, "Tiles", "Ground")->size() == 1);
    CHECK(named(game, "Shape") == kNoEntity);
    CHECK(game.transform(door).position.x == doctest::Approx(40.0f));

    // A scene with an instance saves only what's its own, and loads whole.
    std::string error;
    const std::string text = writeScene(game, &p.db, &prefabs);
    CHECK(text.find("cells") == std::string::npos);
    const auto back = readScene(text, &error, &p.db, nullptr, &prefabs);
    REQUIRE(back);
    CHECK(layerOf(*back, "Tiles", "Ground")->get(2, -1) == 7);

    // A tileset in a file of its own changed: the map reads it again when told to.
    std::string larger = kTsx;
    larger.replace(larger.find("columns=\"4\""), 11, "columns=\"2\"");
    p.write("ground.tsx", larger);
    CHECK(layerOf(*prefabs.get("level.tmx"), "Tiles", "Ground")->columns == 4);
    prefabs.expire("level.tmx");
    CHECK(layerOf(*prefabs.get("level.tmx"), "Tiles", "Ground")->columns == 2);

    CHECK(!saveSceneFile(game, p.db.absolutePath("level.tmx"), &error, &p.db));
    CHECK(error.find("level.tmx") != std::string::npos);
    std::ifstream in(p.root / "level.tmx", std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(in), {}) == file);

}

TEST_CASE("mirrored tiles are the same tile for paths and terrains, and are saved") {
    Scene s;
    Tilemap map;
    map.layers.push_back({});
    map.layers[0].collision = true;
    map.layers[0].set(1, 0, 3 | TileLayer::kFlipX | TileLayer::kTurned);
    map.layers[0].tileSize = {1.0f, 2.0f};
    map.layers[0].opacity = 0.25f;
    s.set(s.create("Map"), map);
    const auto back = readScene(writeScene(s));
    REQUIRE(back);
    CHECK(back->get<Tilemap>(back->all().front())->layers[0] == map.layers[0]);
}

TEST_CASE("damaged maps are refused with a reason, or read as far as they go") {
    std::mt19937 rng(7);
    const auto read = [](const std::string&) { return std::optional<std::string>(kTsx); };
    const std::pair<std::string, const char*> files[] = {{tmx(kCells), "tmx"}, {kLdtk, "ldtk"}, {tmx("<data encoding=\"base64\">AQAAAAIAAIADAAAACQAAAAAAAAABAAAg</data>"), "tmx"}};
    int good = 0, refused = 0;
    for (const auto& [text, kind] : files)
        for (int i = 0; i < 1500; ++i) {
            std::string error;
            if (assets::readMapFile(ayana::testing::mutate(text, rng, i % 2 == 1), kind, read, &error)) ++good;
            else {
                ++refused;
                CHECK(!error.empty());
            }
        }
    MESSAGE("read ", good, ", refused ", refused);
    std::string deep(100000, '[');
    std::string error;
    CHECK(!assets::readMapFile(deep, "ldtk", read, &error));
}

TEST_CASE("Tiled's isometric, staggered and hexagonal maps: every tile is where Tiled has it (D-377)") {
    struct Kind {
        std::string attributes;
        int w, h, side;
        bool x, even;
        scene::TileGridShape shape;
    };
    const Kind kinds[] = {
        {R"(orientation="isometric" tilewidth="64" tileheight="32")", 64, 32, 0, false, false, scene::TileGridShape::Isometric},
        {R"(orientation="staggered" tilewidth="64" tileheight="32" staggeraxis="y" staggerindex="odd")", 64, 32, 0, false, false, scene::TileGridShape::Isometric},
        {R"(orientation="staggered" tilewidth="64" tileheight="32" staggeraxis="y" staggerindex="even")", 64, 32, 0, false, true, scene::TileGridShape::Isometric},
        {R"(orientation="staggered" tilewidth="64" tileheight="32" staggeraxis="x" staggerindex="odd")", 64, 32, 0, true, false, scene::TileGridShape::Isometric},
        {R"(orientation="staggered" tilewidth="64" tileheight="32" staggeraxis="x" staggerindex="even")", 64, 32, 0, true, true, scene::TileGridShape::Isometric},
        {R"(orientation="hexagonal" tilewidth="14" tileheight="12" hexsidelength="6" staggeraxis="y" staggerindex="odd")", 14, 12, 6, false, false, scene::TileGridShape::Hexagonal},
        {R"(orientation="hexagonal" tilewidth="18" tileheight="18" hexsidelength="10" staggeraxis="y" staggerindex="even")", 18, 18, 10, false, true, scene::TileGridShape::Hexagonal},
        {R"(orientation="hexagonal" tilewidth="40" tileheight="34" hexsidelength="20" staggeraxis="x" staggerindex="odd")", 40, 34, 20, true, false, scene::TileGridShape::HexagonalFlat},
        {R"(orientation="hexagonal" tilewidth="40" tileheight="30" hexsidelength="24" staggeraxis="x" staggerindex="even")", 40, 30, 24, true, true, scene::TileGridShape::HexagonalFlat},
    };
    constexpr int kWide = 5, kHigh = 6;
    for (const Kind& k : kinds) {
        CAPTURE(k.attributes);
        std::string cells;
        for (int i = 1; i <= kWide * kHigh; ++i) cells += std::to_string(i) + (i < kWide * kHigh ? "," : "");
        Project p;
        p.write("tiles.png", "");
        p.write("map.tmx", "<map version=\"1.10\" " + k.attributes + " width=\"5\" height=\"6\" infinite=\"0\"><tileset firstgid=\"1\" name=\"t\" tilewidth=\"" +
                               std::to_string(k.w) + "\" tileheight=\"" + std::to_string(k.h + 8) + "\" tilecount=\"30\" columns=\"5\"><tileoffset x=\"2\" y=\"4\"/><image source=\"tiles.png\" width=\"" +
                               std::to_string(k.w * 5) + "\" height=\"" + std::to_string((k.h + 8) * 6) + "\"/></tileset><layer id=\"1\" name=\"Ground\" width=\"5\" height=\"6\"><data encoding=\"csv\">" + cells +
                               "</data></layer></map>");
        p.open();
        std::string error;
        std::vector<std::string> warnings;
        const auto s = loadSceneFile(p.db.absolutePath("map.tmx"), &error, &p.db, &warnings);
        REQUIRE_MESSAGE(s, error);
        EntityId e = kNoEntity;
        for (const EntityId any : s->all())
            if (s->has<Tilemap>(any)) e = any;
        REQUIRE(e != kNoEntity);
        const Tilemap& map = *s->get<Tilemap>(e);
        CHECK((map.grid == k.shape));
        const scene::TileGrid grid = map.cells();
        const math::mat4 world = s->worldMatrix(e);
        const TileLayer& layer = map.layers.at(0);
        REQUIRE(layer.size() == kWide * kHigh);
        const float unit = math::length(world.cols[0].xyz());
        CHECK(unit == doctest::Approx(1.0f)); // a cell is a unit wide
        const float pixels = static_cast<float>(k.w) / layer.tileSize.x;
        CHECK(layer.tileSize.y * pixels == doctest::Approx(k.h + 8));
        layer.forEach([&](i32 x, i32 y, i32 tile) {
            const int col = tile % kWide, row = tile / kWide;
            // As in Tiled's documentation, in its pixels with y down: the bottom left of the cell's rectangle.
            const float w = static_cast<float>(k.w), h = static_cast<float>(k.h), side = static_cast<float>(k.side);
            float left = 0.0f, bottom = 0.0f;
            const bool moved = ((k.x ? col : row) % 2 == 1) != k.even;
            if (k.attributes.find("isometric") != std::string::npos) {
                left = static_cast<float>(col - row) * w / 2 - w / 2;
                bottom = static_cast<float>(col + row) * h / 2 + h;
            } else if (k.x) {
                left = static_cast<float>(col) * (w + side) / 2;
                bottom = static_cast<float>(row) * h + (moved ? h / 2 : 0) + h;
            } else {
                left = static_cast<float>(col) * w + (moved ? w / 2 : 0);
                bottom = static_cast<float>(row) * (h + side) / 2 + h;
            }
            const math::vec2 at = grid.center(x, y) - math::vec2{0.5f, grid.height * 0.5f} + layer.tileOffset; // where its picture starts
            CHECK(std::abs((world.cols[3].x + at.x) * pixels - (left + 2.0f)) < 0.01f);
            CHECK(std::abs((world.cols[3].y + at.y) * pixels + bottom + 4.0f) < 0.01f);
        });
    }
}

TEST_CASE("an isometric map's objects lie on its ground (D-377)") {
    const auto map = assets::readMapFile(R"({"orientation":"isometric","tilewidth":64,"tileheight":32,"tilesets":[],"layers":[{"type":"objectgroup","id":1,"name":"o","objects":[
        {"id":1,"x":64,"y":32,"point":true},{"id":2,"x":32,"y":0,"width":32,"height":64}]}]})",
                                         "tmj", [](const std::string&) { return std::nullopt; });
    REQUIRE(map);
    const auto& objects = map->levels.at(0).layers.at(0).objects;
    CHECK(objects[0].position.x == doctest::Approx(32)); // 2 cells down to the right, 1 down to the left
    CHECK(objects[0].position.y == doctest::Approx(48));
    CHECK((objects[1].shape == assets::MapObject::Shape::Polygon));
    CHECK(objects[1].position.x + objects[1].points.at(0).x == doctest::Approx(32)); // its first corner, 1 cell down to the right
    CHECK(objects[1].position.y + objects[1].points.at(0).y == doctest::Approx(16));
}
