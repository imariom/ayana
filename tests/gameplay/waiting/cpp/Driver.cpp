// Waiting parity (tests/gameplay/waiting): the same as Driver.lua and Driver.cs, as callbacks (C++ has no wait).
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

namespace {
std::string frame() { return std::to_string(game::frame()); }
} // namespace

struct Driver : Behaviour {
    void onStart() override {
        engine::print("parity: run starts at frame " + frame());
        timer::after(0.5, [] {
            engine::print("parity: waited 0.5 s, frame " + frame());
            timer::frames(3, [] {
                engine::print("parity: waited 3 frames, frame " + frame());
                timer::until([] { return game::frame() >= 40; }, [] {
                    engine::print("parity: waited until frame 40, frame " + frame());
                    timer::after(0, [] {
                        engine::print("parity: waited a frame, frame " + frame());
                        game::pause();
                        timer::after(0.25, [] {
                            engine::print("parity: waited 0.25 s across a pause, frame " + frame());
                            timer::frames(5, [] { game::quit(); });
                        });
                    });
                });
            });
        });
        engine::print("parity: on_start goes on");
        timer::until([] { return true; },
                     [] { engine::print("parity: an already true condition doesn't wait, frame " + frame()); });
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 20) scene::find("Listener")->destroy();
        else if (f == 56) game::resume();
    }
};
AYANA_BEHAVIOUR(Driver);
