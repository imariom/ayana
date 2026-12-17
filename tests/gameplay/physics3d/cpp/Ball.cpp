// The same as Ball.lua and Ball.cs.
#include <ayana/module/Module.h>

using namespace ayana::module;

struct Ball : Behaviour {
    void onTriggerEnter(Entity other) override { engine::print("parity: ball enters " + other.name()); }
    void onTriggerExit(Entity other) override { engine::print("parity: ball leaves " + other.name()); }
    void onCollisionEnter(Entity other) override { engine::print("parity: ball hits " + other.name()); }
    void onCollisionExit(Entity other) override { engine::print("parity: ball parts from " + other.name()); }
};
AYANA_BEHAVIOUR(Ball);
