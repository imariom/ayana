// Analytics parity (tests/gameplay/analytics): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <limits>
#include <string>

using namespace ayana::module;

namespace {
std::string b(bool v) { return v ? "true" : "false"; }
template <typename F> bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
void state() { engine::print("parity: ask " + b(analytics::should_ask()) + ", " + analytics::consent()); }
} // namespace

struct Driver : Behaviour {
    void onStart() override {
        state();
        analytics::event("before");
        analytics::set_consent(true);
        state();
        analytics::event("level_done", "Cave", 42.5f);
        analytics::event("died");
        engine::print("parity: no name fails " + b(fails([] { analytics::event(""); })) + ", a number that isn't one fails " +
                      b(fails([] { analytics::event("x", "", std::numeric_limits<float>::quiet_NaN()); })));
        analytics::set_consent(false);
        state();
        game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
