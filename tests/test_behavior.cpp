// Behavior trees (TODO 7.3 b, D-411): the file, each kind of step, what takes over from what, and the script API.
#include <algorithm>
#include <ayana/scene/Behavior.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <map>
#include <optional>
#include <string>

using namespace ayana;
using namespace ayana::scene;
using math::vec3;

namespace {

constexpr const char* kGuard = R"(# A guard
value alarm = false  # someone rang it
value pace = 1.5
value post = (1 2 3)
value word = "hello # there"
value who = none

choose
    knows  # Chase
        walk_to target speed=4 near=1
        do catch_them wait=true
    # after a noise
    clue heard
        walk_to clue speed=pace
        look_around 45 seconds=2
        forget
    if pace >= 2
        log "a \"quoted\" word"
    patrol "The Posts" order=back
# the end
)";

// Walks in a straight line, and remembers what it was asked.
struct Game final : BehaviorHost {
    Scene scene;
    BehaviorSystem trees;
    SenseSystem senses;
    std::map<std::string, std::string> files;
    EntityId guard;
    std::optional<vec3> to;
    float speed = 0.0f;
    int walks = 0;
    bool way = true;
    std::string done; // methods, events and clips, in order

    explicit Game(const std::string& text) {
        guard = scene.create("Guard");
        files["guard.behavior"] = text;
        scene.set(guard, BehaviorTree{.behavior = "guard.behavior"});
        trees.setLoader([this](const std::string& path) { return files.contains(path) ? std::optional(files[path]) : std::nullopt; });
        trees.setSenses(&senses);
    }
    void run(float seconds, float dt = 0.1f) {
        for (int i = 0; i < static_cast<int>(seconds / dt + 0.5f); ++i) {
            if (to) {
                vec3& at = scene.transform(guard).position;
                const vec3 d = *to - at;
                const float far = math::length(d);
                if (far <= speed * dt) at = *to, to.reset();
                else at = at + d * (speed * dt / far);
            }
            senses.update(scene, dt);
            trees.update(scene, dt, *this);
        }
    }
    vec3 at() { return scene.transform(guard).position; }
    BehaviorValue value(const char* name) {
        std::string problem;
        return trees.get(scene, guard, name, problem).value_or(BehaviorValue{});
    }
    void set(const char* name, BehaviorValue v) {
        std::string problem;
        trees.set(scene, guard, name, std::move(v), problem);
        CHECK(problem == "");
    }

    bool walk(EntityId, std::string_view, vec3 where, float s, std::string&) override {
        ++walks;
        if (!way) return false;
        to = where;
        speed = s;
        return true;
    }
    bool walking(EntityId) override { return to.has_value(); }
    void stopWalking(EntityId) override { to.reset(); }
    void play(EntityId, std::string_view clip, float, std::string&) override { done += "~" + std::string(clip); }
    void emit(EntityId, std::string_view event) override { done += "!" + std::string(event); }
    bool call(EntityId, std::string_view method) override {
        done += "." + std::string(method);
        return method != "missing";
    }
    void moved(EntityId) override {}
};

std::vector<std::string> problems(const std::string& text) {
    std::vector<std::string> errors;
    parseBehavior(text, errors);
    return errors;
}

} // namespace

TEST_CASE("Behavior: a file is read, and written the same") {
    std::vector<std::string> errors;
    const Behavior b = parseBehavior(kGuard, errors);
    REQUIRE(errors == std::vector<std::string>{});
    REQUIRE(b.values.size() == 5);
    CHECK(b.values[0].above == "# A guard");
    CHECK(b.values[0].note == "someone rang it");
    CHECK(std::get<double>(b.values[1].value) == 1.5);
    CHECK(std::get<vec3>(b.values[2].value) == vec3{1, 2, 3});
    CHECK(std::get<std::string>(b.values[3].value) == "hello # there");
    REQUIRE(b.nodes.size() == 1);
    REQUIRE(b.nodes[0].children.size() == 4);
    CHECK(b.nodes[0].children[0].note == "Chase");
    CHECK(b.nodes[0].children[1].above == "# after a noise");
    CHECK(b.nodes[0].children[3].args[0] == "The Posts");
    CHECK(b.nodes[0].children[3].args[2] == "back");
    CHECK(b.below == "# the end");
    CHECK(writeBehavior(b) == kGuard);
    // Each kind of step, as it is when it's new, comes back as it was.
    for (const BehaviorKind& k : behaviorKinds()) {
        Behavior one;
        one.nodes.push_back(makeBehaviorNode(k));
        errors.clear();
        CHECK_MESSAGE(parseBehavior(writeBehavior(one), errors) == one, k.name);
    }
}

