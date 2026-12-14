// Timers and events parity (tests/gameplay/callbacks): the same as Driver.lua and Driver.cs.
#include "Describe.h"

struct Driver : Behaviour {
    int ticks = 0;
    timer::Handle tick;
    events::Subscription hit;

    void onStart() override {
        timer::after(0.5, [] { engine::print("parity: after 0.5 at frame " + std::to_string(game::frame())); });
        timer::after(0, [] { engine::print("parity: after 0 at frame " + std::to_string(game::frame())); });
        tick = timer::every(0.25, [this] {
            ++ticks;
            engine::print("parity: tick " + std::to_string(ticks) + " at frame " + std::to_string(game::frame()));
            if (ticks == 3) engine::print("parity: tick cancels itself " + str(tick.cancel()));
        });
        const timer::Handle never = timer::after(1, [] { engine::print("parity: a cancelled timer ran"); });
        const bool first = never.cancel();
        engine::print("parity: cancel " + str(first) + ", again " + str(never.cancel()));
        hit = events::on("hit", [](const Value& v) { engine::print("parity: driver got " + describe(v)); });
        events::on("pong", [](const Value& v) { engine::print("parity: driver got pong " + describe(v)); });
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 10) {
            engine::print("parity: emit ran " + std::to_string(events::emit("hit", 5)));
        } else if (f == 11) {
            events::emit("hit", "text");
            events::emit("hit", true);
            events::emit("hit", Vec3{1, 2, 3});
            events::emit("hit", entity);
            events::emit("hit");
        } else if (f == 12) {
            const bool off = hit.off();
            engine::print("parity: off " + str(off) + ", again " + str(hit.off()));
            engine::print("parity: emit ran " + std::to_string(events::emit("hit", 7)));
            engine::print("parity: nobody listens " + std::to_string(events::emit("nothing")));
        } else if (f == 13) {
            engine::print("parity: ping ran " + std::to_string(events::emit("ping")));
        } else if (f == 14) {
            scene::find("Listener")->destroy();
        } else if (f == 15) {
            engine::print("parity: after the listener went, emit ran " + std::to_string(events::emit("hit", 1)));
        } else if (f == 50) {
            game::pause();
            timer::after(0.25, [] { engine::print("parity: paused timer at frame " + std::to_string(game::frame())); });
        } else if (f == 80) {
            game::resume(); // the 0.25 s timer fires 15 frames of game time later: frame 95
        } else if (f == 100) {
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
