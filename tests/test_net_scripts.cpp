#include <ayana/assets/Project.h>
#include <ayana/net/Session.h>
#include <ayana/platform/InputState.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <utility>

// A multiplayer game in scripts (TODO 7.1 d, D-401): the same Lua on every computer, over a real connection on this one.

using namespace ayana;
using namespace ayana::scene;

namespace {

constexpr float kStep = 1.0f / 60.0f;

constexpr const char* kGame = R"(
joined, left, ended, ready = 0, 0, "", 0
heard, from, seen = "", 0, nil
function on_start(self)
    events.on("net_ready", function(me)
        ready = me
        if net.is_host() then for i = 1, net.player_count() do make(net.player_at(i)) end end
    end)
    events.on("net_player_joined", function(p) joined = p if net.is_host() then make(p) end end)
    events.on("net_player_left", function(p) left, leftName = p, net.player_name(p) end)
    events.on("net_ended", function(why) ended = why end)
    events.on("net:hello", function(v)
        heard, from = v, net.sender()
        if net.is_host() and from ~= 1 then net.send_to(from, "answer", "hi " .. net.player_name(from)) end
    end)
    events.on("net:answer", function(v) heard, from = v, net.sender() end)
    events.on("net:look", function(e) seen = e end)
end
function make(p)
    local h = scene.instantiate("Hero.prefab", vec(p * 3, 0, 0))
    net.set_owner(h, p)
    net.set(h, "health", 100)
    net.set(h, "name", net.player_name(p))
end
)";

constexpr const char* kHero = R"(
jumps, fixed_jumps, turn = 0, 0, 0
function on_update(self, dt)
    if input.action_pressed("jump") then jumps = jumps + 1 end
end
function on_fixed_update(self, dt)
    local m = input.action_axis("move")
    self.CharacterController2D.velocity = vec(m * 4, 0, 0)
    if input.action_pressed("jump") then fixed_jumps = fixed_jumps + 1 end
    turn = net.input(self, "turn", -1)
    if net.is_host() and input.pressed("k") then net.set(self, "health", net.get(self, "health") - 10) end
end
)";

Scene arena(const char* name) {
    Scene s(name);
    const EntityId e = s.create("Game");
    addScript(s, e, ScriptLanguage::Lua, "game.lua");
    return s;
}
Scene heroPrefab() {
    Scene s("Hero");
    const EntityId e = s.create("Hero");
    s.set<NetworkObject>(e);
    s.set<Collider2D>(e, {});
    s.set<RigidBody2D>(e);
    s.set<CharacterController2D>(e);
    addScript(s, e, ScriptLanguage::Lua, "hero.lua");
    return s;
}

struct Computer {
    std::map<std::string, Scene> library;
    Scene scene;
    PhysicsSystem2D physics;
    platform::InputState input;
    scripting::ScriptSystem scripts;
    assets::Project project;
    bool restart = false;

    explicit Computer(const char* game = "Duel", scripting::ScriptSystem::OnlineStart start = {}) {
        library["Main.scene"] = arena("Main");
        library["Two.scene"] = arena("Two");
        library["Two.scene"].create("OnlyInTwo");
        library["Hero.prefab"] = heroPrefab();
        project.name = game;
        project.inputActions = {{"move", "axis", {"a/d"}}, {"jump", "button", {"space"}}};
        begin(std::move(start));
    }
    void begin(scripting::ScriptSystem::OnlineStart start = {}) {
        scene = library.at("Main.scene");
        physics.start(scene);
        scripts.init(scene, &physics, &input, [](const std::string& path) -> std::optional<std::string> { return path == "game.lua" ? kGame : kHero; });
        scripts.setRestartHandler([this] { restart = true; });
        scripts.setInputActions(&project);
        scripts.setSceneLoader(
            [this](const std::string& path, std::string& error) -> std::optional<Scene> {
                if (const auto it = library.find(path); it != library.end()) return it->second;
                error = "not found";
                return std::nullopt;
            },
            "Main.scene");
        scripts.setOnlineStart(std::move(start));
        scripts.startScripts();
    }
    void key(platform::Key k, bool down) {
        platform::Event e;
        e.type = down ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        e.key = k;
        input.handle(e);
    }
    void frame() {
        scripts.runFrame(kStep, physics);
        input.beginFrame();
        if (std::exchange(restart, false)) {
            scripts.shutdown(true);
            physics.stop(scene);
            begin();
        }
    }
    std::string run(const std::string& code) {
        const auto r = scripts.execute(code);
        return r.ok ? r.text : "error: " + r.text;
    }
    // A variable of a script on the object.
    std::string var(const char* object, const char* name) {
        return run(std::string("scene.find('") + object + "'):script('" + (std::string(object) == "Game" ? "game" : "hero") + "')." + name);
    }
    // The hero of a player: a Lua expression.
    static std::string heroOf(int player) {
        return "(function() for _, h in scene.find_with('NetworkObject') do if net.owner(h) == " + std::to_string(player) + " then return h end end end)()";
    }
    double number(const std::string& code) { return std::atof(run(code).c_str()); }
};

