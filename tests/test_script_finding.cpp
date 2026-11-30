// Scripts finding, adding and removing each other in Lua (D-097, polish 2.6). The C# and C++ cases are in
// tests/dotnet and tests/modules.
#include <ayana/core/Log.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {

constexpr float kFrame = 1.0f / 60.0f;

struct Run {
    Scene scene;
    PhysicsSystem2D physics;
    scripting::ScriptSystem lua;
    std::shared_ptr<LogRingBuffer> ring = std::make_shared<LogRingBuffer>(4096);
    u64 seen = 0;
    std::map<std::string, std::string> files;

    Run() {
        registerReflection();
        Logger::get().addSink(ring);
        files["Scripts/health.lua"] = R"(
            hp = 100
            local name
            local function say(what) print("@ " .. name .. " health " .. what) end
            function damage(amount) hp = hp - amount return hp end
            function on_enable(self) name = self.name say("enable") end
            function on_start() say("start") end
            function on_update() say("update") end
            function on_disable() say("disable") end
            function on_destroy() say("destroy") end
        )";
    }
    ~Run() { Logger::get().removeSink(ring.get()); }
    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;

    EntityId add(const char* name, std::initializer_list<const char*> scripts = {}, bool active = true) {
        const EntityId id = scene.create(name);
        scene.info(id).active = active;
        for (const char* path : scripts) addScript(scene, id, ScriptLanguage::Lua, path);
        return id;
    }
    void init() {
        physics.start(scene);
        lua.init(scene, &physics, nullptr, [this](const std::string& path) -> std::optional<std::string> {
            const auto it = files.find(path);
            if (it == files.end()) return std::nullopt;
            return it->second;
        });
    }
    void play() {
        init();
        lua.startScripts();
    }
    // What the scripts said ("@ ...") since last time, joined by ", ".
    std::string said() {
        std::vector<LogEntry> entries;
        seen = ring->copySince(seen, entries);
        std::string out;
        for (const LogEntry& e : entries) {
            const auto at = e.message.find("@ ");
            if (at != std::string::npos) out += (out.empty() ? "" : ", ") + e.message.substr(at + 2);
        }
        return out;
    }
    std::string frame() {
        lua.runFrame(kFrame, physics);
        return said();
    }
    std::string eval(const std::string& expression) {
        const auto r = lua.execute(expression);
        REQUIRE_MESSAGE(r.ok, r.text);
        return r.text;
    }
    std::string error(const std::string& source) {
        const auto r = lua.execute(source);
        CHECK_FALSE(r.ok);
        return r.text;
    }
    int logged(const std::string& text) {
        std::vector<LogEntry> entries;
        ring->copySince(0, entries);
        int n = 0;
        for (const LogEntry& e : entries) n += e.message.find(text) != std::string::npos;
        return n;
    }
};

} // namespace

TEST_CASE("scripts: Lua finds another script by name or path and uses its variables and functions") {
    Run r;
    r.files["Scripts/enemy.lua"] = R"(
        function on_start(self)
            local player = scene.find("Player")
            local health = player:script("health")
            print("@ hp " .. health.damage(30) .. " " .. tostring(health == player:script("Scripts/health.lua")))
            health.hp = health.hp + 5
        end
    )";
    // The finder is first in the Hierarchy: the other script exists already, though it hasn't started.
    r.add("Enemy", {"Scripts/enemy.lua"});
    const EntityId player = r.add("Player", {"Scripts/health.lua", "Scripts/health.lua"});
    r.play();
    CHECK(r.said() == "Player health enable, Player health enable, hp 70 true, Player health start, "
                      "Player health start");
    CHECK(r.eval("scene.find('Player'):script('health').hp") == "75"); // the first of the two
    CHECK(r.eval("scene.find('Player'):script('mana')") == "nil");
    CHECK(r.eval("scene.find('Enemy'):script('health')") == "nil");
    CHECK(r.lua.instanceCount() == 3);

    // Not a variable of the caller, and the caller's aren't the script's.
    CHECK(r.eval("scene.find('Enemy'):script('enemy').hp") == "nil");

    // A hot reload re-runs the file in the same place: a reference held by another script stays good.
    r.eval("kept = scene.find('Player'):script('health')");
    r.files["Scripts/health.lua"] = "hp = hp or 100 function damage(n) hp = hp - 2 * n return hp end";
    r.lua.reload("Scripts/health.lua");
    CHECK(r.eval("kept.damage(5)") == "65");
    (void)player;
}

