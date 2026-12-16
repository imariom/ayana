// 3D camera parity (tests/gameplay/camera3d): the same as Driver.lua and Driver.cs. The screen is the headless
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
std::string at(float x, float y, float z) { return px(camera::world_to_screen({x, y, z})); }
std::string ray(float x, float y) {
    const auto hit = camera::screen_ray({x, y});
    return v(hit.origin) + " to " + v(hit.direction);
}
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
        engine::print("parity: " + camera::main()->name() + ": middle " + ray(960, 540) + ", corner " + ray(0, 0));
        engine::print("parity: origin at " + at(0, 0, 0) + ", (2,1) at " + at(2, 1, 0) + ", behind " + at(0, 0, 20));
        const auto hit = camera::screen_ray({1500, 200});
        engine::print("parity: and back " + at(hit.origin.x + hit.direction.x * 7, hit.origin.y + hit.direction.y * 7,
                                               hit.origin.z + hit.direction.z * 7));
        camera::main()->set_rotation(90);
        engine::print("parity: on its side, (1,0) at " + at(1, 0, 0) + ", right of the middle " + ray(1500, 540));
        camera::main()->set_rotation(0);
        camera::set_zoom(2);
        engine::print("parity: zoom 2, (1,0) at " + at(1, 0, 0));
        camera::set_zoom(1);
        camera::set_main(scene::find("Flat Camera"));
        engine::print("parity: " + camera::main()->name() + ": middle " + ray(960, 540) + ", corner " + ray(0, 0));
        engine::print("parity: (11,1) at " + at(11, 1, -5) + ", further off " + at(11, 1, -50) + ", behind " + at(11, 1, 5));
        camera::main()->getCameraComponent()->set_enabled(false);
        camera::set_main(std::nullopt);
        camera::main()->getCameraComponent()->set_enabled(false);
        engine::print("parity: without one it fails " + b(fails([] { camera::screen_ray({0, 0}); })));
        game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
