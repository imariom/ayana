// Sprite animation parity (tests/gameplay/animation): the same as Driver.lua and Driver.cs. The hero's animator:
// Idle (frames 0-1 at 4 fps) -> Run (2-5 at 10 fps) when speed > 0.1, Any -> Jump (6 7, once) on the jump trigger,
// Jump -> Idle when grounded once the jump clip has played.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string b(bool v) { return v ? "true" : "false"; }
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
    std::string frame() const { return std::to_string(entity.getSpriteRenderer()->firstFrame()); }

    void onStart() override {
        engine::print("parity: before the first frame state '" + entity.anim_state() + "', speed " + n(entity.anim_float("speed")) +
                      ", grounded " + b(entity.anim_bool("grounded")));
        engine::print("parity: bool for a float fails " + b(fails([this] { entity.set_anim_bool("speed", true); })) +
                      ", unknown fails " + b(fails([this] { entity.set_anim_float("height", 1); })) + ", bad state fails " +
                      b(fails([this] { entity.play_anim("Fly"); })));
    }

    void onAnimationEvent(std::string_view name) override {
        engine::print("parity: event " + std::string(name) + " at frame " + std::to_string(game::frame()) + " in " +
                      entity.anim_state() + ", showing " + frame());
    }

    // The arm's hand (D-378), in hundredths: the scene has it reach for the ball, and scripts elsewhere for a frame.
    static std::string c(float x) { return std::to_string(static_cast<int>(std::floor(x * 100 + 0.5f))); }
    static void hand(const std::string& what) {
        const Vec3 p = *scene::find("Arm")->joint_position("Hand");
        engine::print("parity: " + what + ": hand at " + c(p.x) + " " + c(p.y));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        const Entity arm = *scene::find("Arm");
        if (f == 3) hand("the list");
        if (f == 4) {
            engine::print("parity: no such bone fails " + b(fails([&] { arm.reach_for("Foot", {0, 0, 0}); })) + ", has no place " +
                          b(!arm.joint_position("Foot")));
            arm.reach_for("Fore", {13, 5, 0}, 1, Vec3{11, 0, 0});
            arm.look_toward("Hand", {13, 9, 0}, 1, 40);
        }
        if (f == 5) {
            hand("asked");
            const Vec3 e = *arm.joint_position("Fore");
            engine::print("parity: elbow at " + c(e.x) + " " + c(e.y));
        }
        if (f == 6) hand("forgotten");
        if (f == 2 || f == 30) engine::print("parity: frame " + std::to_string(f) + " " + entity.anim_state() + " showing " + frame());
        if (f == 40) entity.set_anim_float("speed", 2);
        if (f == 60) {
            engine::print("parity: frame 60 " + entity.anim_state() + " showing " + frame());
            entity.trigger_anim("jump");
            entity.set_anim_bool("grounded", false);
            engine::print("parity: jump set " + b(entity.anim_bool("jump")));
        }
        if (f == 62) engine::print("parity: frame 62 " + entity.anim_state() + ", jump used up " + b(!entity.anim_bool("jump")));
        if (f == 100) {
            engine::print("parity: frame 100 " + entity.anim_state() + " held on " + frame());
            entity.set_anim_float("speed", 0);
            entity.set_anim_bool("grounded", true);
        }
        if (f == 102) {
            engine::print("parity: frame 102 " + entity.anim_state());
            entity.play_anim("Run");
            engine::print("parity: played Run: " + entity.anim_state() + ", time " + n(entity.anim_time()));
        }
        if (f == 104) {
            engine::print("parity: frame 104 " + entity.anim_state());
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
