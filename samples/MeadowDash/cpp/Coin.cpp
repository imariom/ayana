// Coin.cpp: bobs with a tween; the hero picks it up for a point. The same as Coin.lua and Coin.cs.
#include "GameState.h"

using namespace ayana::module;

struct Coin : Behaviour {
    bool taken = false;

    void onStart() override {
        tween::to(entity, "position.y", entity.position().y + 0.15f, 0.5, {.ease = "in_out", .plays = 0, .yoyo = true});
    }

    void onTriggerEnter(Entity other) override {
        if (taken || other.tag() != "Player") return;
        taken = true;
        events::emit("points", 1);
        audio::play("Audio/coin.wav", 0.8f);
        tween::stop_all(entity);
        tween::to(entity, "position.y", entity.position().y + 1, 0.3, {.ease = "out"});
        tween::to(entity, "SpriteRenderer.color.a", 0.0f, 0.3, {.on_done = [this] { entity.destroy(); }});
    }
};
AYANA_BEHAVIOUR(Coin);