TEST_CASE("scripts: a script on an inactive object can be found; it starts when the object does") {
    Run r;
    const EntityId sleeper = r.add("Sleeper", {"Scripts/health.lua"}, false);
    r.play();
    CHECK(r.said().empty());
    CHECK(r.lua.instanceCount() == 0);
    CHECK(r.eval("scene.find('Sleeper'):script('health').damage(10)") == "90");
    CHECK(r.lua.instanceCount() == 1);
    CHECK(r.frame().empty()); // found, not switched on
    r.scene.info(sleeper).active = true;
    CHECK(r.frame() == "Sleeper health enable, Sleeper health start, Sleeper health update");
    CHECK(r.eval("scene.find('Sleeper'):script('health').hp") == "90"); // the same one all along
    // Destroyed without ever having been on: no callbacks.
    r.add("Never", {"Scripts/health.lua"}, false);
    r.eval("scene.find('Never'):script('health') scene.find('Never'):destroy()");
    CHECK(r.said().empty());
}

TEST_CASE("scripts: add_script starts at once and returns the script") {
    Run r;
    r.add("A");
    r.play();
    CHECK(r.eval("scene.find('A'):add_script('Scripts/health.lua').hp") == "100");
    CHECK(r.said() == "A health enable, A health start");
    CHECK(r.frame() == "A health update");
    // Added to an inactive object: it waits for the object.
    const EntityId off = r.add("Off", {}, false);
    CHECK(r.eval("scene.find('Off'):add_script('Scripts/health.lua').hp") == "100");
    CHECK(r.frame() == "A health update");
    r.scene.info(off).active = true;
    CHECK(r.frame() == "Off health enable, Off health start, A health update, Off health update");

    CHECK(r.error("scene.find('A'):add_script('Scripts/nope.lua')").find("not found") != std::string::npos);
    CHECK(r.scene.get<Scripts>(r.scene.find(r.scene.guid(off)))->entries.size() == 1);
    // One that doesn't compile stays on the list (fix the file and it reloads) but isn't handed out.
    r.files["Scripts/broken.lua"] = "function on_start( end";
    CHECK(r.eval("scene.find('Off'):add_script('Scripts/broken.lua')") == "nil");
    CHECK(r.scene.get<Scripts>(off)->entries.size() == 2);
}

TEST_CASE("scripts: remove_script switches it off at once; a script can remove itself") {
    Run r;
    r.files["Scripts/once.lua"] = R"(
        function on_update(self)
            print("@ once " .. tostring(self:remove_script("once")))
            print("@ once again " .. tostring(self:remove_script("once")) .. ", still running")
        end
        function on_disable() print("@ once disable") end
        function on_destroy() print("@ once destroy") end
    )";
    const EntityId a = r.add("A", {"Scripts/once.lua", "Scripts/health.lua"});
    r.play();
    r.said();
    CHECK(r.frame() == "once disable, once true, once again false, still running, A health update, once destroy");
    CHECK(r.frame() == "A health update");
    CHECK(r.scene.get<Scripts>(a)->entries.size() == 1);

    // By the script itself; the next one in the same frame doesn't run any more.
    r.files["Scripts/remover.lua"] = R"(
        function on_update(self)
            local h = self:script("health")
            if h then print("@ removed " .. tostring(self:remove_script(h))) end
        end
    )";
    addScript(r.scene, a, ScriptLanguage::Lua, "Scripts/remover.lua");
    CHECK(moveScript(*r.scene.get<Scripts>(a), r.scene.get<Scripts>(a)->entries.back().id, 0));
    CHECK(r.frame() == "A health disable, removed true, A health destroy");
    CHECK(r.eval("scene.find('A'):remove_script('health')") == "false");
    CHECK(r.eval("scene.find('A'):remove_script({})") == "false");

    // One that was never made (inactive object) just leaves the list.
    const EntityId off = r.add("Off", {"Scripts/health.lua"}, false);
    CHECK(r.eval("scene.find('Off'):remove_script('health')") == "true");
    CHECK_FALSE(r.scene.has<Scripts>(off));
    CHECK(r.said().empty());
}

