// 3D physics parity (tests/gameplay/physics3d): the same as Driver.lua and Driver.cs. Bodies step at 1/60 s; numbers are x100.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string v(Vec3 p) { return "(" + r(p.x) + "," + r(p.y) + "," + r(p.z) + ")"; }
std::string b(bool x) { return x ? "true" : "false"; }
std::string n(double x) { return std::to_string(static_cast<long long>(x)); }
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
    Entity ball, crate, floor;

    void onStart() override {
        ball = *scene::find("Ball");
        crate = *scene::find("Crate");
        floor = *scene::find("Floor");
        engine::print("parity: masses " + r(ball.mass()) + " " + r(crate.mass()) + " " + n(floor.mass()) + ", gravity " + v(physics::gravity_3d()));
        const auto hit = *physics::raycast_3d({0, 10, 0}, {0, -10, 0}, ball);
        engine::print("parity: ray down past the ball hits " + Entity{hit.entity}.name() + " at " + v(hit.point) + ", normal " + v(hit.normal));
        engine::print("parity: with triggers " + Entity{physics::raycast_3d({0, 10, 0}, {0, -10, 0}, ball, -1, true)->entity}.name() +
                      ", nothing up there " + b(!physics::raycast_3d({0, 10, 0}, {0, 20, 0})));
        const auto fat = *physics::cast_sphere({-10, 0.6f, 0}, {10, 0.6f, 0}, 0.5f);
        engine::print("parity: sphere cast hits " + Entity{fat.entity}.name() + ", fraction " + r(fat.fraction));
        engine::print("parity: near the crate " + std::to_string(physics::overlap_sphere({4, 1, 0}, 0.4f).size()) + ", in a box " +
                      std::to_string(physics::overlap_box_3d({2, 1, 0}, {6, 1, 1}, Vec3{0, 0, 0}, crate).size()));
        engine::print("parity: force on the floor fails " + b(fails([&] { floor.apply_force({1, 0, 0}); })) + ", radius 0 fails " +
                      b(fails([] { physics::cast_sphere({0, 0, 0}, {1, 0, 0}, 0); })));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 90) {
            const auto c = *ball.contact_with(floor);
            engine::print("parity: frame 90 ball at " + v(ball.position()) + ", contacts " + std::to_string(ball.contact_count()) + ", normal " + v(c.normal));
            crate.apply_impulse({2, 3, 0});
            engine::print("parity: crate pushed to " + v(crate.velocity()));
            crate.set_angular_velocity_3d({0, 90, 0});
            engine::print("parity: crate turning " + v(crate.angular_velocity_3d()));
            physics::set_gravity_3d({0, 0, 0});
            ball.set_velocity({0, 1, 0});
        }
        if (f == 150) {
            engine::print("parity: frame 150 ball y " + r(ball.position().y) + ", crate turned " +
                          n(std::floor(crate.rotation_3d().y / 10 + 0.5) * 10) + ", gravity " + v(physics::gravity_3d()));
            game::quit();
        }
    }

    void onFixedUpdate(float) override {
        if (game::frame() > 120) ball.apply_torque_3d({0, 0, 0.1f});
    }
};
AYANA_BEHAVIOUR(Driver);
