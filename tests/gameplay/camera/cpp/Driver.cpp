// Camera and screen parity (tests/gameplay/camera): the same as Driver.lua and Driver.cs. The screen is the headless
// 1920 x 1080; the main camera shows 11 units at 16 art pixels a unit, so 96 pixels a unit.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
std::string px(Vec2 v) { return "(" + r(v.x) + "," + r(v.y) + ")"; }
std::string n(double x) { return x == std::floor(x) ? std::to_string(static_cast<long long>(x)) : std::to_string(x); }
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
    bool second = false;

    void onStart() override {
        second = camera::zoom() != 1.0f;
        if (second) {
            engine::print("parity: after the load zoom x10 " + r(camera::zoom() * 10) + ", main " + camera::main()->name() +
                          ", fade x10 " + r(screen::fade_alpha() * 10));
            return;
        }
        engine::print("parity: main " + camera::main()->name() + ", screen " + px(screen::size()) + ", zoom " + n(camera::zoom()));
        engine::print("parity: (1,0) at " + px(camera::world_to_screen({1, 0, 0})) + ", (0,1) at " +
                      px(camera::world_to_screen({0, 1, 0})));
        const Vec3 w = camera::screen_to_world({1056, 444});
        engine::print("parity: (1056,444) is x100 (" + r(w.x * 100) + "," + r(w.y * 100) + ")");
        camera::set_zoom(2);
        engine::print("parity: zoom 2: (1,0) at " + px(camera::world_to_screen({1, 0, 0})) + ", zoom 0 fails " +
                      b(fails([] { camera::set_zoom(0); })));
        camera::set_zoom(1);
        camera::set_main(scene::find("Close Camera"));
        engine::print("parity: main " + camera::main()->name() + ", (10,0) at " + px(camera::world_to_screen({10, 0, 0})) +
                      ", (11,0) at " + px(camera::world_to_screen({11, 0, 0})));
        engine::print("parity: a camera-less object fails " + b(fails([this] { camera::set_main(entity); })));
        camera::set_main(std::nullopt);
        engine::print("parity: back to " + camera::main()->name() + ", fading " + b(screen::fading()) + ", fade " +
                      n(screen::fade_alpha()));
        camera::shake(0.5f, 1);
        screen::fade(1, 0.5f, Vec3{1, 1, 1});
        engine::print("parity: shaking " + b(camera::shaking()) + ", fading " + b(screen::fading()));
    }

    void onUpdate(float) override {
        if (second) {
            game::quit();
            return;
        }
        const auto f = game::frame();
        if (f == 15) engine::print("parity: frame 15 fade x10 " + r(screen::fade_alpha() * 10) + ", fading " + b(screen::fading()));
        if (f == 30) {
            const Vec2 c = camera::world_to_screen({0, 0, 0});
            engine::print("parity: frame 30 shaking " + b(camera::shaking()) + ", origin moved " + b(c.x != 960 || c.y != 540) +
                          ", fade " + n(screen::fade_alpha()) + ", fading " + b(screen::fading()));
        }
        if (f == 60) {
            game::pause();
            screen::fade(0, 0.5f);
            engine::print("parity: paused at " + r(game::time() * 60) + ", fading back");
        }
        if (f == 75)
            engine::print("parity: frame 75 paused " + b(game::paused()) + ", fade x10 " + r(screen::fade_alpha() * 10) +
                          ", game time " + r(game::time() * 60));
        if (f == 95) {
            game::resume();
            engine::print("parity: frame 95 fade " + n(screen::fade_alpha()) + ", fading " + b(screen::fading()));
        }
        if (f == 100) {
            engine::print("parity: frame 100 shaking " + b(camera::shaking()) + ", origin at " + px(camera::world_to_screen({0, 0, 0})));
            camera::set_zoom(1.5f);
            camera::set_main(scene::find("Close Camera"));
            screen::fade(1, 0);
            scene::load("Scenes/Main.scene");
        }
    }
};
AYANA_BEHAVIOUR(Driver);
