// 3D rotation parity (tests/gameplay/rotation3d): the same as Driver.lua and Driver.cs. Numbers are printed x10.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 10 + 0.5))); }
std::string v(Vec3 p) { return "(" + r(p.x) + "," + r(p.y) + "," + r(p.z) + ")"; }
std::string b(bool x) { return x ? "true" : "false"; }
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
    Entity ship, body;

    void onStart() override {
        ship = *scene::find("Ship");
        body = *scene::find("Body");
        engine::print("parity: start " + v(ship.rotation_3d()) + " forward " + v(ship.forward()) + " right " + v(ship.right()) +
                      " up " + v(ship.up()));
        ship.set_rotation_3d({20, 40, 10});
        engine::print("parity: set " + v(ship.rotation_3d()) + " rotation " + r(ship.rotation()));
        ship.set_rotation(70);
        engine::print("parity: Z alone " + v(ship.rotation_3d()) + " rotation " + r(ship.rotation()) + " forward " +
                      v(ship.forward()) + " right " + v(ship.right()) + " up " + v(ship.up()));
        ship.set_rotation_3d({90, 0, 0});
        ship.set_rotation(45);
        ship.set_rotation(45);
        engine::print("parity: lying flat " + v(ship.rotation_3d()));
        ship.look_at({10, 0, 0});
        engine::print("parity: at +X " + v(ship.rotation_3d()) + " forward " + v(ship.forward()) + " up " + v(ship.up()));
        ship.look_at({3, 4, -12});
        engine::print("parity: at a point " + v(ship.rotation_3d()) + " forward " + v(ship.forward()));
        ship.look_at({0, -5, 0});
        engine::print("parity: straight down forward " + v(ship.forward()) + " up " + v(ship.up()));
        ship.look_at({0, 0, -5}, Vec3{1, 0, 0});
        engine::print("parity: its top to +X " + v(ship.rotation_3d()) + " up " + v(ship.up()));
        ship.look_at(ship.position());
        engine::print("parity: at itself " + v(ship.rotation_3d()) + ", no up fails " +
                      b(fails([this] { ship.look_at({1, 0, 0}, Vec3{0, 0, 0}); })));

        Entity turret = *scene::find("Turret"), gun = *scene::find("Gun");
        gun.set_parent(turret);
        gun.set_rotation_3d({30, 0, 0});
        engine::print("parity: under a turned parent " + v(gun.rotation_3d()) + " forward " + v(gun.forward()));
        gun.look_at({5, 1, 9});
        engine::print("parity: it looks at +Z, forward " + v(gun.forward()) + " up " + v(gun.up()));
        turret.set_rotation_3d({0, 0, 0});
        engine::print("parity: its parent turned back, forward " + v(gun.forward()));

        body.set_rotation_3d({30, -50, 10});
        body.set_angular_velocity(90);
    }

    void onUpdate(float) override {
        if (game::frame() == 60) {
            const Vec3 a = body.rotation_3d();
            engine::print("parity: the body keeps x " + r(a.x) + " y " + r(a.y) + " and turned " + b(a.z > 80 && a.z < 120));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