TEST_CASE("Behavior: what's wrong in a file is said, with its line") {
    CHECK(problems("wait\n    wait") == std::vector<std::string>{"line 2: wait can't have steps under it"});
    CHECK(problems("dance\n    wait\nwait") == std::vector<std::string>{"line 1: there's no step 'dance'"});
    CHECK(problems("wait long").size() == 1);
    CHECK(problems("wait 1 2").size() == 1);
    CHECK(problems("wait 1 for=2").size() == 1);
    CHECK(problems("if alarm\n    wait").size() == 1); // no such value
    CHECK(problems("value target = 1").size() == 1);
    CHECK(problems("value a = 1\nvalue a = 2").size() == 1);
    CHECK(problems("value a = maybe").size() == 1);
    CHECK(problems("choose").size() == 1);
    CHECK(problems("log \"never ends").size() >= 1);
    CHECK(problems("walk_to (1 2").size() >= 1);
    CHECK(problems("together ends=never\n    wait").size() == 1);
    CHECK(problems("do").size() == 1);
    std::string deep;
    for (int i = 0; i < 200; ++i) deep += std::string(static_cast<usize>(i), ' ') + "always\n";
    CHECK(problems(deep).size() >= 1);
    for (usize n = 0; n < std::string_view(kGuard).size(); ++n) problems(std::string(kGuard).substr(0, n)); // cut off anywhere
}

TEST_CASE("Behavior: steps in order, again from the top, and waiting") {
    Game g("emit a\nwait 0.5\nemit b\nwait 0.5");
    g.run(0.3f);
    CHECK(g.done == "!a");
    CHECK(g.trees.step(g.guard) == "wait");
    g.run(0.4f);
    CHECK(g.done == "!a!b");
    g.run(0.6f);
    CHECK(g.done == "!a!b!a");
    g.scene.get<BehaviorTree>(g.guard)->again = false;
    g.run(5.0f);
    CHECK(g.done == "!a!b!a!b");
    CHECK(g.trees.step(g.guard) == "");
}

TEST_CASE("Behavior: a higher step takes over, and the lower one's walk stops") {
    Game g("value alarm = false\nchoose\n    if alarm\n        walk_to (0 0 5) speed=1\n        emit there\n    walk_to (9 0 0) speed=1");
    g.run(1.0f);
    CHECK(g.at().x > 0.5f);
    CHECK(g.at().z == 0.0f);
    g.set("alarm", true);
    g.run(1.0f);
    CHECK(g.walks == 2);
    CHECK(g.at().z > 0.5f);
    g.set("alarm", false); // looked at again each frame: back to the other
    const float z = g.at().z;
    g.run(0.3f);
    CHECK(g.walks == 3);
    CHECK(g.at().z < z + 0.11f); // a frame of the old walk
    g.set("alarm", true);
    g.run(6.0f);
    CHECK(g.done.starts_with("!there"));
}

TEST_CASE("Behavior: what changes how a step ends") {
    SUBCASE("not and always") {
        Game g("value on = false\nnot\n    if on\nalways\n    if on\nemit both\nwait 9");
        g.run(0.2f);
        CHECK(g.done == "!both");
    }
    SUBCASE("limit") {
        Game g("choose\n    limit 0.5\n        wait 9\n    emit late\nwait 9");
        g.run(0.4f);
        CHECK(g.done == "");
        g.run(0.4f);
        CHECK(g.done == "!late");
    }
    SUBCASE("repeat") {
        Game g("repeat 3\n    emit x\nemit y\nwait 9");
        g.run(1.0f);
        CHECK(g.done == "!x!x!x!y");
    }
    SUBCASE("cooldown") {
        Game g("value on = false\nchoose\n    cooldown 1\n        if on\n        emit shot\n    wait 0.1");
        g.run(0.5f);
        g.set("on", true); // it hasn't been done yet, only not possible
        g.run(0.2f);
        CHECK(g.done == "!shot");
        g.run(0.5f);
        CHECK(g.done == "!shot");
        g.run(1.0f);
        CHECK(g.done == "!shot!shot");
    }
    SUBCASE("together") {
        Game g("together\n    wait 0.3\n    walk_to (5 0 0) speed=1\nemit all\nwait 9");
        g.run(1.0f);
        CHECK(g.done == "");
        g.run(6.0f);
        CHECK(g.done == "!all");
        Game f("together ends=first\n    wait 0.3\n    walk_to (5 0 0) speed=1\nemit first\nwait 9");
        f.run(0.5f);
        CHECK(f.done == "!first");
        CHECK_FALSE(f.to);
    }
    SUBCASE("random and chance") {
        Game g("random\n    emit a\n    emit b\nchance 50\n    emit c");
        g.run(20.0f);
        const auto count = [&](char c) { return std::count(g.done.begin(), g.done.end(), c); };
        CHECK(count('a') > 50);
        CHECK(count('b') > 50);
        CHECK(count('c') > 50);
        CHECK(count('c') < 150);
    }
}

