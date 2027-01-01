// Split screen parity (tests/gameplay/split_screen): the same as Driver.lua and Driver.cs. The screen is the headless
// 1920 x 1080. Positions are printed x100, pixels as they are.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
std::string v(Vec3 p) { return "(" + r(p.x * 100) + "," + r(p.y * 100) + "," + r(p.z * 100) + ")"; }
std::string px(Vec2 p) { return "(" + r(p.x) + "," + r(p.y) + ")"; }
std::string at(float x, float y) { return camera::at({x, y})->name(); }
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
        const Entity left = *scene::find("Main Camera"), right = *scene::find("Flat Camera");
        auto a = *left.getCameraComponent(), c = *right.getCameraComponent();
        engine::print("parity: one camera: " + at(100, 540) + ", " + at(1800, 540));
        a.set_screenSize({0.5f, 1});
        c.set_screenPosition({0.5f, 0});
        c.set_screenSize({0.5f, 1});
        engine::print("parity: two: " + at(100, 540) + ", " + at(959, 540) + ", " + at(960, 540) + ", main " + camera::main()->name());
        engine::print("parity: middles " + v(camera::screen_ray({480, 540}).direction) + ", " + v(camera::screen_ray({1440, 540}).origin) + ", corner " + v(camera::screen_ray({960, 0}).origin));
        engine::print("parity: main (0,0) at " + px(camera::world_to_screen({0, 0, 0})) + ", right (10,0) at " + px(camera::world_to_screen({10, 0, -5}, right)) + ", outside " +
                      px(camera::world_to_screen({0, 0, -5}, right)));
        const auto hit = camera::screen_ray({700, 200});
        engine::print("parity: and back " + px(camera::world_to_screen({hit.origin.x + hit.direction.x * 7, hit.origin.y + hit.direction.y * 7, hit.origin.z + hit.direction.z * 7}, left)));
        a.set_screenSize({1, 1});
        engine::print("parity: one over the other: " + at(959, 540) + ", " + at(960, 540) + ", main (0,0) at " + px(camera::world_to_screen({0, 0, 0})));
        engine::print("parity: no camera fails " + b(fails([&] { camera::world_to_screen({0, 0, 0}, entity); })));
        a.set_enabled(false);
        c.set_mode(1); // Orthographic2D
        c.set_screenPosition({0, 0});
        c.set_screenSize({1, 1});
        c.set_resolution({300, 200});
        engine::print("parity: 300 x 200 in the middle: (10,0) at " + px(camera::world_to_screen({10, 0, 0})) + ", (11,1) at " + px(camera::world_to_screen({11, 1, 0})) + ", corner " +
                      v({camera::screen_to_world({210, 40}).x, camera::screen_to_world({210, 40}).y, 0}));
        game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
