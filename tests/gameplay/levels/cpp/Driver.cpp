// Levels parity (tests/gameplay/levels): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <optional>
#include <string>

using namespace ayana::module;

namespace {
std::string n(long long v) { return std::to_string(v); }
std::string r(double x) { return n(static_cast<long long>(std::floor(x * 10000 + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
std::string p(const std::optional<Vec2>& c) { return c ? "(" + n(static_cast<long long>(c->x)) + "," + n(static_cast<long long>(c->y)) + ")" : "none"; }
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
    void onStart() override {
        Entity map = *scene::find("Map"), land = *scene::find("Land");
        levels::start("dungeon", 48, 24, 2026);
        const int count = levels::rooms("dungeon", 6, 4, 8);
        const auto room = *levels::room("dungeon", 1);
        const int doors = levels::replace("dungeon", "#,#/?.?", "#+#/???");
        engine::print("parity: " + n(count) + " rooms, the first at (" + n(room.x) + "," + n(room.y) + ") of " + n(room.width) + " x " + n(room.height) + ", room 99 is there " +
                      b(levels::room("dungeon", 99).has_value()) + ", " + n(doors) + " doors");
        engine::print("parity: " + levels::text("dungeon"));
        const float chance = levels::random("dungeon");
        const int one = levels::random_int("dungeon", 1, 6), two = levels::random_int("dungeon", 1, 6);
        const auto floor = levels::pick("dungeon");
        engine::print("parity: chance " + r(chance) + " " + n(one) + " " + n(two) + ", a floor " + p(floor) + ", the way out " + p(levels::farthest("dungeon", room.x, room.y)) + ", no x " +
                      p(levels::pick("dungeon", "x")));
        levels::start("cave", 40, 20, -5);
        levels::caves("cave", 0.52f);
        engine::print("parity: joined " + n(levels::connect("cave", ",", 6)));
        levels::noise("cave", "~", 0.55f, 6, ".");
        engine::print("parity: " + levels::text("cave"));
        engine::print("parity: noise x10000 " + r(levels::noise_at(3.25f, -7.5f)) + " " + r(levels::noise_at(3.25f, -7.5f, 9, 4, 1)));
        levels::start("small", 6, 4, 1, ".");
        levels::write("small", 1, 1, "ab?/cd");
        levels::set("small", 5, 3, "z");
        engine::print("parity: '" + levels::get("small", 1, 2) + "' '" + levels::get("small", 3, 2) + "' '" + levels::get("small", 5, 3) + "' outside '" + levels::get("small", 6, 0) + "', dots " +
                      n(levels::count("small", ".")));
        const int once = levels::replace("small", ".z", "yx", 1, 1, false);
        engine::print("parity: once unturned " + n(once) + " '" + levels::get("small", 4, 3) + levels::get("small", 5, 3) + "'");
        const int walls = map.lay_tiles("dungeon", "#", 5), laid = map.lay_tiles("dungeon", "+", 7, 10, 0, "Decor");
        engine::print("parity: laid " + n(walls) + " walls, " + n(laid) + " doors, wall " + n(map.tile(0, 0)) + ", floor " + n(map.tile(room.x, room.y)) + ", decor " + n(map.tile_count("Decor")));
        const int grass = land.lay_terrain("small", ".", "Grass", 1, 1);
        engine::print("parity: laid " + n(grass) + " grass, '" + land.terrain(1, 1) + "' " + n(land.tile(1, 1)) + ", beside it '" + land.terrain(2, 2) + "'");
        engine::print("parity: no plan fails " + b(fails([] { levels::rooms("none", 3); })) + ", two marks fail " + b(fails([] { levels::set("small", 0, 0, "ab"); })) + ", sizes that differ fail " +
                      b(fails([] { levels::replace("small", "..", "."); })) + ", too large fails " + b(fails([] { levels::start("big", 5000, 5000, 1); })) + ", no tile 99 " +
                      b(fails([&] { map.lay_tiles("small", ".", 99); })));
        game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
