// Players parity (tests/gameplay/players): the same as Driver.lua and Driver.cs. Prints whenever who moves, or how, changes.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string v(Vec2 p) { return "(" + r(p.x) + "," + r(p.y) + ")"; }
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
    std::string last;
    int frames = 0;

    void onStart() override {
        engine::print("parity: at first '" + input::devices(1) + "', '" + input::devices(2) + "', '" + input::devices(4) + "'");
        engine::print("parity: player 5 fails " + b(fails([] { input::action_down("jump", 5); })) + ", 0 fails " + b(fails([] { input::devices(0); })) + ", a wheel fails " +
                      b(fails([] { input::set_devices(1, "wheel"); })));
    }
    void onUpdate(float /*dt*/) override {
        ++frames;
        const std::string now = "1 " + v(input::action_vector("move", 1)) + " 2 " + v(input::action_vector("move", 2)) + " anyone " + v(input::action_vector("move")) + " sideways " +
                                r(input::axis("horizontal", 2));
        if (now != last) engine::print("parity: " + now);
        last = now;
        for (int player = 1; player <= 2; ++player) {
            const std::string who = std::to_string(player);
            if (input::action_pressed("jump", player)) engine::print("parity: " + who + " jumps, down " + b(input::action_down("jump", player)));
            if (input::action_released("jump", player)) engine::print("parity: " + who + " lands");
        }
        if (!input::last_device().empty()) engine::print("parity: on " + input::last_device());
        if (frames == 42) {
            input::set_devices(1, "keyboard_left");
            input::set_devices(2, "Keyboard_Right, pad1");
            engine::print("parity: now '" + input::devices(1) + "', '" + input::devices(2) + "'");
        }
        if (input::last_device() == "pad1") {
            input::set_devices(1, "pad2");
            input::set_devices(2, "");
            engine::print("parity: joined '" + input::devices(1) + "', '" + input::devices(2) + "'");
        }
        if (frames == 100) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
