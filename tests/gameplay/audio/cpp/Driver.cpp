// Audio parity (tests/gameplay/audio): the same as Driver.lua and Driver.cs. Main sets the volumes and starts the
// music, then loads Level2, which finds the music still playing and crossfades to its own.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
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
    bool level2 = false;

    void onStart() override {
        level2 = scene::current() == "Scenes/Level2.scene";
        if (level2) {
            engine::print("parity: Level2 hears '" + music::current() + "', playing " + b(music::playing()) + ", music volume x100 " +
                          r(audio::volume("music")) + ", own x100 " + r(music::volume()));
            music::play("Audio/boss.ogg", 0.5f);
            engine::print("parity: crossfading to '" + music::current() + "'");
            return;
        }
        engine::print("parity: volumes x100 " + r(audio::volume("master")) + " " + r(audio::volume("music")) + " " +
                      r(audio::volume("effects")) + " " + r(audio::volume("voice")));
        audio::set_volume("music", 0.5f);
        audio::set_volume("effects", 2);
        audio::set_volume("voice", -1);
        engine::print("parity: set x100 music " + r(audio::volume("music")) + ", effects " + r(audio::volume("effects")) +
                      ", voice " + r(audio::volume("voice")));
        engine::print("parity: bad group fails " + b(fails([] { audio::set_volume("sfx", 1); })) + ", play in master fails " +
                      b(fails([] { audio::play_in("master", "Audio/x.wav"); })));
        engine::print("parity: music '" + music::current() + "', playing " + b(music::playing()));
        music::play("Audio/theme.ogg", 1);
        music::play("Audio/theme.ogg", 1);
        music::set_volume(0.8f);
        engine::print("parity: music '" + music::current() + "', playing " + b(music::playing()) + ", own x100 " + r(music::volume()) +
                      ", empty track fails " + b(fails([] { music::play(""); })));
        const Entity speaker = *scene::find("Speaker");
        const auto source = *speaker.getAudioSource();
        source.set_volume(0.25f);
        engine::print("parity: speaker in voice " + b(source.group() == 2) + ", volume x100 " + r(source.volume()) +
                      ", playing " + b(speaker.sound_playing()));
        engine::print("parity: heard everywhere " + b(source.space() == 0) + ", distances x100 " + r(source.nearDistance()) + " " +
                      r(source.farDistance()));
        source.set_space(1);
        source.set_farDistance(8);
        source.set_falloff(1);
        engine::print("parity: placed in 2D " + b(source.space() == 1) + ", far x100 " + r(source.farDistance()) + ", linear " +
                      b(source.falloff() == 1));
        audio::set_volume("voice", 1);
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (!level2) {
            if (f == 5) scene::load("Scenes/Level2.scene");
            return;
        }
        if (f == 40) {
            engine::print("parity: frame 40 '" + music::current() + "'");
            music::stop(1);
            engine::print("parity: stopped: '" + music::current() + "', playing " + b(music::playing()));
        }
        if (f == 45) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
