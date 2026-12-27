// Accessibility parity (tests/gameplay/accessibility): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string b(bool v) { return v ? "true" : "false"; }
std::string n(double x) {
    if (x == std::floor(x)) return std::to_string(static_cast<long long>(x));
    std::string s = std::to_string(x);
    s.erase(s.find_last_not_of('0') + 1);
    return s;
}
std::string lines() {
    std::string s = captions::current();
    for (std::size_t at = 0; (at = s.find('\n', at)) != std::string::npos; at += 3) s.replace(at, 1, " / ");
    return s;
}
template <typename F> bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
void settings() {
    engine::print("parity: text " + n(accessibility::text_scale()) + ", ui " + n(accessibility::ui_scale()) + ", filter " + accessibility::color_filter() +
                  ", still " + b(accessibility::reduce_motion()) + ", captions " + b(captions::enabled()));
}
} // namespace

struct Driver : Behaviour {
    void onStart() override {
        settings();
        accessibility::set_text_scale(1.5f);
        accessibility::set_ui_scale(2);
        accessibility::set_color_filter("deuteranopia");
        accessibility::set_reduce_motion(true);
        captions::set_enabled(true);
        captions::set_background(0.5f);
        settings();
        engine::print("parity: huge text fails " + b(fails([] { accessibility::set_text_scale(4); })) + ", tiny ui fails " +
                      b(fails([] { accessibility::set_ui_scale(0.1f); })) + ", unknown filter fails " +
                      b(fails([] { accessibility::set_color_filter("red"); })) + ", filter " + accessibility::color_filter());
        accessibility::set_color_filter("tritanopia", 0.5f);
        engine::print("parity: filter " + accessibility::color_filter());
        scene::find("Door")->play_sound();
        scene::find("Far")->play_sound();
        captions::show("Who is there?", 0.5f, "name.mia");
        engine::print("parity: captions " + lines());
        text::set_language("pt");
        scene::find("Door")->stop_sound();
        engine::print("parity: stopped " + lines());
        scene::find("Door")->play_sound();
        engine::print("parity: again " + lines());
        timer::after(1, [] {
            engine::print("parity: after a second " + lines());
            captions::clear();
            engine::print("parity: cleared '" + lines() + "'");
            game::quit();
        });
    }
};
AYANA_BEHAVIOUR(Driver);