bool until(std::initializer_list<Computer*> all, const std::function<bool()>& done, double seconds = 5.0) {
    const auto start = std::chrono::steady_clock::now();
    auto next = start;
    while (!done()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::duration<double>(seconds)) return false;
        for (Computer* c : all) c->frame();
        next = std::max(next + std::chrono::microseconds(16667), std::chrono::steady_clock::now()); // never several at once to catch up
        std::this_thread::sleep_until(next);
    }
    return true;
}
// So many seconds of the game, in frames: on a busy computer they take longer.
void play(std::initializer_list<Computer*> all, double seconds) {
    until(all, [left = static_cast<int>(seconds * 60.0)]() mutable { return left-- == 0; }, seconds * 10.0 + 10.0);
}

} // namespace

TEST_CASE("net in Lua: a game for one is a game of the host's own (D-401)") {
    Computer c;
    c.frame();
    CHECK(c.run("net.online()") == "false");
    CHECK(c.run("net.is_host()") == "true");
    CHECK(c.run("net.player()") == "1");
    CHECK(c.run("net.player_count()") == "1");
    CHECK(c.run("net.player_at(1)") == "1");
    CHECK(c.run("net.player_at(2)") == "0");
    CHECK(c.run("net.sender()") == "0");
    // The same code runs: values, messages, input.
    c.run("scene.find('Game'):script('game').make(1)");
    CHECK(c.run("net.get(scene.find('Hero'), 'health')") == "100");
    CHECK(c.run("net.get(scene.find('Hero'), 'mana', 7)") == "7");
    CHECK(c.run("net.get(scene.find('Hero'), 'mana')") == "nil");
    c.run("net.set(scene.find('Hero'), 'at', vec(1, 2, 3)) net.set(scene.find('Hero'), 'ready', true) net.set(scene.find('Hero'), 'health', nil)");
    CHECK(c.run("net.get(scene.find('Hero'), 'at').y") == "2");
    CHECK(c.run("net.get(scene.find('Hero'), 'ready')") == "true");
    CHECK(c.run("net.get(scene.find('Hero'), 'health')") == "nil");
    c.run("net.send('hello', 'me')");
    CHECK(c.var("Game", "heard") == "me");
    CHECK(c.var("Game", "from") == "1");
    CHECK(c.run("net.mine(scene.find('Hero'))") == "true");
    c.run("net.set_input('turn', 0.5)");
    c.frame();
    CHECK(c.var("Hero", "turn") == "0.5");
    // Mistakes are said, not swallowed.
    CHECK(c.run("net.set(scene.find('Game'), 'x', 1)").starts_with("error:")); // no Network Object
    CHECK(c.run("net.set(scene.find('Hero'), 'x', {})").starts_with("error:"));
    CHECK(c.run("net.set(scene.find('Hero'), '', 1)").starts_with("error:"));
    CHECK(c.run("net.set(scene.find('Hero'), 'x', 0/0)").starts_with("error:"));
    CHECK(c.run("net.set_input('x', 'text')").starts_with("error:"));
    CHECK(c.run("net.host(4, 99999)").starts_with("error:"));
    // The Console, outside Play, has no session.
    Scene s;
    scripting::ScriptSystem console;
    console.init(s, nullptr, nullptr, [](const std::string&) { return std::optional<std::string>(); });
    CHECK_FALSE(console.execute("net.host()").ok);
    CHECK(console.execute("net.is_host()").text == "true");
}

