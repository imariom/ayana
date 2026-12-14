// Waiting parity (tests/gameplay/waiting): the same as Listener.lua and Listener.cs, with timers.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

struct Listener : Behaviour {
    void onStart() override {
        timer::every(0.25, [] { engine::print("parity: listener tick at frame " + std::to_string(game::frame())); });
    }
};
AYANA_BEHAVIOUR(Listener);
