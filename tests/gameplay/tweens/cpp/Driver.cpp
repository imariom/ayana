// Tweens parity (tests/gameplay/tweens): the same as Driver.lua and Driver.cs. Frames are 1/60 s; tweens move at the
// start of each update, before onUpdate.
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
    Entity box, coin, temp;
    tween::Handle move, fade, bob, spin, glow, doomed;

    void onStart() override {
        box = *scene::find("Box");
        coin = *scene::find("Coin");
        temp = *scene::find("Temp");
        move = tween::to(box, "position", Vec3{4, 0, 0}, 1, {.on_done = [this] {
            engine::print("parity: box arrived at frame " + std::to_string(game::frame()) + ", x100 " + r(box.position().x));
        }});
        fade = tween::to(box, "SpriteRenderer.color.a", 0.0f, 0.5, {.ease = "in", .delay = 0.5});
        bob = tween::to(coin, "scale.y", 2.0f, 0.25, {.plays = 4, .yoyo = true});
        spin = tween::to(coin, "rotation", 90.0f, 1, {.ease = "out", .plays = 0});
        glow = tween::to(coin, "SpriteRenderer.brightness", 3.0f, 2, {.on_done = [] {
            engine::print("parity: glow done at frame " + std::to_string(game::frame()));
        }});
        doomed = tween::to(temp, "position.y", 10.0f, 1, {.on_done = [] { engine::print("parity: doomed tween called back (wrong)"); }});
        engine::print("parity: running " + b(move.running()) + ", " + b(fade.running()) + ", unknown " + b(tween::running(999999)));
        engine::print("parity: bad field fails " + b(fails([this] { tween::to(box, "colour", 1.0f, 1); })) +
                      ", number for a vector fails " + b(fails([this] { tween::to(box, "position", 1.0f, 1); })));
        engine::print("parity: vector for a number fails " + b(fails([this] { tween::to(box, "rotation", Vec3{1, 0, 0}, 1); })) +
                      ", bad ease fails " + b(fails([this] { tween::to(box, "rotation", 1.0f, 1, {.ease = "wobbly"}); })));
        engine::print("parity: negative time fails " + b(fails([this] { tween::to(box, "rotation", 1.0f, -1); })) +
                      ", .w of position fails " + b(fails([this] { tween::to(box, "position.w", 1.0f, 1); })));
        engine::print("parity: missing component fails " + b(fails([this] { tween::to(entity, "SpriteRenderer.color.a", 1.0f, 1); })) +
                      ", int field fails " + b(fails([this] { tween::to(box, "SpriteRenderer.order", 1.0f, 1); })));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 8) engine::print("parity: frame 8 coin scale.y x100 " + r(coin.scale().y));
        if (f == 10) temp.destroy();
        if (f == 11) engine::print("parity: frame 11 doomed running " + b(doomed.running()));
        if (f == 30) {
            engine::print("parity: frame 30 box x100 " + r(box.position().x) + ", alpha x100 " + r(box.getSpriteRenderer()->color().w));
            const bool first = glow.finish();
            const bool second = glow.finish();
            engine::print("parity: finishing glow " + b(first) + ", again " + b(second) + ", brightness x100 " +
                          r(coin.getSpriteRenderer()->brightness()));
        }
        if (f == 45) {
            const std::string alpha = r(box.getSpriteRenderer()->color().w);
            const bool stopped = spin.stop();
            engine::print("parity: frame 45 alpha x100 " + alpha + ", spin stopped " + b(stopped) + ", rotation x100 " + r(coin.rotation()));
        }
        if (f == 61) {
            engine::print("parity: frame 61 move " + b(move.running()) + ", fade " + b(fade.running()) + ", bob " + b(bob.running()) +
                          ", alpha " + r(box.getSpriteRenderer()->color().w) + ", coin scale.y x100 " + r(coin.scale().y));
            const tween::Handle again = tween::to(box, "position.x", 0.0f, 0.1);
            const int stopped = tween::stop_all(box);
            engine::print("parity: stop_all on the box " + std::to_string(stopped) + ", running " + b(again.running()));
        }
        if (f == 75) {
            engine::print("parity: frame 75 rotation x100 " + r(coin.rotation()) + ", box x100 " + r(box.position().x));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