TEST_CASE("net in Lua: two computers, one game (D-401)") {
    Computer host, ann;
    REQUIRE(host.run("net.host(4, 0, 'pw', 'Hana')") == "true");
    host.frame();
    CHECK(host.var("Game", "ready") == "1");
    const std::string port = host.run("net.port()");
    REQUIRE(std::atoi(port.c_str()) > 0);
    if (const std::string address = host.run("net.address()"); !address.empty()) { // a computer without a network has none
        CHECK(std::count(address.begin(), address.end(), '.') == 3);
        CHECK_FALSE(address.starts_with("127."));
    }
    CHECK(ann.run("net.join('127.0.0.1:" + port + "', 'pw', 'Ann')") == "true");
    REQUIRE(until({&host, &ann}, [&] { return ann.number("#scene.find_with('NetworkObject')") == 2.0; }));
    CHECK(ann.var("Game", "ready") == "2");
    CHECK(host.var("Game", "joined") == "2");
    CHECK(ann.run("net.is_host()") == "false");
    CHECK(ann.run("net.player()") == "2");
    CHECK(ann.run("net.player_count()") == "2");
    CHECK(ann.run("net.player_name(1)") == "Hana");
    CHECK(ann.number("net.ping()") >= 0.0);
    CHECK(ann.scene.all().size() == 3); // the Game object and two heroes, not twice
    CHECK(ann.run("net.get(" + Computer::heroOf(2) + ", 'name')") == "Ann");
    CHECK(ann.run("net.mine(" + Computer::heroOf(2) + ")") == "true");
    CHECK(ann.run("net.mine(" + Computer::heroOf(1) + ")") == "false");

    // Each moves their own, and only that.
    const std::string hers = Computer::heroOf(2) + ".position.x", his = Computer::heroOf(1) + ".position.x";
    const double before = host.number(hers), still = host.number(his);
    ann.key(platform::Key::D, true);
    play({&host, &ann}, 0.6);
    ann.key(platform::Key::D, false);
    play({&host, &ann}, 0.4);
    CHECK(host.number(hers) > before + 1.5);
    CHECK(std::abs(host.number(hers) - ann.number(hers)) < 0.05);
    CHECK(std::abs(host.number(his) - still) < 0.01);

    // One press is one press, at the host as well, in both kinds of update.
    ann.key(platform::Key::Space, true);
    ann.frame();
    host.frame();
    ann.key(platform::Key::Space, false);
    play({&host, &ann}, 0.3);
    const std::string script = Computer::heroOf(2) + ":script('hero').";
    CHECK(host.run(script + "fixed_jumps") == "1");
    CHECK(ann.run(script + "fixed_jumps") == "1");
    CHECK(host.run(script + "jumps") == "1");
    CHECK(ann.run(script + "jumps") == "1");
    CHECK(host.run(Computer::heroOf(1) + ":script('hero').jumps") == "0");

    // Values are the host's; what a player asks for goes through their input or a message.
    ann.run("net.set(" + Computer::heroOf(2) + ", 'health', 999)");
    ann.key(platform::Key::K, true);
    play({&host, &ann}, 0.3);
    ann.key(platform::Key::K, false);
    CHECK(host.run("net.get(" + Computer::heroOf(2) + ", 'health')") == "90");
    CHECK(ann.run("net.get(" + Computer::heroOf(2) + ", 'health')") == "90");
    ann.run("net.set_input('turn', vec(1, 2, 3))");
    play({&host, &ann}, 0.3);
    CHECK(host.run(script + "turn.z") == "3");
    CHECK(ann.run(script + "turn.z") == "3");

    ann.run("net.send('hello', 'it is me')");
    REQUIRE(until({&host, &ann}, [&] { return ann.var("Game", "heard") == "hi Ann"; }));
    CHECK(host.var("Game", "heard") == "it is me");
    CHECK(host.var("Game", "from") == "2");
    CHECK(ann.var("Game", "from") == "1");
    host.run("net.send_all('look', " + Computer::heroOf(1) + ")"); // an object arrives as the same one there
    REQUIRE(until({&host, &ann}, [&] { return ann.var("Game", "seen ~= nil") == "true"; }));
    CHECK(ann.run("net.owner(scene.find('Game'):script('game').seen)") == "1");
    CHECK(host.var("Game", "seen ~= nil") == "true");

    // What only the host does.
    CHECK(ann.run("scene.instantiate('Hero.prefab')").starts_with("error:"));
    CHECK(ann.run("scene.load('Two.scene')").starts_with("error:"));
    CHECK(ann.run("net.send_all('hello', 1)").starts_with("error:"));
    ann.run(Computer::heroOf(1) + ":destroy()");
    play({&host, &ann}, 0.1);
    CHECK(ann.run("#scene.find_with('NetworkObject')") == "2");

    // Another scene, for everyone; then a restart, which isn't leaving.
    host.run("scene.load('Two.scene')");
    REQUIRE(until({&host, &ann}, [&] { return ann.run("scene.find('OnlyInTwo') ~= nil") == "true" && ann.run("net.online()") == "true"; }));
    CHECK(ann.scripts.currentScene() == "Two.scene");
    REQUIRE(until({&host, &ann}, [&] { return ann.run("#scene.find_with('NetworkObject')") == "2"; })); // its scripts heard net_ready too
    CHECK(ann.var("Game", "ready") == "2");
    host.run("game.restart()");
    REQUIRE(until({&host, &ann}, [&] { return ann.scripts.currentScene() == "Main.scene" && ann.run("net.online()") == "true"; }));
    CHECK(host.run("net.player_count()") == "2");
    REQUIRE(until({&host, &ann}, [&] { return ann.run("#scene.find_with('NetworkObject')") == "2"; }));

    // The host goes: the other hears why, and can go on alone.
    host.scripts.shutdown();
    REQUIRE(until({&ann}, [&] { return ann.var("Game", "ended") != ""; }));
    CHECK(ann.run("net.problem()") == ann.var("Game", "ended"));
    CHECK(ann.run("net.is_host()") == "true");
    CHECK(ann.run("net.player_count()") == "1");
}

