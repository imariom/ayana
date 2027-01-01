// Animator 3D parity (tests/gameplay/clips3d): the same as Driver.lua and Driver.cs. Numbers are x10.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 10 + 0.5))); }
std::string v(Vec3 p) { return "(" + r(p.x) + "," + r(p.y) + "," + r(p.z) + ")"; }
} // namespace

struct Driver : Behaviour {
    Entity column, sword, dancer;

    void say(const std::string& what) {
        engine::print("parity: " + what + ": hat " + v(*column.joint_position("Hat")) + " sword " + v(sword.position()) + " clip " +
                      std::string(column.getAnimator3D()->clip()) + " at " + r(column.clip_time()));
    }

    void onStart() override {
        column = *scene::find("Column");
        sword = *scene::find("Sword");
        dancer = *scene::find("Dancer");
        engine::print("parity: lengths " + r(column.clip_length()) + " " + r(column.clip_length("Slide")) + " " + r(column.clip_length("Dance")));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 31) say("bending");
        if (f >= 132 && f <= 160) {
            dancer.reach_for("Hat", {-2, 1.5f, 0.5f}, 1, Vec3{-5, 1, 0});
            if (f == 150) dancer.look_toward("Hat", {-2, 1.5f, 9}, 1, 20);
            if (f == 140) engine::print("parity: dancer reaches " + v(*dancer.joint_position("Hat")) + " by " + v(*dancer.joint_position("High")));
        }
        if (f == 40) dancer.set_anim_float("way", 1);
        if (f == 70 || f == 130)
            engine::print("parity: dancer " + dancer.anim_state() + " " + v(*dancer.joint_position("Hat")) + " at " + r(dancer.anim_time()) + " way " + r(dancer.anim_float("way")));
        if (f == 120) dancer.trigger_anim("hop");
        if (f == 165) {
            dancer.play_anim("Hop");
            engine::print("parity: dancer plays " + dancer.anim_state());
        }
        if (f == 80) {
            say("bent");
            engine::print(std::string("parity: no such joint ") + (column.joint_position("Tail") ? "false" : "true"));
            column.play_clip("Step", 0.2f);
        }
        if (f == 82) { // mud where it is now, on its skin (D-460)
            Entity mud = *scene::spawn(*scene::find("Mud"), Vec3{-1, 1, 0.3f});
            mud.set_parent(column);
            auto decal = mud.getDecal();
            decal->set_onCharacter(true);
            decal->set_size({0.4f, 0.4f, 0.6f});
            engine::print(std::string("parity: mud ") + (decal->onCharacter() ? "true" : "false") + " " + v(decal->size()) + " at " + v(mud.local_position()) + " under " +
                          std::string(mud.parent()->name()));
        }
        if (f == 87) say("fading");
        if (f == 100) say("stepped");
        if (f == 110) column.getAnimator3D()->set_clip("Slide");
        if (f == 126) say("fading again");
        if (f == 171) say("sliding");
        if (f == 180) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