TEST_CASE("scripts: removing and adding again in one frame; destroying after removing") {
    Run r;
    r.add("A", {"Scripts/health.lua"});
    r.play();
    r.said();
    r.eval("local a = scene.find('A') a:remove_script('health') a:add_script('Scripts/health.lua')");
    // The old one is switched off at once and destroyed when the code that removed it is done.
    CHECK(r.said() == "A health disable, A health enable, A health start, A health destroy");
    CHECK(r.frame() == "A health update");
    r.eval("local a = scene.find('A') a:remove_script('health') a:destroy()");
    CHECK(r.said() == "A health disable, A health destroy");
    CHECK(r.frame().empty());
    CHECK(r.lua.instanceCount() == 0);
}

TEST_CASE("scripts: a script that adds itself as it starts is stopped, not a crash") {
    Run r;
    r.files["Scripts/bomb.lua"] = "function on_start(self) self:add_script('Scripts/bomb.lua') end";
    r.files["Scripts/early.lua"] = "local x = 1 print('@ loaded')\n";
    r.add("A", {"Scripts/bomb.lua"});
    r.play();
    CHECK(r.logged("add_script: stopped after 32 add_script calls inside one another") == 1);
    CHECK(r.lua.instanceCount() <= 33);
    r.frame();
}

TEST_CASE("scripts: Lua sees only Lua scripts; outside Play add_script only fills the list") {
    Run r;
    const EntityId a = r.add("A");
    addScript(r.scene, a, ScriptLanguage::CSharp, "health");
    addScript(r.scene, a, ScriptLanguage::Cpp, "health");
    r.init(); // the editor's Console: no startScripts
    CHECK(r.eval("scene.find('A'):script('health')") == "nil");
    CHECK(r.eval("scene.find('A'):add_script('Scripts/health.lua')") == "nil");
    CHECK(r.eval("scene.find('A'):script('health')") == "nil");
    CHECK(r.scene.get<Scripts>(a)->entries.size() == 3);
    CHECK(r.eval("scene.find('A'):remove_script('health')") == "true"); // the Lua one
    CHECK(r.scene.get<Scripts>(a)->entries.size() == 2);
    CHECK(r.said().empty()); // nothing ran
}

TEST_CASE("scripts: looking one up while a file loads doesn't move it out of its place") {
    Run r;
    // The top level runs while the scripts are still being made: B's doesn't exist yet.
    r.files["Scripts/eager.lua"] = R"(
        local later = scene.find("B"):script("health")
        function on_enable() print("@ eager enable " .. tostring(later ~= nil)) end
        function on_start() print("@ eager start") end
        function on_update() print("@ eager update") end
    )";
    r.add("A", {"Scripts/eager.lua"});
    r.add("B", {"Scripts/health.lua"});
    r.add("C", {"Scripts/health.lua"});
    r.play();
    CHECK(r.said() == "eager enable true, B health enable, C health enable, eager start, B health start, "
                      "C health start");
    CHECK(r.frame() == "eager update, B health update, C health update");
}
