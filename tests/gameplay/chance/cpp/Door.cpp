// Chance parity: what Driver calls.
#include <ayana/module/Module.h>

using namespace ayana::module;

struct Door : Behaviour {
    int times = 0;

    void openDoor(Entity) {
        ++times;
        engine::print("parity: " + entity.name() + " opens, time " + text::number(times));
    }
};
AYANA_BEHAVIOUR(Door, AYANA_METHOD(Door, openDoor));