TEST_CASE("Behavior: values") {
    Game g("value n = 1\nvalue where = none\nvalue word = \"a\"\nadd n 2\nset where self\nif n > 2\n    if word = \"a\"\n        set word \"b\"\nif where\nif word != \"a\"\nif n = 3\nemit yes\nwait 9");
    CHECK(std::get<double>(g.value("n")) == 1.0); // before its first turn too
    g.run(0.1f);
    CHECK(std::get<double>(g.value("n")) == 3.0);
    CHECK(std::get<EntityId>(g.value("where")) == g.guard);
    CHECK(g.done == "!yes");
    std::string problem;
    CHECK_FALSE(g.trees.get(g.scene, g.guard, "x", problem));
    CHECK(problem == "guard.behavior has no value 'x'");
    g.trees.restart(g.scene, g.guard, problem);
    CHECK(std::get<double>(g.value("n")) == 1.0);
    g.run(0.1f);
    CHECK(g.done == "!yes!yes");
    // The file is saved while it plays: from the top, with the values as they are.
    g.files["guard.behavior"] = "value n = 7\nvalue more = 5\nemit new\nwait 9";
    g.trees.invalidate("guard.behavior");
    g.run(0.1f);
    CHECK(g.done == "!yes!yes!new");
    CHECK(std::get<double>(g.value("n")) == 3.0);
    CHECK(std::get<double>(g.value("more")) == 5.0);
    g.files["guard.behavior"] = "dance"; // broken: it does nothing, rather than half
    g.trees.invalidate("guard.behavior");
    g.run(0.2f);
    CHECK(g.done == "!yes!yes!new");
}

TEST_CASE("Behavior: walking, following, patrolling and looking") {
    SUBCASE("it follows one that moves, and there may be no way") {
        Game g("choose\n    walk_to Cart speed=2 near=1\n    emit stuck\nwait 0.5");
        const EntityId cart = g.scene.create("Cart");
        g.scene.transform(cart).position = {4, 0, 0};
        g.run(1.0f);
        g.scene.transform(cart).position = {4, 0, 6};
        g.run(4.0f);
        CHECK(math::length(g.at() - vec3{4, 0, 6}) <= 1.05f);
        CHECK(g.done == "");
        g.way = false;
        g.scene.transform(cart).position = {40, 0, 0};
        g.run(0.6f);
        CHECK(g.done == "!stuck");
    }
    SUBCASE("patrol") {
        Game g("patrol Posts speed=10\nemit at");
        const EntityId posts = g.scene.create("Posts");
        for (int i = 0; i < 3; ++i) g.scene.transform(g.scene.create("Post", posts)).position = {static_cast<float>(i) * 3.0f, 0, 3};
        std::string order;
        usize told = 0;
        for (int i = 0; i < 60; ++i) {
            g.run(0.1f);
            if (g.done.size() > told) order += static_cast<char>('0' + static_cast<int>(g.at().x / 3.0f + 0.5f)), told = g.done.size();
        }
        CHECK(order.starts_with("012012"));
        for (const bool byName : {false, true}) { // from a value: the object, or its name
            Game v("value round = none\npatrol round speed=10\nemit at");
            const EntityId points = v.scene.create("Its Posts");
            v.scene.transform(v.scene.create("Post", points)).position = {4, 0, 0};
            v.set("round", byName ? BehaviorValue(std::string("Its Posts")) : BehaviorValue(points));
            v.run(0.8f);
            CHECK(v.done.starts_with("!at"));
        }
    }
    SUBCASE("look_at turns it, no faster than it may") {
        Game g("look_at Cart turn=90\nemit seen\nwait 9");
        g.scene.transform(g.scene.create("Cart")).position = {5, 0, 0}; // to its right: 90 degrees
        g.run(0.5f);
        CHECK(g.done == "");
        g.run(0.7f);
        CHECK(g.done == "!seen");
        CHECK(math::length(math::rotate(g.scene.transform(g.guard).rotation, vec3{0, 0, -1}) - vec3{1, 0, 0}) < 0.02f);
    }
    SUBCASE("look_around ends as it began") {
        Game g("look_around 60 seconds=1\nemit done\nwait 9");
        g.run(0.3f);
        CHECK(math::rotate(g.scene.transform(g.guard).rotation, vec3{0, 0, -1}).x < -0.5f); // left first
        g.run(0.9f);
        CHECK(g.done == "!done");
        CHECK(std::abs(math::rotate(g.scene.transform(g.guard).rotation, vec3{0, 0, -1}).x) < 0.01f);
    }
}

