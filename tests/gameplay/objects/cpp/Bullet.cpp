// Objects parity (tests/gameplay/objects): the same as Bullet.lua and Bullet.cs. On the prefab and the template.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

struct Bullet : Behaviour {
    void say(const char* what) {
        engine::print("parity: " + entity.name() + " " + what + " at frame " + std::to_string(game::frame()));
    }
    void onEnable() override { say("on"); }
    void onStart() override { say("starts"); }
    void onDisable() override { say("off"); }
    void onDestroy() override { say("destroyed"); }
};
AYANA_BEHAVIOUR(Bullet);
