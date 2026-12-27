// Tilemaps parity (tests/gameplay/tilemaps): the same as Driver.lua and Driver.cs. The map sits at x 10, scaled 2:
// cell (x, y) covers world x 10 + 2x to 12 + 2x.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string i(double x) { return std::to_string(static_cast<long long>(x)); }
std::string b(bool v) { return v ? "true" : "false"; }
template <typename F> bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
} // namespace

struct Driver : Behaviour {
    Entity map, box;

    void onStart() override {
        map = *scene::find("Map");
        box = *scene::find("Box");
        engine::print("parity: tile (0,0) " + std::to_string(map.tile(0, 0)) + ", (9,9) " + std::to_string(map.tile(9, 9)) +
                      ", decor (2,3) " + std::to_string(map.tile(2, 3, "Decor")) + ", ground count " + std::to_string(map.tile_count()));
        engine::print("parity: bad layer fails " + b(fails([this] { map.tile(0, 0, "Sky"); })) + ", tile 32 fails " +
                      b(fails([this] { map.set_tile(0, 0, 32); })) + ", no tilemap fails " + b(fails([this] { entity.tile(0, 0); })));
        const Vec2 cell = map.cell_at({15.5f, 1, 0});
        const Vec3 center = map.cell_center(2, 0);
        const Vec2 corner = map.cell_at({9.9f, -0.1f, 0});
        engine::print("parity: (15.5,1) is cell (" + i(cell.x) + "," + i(cell.y) + "), cell (2,0) center x100 (" + r(center.x) + "," +
                      r(center.y) + "), (9.9,-0.1) is cell (" + i(corner.x) + "," + i(corner.y) + ")");
        map.set_tile(5, 0, 2);
        const int count = map.tile_count();
        const int changed = map.flood_fill(0, 0, 3);
        engine::print("parity: set (5,0), count " + std::to_string(count) + ", flood of 1s to 3 changed " + std::to_string(changed) +
                      ", (4,0) " + std::to_string(map.tile(4, 0)) + ", (5,0) " + std::to_string(map.tile(5, 0)));
        const int decor = map.flood_fill(2, 4, 6, "Decor");
        engine::print("parity: flood of empty decor space changed " + std::to_string(decor) + ", decor count " +
                      std::to_string(map.tile_count("Decor")));
        map.clear_tiles("Decor");
        map.fill_tiles(7, 0, 6, 0, 3);
        engine::print("parity: decor cleared " + std::to_string(map.tile_count("Decor")) + ", filled to (7,0) " +
                      std::to_string(map.tile(7, 0)) + ", count " + std::to_string(map.tile_count()));
        // Terrains (D-222): tiles 0 to 8 of the 3 x 3 sheet are the corners, sides and middle of Grass.
        Entity land = *scene::find("Land");
        const auto row = [&](int y) {
            return std::to_string(land.tile(0, y)) + " " + std::to_string(land.tile(1, y)) + " " + std::to_string(land.tile(2, y)) +
                   " " + std::to_string(land.tile(3, y));
        };
        land.fill_terrain(3, 0, 0, 2, "Grass");
        engine::print("parity: grass rows " + row(2) + " / " + row(1) + " / " + row(0) + ", terrain '" + land.terrain(1, 1) +
                      "', outside '" + land.terrain(9, 9) + "'");
        land.set_terrain(3, 2, "");
        land.set_terrain(3, 1, "");
        land.set_terrain(3, 0, "");
        engine::print("parity: a column less " + row(2) + " / " + row(1) + " / " + row(0) + ", count " + std::to_string(land.tile_count()));
        engine::print("parity: no such terrain fails " + b(fails([&] { land.set_terrain(0, 0, "Lava"); })) + ", no terrains fails " +
                      b(fails([&] { map.set_terrain(0, 0, "Grass"); })));
        // A hexagonal grid (D-377), with a solid tile at (1, 1).
        Entity hive = *scene::find("Hive");
        const Vec2 up = hive.cell_neighbor(0, 1, 2);
        const Vec3 middle = hive.cell_center(static_cast<int>(up.x), static_cast<int>(up.y));
        const Vec2 back = hive.cell_at(middle);
        engine::print("parity: hexagons: up right of (0,1) is (" + i(up.x) + "," + i(up.y) + "), its middle x100 (" + r(middle.x) + "," + r(middle.y) + ") is in (" +
                      i(back.x) + "," + i(back.y) + "), (0,0) to (3,-4) is " + std::to_string(hive.cell_distance(0, 0, 3, -4)) + " steps");
        engine::print("parity: side 7 fails " + b(fails([&] { hive.cell_neighbor(0, 0, 7); })) + ", side 5 of a square fails " + b(fails([this] { map.cell_neighbor(0, 0, 5); })) +
                      ", a way of " + std::to_string(path::find(hive, hive.cell_center(0, 1), hive.cell_center(2, 1)).size()) + " cells around a tile");
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 60) {
            engine::print("parity: frame 60 box on the tiles at y x100 " + r(box.position().y));
            map.fill_tiles(1, 0, 3, 0, -1);
            engine::print("parity: erased under it, count " + std::to_string(map.tile_count()));
        }
        if (f == 120) {
            engine::print("parity: frame 120 box fell through " + b(box.position().y < 0));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
