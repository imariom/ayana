// 2D physics parity (tests/gameplay/physics): the same as Driver.lua and Driver.cs. Bodies step at 1/60 s.
#include <ayana/module/Module.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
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
    Entity ball, ground, spinner, door, weight, spring, breaker;
    bool landed = false;
    float highest = -1;

    void onStart() override {
        ball = *scene::find("Ball"); ground = *scene::find("Ground"); spinner = *scene::find("Spinner");
        door = *scene::find("Door"); weight = *scene::find("Weight"); spring = *scene::find("Spring");
        breaker = *scene::find("Breaker");
        engine::print("parity: ball mass x100 " + r(ball.mass()) + ", ground mass " + n(ground.mass()) + ", joints on " +
                      b(door.getJoint2D()->enabled()) + " " + b(breaker.getJoint2D()->enabled()));
        const auto down = *physics::cast_circle({0, 8, 0}, {0, -2, 0}, 0.25f);
        engine::print("parity: circle cast down hits " + Entity{down.entity}.name() + " at y x100 " + r(down.point.y) + ", normal y " + r(down.normal.y));
        const auto across = *physics::cast_box({20, 3, 0}, {-20, 3, 0}, {0.5f, 0.5f});
        engine::print("parity: box cast left hits " + Entity{across.entity}.name() + ", fraction x100 " + r(across.fraction));
        engine::print("parity: nothing there " + b(!physics::cast_circle({30, 30, 0}, {31, 30, 0}, 0.5f)) + ", radius 0 fails " +
                      b(fails([] { physics::cast_circle({0, 0, 0}, {1, 0, 0}, 0); })));
        engine::print("parity: force on the ground fails " + b(fails([this] { ground.apply_force({1, 0, 0}); })) +
                      ", no contacts yet " + std::to_string(ball.contact_count()));
        spinner.apply_angular_impulse(0.5f);
    }

    void onFixedUpdate(float) override { spinner.apply_torque(0.1f); } // keeps pushing

    void onUpdate(float) override {
        const auto f = game::frame();
        const auto c = ball.contact_with(ground);
        if (c && !landed) {
            landed = true;
            engine::print("parity: ball landed by frame " + std::to_string(f) + ", at x100 (" + r(c->point.x) + "," + r(c->point.y) +
                          "), normal (" + r(c->normal.x) + "," + r(c->normal.y) + "), count " + std::to_string(ball.contact_count()) +
                          ", other " + Entity{ball.contact(1)->entity}.name());
        }
        if (landed && f < 150) highest = std::max(highest, ball.position().y);
        if (f == 2) engine::print("parity: frame 2 breaker joint " + b(breaker.getJoint2D()->enabled()));
        if (f == 60) {
            engine::print("parity: frame 60 door angle " + std::to_string(static_cast<long long>(std::floor(door.joint_angle()))) +
                          ", spinner turning " + b(spinner.angular_velocity() > 0));
            engine::print("parity: rope length x100 " + r(weight.joint_length()) + ", spring length x100 " + r(spring.joint_length()) +
                          ", weight y x100 " + r(weight.position().y));
            spinner.set_angular_velocity(0);
            engine::print("parity: spinner stopped " + n(spinner.angular_velocity()));
        }
        if (f == 150) {
            engine::print("parity: bounced back up " + b(highest > 1) + ", breaker fell " + b(breaker.position().y < 2));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
