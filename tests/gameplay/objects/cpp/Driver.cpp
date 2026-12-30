// Objects parity (tests/gameplay/objects): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }
std::string where(Entity e) {
    const Vec3 p = e.position();
    return "(" + r(p.x) + "," + r(p.y) + ")";
}
std::string parentName(Entity e) {
    const auto p = e.parent();
    return p ? p->name() : "none";
}
std::string str(bool b) { return b ? "true" : "false"; }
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
    Pool bullets{std::string("Prefabs/Bullet.prefab")};
    Entity first, pooled;

    void onStart() override {
        const Entity b = *scene::instantiate("Prefabs/Bullet.prefab", Vec3{1, 2, 0}, 90.0f);
        engine::print("parity: instantiated " + b.name() + " at " + where(b) + " turned " + r(b.rotation()) + " trail " +
                      str(b.find_child("Trail").has_value()) + " parent " + parentName(b) + " children " + std::to_string(b.children().size()) +
                      " first " + b.children()[0].name() + " its own " + std::to_string(b.children()[0].children().size()));
        engine::print("parity: missing prefab fails " + str(fails([] { scene::instantiate("Prefabs/Missing.prefab"); })));
        engine::print("parity: a scene isn't a prefab " + str(fails([] { scene::instantiate("Scenes/Main.scene"); })));
        const Entity holder = *scene::find("Holder");
        const Entity c = *scene::instantiate("Prefabs/Bullet.prefab", std::nullopt, std::nullopt, holder);
        engine::print("parity: " + c.name() + " under " + parentName(c) + " at " + where(c));
        c.set_parent();
        engine::print("parity: " + c.name() + " moved to " + parentName(c) + " at " + where(c));
        holder.set_parent(c);
        const bool cycle = fails([&] { c.set_parent(holder); });
        const bool itself = fails([&] { c.set_parent(c); });
        engine::print("parity: holder under " + parentName(holder) + ", cycle fails " + str(cycle) + ", itself fails " +
                      str(itself));
        engine::print("parity: sprites " + std::to_string(scene::find_with("SpriteRenderer").size()) +
                      ", unknown fails " + str(fails([] { scene::find_with("Nope"); })));
        engine::print("parity: negative delay fails " + str(fails([&] { b.destroy(-1.0f); })));
        b.destroy(0.25f);
        first = b;
    }

    void onUpdate(float) override {
        const long long f = game::frame();
        if (f == 1) {
            pooled = *bullets.get(Vec3{5, 0, 0});
            engine::print("parity: pool made " + pooled.name() + " at " + where(pooled) + ", available " +
                          std::to_string(bullets.available()));
        } else if (f == 2) {
            bullets.release(pooled);
            bullets.release(pooled);
            engine::print("parity: released, active " + str(pooled.active()) + ", available " +
                          std::to_string(bullets.available()));
        } else if (f == 4) {
            const Entity again = *bullets.get(Vec3{6, 0, 0});
            engine::print("parity: pool gave back the same " + str(again.bits == pooled.bits) + " at " + where(again) +
                          ", active " + str(again.active()) + ", available " + std::to_string(bullets.available()));
        } else if (f == 5) {
            Pool sparks{*scene::find("Spark")};
            const Entity s = *sparks.get(Vec3{0, 7, 0});
            engine::print("parity: spark copy " + s.name() + " active " + str(s.active()) + " at " + where(s));
        } else if (f == 20) {
            engine::print("parity: first bullet exists " + str(first.exists()));
            pooled.destroy();
        } else if (f == 21) {
            engine::print("parity: pooled exists " + str(pooled.exists()) + ", available " +
                          std::to_string(bullets.available()));
            bullets.release(pooled);
            const Entity n = *bullets.get();
            engine::print("parity: pool made a new one " + str(n.bits != pooled.bits) + " at " + where(n));
        } else if (f == 25) {
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
