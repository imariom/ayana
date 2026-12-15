// Pebble.cpp: thrown by the hero; knocks out the first slime it touches, and breaks on the ground. The same as
// Pebble.lua and Pebble.cs.
#include "GameState.h"

#include <string>

using namespace ayana::module;

struct Pebble : Behaviour {
    bool done = false;

    void onStart() override { entity.destroy(1.5f); }

    void onTriggerEnter(Entity other) override {
        if (done) return;
        if (other.tag() == "Enemy") {
            done = true;
            engine::print("game: a pebble knocked out " + other.name() + " at frame " + std::to_string(game::frame()));
            audio::play("Audio/hit.wav", 0.6f, 1.4f);
            events::emit("points", 5);
            other.destroy();
            entity.destroy();
        } else if (other.tag() == "Ground") {
            done = true;
            entity.destroy();
        }
    }
};
AYANA_BEHAVIOUR(Pebble);
