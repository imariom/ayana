// Multiplayer parity (tests/gameplay/net): the same as Driver.lua and Driver.cs, at the server and at the player who joins.
#include <ayana/module/Module.h>

#include <cmath>
#include <optional>
#include <string>

using namespace ayana::module;

namespace {
void say(const std::string& text) { engine::print("parity: " + text); }
std::string str(bool b) { return b ? "true" : "false"; }
std::string str(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }
template <typename F> std::string fails(F f) {
    try {
        f();
        return "false";
    } catch (const ScriptError&) {
        return "true";
    }
}
} // namespace

struct Driver : Behaviour {
    std::optional<Entity> hero;
    bool seen = false, answered = false, looked = false, done = false;

    void onStart() override {
        say("host " + str(net::is_host()) + ", online " + str(net::online()));
        events::on("net_ready", [](const Value& v) {
            const int me = static_cast<int>(v.as_number());
            say("ready, it's me " + str(me == net::player()) + ", players " + std::to_string(net::player_count()) + ", called '" +
                std::string(net::player_name(me)) + "'");
        });
        events::on("net_player_joined", [this](const Value& v) {
            if (!net::is_host()) return;
            const int p = static_cast<int>(v.as_number());
            say("joined: " + std::string(net::player_name(p)) + ", the last is them " + str(net::player_at(net::player_count()) == p));
            hero = scene::instantiate("Prefabs/Hero.prefab", Vec3{1, 2, 0});
            net::set_owner(*hero, p);
            net::set(*hero, "health", 100);
            net::set(*hero, "name", "Ann's");
            net::set(*hero, "alive", true);
            net::set(*hero, "home", Vec3{4, 5, 6});
            net::set(*hero, "gone", 1);
            net::set(*hero, "gone", {});
        });
        events::on("net_player_left", [this](const Value& v) {
            if (!net::is_host()) return;
            say("left, still here " + str(!std::string(net::player_name(static_cast<int>(v.as_number()))).empty()) + ", their hero " + str(hero->exists()));
            hero.reset();
            game::quit();
        });
        events::on("net:ask", [this](const Value& v) {
            const int from = net::sender();
            say("asked for " + v.as_string() + " by the hero's owner " + str(from == net::owner(*hero)));
            net::send_to(from, "answer", 42);
            net::set(*hero, "health", 70);
            net::send_all("look", *hero);
        });
        events::on("net:answer", [this](const Value& v) {
            say("answer " + str(v.as_number()) + " from " + std::to_string(net::sender()));
            answered = true;
        });
        events::on("net:look", [this](const Value& v) {
            const Entity e = *v.as_entity();
            say("look at " + net::get(e, "name").as_string() + " " + std::string(e.name()));
            looked = true;
        });
    }

    void onFixedUpdate(float) override {
        if (net::is_host() && hero && net::get(*hero, "turned").is_nil() && net::input(*hero, "turn", Vec3{}).as_vector().y == 1.0f) {
            say("they turn");
            net::set(*hero, "turned", true);
        }
    }

    void onUpdate(float) override {
        if (net::is_host() || !net::online() || done) return;
        if (!seen) {
            hero = scene::find("Hero");
            if (!hero) return;
            seen = true;
            const Vec3 home = net::get(*hero, "home").as_vector();
            say("hero of mine " + str(net::mine(*hero)) + ", " + net::get(*hero, "name").as_string() + ", health " + str(net::get(*hero, "health").as_number()) +
                ", alive " + str(net::get(*hero, "alive").as_bool()) + ", home " + str(double(home.x)) + str(double(home.y)) + str(double(home.z)) + ", gone " +
                net::get(*hero, "gone", "yes").as_string());
            net::set(*hero, "health", 1); // the host's to say
            say("health is still " + str(net::get(*hero, "health").as_number()));
            net::set_input("turn", Vec3{0, 1, 0});
            net::send("ask", "color");
        } else if (answered && looked && net::get(*hero, "turned").as_bool() && net::get(*hero, "health").as_number() == 70.0) {
            done = true;
            const std::string makes = fails([] { scene::instantiate("Prefabs/Hero.prefab"); });
            const std::string loads = fails([] { scene::load("Scenes/Main.scene"); });
            const std::string tells = fails([] { net::send_all("x"); });
            say("only the host makes objects " + makes + ", loads scenes " + loads + ", tells everyone " + tells);
            net::leave();
            say("online " + str(net::online()) + ", host " + str(net::is_host()) + ", players " + std::to_string(net::player_count()));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
