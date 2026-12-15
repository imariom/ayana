// Settings and localization parity (tests/gameplay/settings): the same as Driver.lua and Driver.cs. English is the
// default language; Portuguese lacks some keys.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string b(bool v) { return v ? "true" : "false"; }
std::string r(Vec2 v) { return std::to_string(static_cast<long long>(v.x)) + "x" + std::to_string(static_cast<long long>(v.y)); }
std::string n(double x) { return x == std::floor(x) ? std::to_string(static_cast<long long>(x)) : std::to_string(x); }
template <typename F> bool fails(F f) {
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
        engine::print("parity: fullscreen " + b(display::fullscreen()) + ", resolution " + r(display::resolution()) + ", vsync " +
                      b(display::vsync()) + ", cap " + n(display::frame_rate_cap()));
        display::set_resolution(1280, 720);
        display::set_vsync(false);
        display::set_frame_rate_cap(30);
        display::set_fullscreen(true);
        engine::print("parity: now fullscreen " + b(display::fullscreen()) + ", resolution " + r(display::resolution()) + ", vsync " +
                      b(display::vsync()) + ", cap " + n(display::frame_rate_cap()));
        engine::print("parity: tiny window fails " + b(fails([] { display::set_resolution(10, 10); })) + ", negative cap fails " +
                      b(fails([] { display::set_frame_rate_cap(-1); })));
        engine::print("parity: language " + text::language() + ", " + std::to_string(text::language_count()) + " languages: " +
                      text::language_at(1) + " " + text::language_at(2) + ", language 3 fails " + b(fails([] { text::language_at(3); })));
        engine::print("parity: start '" + text::get("menu.start") + "', has quit " + b(text::has("menu.quit")) + ", missing '" +
                      text::get("menu.nope") + "', has missing " + b(text::has("menu.nope")));
        text::set_language("pt");
        engine::print("parity: in " + text::language() + ": start '" + text::get("menu.start") + "', quit '" + text::get("menu.quit") +
                      "', English only '" + text::get("menu.only_en") + "'");
        const bool french = fails([] { text::set_language("fr"); });
        engine::print("parity: French fails " + b(french) + ", still " + text::language() + ", two lines " +
                      std::to_string(text::get("help.lines").size()));
        game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
