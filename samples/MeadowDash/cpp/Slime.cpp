// Slime.cpp: patrols two cells each way from where it starts, walking the level's tilemap (walk_to). The same as
// Slime.lua and Slime.cs.
#include "GameState.h"

using namespace ayana::module;

struct Slime : Behaviour {
    Entity map{};
    Vec3 home{};
    int dir = 1;

    void onStart() override {
        map = *scene::find("Level");
        home = entity.position();
    }

    void onUpdate(float) override {
        if (!entity.walking()) {
            entity.walk_to(map, home + Vec3{2.0f * static_cast<float>(dir), 0, 0}, 1.5f, false);
            dir = -dir;
        }
        entity.set_flip_x(entity.velocity().x < 0);
    }
};
AYANA_BEHAVIOUR(Slime);
