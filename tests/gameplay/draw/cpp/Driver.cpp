// Debug drawing parity (tests/gameplay/draw): the same as Driver.lua and Driver.cs. A shape drawn for one frame goes
// at the next; one drawn for seconds stays that long (real time).
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

namespace {
std::string b(bool v) { return v ? "true" : "false"; }
} // namespace

struct Driver : Behaviour {
    void onStart() override {
        engine::print("parity: enabled " + b(draw::enabled()) + ", count " + std::to_string(draw::count()));
        draw::line({0, 0, 0}, {3, 1, 0});
        draw::box({1, 1, 0}, {2, 1}, Vec3{0, 1, 0}, 0.5f, 30);
        draw::circle({-2, 0, 0}, 1.5f, Vec3{1, 0, 0});
        draw::text({0, 2, 0}, "hello", Vec3{1, 1, 0}, 1.2f);
        engine::print("parity: after four, count " + std::to_string(draw::count()));
        draw::cube({0, 0, 0}, {1, 2, 3}, Vec3{1, 0, 0}, 0, Vec3{0, 45, 0}, true);
        draw::sphere({0, 1, 0}, 2, std::nullopt, 0.5f);
        engine::print("parity: after the 3D ones, count " + std::to_string(draw::count()));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 1 || f == 31 || f == 80) engine::print("parity: frame " + std::to_string(f) + " count " + std::to_string(draw::count()));
        if (f == 90) {
            draw::line({0, 0, 0}, {1, 0, 0});
            draw::line({0, 0, 0}, {0, 1, 0}, std::nullopt, 5);
            engine::print("parity: frame 90 count " + std::to_string(draw::count()));
            draw::clear();
            engine::print("parity: cleared, count " + std::to_string(draw::count()));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
