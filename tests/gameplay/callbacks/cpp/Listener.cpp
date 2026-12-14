// Timers and events parity (tests/gameplay/callbacks): the same as Listener.lua and Listener.cs.
#include "Describe.h"

struct Listener : Behaviour {
    void onStart() override {
        events::on("hit", [](const Value& v) {
            engine::print("parity: listener got " + describe(v) + " at frame " + std::to_string(game::frame()));
        });
        events::on("ping", [] {
            engine::print("parity: listener got ping, sends pong");
            events::emit("pong", "from listener");
        });
    }
};
AYANA_BEHAVIOUR(Listener);