TEST_CASE("net in Lua: a wrong password, another game, a kick, and a start without a menu (D-401)") {
    using Start = scripting::ScriptSystem::OnlineStart;
    Computer host("Duel", {.kind = Start::Kind::Server, .port = 0, .password = "pw"});
    const std::string port = host.run("net.port()");
    REQUIRE(std::atoi(port.c_str()) > 0);
    CHECK(host.run("net.player()") == "0"); // nobody plays here
    CHECK(host.run("net.player_count()") == "0");
    CHECK(host.run("net.is_host()") == "true");
    Computer wrong("Duel", {.kind = Start::Kind::Join, .address = "127.0.0.1:" + port, .password = "no"});
    REQUIRE(until({&host, &wrong}, [&] { return wrong.var("Game", "ended") != ""; }));
    CHECK(wrong.var("Game", "ended").find("password") != std::string::npos);
    Computer other("Golf", {.kind = Start::Kind::Join, .address = "127.0.0.1:" + port, .password = "pw"});
    REQUIRE(until({&host, &other}, [&] { return other.var("Game", "ended") != ""; }));
    Computer ann("Duel", {.kind = Start::Kind::Join, .address = "127.0.0.1:" + port, .name = "Ann", .password = "pw"});
    REQUIRE(until({&host, &ann}, [&] { return ann.var("Game", "ready") != "0"; }));
    const std::string me = ann.run("net.player()");
    const auto status = host.scripts.onlineStatus();
    CHECK(status.hosting);
    REQUIRE(status.players.size() == 1);
    CHECK(status.players[0].name == "Ann");
    host.run("net.kick(" + me + ", 'Too good')");
    REQUIRE(until({&host, &ann}, [&] { return ann.var("Game", "ended") != ""; }));
    CHECK(ann.var("Game", "ended").find("Too good") != std::string::npos);
    CHECK(ann.run("net.join('')") == "false");
    CHECK(ann.run("net.problem()") != "");
}
