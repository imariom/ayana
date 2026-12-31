// Written by Flow from CoinPickup.flow. Change the graph: what's changed here is lost. bf5fe602acfb78a5
#include <ayana/module/Module.h>
#include <ayana/module/Vectors.h>

#include <cmath>
#include <numbers>
#include <string>

using namespace ayana::module;

struct CoinPickup : Behaviour {
    double value = 1;  // How many coins it's worth
    double baseHeight = 0;

    void onStart() override {
        baseHeight = entity.position().y;
    }

    void onUpdate(float) override {
        entity.set_local_position(Vec3{entity.position().x, static_cast<float>(baseHeight + std::sin(game::time() * 230 * std::numbers::pi / 180.0) * 0.08), entity.position().z});
    }

    void onTriggerEnter(Entity other) override {
        // Only the player picks it up
        if (other.tag() == "Player") {
            events::emit("coin", value);
            audio::play("Audio/coin.wav", 0.8f);
            entity.destroy();
        }
    }
};
AYANA_BEHAVIOUR(CoinPickup,
                ::ayana::module::rangedPropertyOf(AYANA_PROPERTY(CoinPickup, value), 1, 10, 1),
                AYANA_STATE(CoinPickup, baseHeight));
