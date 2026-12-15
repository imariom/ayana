// Save data parity (tests/gameplay/save): the same as Driver.lua and Driver.cs. Run 1 saves; game::restart()
// reloads the store from disk; run 2 reads it back.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string kind(const Value& v) {
    switch (v.kind()) {
    case Value::Kind::Bool: return "bool";
    case Value::Kind::Number: return "number";
    case Value::Kind::String: return "string";
    case Value::Kind::Vector: return "vector";
    default: return "nil";
    }
}
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }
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
    int runs = 0;

    void onStart() override {
        runs = static_cast<int>(save::get("runs", 0).as_number()) + 1;
        save::set("runs", runs);
        engine::print("parity: run " + std::to_string(runs));
        if (runs == 1) {
            engine::print("parity: has name " + str(save::has("name")) + ", missing gives " +
                          save::get("missing", "fallback").as_string() + ", nil default " +
                          str(save::get("missing").kind() == Value::Kind::Nil));
            save::set("name", "Ayana");
            save::set("score", 12.5);
            save::set("alive", true);
            save::set("spawn", Vec3{1, 2, 3});
            save::set("temp", 1);
            const bool first = save::remove("temp");
            engine::print("parity: remove temp " + str(first) + ", again " + str(save::remove("temp")));
            save::set("gone", 5);
            save::set("gone", Value{});
            engine::print("parity: nil removes " + str(!save::has("gone")));
            const bool emptyKey = fails([] { save::set("", 1); });
            const bool object = fails([this] { save::set("me", entity); });
            engine::print("parity: empty key fails " + str(emptyKey) + ", object fails " + str(object));
            const bool badWrite = fails([] { save::write("../x", ""); });
            const bool badRead = fails([] { save::read("a/b"); });
            engine::print("parity: bad file name fails " + str(badWrite) + ", read too " + str(badRead));
            save::write("slot1", "level=3;coins=40");
            engine::print("parity: slot2 missing " + str(!save::read("slot2").has_value()));
            save::flush();
        } else {
            const Value name = save::get("name"), score = save::get("score"), alive = save::get("alive"),
                        spawn = save::get("spawn");
            engine::print("parity: name " + name.as_string() + " (" + kind(name) + "), score x10 " +
                          r(score.as_number() * 10) + " (" + kind(score) + "), alive " + str(alive.as_bool()) + " (" +
                          kind(alive) + ")");
            const Vec3 p = spawn.as_vector();
            engine::print("parity: spawn (" + r(p.x) + "," + r(p.y) + "," + r(p.z) + ") (" + kind(spawn) + "), temp " +
                          str(save::has("temp")));
            engine::print("parity: slot1 " + save::read("slot1").value_or("?"));
            const bool removed = save::remove_file("slot1");
            const bool again = save::remove_file("slot1");
            engine::print("parity: remove slot1 " + str(removed) + ", again " + str(again) + ", read " +
                          str(!save::read("slot1").has_value()));
        }
    }

    void onUpdate(float) override {
        if (game::frame() == 2) {
            if (runs == 1) game::restart();
            else game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
