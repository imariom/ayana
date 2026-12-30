// Chance parity (tests/gameplay/chance): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

using namespace ayana::module;

namespace {
std::string yes(bool b) { return b ? "true" : "false"; }
template <typename F>
bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
} // namespace

struct Driver : Behaviour {
    void onStart() override {
        using text::number;
        engine::print("parity: numbers " + number(3) + " " + number(2.5) + " " + number(-0.0001) + " " + number(1234567.891, 1) + " " + number(2.0 / 3.0) + " " + number(0.5, 0));
        engine::print("parity: vector " + text::vector(Vec3{1, 2.5f, -0.25f}));
        engine::print("parity: too many decimals fail " + yes(fails([] { text::number(1, 12); })));
        for (int i = 1; i <= 5; ++i) {
            const std::string a = number(game::random()), b = number(game::random(-5, 5)), c = number(game::random_int(1, 6));
            engine::print("parity: " + a + " " + b + " " + c);
        }
        const Entity door = *scene::find("Door");
        const bool one = door.call("open_door"), two = door.call("OpenDoor"), three = door.call("openDoor");
        engine::print("parity: called " + yes(one) + " " + yes(two) + " " + yes(three));
        engine::print("parity: nothing by that name " + yes(door.call("close")));
    }
};
AYANA_BEHAVIOUR(Driver);