TEST_CASE("Behavior: with senses: a noise, then someone") {
    Game g("choose\n    knows  # Chase\n        walk_to target speed=2\n        emit caught\n        forget\n    clue\n        walk_to clue speed=2\n        forget\n        emit nothing\n    wait 1");
    g.scene.set(g.guard, SensesComponent{.noticeAfter = 0.0f});
    const EntityId thief = g.scene.create("Thief");
    g.scene.info(thief).tag = "Player";
    g.scene.transform(thief).position = {0, 1.6f, 90};
    g.run(0.5f);
    g.senses.noise(g.scene, {3, 0, 0}, 10.0f, kNoEntity);
    g.run(2.0f);
    CHECK(g.done == "!nothing");
    g.scene.transform(thief).position = {3, 1.6f, -4};
    g.run(0.2f);
    CHECK(g.trees.step(g.guard) == "walk_to");
    g.run(3.0f);
    CHECK(g.done.starts_with("!nothing!caught"));
    const auto shown = g.trees.shown(g.guard);
    REQUIRE(shown.size() == 10);
    CHECK(shown[0].ago < 1.0f);
}

TEST_CASE("Behavior: scripts do steps, and stop it") {
    Game g("do a\ndo b wait=true  # Working\ndo missing\nemit never");
    g.run(0.5f);
    CHECK(g.done == ".a.b");
    CHECK(g.trees.step(g.guard) == "Working");
    CHECK(g.trees.finish(g.guard, true));
    g.run(0.1f);
    CHECK(g.done == ".a.b.missing");
    CHECK_FALSE(g.trees.finish(g.guard, true)); // none waits
    std::string problem;
    g.trees.stop(g.scene, g.guard, problem);
    g.run(1.0f);
    CHECK(g.done == ".a.b.missing");
    g.trees.restart(g.scene, g.guard, problem);
    g.run(0.1f);
    CHECK(g.done == ".a.b.missing.a.b");
}

TEST_CASE("Behavior: from Lua, in a game") {
    Scene s;
    const EntityId guard = s.create("Guard");
    s.set(guard, BehaviorTree{.behavior = "Guard.behavior"});
    ScriptEntry entry;
    entry.id = Guid::generate();
    entry.path = "Guard.lua";
    s.set(guard, Scripts{{entry}});
    const std::map<std::string, std::string> files{
        {"Guard.behavior", "value strength = 3\nvalue goal = none\nvalue name = \"Bo\"\ndo greet\ndo work wait=true\nemit worked\ndo go"},
        {"Guard.lua", "log_ = ''\nfunction on_start(self) ai.set(self, 'goal', self) end\nfunction greet(self) log_ ..= 'hi ' .. ai.get(self, 'name') end\n"
                      "function work(self) timer.after(0.25, function() ai.finish(self) end) end\nfunction go(self) log_ ..= ' go' ai.stop(self) end\n"}};
    scripting::ScriptSystem scripts;
    scene::Simulation none;
    scripts.init(s, &none, nullptr, [&](const std::string& path) { return files.contains(path) ? std::optional(files.at(path)) : std::nullopt; });
    scripts.startScripts();
    const auto run = [&](const char* code) {
        const auto r = scripts.execute(code);
        return r.ok ? std::string() : r.text;
    };
    CHECK(run("guard = scene.find('Guard') events.on('worked', function(who) worked = who.name end)") == "");
    scripts.runFrame(0.1f, none);
    CHECK(run("assert(ai.step(guard) == 'work', ai.step(guard)) assert(ai.get(guard, 'goal') == guard and ai.get(guard, 'strength') == 3 and worked == nil)") == "");
    for (int i = 0; i < 4; ++i) scripts.runFrame(0.1f, none);
    CHECK(run("assert(worked == 'Guard') assert(ai.step(guard) == '')") == "");
    CHECK(scripts.scriptVariableJson(guard, "log_").text == "\"hi Bo go\"");
    CHECK(run("ai.set(guard, 'goal', vec(1, 2, 3)) assert(ai.get(guard, 'goal') == vec(1, 2, 3)) ai.set(guard, 'goal', nil) assert(ai.get(guard, 'goal') == nil)") == "");
    CHECK_FALSE(scripts.execute("ai.set(guard, 'nothing', 1)").ok);
    CHECK_FALSE(scripts.execute("ai.set(guard, 'goal', {})").ok);
    CHECK_FALSE(scripts.execute("ai.get(scene.create('Other'), 'goal')").ok);
    scripts.shutdown();
}
