// Game time parity (tests/gameplay/time): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string ms(double seconds) { return std::to_string(static_cast<long long>(std::floor(seconds * 1000 + 0.5))); }
std::string str(bool b) { return b ? "true" : "false"; }
} // namespace

struct Driver : Behaviour {
    int frames = 0;
    int steps = 0; // physics steps (onFixedUpdate)
    int stepsAtPause = 0;

    void onStart() override {
        engine::print("parity: start frame " + std::to_string(game::frame()) + " scale " + ms(game::time_scale()) +
                      " paused " + str(game::paused()));
    }

    void onFixedUpdate(float) override { ++steps; }

    void onUpdate(float dt) override {
        ++frames;
        if (game::frame() != frames)
            engine::print("parity: frame " + std::to_string(game::frame()) + " in update " + std::to_string(frames));
        if (dt != game::delta())
            engine::print("parity: dt " + std::to_string(dt) + " isn't game.delta() " + std::to_string(game::delta()));
        if (frames == 10) {
            engine::print("parity: frame 10 dt " + ms(dt) + " unscaled " + ms(game::unscaled_delta()) + " steps " +
                          std::to_string(steps));
            game::set_time_scale(0.5f);
        } else if (frames == 11) {
            engine::print("parity: slow dt " + ms(dt) + " unscaled " + ms(game::unscaled_delta()) + " scale " +
                          ms(game::time_scale()));
        } else if (frames == 20) {
            game::pause();
            engine::print("parity: pausing, paused " + str(game::paused()) + ", steps " + std::to_string(steps));
        } else if (frames == 21) {
            stepsAtPause = steps; // frame 20 stepped before the pause applied
            engine::print("parity: paused " + str(game::paused()) + " dt " + ms(dt) + " unscaled " +
                          ms(game::unscaled_delta()) + " scale " + ms(game::time_scale()));
        } else if (frames == 25) {
            engine::print("parity: steps while paused " + std::to_string(steps - stepsAtPause) + ", game time " +
                          ms(game::time()));
            game::resume();
        } else if (frames == 26) {
            engine::print("parity: resumed " + str(!game::paused()) + " dt " + ms(dt));
        } else if (frames == 30) {
            game::set_time_scale(1.0f);
        } else if (frames == 40) {
            engine::print("parity: quitting at game time " + ms(game::time()) + ", steps " + std::to_string(steps));
            game::quit();
        } else if (frames > 40) {
            engine::print("parity: still running after game.quit()");
        }
    }
};
AYANA_BEHAVIOUR(Driver);
