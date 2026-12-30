// Files and textures parity (tests/gameplay/files): the same as Manager.lua and Manager.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string num(double n) { return std::to_string(std::lround(n)); }
std::string word(bool b) { return b ? "true" : "false"; }
template <class F> void fails(const std::string& what, F f) {
    bool failed = false;
    try {
        f();
    } catch (const ScriptError&) {
        failed = true;
    }
    engine::print("parity: " + what + " fails " + word(failed));
}
} // namespace

struct Manager : Behaviour {
    void onStart() override {
        const std::string waves(assets::read_text("Data/waves.json"));
        engine::print("parity: " + std::to_string(waves.size()) + " letters, first " + waves.substr(0, 1));
        engine::print("parity: " + std::string(assets::read_text("Data/shop.csv")).substr(0, 10));
        engine::print("parity: " + std::string(assets::read_text("Localization/en.strings")).substr(0, 18));
        engine::print("parity: exists " + word(assets::exists("Data/shop.csv")) + " " + word(assets::exists("Data/none.csv")));
        fails("a missing file", [] { (void)assets::read_text("Data/none.csv"); });
        fails("a scene", [] { (void)assets::read_text("Scenes/Main.scene"); });

        const std::string map(texture::create("map", 8, 4));
        engine::print("parity: made " + map);
        texture::fill(map, -2, 1, 5, 99, {1, 0, 0.2f});
        texture::set_pixel("map", 7, 0, {0, 1, 0});
        texture::set_pixel(map, 8, 0, {1, 1, 1});
        const int places[][2] = {{0, 0}, {0, 1}, {2, 3}, {3, 3}, {7, 0}, {8, 0}};
        for (const auto& at : places) {
            const auto c = texture::pixel(map, at[0], at[1]);
            engine::print("parity: " + num(at[0]) + " " + num(at[1]) + " is " + num(c.x * 10) + " " + num(c.y * 10) + " " + num(c.z * 10));
        }
        fails("too large a texture", [] { (void)texture::create("big", 5000, 4); });
        fails("a texture without a name", [] { (void)texture::create("", 4, 4); });
        fails("drawing into none", [] { texture::fill("none", 0, 0, 1, 1, {1, 1, 1}); });
        const bool first = texture::remove(map), second = texture::remove(map);
        engine::print("parity: removed " + word(first) + " " + word(second));
    }

    void onUpdate(float) override {
        if (game::frame() == 2) game::quit();
    }
};
AYANA_BEHAVIOUR(Manager);
