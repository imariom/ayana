#include <ayana/audio/AudioEngine.h>
#include <ayana/core/LoadTime.h>
#include <ayana/core/Log.h>
#include <ayana/platform/Event.h>
#include <ayana/platform/InputActions.h>
#include <ayana/platform/InputState.h>
#include <ayana/scripting/Api.h>
#include <ayana/scene/FarCells.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Animation2D.h>
#include <ayana/scene/Localization.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/SaveData.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>
#include <string>
#include <thread>

using namespace ayana;
using namespace ayana::scene;

namespace {

// Scripts served from memory instead of the Assets folder.
struct Files {
    std::map<std::string, std::string> files;
    scripting::ScriptSystem::SourceLoader loader() {
        return [this](const std::string& path) -> std::optional<std::string> {
            const auto it = files.find(path);
            if (it == files.end()) return std::nullopt;
            return it->second;
        };
    }
};

EntityId scripted(Scene& s, const char* name, const char* path) {
    const EntityId id = s.create(name);
    addScript(s, id, ScriptLanguage::Lua, path);
    return id;
}

} // namespace

TEST_CASE("console evaluates expressions and statements") {
    Scene s;
    const EntityId cube = s.create("Cube");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    CHECK(lua.execute("1 + 2").text == "3");
    CHECK(lua.execute("x = 40").ok);
    CHECK(lua.execute("x + 2").text == "42"); // console globals persist
    CHECK(lua.execute("scene.find('Cube').name").text == "Cube");
    CHECK(lua.execute("scene.find('Nope')").text == "nil");
    lua.execute("scene.find('Cube').position = vec(1, 2, 3)");
    CHECK(s.transform(cube).position.y == doctest::Approx(2.0f));
    const auto err = lua.execute("scene.find('Cube').missing");
    CHECK_FALSE(err.ok);
    CHECK(err.text.find("no member 'missing'") != std::string::npos);
    CHECK_FALSE(lua.execute("math.pi = 1").ok); // engine libraries are read-only
    CHECK_FALSE(lua.execute("input.down = nil").ok);
}

TEST_CASE("on_start / on_update run per entity with their own globals") {
    Files fs;
    fs.files["mover.lua"] = R"(
        speed = 2
        function on_start(self) self.position = vec(0, 0, 0) end
        function on_update(self, dt) self.position = self.position + vec(speed * dt, 0, 0) end
    )";
    Scene s;
    const EntityId a = scripted(s, "A", "mover.lua");
    const EntityId b = scripted(s, "B", "mover.lua");
    s.transform(b).position = {5, 5, 5};
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    CHECK(lua.instanceCount() == 2);
    lua.update(0.5f);
    CHECK(s.transform(a).position.x == doctest::Approx(1.0f));
    CHECK(s.transform(b).position.y == doctest::Approx(0.0f));

    SUBCASE("hot reload replaces functions and keeps state") {
        fs.files["mover.lua"] = R"(
            function on_update(self, dt) self.position = self.position + vec(0, speed * dt, 0) end
        )";
        lua.reload("mover.lua");
        lua.update(0.5f);
        CHECK(s.transform(a).position.x == doctest::Approx(1.0f));
        CHECK(s.transform(a).position.y == doctest::Approx(1.0f)); // `speed` survived the reload
    }
}

TEST_CASE("a failing script is paused until its file changes") {
    Files fs;
    fs.files["bad.lua"] = "count = 0\nfunction on_update(self) count = count + 1; error('boom') end";
    Scene s;
    const EntityId bad = scripted(s, "A", "bad.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    lua.update(0.1f);
    lua.update(0.1f); // paused: no second call
    fs.files["bad.lua"] = "function on_update(self) self.name = 'fixed ' .. count end";
    lua.reload("bad.lua");
    lua.update(0.1f);
    CHECK(s.info(bad).name == "fixed 1");
}

TEST_CASE("script errors are logged with their file and line (structured diagnostics)") {
    auto ring = std::make_shared<LogRingBuffer>(64);
    Logger::get().addSink(ring);
    Files fs;
    fs.files["Scripts/bad.lua"] = "local n = 0\nfunction on_update(self)\n  n = n + nil\nend";
    fs.files["Scripts/broken.lua"] = "function on_start(self)\n  if then\nend";
    Scene s;
    scripted(s, "A", "Scripts/bad.lua");
    scripted(s, "B", "Scripts/broken.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    lua.update(0.1f);
    std::vector<LogEntry> got;
    ring->copySince(0, got);
    Logger::get().removeSink(ring.get());
    const LogEntry* runtime = nullptr;
    const LogEntry* compile = nullptr;
    for (const LogEntry& e : got) {
        if (!e.diagnostic) continue;
        if (e.diagnostic->file == "Scripts/bad.lua") runtime = &e;
        if (e.diagnostic->file == "Scripts/broken.lua") compile = &e;
    }
    REQUIRE(runtime);
    CHECK(runtime->diagnostic->line == 3);
    CHECK((runtime->level == LogLevel::Error));
    REQUIRE(compile);
    CHECK(compile->diagnostic->line == 2);
}

TEST_CASE("reload reports what it did: instances and errors (for the reload status)") {
    Files fs;
    fs.files["Scripts/a.lua"] = "function on_update(self) end";
    Scene s;
    scripted(s, "A", "Scripts/a.lua");
    scripted(s, "B", "Scripts/a.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();

    fs.files["Scripts/a.lua"] = "-- edited\nfunction on_update(self) end";
    auto ok = lua.reload("Scripts/a.lua");
    CHECK(ok.instances == 2);
    CHECK(ok.ok());

    fs.files["Scripts/a.lua"] = "function on_update(self)\n  if then\nend";
    auto bad = lua.reload("Scripts/a.lua");
    CHECK(bad.instances == 2);
    REQUIRE(bad.diagnostics.size() == 1); // the same error from both objects is reported once
    CHECK(bad.diagnostics[0].file == "Scripts/a.lua");
    CHECK(bad.diagnostics[0].line == 2);

    fs.files["Scripts/a.lua"] = "local x = nil\nx.y = 1";
    auto runtime = lua.reload("Scripts/a.lua");
    REQUIRE(runtime.diagnostics.size() == 1);
    CHECK(runtime.diagnostics[0].line == 2);

    CHECK(lua.reload("Scripts/unused.lua").instances == 0);
}

TEST_CASE("checkSyntax compiles without running") {
    CHECK_FALSE(scripting::ScriptSystem::checkSyntax("Scripts/ok.lua", "error('not run')"));
    const auto d = scripting::ScriptSystem::checkSyntax("Scripts/bad.lua", "local a = 1\nlocal = 2");
    REQUIRE(d);
    CHECK(d->file == "Scripts/bad.lua");
    CHECK(d->line == 2);
    CHECK_FALSE(d->message.empty());
}

TEST_CASE("time spent on loading is counted once, and not as a script's own") {
    const double before = LoadTime::seconds();
    {
        const LoadTime model;
        const LoadTime itsPicture;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(LoadTime::seconds() == before); // still at it
    }
    const double took = LoadTime::seconds() - before;
    CHECK(took >= 0.019);
    CHECK(took < 1.0);
}

TEST_CASE("an endless loop is stopped by the time budget") {
    Files fs;
    fs.files["loop.lua"] = "function on_update(self) while true do end end";
    Scene s;
    scripted(s, "A", "loop.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    lua.update(0.1f); // returns after ~1 s instead of hanging
    CHECK(lua.execute("1").ok);
}

TEST_CASE("spawn copies an entity with its script; destroy removes it after the update") {
    Files fs;
    fs.files["spawner.lua"] = R"(
        function on_start(self)
            local copy = scene.spawn(scene.find('Template'), vec(3, 0, 0))
            copy.name = 'Spawned'
        end
    )";
    fs.files["tick.lua"] = "ticks = 0\nfunction on_update(self) ticks = ticks + 1; if ticks == 2 then self:destroy() end end";
    Scene s;
    scripted(s, "Spawner", "spawner.lua");
    const EntityId templ = scripted(s, "Template", "tick.lua");
    s.info(templ).active = false; // an inactive template doesn't run; spawned copies are activated
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    REQUIRE(s.size() == 3);
    CHECK(lua.instanceCount() == 2); // spawner + the copy
    CHECK(lua.execute("scene.find('Spawned').position.x").text == "3");
    lua.update(0.1f);
    CHECK(s.size() == 3);
    lua.update(0.1f);
    CHECK(s.size() == 2);
    CHECK(lua.execute("scene.find('Spawned')").text == "nil");
    CHECK(lua.instanceCount() == 1);
}

TEST_CASE("trigger callbacks and velocity with physics") {
    Files fs;
    fs.files["coin.lua"] = "function on_trigger_enter(self, other) other.name = 'Collector'; self:destroy() end";
    fs.files["faller.lua"] = "function on_start(self) self.velocity = vec(0, -5, 0) end";
    Scene s;
    const EntityId coin = scripted(s, "Coin", "coin.lua");
    Collider2D trigger;
    trigger.shape = ColliderShape2D::Circle;
    trigger.radius = 0.5f;
    trigger.sensor = true;
    s.set(coin, trigger);
    const EntityId ball = scripted(s, "Ball", "faller.lua");
    s.transform(ball).position = {0, 3, 0};
    s.set<RigidBody2D>(ball);
    s.get<RigidBody2D>(ball)->gravityScale = 0.0f;
    Collider2D body;
    body.shape = ColliderShape2D::Circle;
    body.radius = 0.25f;
    s.set(ball, body);

    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    lua.startScripts();
    for (int i = 0; i < 90 && s.exists(coin); ++i) {
        lua.update(1.0f / 60.0f);
        physics.step(s, 1.0f / 60.0f);
        lua.dispatchPhysicsEvents();
    }
    CHECK(!s.exists(coin));
    CHECK(s.info(ball).name == "Collector");
    CHECK(s.transform(ball).position.y < 1.0f);
}

TEST_CASE("audio sources start on play and scripts control them") {
    // A 1 s mono tone in the temp folder.
    const auto dir = std::filesystem::temp_directory_path() / "ayana_script_audio";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "tone.wav", std::ios::binary);
        const u32 rate = 8000, frames = rate, bytes = frames * 2;
        auto u32le = [&](u32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16le = [&](u16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
        f.write("RIFF", 4); u32le(36 + bytes); f.write("WAVEfmt ", 8); u32le(16); u16le(1); u16le(1);
        u32le(rate); u32le(rate * 2); u16le(2); u16le(16); f.write("data", 4); u32le(bytes);
        for (u32 i = 0; i < frames; ++i) {
            const i16 v = static_cast<i16>(std::sin(i * 0.3) * 8000.0);
            f.write(reinterpret_cast<const char*>(&v), 2);
        }
    }
    audio::AudioEngine sound;
    audio::AudioEngine::Options opts;
    opts.noDevice = true;
    REQUIRE(sound.init(opts));
    sound.setAssetRoot(dir);

    Files fs;
    fs.files["boom.lua"] = R"(
        function on_start(self) audio.play('tone.wav', 0.5) end
        function on_update(self) self:play_sound() end
    )";
    Scene s;
    const EntityId music = s.create("Music");
    s.set(music, AudioSource{.clip = "tone.wav", .loop = true, .playOnStart = true});
    const EntityId fx = scripted(s, "Fx", "boom.lua");
    s.set(fx, AudioSource{.clip = "tone.wav", .loop = false, .playOnStart = false});

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader(), &sound);
    lua.startScripts();
    CHECK(sound.activeVoices() == 2); // music (play on start) + audio.play
    CHECK(sound.isPlaying({s.get<AudioSource>(music)->voice}));
    lua.update(0.1f);
    CHECK(sound.activeVoices() == 3);
    lua.update(0.1f); // play_sound restarts its own voice instead of stacking
    CHECK(sound.activeVoices() == 3);
    lua.execute("scene.find('Music'):destroy()");
    CHECK(sound.activeVoices() == 2); // destroying an object stops its source
}

TEST_CASE("tags: get, set, find_tag and find_all") {
    Scene s;
    const EntityId a = s.create("A");
    s.info(a).tag = "Coin";
    s.create("B");
    const EntityId c = s.create("C");
    s.info(c).tag = "Coin";
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    CHECK(lua.execute("#scene.find_all('Coin')").text == "2");
    CHECK(lua.execute("scene.find_tag('Coin').name").text == "A");
    CHECK(lua.execute("scene.find_tag('Nope')").text == "nil");
    lua.execute("scene.find('B').tag = 'Coin'");
    CHECK(lua.execute("#scene.find_all('Coin')").text == "3");
}

TEST_CASE("game library: shared state, view size, restart request") {
    Files fs;
    fs.files["a.lua"] = "function on_update(self) game.state.score = (game.state.score or 0) + 1 end";
    fs.files["b.lua"] = "function on_update(self) if game.state.score == 2 then game.restart() end end";
    Scene s;
    scripted(s, "A", "a.lua");
    scripted(s, "B", "b.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    int restarts = 0;
    lua.setRestartHandler([&] { ++restarts; });
    lua.setViewSize({20.0f, 11.0f});
    lua.startScripts();
    CHECK(lua.execute("game.view_size().x").text == "20");
    lua.update(0.1f);
    lua.processRequests();
    CHECK(restarts == 0);
    lua.update(0.1f); // a: score 2, b sees it
    lua.processRequests();
    CHECK(restarts == 1);
    CHECK(lua.execute("game.state.score").text == "2"); // the console shares it too
    CHECK_FALSE(lua.execute("game.restart = nil").ok);  // the library itself is read-only
}

TEST_CASE("game.state is read live by scripts loaded after it was set (D-192)") {
    // Luau resolves a.b.c chains of globals once, when a script loads in a sandboxed environment; game.state's
    // fields must not be resolved that way, or a level's script reads the lives it had when it started forever.
    Files fs;
    fs.files["a.lua"] = "function on_update(self) game.state.lives -= 1 end";
    Scene s;
    scripted(s, "A", "a.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.execute("game.state.lives = 3"); // set before the script loads, as an earlier scene does
    lua.startScripts();
    lua.update(0.1f);
    lua.update(0.1f);
    CHECK(lua.execute("game.state.lives").text == "1");
}

TEST_CASE("game time: scale, pause, frames and quit (D-175)") {
    Files fs;
    fs.files["a.lua"] = "function on_update(self, dt) game.state.dt = dt end";
    Scene s;
    scripted(s, "A", "a.lua");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    int quits = 0, restarts = 0;
    lua.setQuitHandler([&] { ++quits; });
    lua.setRestartHandler([&] { ++restarts; });
    lua.startScripts();
    CHECK(lua.execute("game.frame()").text == "0");
    CHECK(lua.runFrame(0.1f, physics) == doctest::Approx(0.1f));
    CHECK(lua.execute("game.frame()").text == "1");

    // The scale applies from the next frame, to dt, game.delta() and game time; unscaled_delta stays real.
    CHECK(lua.execute("game.set_time_scale(0.5)").ok);
    CHECK(lua.gameTimeScale() == 1.0f);
    CHECK(lua.runFrame(0.1f, physics) == doctest::Approx(0.05f));
    CHECK(lua.gameTimeScale() == 0.5f);
    CHECK(lua.execute("game.state.dt == game.delta()").text == "true");
    CHECK(lua.execute("game.unscaled_delta()").text == "0.10000000149011612");
    CHECK(lua.execute("math.abs(game.time() - 0.15) < 1e-6").text == "true");

    // Paused: game time stops, on_update still runs; resume goes back to the scale.
    lua.execute("game.pause()");
    CHECK(lua.execute("game.paused()").text == "true");
    CHECK(lua.runFrame(0.1f, physics) == 0.0f);
    CHECK(lua.execute("game.state.dt").text == "0");
    CHECK(lua.execute("game.time_scale()").text == "0.5");
    lua.execute("game.resume()");
    CHECK(lua.runFrame(0.1f, physics) == doctest::Approx(0.05f));
    CHECK(lua.execute("game.frame()").text == "4");

    // A negative (or NaN) scale is an error and changes nothing.
    CHECK_FALSE(lua.execute("game.set_time_scale(-1)").ok);
    CHECK_FALSE(lua.execute("game.set_time_scale(0/0)").ok);
    CHECK(lua.execute("game.time_scale()").text == "0.5");

    // quit wins over a restart asked for in the same frame.
    lua.execute("game.restart() game.quit()");
    lua.processRequests();
    CHECK(quits == 1);
    CHECK(restarts == 0);
}

TEST_CASE("game feel: hit-stop and squash and stretch are one call each (TODO 4.7, D-279)") {
    Files fs;
    fs.files["a.lua"] = "function on_update(self, dt) end";
    Scene s;
    const EntityId a = scripted(s, "A", "a.lua");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    lua.startScripts();
    lua.runFrame(0.1f, physics);
    lua.execute("game.set_time_scale(0.5)");

    // Game time stops for 0.25 real seconds from the next frame, then goes on at the time scale it had.
    CHECK(lua.execute("game.hit_stop(0.25)").ok);
    CHECK(lua.runFrame(0.1f, physics) == 0.0f);
    CHECK(lua.runFrame(0.1f, physics) == 0.0f);
    CHECK(lua.runFrame(0.1f, physics) == 0.0f);
    CHECK(lua.runFrame(0.1f, physics) == doctest::Approx(0.05f));
    CHECK(lua.execute("game.time_scale()").text == "0.5");
    // At a scale instead: slow motion for a moment.
    lua.execute("game.hit_stop(0.1, 0.2)");
    CHECK(lua.runFrame(0.1f, physics) == doctest::Approx(0.02f));
    CHECK(lua.runFrame(0.1f, physics) == doctest::Approx(0.05f));
    CHECK_FALSE(lua.execute("game.hit_stop(-1)").ok);
    lua.execute("game.set_time_scale(1)");

    // Squashed flat at once, the area kept, then back to its own scale, through a little stretch.
    s.transform(a).scale = {2.0f, 1.0f, 1.0f};
    CHECK(lua.execute("local a = scene.find('A') a:squash(0.5, 0.4)").ok);
    CHECK(s.transform(a).scale.x == doctest::Approx(3.0f));
    CHECK(s.transform(a).scale.y == doctest::Approx(1.0f / 1.5f));
    bool stretched = false;
    for (int i = 0; i < 4; ++i) {
        lua.runFrame(0.1f, physics);
        stretched |= s.transform(a).scale.y > 1.0f; // taller than it was, for a moment
    }
    CHECK(stretched);
    CHECK(s.transform(a).scale.x == doctest::Approx(2.0f));
    CHECK(s.transform(a).scale.y == doctest::Approx(1.0f));
    // A second one during the first goes back to the scale before both.
    lua.execute("local a = scene.find('A') a:squash(-0.3) a:squash(0.4)");
    for (int i = 0; i < 4; ++i) lua.runFrame(0.1f, physics);
    CHECK(s.transform(a).scale.x == doctest::Approx(2.0f));
    CHECK(s.transform(a).scale.y == doctest::Approx(1.0f));
    CHECK_FALSE(lua.execute("scene.find('A'):squash(-1)").ok);
}

TEST_CASE("timers and events in Lua: errors, the Console, nesting, a failing handler (D-176)") {
    Files fs;
    fs.files["a.lua"] = "count = 0\n"
                        "events.on('count', function(v) count += v end)\n"
                        "events.on('loop', function() events.emit('loop') end)\n"
                        "events.on('bad', function() error('bad handler') end)\n";
    fs.files["b.lua"] = "events.on('count', function(v) game.state.b = (game.state.b or 0) + v end)";
    Scene s;
    scripted(s, "A", "a.lua");
    const EntityId b = scripted(s, "B", "b.lua");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    lua.startScripts();
    const auto run = [&](const char* code) { return lua.execute(code); };

    CHECK(run("events.emit('count', 2)").text == "2");
    CHECK(run("game.state.b").text == "2");
    CHECK_FALSE(run("events.emit('count', {})").ok); // tables don't cross languages
    CHECK_FALSE(run("timer.every(0, function() end)").ok);
    CHECK_FALSE(run("timer.after(-1, function() end)").ok);
    CHECK_FALSE(run("timer.after(1)").ok);
    CHECK_FALSE(run("events.on('', function() end)").ok);

    // An event handled by emitting itself stops at a depth limit, as an error in the handler.
    run("events.emit('loop')");
    CHECK(lua.execute("events.emit('count', 1)").text == "1"); // A is paused by the error; B still counts

    // The Console's own timers and handlers (owner 0) live until the game stops.
    run("fired = 0 timer.after(0.05, function() fired += 1 end)");
    lua.runFrame(0.1f, physics);
    CHECK(run("fired").text == "1");

    // A destroyed script's handlers go with it.
    s.destroy(b);
    lua.runFrame(0.1f, physics);
    CHECK(run("events.emit('count', 1)").text == "0");
}

TEST_CASE("scenes from Lua: load, keep_on_load, additive, unload and their errors (M3-G step 6, D-178)") {
    Files fs;
    fs.files["kept.lua"] = "loads = {}\nfunction on_scene_loaded(self, path) table.insert(loads, path) end";
    Scene s;
    const EntityId root = scripted(s, "Kept", "kept.lua");
    const EntityId child = s.create("Child", root);
    s.create("Gone");
    std::map<std::string, Scene> library;
    library["Two.scene"] = Scene("Two");
    library["Two.scene"].create("TwoThing");
    library["Hud.scene"] = Scene("Hud");
    library["Hud.scene"].create("HudThing");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    const auto run = [&](const char* code) { return lua.execute(code); };

    // Without a loader (the Console VM, a host that can't), loading is an error.
    CHECK_FALSE(run("scene.load('Two.scene')").ok);
    int changed = 0;
    lua.setSceneLoader(
        [&library](const std::string& path, std::string& error) -> std::optional<Scene> {
            if (const auto it = library.find(path); it != library.end()) return it->second;
            error = "not found";
            return std::nullopt;
        },
        "One.scene");
    lua.setSceneChangedHandler([&changed] { ++changed; });
    lua.startScripts();
    CHECK(lua.currentScene() == "One.scene");
    CHECK(run("scene.current()").text == "One.scene");
    CHECK_FALSE(run("scene.load('Nope.scene')").ok);       // read now: the error is immediate
    CHECK_FALSE(run("scene.unload('One.scene')").ok);      // the main scene is replaced, not unloaded
    CHECK(run("scene.unload('Hud.scene')").text == "false"); // not loaded

    // keep_on_load on a child keeps its root, with everything under it.
    run("scene.find('Child').keep_on_load = true");
    CHECK(run("scene.find('Kept').keep_on_load").text == "true");

    // Additive: added after the frame; a copy of its object goes with it on unload.
    run("scene.load_additive('Hud.scene')");
    CHECK(run("scene.is_loaded('Hud.scene')").text == "true"); // asked for: counts as loaded
    CHECK(run("scene.find('HudThing')").text == "nil");
    lua.runFrame(0.016f, physics);
    CHECK(changed == 1);
    CHECK(run("scene.find('HudThing') ~= nil").text == "true");
    run("scene.spawn(scene.find('HudThing'))");
    CHECK(run("#scene.find_all('')").text == "5"); // Kept, Child, Gone, HudThing and its copy
    CHECK(run("scene.unload('Hud.scene')").text == "true");
    lua.runFrame(0.016f, physics);
    CHECK(run("scene.find('HudThing')").text == "nil");
    CHECK(run("scene.is_loaded('Hud.scene')").text == "false");

    // A load: what isn't kept goes; the last load of a frame wins.
    run("scene.load_additive('Hud.scene') scene.load('Two.scene')");
    lua.runFrame(0.016f, physics);
    CHECK(lua.currentScene() == "Two.scene");
    CHECK(s.name() == "Two");
    CHECK(s.exists(root));
    CHECK(s.exists(child));
    CHECK(run("scene.find('Gone')").text == "nil");
    CHECK(run("scene.find('HudThing')").text == "nil");
    CHECK(run("scene.find('TwoThing') ~= nil").text == "true");
    CHECK(lua.scriptVariableJson(root, "loads").text == R"(["Hud.scene", "Two.scene"])");

    // A restart in the same frame wins over a load.
    bool restarted = false;
    lua.setRestartHandler([&restarted] { restarted = true; });
    run("scene.load('Hud.scene') game.restart()");
    lua.runFrame(0.5f, physics);
    CHECK(restarted);
    CHECK(lua.currentScene() == "Two.scene");
}

TEST_CASE("prefabs and objects from Lua: instantiate, a delayed destroy, exists, pool (M3-G step 7, D-179)") {
    Files fs;
    Scene s;
    s.create("Driver");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    const auto run = [&](const char* code) { return lua.execute(code); };
    CHECK_FALSE(run("scene.instantiate('Rock.prefab')").ok); // no loader: an error

    Scene rock("Rock");
    rock.create("Rock");
    int reads = 0;
    lua.setSceneLoader(
        [&](const std::string& path, std::string& error) -> std::optional<Scene> {
            ++reads;
            if (path == "Rock.prefab") return rock;
            error = "not found";
            return std::nullopt;
        },
        "Main.scene");
    lua.startScripts();
    CHECK(run("scene.instantiate('Rock.prefab').name").text == "Rock");
    CHECK(run("scene.instantiate('Rock.prefab').name").text == "Rock (1)");
    CHECK(reads == 1); // read once, then copied
    CHECK_FALSE(run("scene.instantiate('Rock.prefab', vec(0/0, 0, 0))").ok);

    // A delayed destroy runs on game time: it waits while paused.
    run("r = scene.find('Rock') r:destroy(0.1) game.pause()");
    for (int i = 0; i < 10; ++i) lua.runFrame(0.05f, physics);
    CHECK(run("r.exists").text == "true");
    run("game.resume()");
    lua.runFrame(0.05f, physics); // the resume applies from this frame
    lua.runFrame(0.05f, physics);
    lua.runFrame(0.05f, physics);
    CHECK(run("r.exists").text == "false");
    CHECK_FALSE(run("r.name").ok); // the other members are an error on a destroyed object

    // The pool: one object comes back; a destroyed one is skipped.
    CHECK(run("p = pool.new('Rock.prefab') a = p:get() p:release(a) b = p:get() return a == b").text == "true");
    CHECK_FALSE(run("pool.new(42)").ok);
    CHECK_FALSE(run("p:release('x')").ok);
}

TEST_CASE("json in Lua: encode, decode, round trips and errors (M3-G step 8, D-180)") {
    Scene s;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    const auto run = [&](const char* code) { return lua.execute(code); };
    CHECK(run("json.encode({b = 2, a = {1, 2, 'x'}, c = true, d = vec(1, 2, 3)})").text ==
          R"({"a": [1, 2, "x"], "b": 2, "c": true, "d": [1, 2, 3]})"); // keys sorted: the same text every time
    CHECK(run("json.encode({})").text == "[]");
    CHECK(run("json.encode('a\"b\\n')").text == R"("a\"b\n")");
    CHECK(run("json.encode(0.1)").text == "0.1");
    CHECK(run("local t = json.decode('{\"n\": [1, 2.5, null, true], \"s\": \"\\\\u00e9\\\\ud83d\\\\ude00\"}') "
              "return t.n[3] == nil, t.n[2], t.n[4], t.s == 'é😀'")
              .text == "true\t2.5\ttrue\ttrue"); // null reads as nil (a gap)
    CHECK(run("json.decode(json.encode({hp = 3, items = {'key', 'map'}})).items[2]").text == "map");
    CHECK(run("json.encode({level = 2}, true)").text == "{\n  \"level\": 2\n}");
    const auto decodeError = run("json.decode('{\"a\": 1,\\n \"b\" 2}')");
    CHECK_FALSE(decodeError.ok);
    CHECK(decodeError.text.find("line 2, column 6") != std::string::npos);
    CHECK_FALSE(run("json.decode('[1] 2')").ok);
    CHECK_FALSE(run("json.encode({1, 2, x = 3})").ok);  // neither an array nor an object
    CHECK_FALSE(run("local t = {} t.t = t return json.encode(t)").ok); // a cycle
    CHECK_FALSE(run("json.encode(0/0)").ok);
    CHECK_FALSE(run("json.encode(print)").ok);
}

TEST_CASE("save data: a folder, a broken store left alone, clearing, memory only (M3-G step 8, D-180)") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ayana-save-test";
    std::string error;
    scripting::SaveData::clear(folder, error);

    Scene s;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    const auto run = [&](const char* code) { return lua.execute(code); };
    // Without a folder: values in memory, files an error.
    run("save.set('a', 1)");
    CHECK(run("save.get('a')").text == "1");
    CHECK_FALSE(run("save.write('slot', 'x')").ok);
    CHECK_FALSE(run("save.set('t', {})").ok); // tables go through json.encode

    lua.setSaveFolder(folder);
    run("save.set('hp', 3) save.write('slot1', 'abc')");
    lua.shutdown(); // writes the store
    CHECK(fs::exists(folder / "values.json"));
    CHECK(fs::exists(folder / "files" / "slot1"));
    CHECK_FALSE(fs::exists(folder / "values.json.tmp"));

    lua.init(s, nullptr, nullptr, {});
    lua.setSaveFolder(folder);
    CHECK(run("save.get('hp')").text == "3");
    lua.shutdown();

    // A store that can't be read is left alone: nothing is saved over it.
    {
        std::ofstream(folder / "values.json", std::ios::binary) << "{broken";
    }
    lua.init(s, nullptr, nullptr, {});
    lua.setSaveFolder(folder);
    CHECK(run("save.has('hp')").text == "false");
    run("save.set('hp', 9)");
    CHECK_FALSE(run("save.flush()").ok);
    lua.shutdown();
    std::ifstream in(folder / "values.json", std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(in), {}) == "{broken");
    in.close();

    // Run > Clear Save Data.
    CHECK(scripting::SaveData::clear(folder, error) == 2);
    CHECK_FALSE(fs::exists(folder));
    CHECK(scripting::SaveData::clear(folder, error) == 0);
    CHECK(scripting::SaveData::userFolder("My: Game").filename() == "My_ Game");
}

TEST_CASE("waiting in Lua: run, wait, wait_frames, wait_until and their errors (M3-G step 5)") {
    Files fs;
    fs.files["a.lua"] = "log_ = {}\n"
                        "function on_start(self)\n"
                        "    run(function(a, b) table.insert(log_, a + b); wait_frames(2); table.insert(log_, 'two') end, 1, 2)\n"
                        "    run(function() wait(); error('boom') end)\n"
                        "end\n";
    Scene s;
    const EntityId a = scripted(s, "A", "a.lua");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    lua.startScripts();
    const auto run = [&](const char* code) { return lua.execute(code); };

    // Waiting only works inside run(): not in a callback, the Console, or a coroutine of the script's own.
    CHECK(run("wait(1)").text.find("only inside run") != std::string::npos);
    CHECK(run("coroutine.wrap(function() wait(1) end)()").text.find("only inside run") != std::string::npos);
    CHECK(run("wait_until(function() return false end)").text.find("wait_until: only inside run") != std::string::npos);
    CHECK(run("run(function() wait_until(5) end)").ok); // the error is the coroutine's: logged, not raised here
    CHECK(run("run(function() wait_frames(0) end)").ok);
    CHECK(run("wait_until(function() return true end)").ok); // nothing to wait for: fine anywhere

    // The Console can run its own (owner 0).
    run("fired = 0 run(function() wait() fired = 1 end)");
    lua.runFrame(0.1f, physics); // frame 1: the first run's 'boom' pauses A; its other run is dropped with it
    CHECK(run("fired").text == "1");
    lua.runFrame(0.1f, physics);
    lua.runFrame(0.1f, physics);
    CHECK(lua.scriptVariableJson(a, "log_").text == "[3]"); // paused before 'two'
}

TEST_CASE("scripts read and write any reflected component (D-035)") {
    Scene s;
    const EntityId a = s.create("A");
    s.set(a, SpriteRenderer{.texture = "Textures/player.png", .columns = 6});
    s.set<MeshRenderer>(a);
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    auto run = [&](const char* code) { return lua.execute(code); };

    CHECK(run("scene.find('A').SpriteRenderer.columns").text == "6");
    CHECK(run("scene.find('A').SpriteRenderer.texture").text == "Textures/player.png");
    run("scene.find('A').SpriteRenderer.fps = 12");
    CHECK(s.get<SpriteRenderer>(a)->fps == 12.0f);
    run("scene.find('A').SpriteRenderer.color = {x = 1, y = 0.5, z = 0, w = 1}");
    CHECK(s.get<SpriteRenderer>(a)->color.y == 0.5f);

    // Nested structs are live references.
    run("local m = scene.find('A').MeshRenderer.material; m.roughness = 0.25");
    CHECK(s.get<MeshRenderer>(a)->material.roughness == 0.25f);
    CHECK(run("scene.find('A').MeshRenderer.mesh").text == "Cube"); // enums by name

    // has / add / remove; a missing component is nil.
    CHECK(run("scene.find('A').Collider2D").text == "nil");
    CHECK(run("scene.find('A'):has('Collider2D')").text == "false");
    run("local c = scene.find('A'):add('Collider2D'); c.shape = 'Circle'; c.radius = 2; c.size = vec(3, 4, 0)");
    REQUIRE(s.has<Collider2D>(a));
    CHECK((s.get<Collider2D>(a)->shape == ColliderShape2D::Circle));
    CHECK(s.get<Collider2D>(a)->radius == 2.0f);
    CHECK(s.get<Collider2D>(a)->size.y == 4.0f);
    CHECK(run("scene.find('A'):remove('Collider2D')").text == "true");
    CHECK_FALSE(s.has<Collider2D>(a));
    run("scene.find('A').Transform.scale = vec(2, 2, 2)");
    CHECK(s.transform(a).scale.x == 2.0f);

    // Errors.
    CHECK(run("scene.find('A').SpriteRenderer.nope").text.find("has no field 'nope'") != std::string::npos);
    CHECK(run("scene.find('A').SpriteRenderer.fps = 'fast'").text.find("expected a number") != std::string::npos);
    CHECK(run("scene.find('A'):add('Telepathy')").text.find("isn't a component type") != std::string::npos);
    CHECK(run("scene.find('A'):remove('Transform')").text.find("keeps its Transform") != std::string::npos);
    CHECK(run("scene.find('A').MeshRenderer.mesh = 'Teapot'").text.find("unknown value 'Teapot'") != std::string::npos);
    // A reference held after the component is removed errors instead of dangling.
    run("held = scene.find('A').SpriteRenderer");
    s.remove<SpriteRenderer>(a);
    CHECK(run("held.fps").text.find("no longer has a SpriteRenderer") != std::string::npos);
}

#include <ayana/scripting/ScriptProperties.h>

TEST_CASE("script properties are read from the source without running it") {
    std::vector<std::string> problems;
    const auto props = scripting::parseScriptProperties(R"(
        -- header comment
        error("never runs")
        properties = {
            speed = 6,
            jump = -2.5,
            double_jump = true,
            greeting = "hi \"there\"",
            offset = vec(1, -2),
            computed = math.sqrt(2),   -- not a literal: skipped with a message
            [1] = "list items are ignored",
        }
        function on_start(self) end
    )", &problems);
    REQUIRE(props.size() == 5);
    CHECK(props[0].name == "speed");
    CHECK((props[0].type == ScriptValueType::Number));
    CHECK(props[0].number == 6.0);
    CHECK(props[1].number == -2.5);
    CHECK((props[2].type == ScriptValueType::Bool));
    CHECK(props[2].flag);
    CHECK(props[3].text == "hi \"there\"");
    CHECK((props[4].type == ScriptValueType::Vector));
    CHECK(props[4].vector.y == -2.0f);
    CHECK(props[4].vector.z == 0.0f);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].find("'computed'") != std::string::npos);

    CHECK(scripting::parseScriptProperties("local properties = { a = 1 }").size() == 1);
    CHECK(scripting::parseScriptProperties("properties = { a = 1 }\nproperties = { b = 2, c = 3 }").size() == 2);
    CHECK(scripting::parseScriptProperties("function on_start(self) end").empty());
    problems.clear();
    CHECK(scripting::parseScriptProperties("properties = { a = ", &problems).empty());
    CHECK(problems.size() == 1); // the syntax error
}

TEST_CASE("script properties: range() gives a number its slider, and is the number when the script runs (D-317)") {
    std::vector<std::string> problems;
    const auto props = scripting::parseScriptProperties(
        "properties = { speed = range(6, 0, 20), lives = range(3, 1, 9, 1), low = range(-1, -5, 5), plain = 2, bad = range(1, 2) }", &problems);
    REQUIRE(props.size() == 4);
    CHECK(props[0].number == 6.0);
    CHECK(props[0].hasRange());
    CHECK(props[0].max == 20.0);
    CHECK(props[0].step == 0.0);
    CHECK(props[1].step == 1.0);
    CHECK(props[2].min == -5.0);
    CHECK_FALSE(props[3].hasRange());
    CHECK(problems.size() == 1);
}

TEST_CASE("script properties: set in a running script, and read back from it (D-317)") {
    Files fs;
    fs.files["live.lua"] = "properties = { speed = range(1, 0, 10), label = 'a', on = false, at = vec(1, 2, 3) }\n"
                           "function on_update(self, dt) self.name = properties.label .. properties.speed; properties.speed += 1 end";
    Scene s;
    const EntityId a = scripted(s, "A", "live.lua"), b = scripted(s, "B", "live.lua");
    const Guid id = s.get<Scripts>(a)->entries[0].id;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    const auto speed = [&](EntityId e) {
        for (const ScriptProperty& p : lua.scriptProperties(e, s.get<Scripts>(e)->entries[0].id))
            if (p.name == "speed") return p.number;
        return -1.0;
    };
    CHECK(lua.scriptProperties(a, id).size() == 4);
    CHECK(speed(a) == 1.0);
    lua.update(0.1f);
    CHECK(speed(a) == 2.0); // what the script made of it
    const ScriptProperty set[] = {{.name = "speed", .type = ScriptValueType::Number, .number = 7},
                                  {.name = "label", .type = ScriptValueType::String, .text = "b"}};
    lua.setScriptProperties(a, id, set);
    lua.update(0.1f);
    CHECK(s.name(a) == "b7");
    CHECK(speed(a) == 8.0);
    CHECK(speed(b) == 3.0); // only the one it was for
    CHECK(lua.scriptProperties(a, Guid{}).empty());
}

TEST_CASE("an entity's property overrides replace the script's defaults before on_start") {
    Files fs;
    fs.files["tuned.lua"] = "properties = { speed = 1, label = 'default', on = false }\n"
                            "function on_start(self) self.name = properties.label .. ':' .. properties.speed .. "
                            "':' .. tostring(properties.on) end";
    Scene s;
    const EntityId a = scripted(s, "A", "tuned.lua");
    const EntityId b = scripted(s, "B", "tuned.lua");
    ScriptEntry& sc = s.get<Scripts>(b)->entries[0];
    sc.properties.push_back({.name = "speed", .type = ScriptValueType::Number, .number = 5});
    sc.properties.push_back({.name = "label", .type = ScriptValueType::String, .text = "tuned"});
    sc.properties.push_back({.name = "on", .type = ScriptValueType::Bool, .flag = true});
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    CHECK(s.name(a) == "default:1:false");
    CHECK(s.name(b) == "tuned:5:true");
}

TEST_CASE("input state: release edges, gamepads in slots, any pad, any press (M3-G step 9)") {
    using namespace ayana::platform;
    InputState in;
    const auto send = [&in](Event e) { in.handle(e); };
    Event key;
    key.type = EventType::KeyDown;
    key.key = Key::Q;
    in.beginFrame();
    send(key);
    CHECK(in.keyPressed(Key::Q));
    CHECK(in.anyPressed());
    in.beginFrame();
    CHECK_FALSE(in.anyPressed());
    key.type = EventType::KeyUp;
    send(key);
    CHECK(in.keyReleased(Key::Q));
    CHECK_FALSE(in.keyDown(Key::Q));
    in.beginFrame();
    CHECK_FALSE(in.keyReleased(Key::Q));

    // Pads take slots in the order they connect; a pad's events go to its slot.
    for (const u32 id : {7u, 3u}) {
        Event add;
        add.type = EventType::GamepadAdded;
        add.gamepadId = id;
        send(add);
    }
    CHECK(in.padCount() == 2);
    CHECK(in.padId(0) == 7);
    CHECK(in.padId(1) == 3);
    Event button;
    button.type = EventType::GamepadButtonDown;
    button.gamepadId = 3;
    button.gamepadButton = GamepadButton::East;
    send(button);
    CHECK(in.padPressed(1, GamepadButton::East));
    CHECK_FALSE(in.padPressed(0, GamepadButton::East));
    CHECK(in.padPressed(-1, GamepadButton::East)); // any pad
    CHECK(in.gamepadDown(GamepadButton::East));
    Event axis;
    axis.type = EventType::GamepadAxisMoved;
    axis.gamepadId = 7;
    axis.gamepadAxis = GamepadAxis::LeftX;
    axis.axisValue = 0.3f;
    send(axis);
    axis.gamepadId = 3;
    axis.axisValue = -0.8f;
    send(axis);
    CHECK(in.padAxis(0, GamepadAxis::LeftX) == doctest::Approx(0.3f));
    CHECK(in.padAxis(-1, GamepadAxis::LeftX) == doctest::Approx(-0.8f)); // any: the one farthest from 0
    in.beginFrame();
    button.type = EventType::GamepadButtonUp;
    send(button);
    CHECK(in.padReleased(1, GamepadButton::East));
    // A removed pad frees its slot; the next pad takes it.
    Event remove;
    remove.type = EventType::GamepadRemoved;
    remove.gamepadId = 7;
    send(remove);
    CHECK_FALSE(in.padConnected(0));
    CHECK(in.padCount() == 1);
    Event add;
    add.type = EventType::GamepadAdded;
    add.gamepadId = 9;
    send(add);
    CHECK(in.padId(0) == 9);
    CHECK(in.padAxis(0, GamepadAxis::LeftX) == 0.0f); // a fresh slot
}

TEST_CASE("input from Lua: key names, mouse in pixels and world, pads by number, the cursor (M3-G step 9)") {
    using namespace ayana::platform;
    CHECK(scripting::api::keyFromName("F12") == Key::F12);
    CHECK(scripting::api::keyFromName("kp7") == Key::Keypad7);
    CHECK(scripting::api::keyFromName("page_down") == Key::PageDown);
    CHECK(scripting::api::keyFromName("right_alt") == Key::RightAlt);
    CHECK_FALSE(scripting::api::keyFromName("f13"));
    CHECK_FALSE(scripting::api::keyFromName("f01"));
    CHECK(scripting::api::padButtonFromName("A") == GamepadButton::South);
    CHECK(scripting::api::padAxisFromName("right_trigger") == GamepadAxis::RightTrigger);
    CHECK(scripting::api::mouseButtonFromName("x2") == MouseButton::X2);

    Scene s;
    InputState in;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, &in, {});
    lua.setScreen({800.0f, 600.0f}, 2.0f, {500.0f, 300.0f});
    lua.setViewSize({16.0f, 12.0f}); // no camera: the view size around the origin
    CHECK(lua.execute("input.mouse_position().x").text == "500");
    CHECK(lua.execute("math.floor(input.mouse_world().x * 100 + 0.5)").text == "200"); // 100 px right of center: 2 units
    CHECK(lua.execute("math.floor(input.mouse_world().y * 100 + 0.5)").text == "0");
    Event move;
    move.type = EventType::MouseMove;
    move.dx = 3.0f; // points
    in.beginFrame();
    in.handle(move);
    CHECK(lua.execute("input.mouse_delta().x").text == "6"); // pixels
    Event key;
    key.type = EventType::KeyDown;
    key.key = Key::RightCtrl;
    in.handle(key);
    CHECK(lua.execute("input.down('ctrl')").text == "true");        // both sides
    CHECK(lua.execute("input.down('left_ctrl')").text == "false");
    lua.setInputEnabled(false);
    CHECK(lua.execute("input.down('ctrl')").text == "false");       // an editor field has the keys
    lua.setInputEnabled(true);
    CHECK_FALSE(lua.execute("input.pad_down('a', 0)").ok);          // pads are 1 to 4
    CHECK_FALSE(lua.execute("input.pad_axis('sideways')").ok);
    CHECK(lua.execute("input.pad_count()").text == "0");
    int rumbles = 0;
    lua.setRumbleHandler([&](u32, float, float, float) { return ++rumbles > 0; });
    CHECK(lua.execute("input.rumble(1, 1, 0.1)").text == "false"); // no pad
    Event add;
    add.type = EventType::GamepadAdded;
    add.gamepadId = 5;
    in.handle(add);
    CHECK(lua.execute("input.rumble(1, 1, 0.1)").text == "true");
    CHECK(rumbles == 1);
    CHECK(lua.execute("input.rumble(1, 1, 0.1, 2)").text == "false"); // pad 2 is not connected: false, not an error
    CHECK(rumbles == 1);
    lua.execute("input.set_cursor_visible(false); input.set_cursor_locked(true)");
    CHECK_FALSE(lua.cursor().visible);
    CHECK(lua.cursor().locked);
}

TEST_CASE("input actions: bindings checked by kind, read any way, edges at endFrame, rebinds (M3-G step 10)") {
    using namespace ayana::platform;
    using K = InputActions::Kind;
    CHECK(InputActions::check(K::Button, "Space").empty());
    CHECK(InputActions::check(K::Button, "pad_right_trigger").empty());
    CHECK_FALSE(InputActions::check(K::Button, "a/d").empty());
    CHECK(InputActions::check(K::Axis, "a/d").empty());
    CHECK(InputActions::check(K::Axis, "-pad_left_y").empty());
    CHECK_FALSE(InputActions::check(K::Axis, "-space").empty());       // '-' flips axes only
    CHECK_FALSE(InputActions::check(K::Axis, "pad_left_stick").empty());
    CHECK(InputActions::check(K::Vector, "pad_right_stick").empty());
    CHECK(InputActions::check(K::Vector, "a/d/s/w").empty());
    CHECK_FALSE(InputActions::check(K::Vector, "a/d").empty());
    CHECK_FALSE(InputActions::check(K::Button, "warp").empty());
    CHECK_FALSE(InputActions::check(K::Button, "a//").empty());
    CHECK(InputActions::normalize(" Mouse_Left ") == "mouse_left");
    CHECK(InputActions::validName("jump_2"));
    CHECK_FALSE(InputActions::validName("Jump"));
    CHECK_FALSE(InputActions::validName("2jump"));

    InputActions actions;
    const auto problems = actions.define({{"jump", K::Button, {"space", "nonsense"}},
                                          {"jump", K::Axis, {}},
                                          {"Bad", K::Button, {}},
                                          {"horizontal", K::Axis, {"j/l"}}}); // replaces the built-in
    CHECK(problems.size() == 3);
    CHECK(actions.bindings("jump") == std::vector<std::string>{"space"});
    CHECK(actions.bindings("horizontal") == std::vector<std::string>{"j/l"});
    CHECK(actions.has("vertical"));
    CHECK(actions.has("move"));
    CHECK(actions.kind("move") == K::Vector);

    InputState in;
    Event e;
    e.type = EventType::KeyDown;
    e.key = Key::Space;
    in.handle(e);
    CHECK(actions.down("jump", &in));
    CHECK(actions.pressed("jump", &in));
    CHECK_FALSE(actions.down("jump", nullptr)); // input off
    actions.endFrame(&in);
    CHECK_FALSE(actions.pressed("jump", &in));
    e.type = EventType::KeyUp;
    in.handle(e);
    CHECK(actions.released("jump", &in));
    actions.endFrame(&in);
    CHECK_FALSE(actions.released("jump", &in));
    CHECK(actions.axis("jump", &in) == 0.0f);

    // Keys both ways cancel; a diagonal is no faster than straight.
    for (const Key k : {Key::A, Key::D, Key::W}) {
        e.type = EventType::KeyDown;
        e.key = k;
        in.handle(e);
    }
    CHECK(actions.vector("move", &in).x == doctest::Approx(0.0f));
    CHECK(actions.vector("move", &in).y == doctest::Approx(1.0f));
    e.type = EventType::KeyUp;
    e.key = Key::A;
    in.handle(e);
    CHECK(actions.vector("move", &in).x == doctest::Approx(0.7071f));
    CHECK(actions.vector("move", &in).y == doctest::Approx(0.7071f));
    CHECK(actions.axis("vertical", &in) == doctest::Approx(1.0f));

    // Rebinding: replace, add, remove; bad ones change nothing.
    CHECK(actions.setBinding("jump", 0, "K").empty());
    CHECK(actions.bindings("jump") == std::vector<std::string>{"k"});
    CHECK_FALSE(actions.isDefault("jump"));
    CHECK(actions.setBinding("jump", 1, "pad_a").empty());
    CHECK_FALSE(actions.setBinding("jump", 3, "x").empty());
    CHECK_FALSE(actions.setBinding("jump", 0, "a/d").empty());
    CHECK_FALSE(actions.setBinding("nope", 0, "x").empty());
    CHECK(actions.setBinding("jump", 0, "").empty());
    CHECK(actions.bindings("jump") == std::vector<std::string>{"pad_a"});
    actions.reset("jump");
    CHECK(actions.bindings("jump") == std::vector<std::string>{"space"});
    CHECK(actions.isDefault("jump"));

    // "Press a key": the first control that went down this frame.
    InputState fresh;
    CHECK(InputActions::lastPressed(fresh).empty());
    e.type = EventType::MouseButtonDown;
    e.mouseButton = MouseButton::Right;
    fresh.handle(e);
    CHECK(InputActions::lastPressed(fresh) == "mouse_right");
}

TEST_CASE("input actions from Lua: rebinds kept in save data, reserved save keys (M3-G step 10)") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "ayana-actions-test";
    std::filesystem::remove_all(folder);
    assets::Project project;
    project.inputActions = {{"jump", "button", {"space"}}, {"odd", "sideways", {"x"}}};
    Scene s;
    platform::InputState in;
    {
        scripting::ScriptSystem lua;
        lua.init(s, nullptr, &in, {});
        lua.setSaveFolder(folder);
        lua.setInputActions(&project); // "odd" has no such kind: left out
        CHECK(lua.execute("input.has_action('odd')").text == "false");
        CHECK(lua.execute("input.binding('jump', 1)").text == "space");
        CHECK(lua.execute("input.rebind('jump', 1, 'k')").ok);
        CHECK(lua.execute("save.has('@input.jump')").text == "false");
        CHECK_FALSE(lua.execute("save.set('@input.jump', 'space')").ok);
        CHECK(lua.execute("save.remove('@input.jump')").text == "false");
        lua.shutdown(); // writes the store
    }
    {
        scripting::ScriptSystem lua;
        lua.init(s, nullptr, &in, {});
        lua.setSaveFolder(folder);
        lua.setInputActions(&project);
        CHECK(lua.execute("input.binding('jump', 1)").text == "k");
        lua.execute("input.reset_bindings()");
        lua.shutdown();
    }
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, &in, {});
    lua.setSaveFolder(folder);
    lua.setInputActions(&project);
    CHECK(lua.execute("input.binding('jump', 1)").text == "space"); // reset is kept too
    CHECK(lua.execute("input.binding('move', 1)").text == "a/d/s/w");
    lua.setInputActions(nullptr); // the built-ins only
    CHECK(lua.execute("input.has_action('jump')").text == "false");
    CHECK_FALSE(lua.execute("input.action_down('jump')").ok);
    lua.shutdown();
    std::filesystem::remove_all(folder);
}

TEST_CASE("camera effects: the chosen camera, shake offset and zoom reach the render camera; the fade (M3-G step 11)") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B");
    for (const EntityId e : {a, b}) {
        CameraComponent cam;
        cam.mode = CameraComponent::Mode::Orthographic2D;
        cam.viewHeight = 10.0f;
        s.set<CameraComponent>(e, cam);
    }
    s.transform(b).position = {5.0f, 0.0f, 0.0f};
    CHECK(s.mainCamera() == a);
    render::Camera2D cam;
    REQUIRE(s.mainCamera2D(cam, 1000.0f));
    CHECK(cam.position.x == 0.0f);
    CHECK(cam.zoom == doctest::Approx(100.0f));
    s.cameraEffects().main = b;
    s.cameraEffects().offset = {0.5f, -0.25f};
    s.cameraEffects().zoom = 2.0f;
    REQUIRE(s.mainCamera2D(cam, 1000.0f));
    CHECK(cam.position.x == doctest::Approx(5.5f));
    CHECK(cam.position.y == doctest::Approx(-0.25f));
    CHECK(cam.zoom == doctest::Approx(200.0f));
    s.info(b).active = false; // an inactive choice falls back to the first camera
    CHECK(s.mainCamera() == a);

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    CHECK(lua.screenFade().w == 0.0f);
    lua.execute("screen.fade(1, 1, vec(1, 1, 1))");
    PhysicsSystem2D physics;
    lua.runFrame(0.5f, physics);
    CHECK(lua.screenFade().w == doctest::Approx(0.5f));
    CHECK(lua.screenFade().x == doctest::Approx(1.0f)); // white stays white in linear
    lua.execute("game.pause()");
    lua.runFrame(0.5f, physics);
    lua.runFrame(0.5f, physics); // fades run while paused
    CHECK(lua.screenFade().w == doctest::Approx(1.0f));
    lua.execute("camera.set_zoom(3)");
    lua.runFrame(0.1f, physics);
    CHECK(s.cameraEffects().zoom == 3.0f);
    CHECK_FALSE(lua.execute("camera.set_zoom(-1)").ok);
}

TEST_CASE("tweens: easing, a vec4 keeps its w, and a script's tweens end with it (M3-G step 12)") {
    Files fs;
    fs.files["mover.lua"] = "function on_start(self) tween.to(scene.find('Target'), 'position', vec(10, 0, 0), 1) end";
    Scene s;
    const EntityId target = s.create("Target");
    s.set<SpriteRenderer>(target, {});
    scripted(s, "Mover", "mover.lua");
    PhysicsSystem2D physics;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, fs.loader());
    lua.startScripts();
    lua.execute("tween.to(scene.find('Target'), 'scale.x', 3, 1, {ease = 'out'})");
    lua.execute("tween.to(scene.find('Target'), 'SpriteRenderer.color', vec(0, 0, 0), 1)");
    lua.runFrame(0.5f, physics);
    CHECK(s.transform(target).position.x == doctest::Approx(5.0f));
    CHECK(s.transform(target).scale.x == doctest::Approx(1.0f + 2.0f * 0.875f)); // out: 1 - (1 - t)^3
    CHECK(s.get<SpriteRenderer>(target)->color.x == doctest::Approx(0.5f));
    CHECK(s.get<SpriteRenderer>(target)->color.w == 1.0f);                      // the alpha isn't a vector part
    lua.execute("scene.find('Mover'):destroy()");
    lua.runFrame(0.25f, physics);
    const float stoppedAt = s.transform(target).position.x;
    lua.runFrame(0.25f, physics);
    CHECK(s.transform(target).position.x == stoppedAt); // its script is gone: so is its tween
    CHECK(s.transform(target).scale.x == doctest::Approx(3.0f)); // the Console's tween finished
}

TEST_CASE("debug drawing: one frame or seconds of real time, off when turned off (M3-G step 14)") {
    scene::DebugDraw d;
    d.line({0, 0, 0}, {1, 0, 0}, {1, 1, 1, 1}, 0.0); // one frame at time 0
    d.box({0, 0, 0}, {1, 1}, 0.0f, {1, 1, 1, 1}, 1.0);
    d.circle({0, 0, 0}, 1.0f, {1, 1, 1, 1}, 2.0);
    CHECK(d.count() == 3);
    d.expire(0.0);
    CHECK(d.count() == 3); // still this frame
    d.expire(0.5);
    CHECK(d.count() == 2);
    d.expire(1.5);
    CHECK(d.count() == 1);
    d.clear();
    CHECK(d.count() == 0);

    Scene s;
    PhysicsSystem2D physics;
    scripting::ScriptSystem lua;
    lua.setDebugDrawing(false); // a release player
    lua.init(s, nullptr, nullptr, {});
    CHECK(lua.execute("draw.enabled()").text == "false");
    lua.execute("draw.line(vec(0, 0, 0), vec(1, 1, 0), nil, 10)");
    CHECK(lua.execute("draw.count()").text == "0");
    lua.setDebugDrawing(true);
    lua.execute("draw.text(vec(0, 0, 0), 'hi', vec(1, 0, 0), 0.25)");
    CHECK(lua.debugDraw()->count() == 1);
    lua.runFrame(0.2f, physics);
    CHECK(lua.debugDraw()->count() == 1);
    lua.execute("game.pause()");
    lua.runFrame(0.2f, physics); // real time: it goes while paused too
    CHECK(lua.debugDraw()->count() == 0);
}

TEST_CASE("tilemaps from scripts: only collision layers rebuild colliders; a huge fill is refused (M3-G step 16)") {
    Scene s;
    const EntityId map = s.create("Map");
    Tilemap t;
    t.layers.resize(2);
    t.layers[0].name = "Solid";
    t.layers[0].collision = true;
    t.layers[1].name = "Art";
    s.set<Tilemap>(map, t);
    PhysicsSystem2D physics;
    physics.start(s);
    CHECK_FALSE(physics.raycast({1.5f, 5.0f}, {1.5f, -5.0f}).has_value()); // no solid tiles yet
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    lua.execute("scene.find('Map'):set_tile(0, 0, 3, 'Art')");
    lua.runFrame(physics::World2D::kFixedStep, physics);
    CHECK_FALSE(physics.raycast({0.5f, 5.0f}, {0.5f, -5.0f}).has_value()); // art only: nothing solid
    lua.execute("scene.find('Map'):fill_tiles(0, 0, 3, 0, 1, 'Solid')");
    lua.runFrame(physics::World2D::kFixedStep, physics);
    CHECK(physics.raycast({1.5f, 5.0f}, {1.5f, -5.0f}).has_value());
    lua.execute("scene.find('Map'):clear_tiles('Solid')");
    lua.runFrame(physics::World2D::kFixedStep, physics);
    CHECK_FALSE(physics.raycast({1.5f, 5.0f}, {1.5f, -5.0f}).has_value());
    CHECK_FALSE(lua.execute("scene.find('Map'):fill_tiles(0, 0, 100000, 100000, 1)").ok);
    // A layer's own tileset says which tiles there are (D-217).
    CHECK_FALSE(lua.execute("scene.find('Map'):set_tile(0, 0, 40, 'Art')").ok); // the map's has 32
    TileLayer& art = s.get<Tilemap>(map)->layers[1];
    art.tileset = "Textures/big.png";
    art.columns = art.rows = 10;
    CHECK(lua.execute("scene.find('Map'):set_tile(0, 0, 40, 'Art')").ok);
    CHECK_FALSE(lua.execute("scene.find('Map'):set_tile(0, 0, 40, 'Solid')").ok);
}

TEST_CASE("sprite animation: a clip edited as blocks keeps its events on their pictures (D-224)") {
    AnimationClip2D clip;
    clip.frames = {4, 4, 4, 5, 6, 6};
    clip.events = {{2, "late"}, {3, "five"}, {4, "six"}, {9, "never"}};
    CHECK(clipBlocks(clip) == std::vector<ClipBlock>{{4, 0, 3}, {5, 3, 1}, {6, 4, 2}});
    const AnimationClip2D before = clip;
    moveClipBlock(clip, 0, 2);
    CHECK(clip.frames == std::vector<i32>{5, 6, 6, 4, 4, 4});
    CHECK(clip.events == std::vector<AnimationClip2D::Event>{{5, "late"}, {0, "five"}, {1, "six"}, {9, "never"}});
    moveClipBlock(clip, 2, 0);
    CHECK(clip == before);
    moveClipBlock(clip, 1, 1);
    CHECK(clip == before);
    resizeClipBlock(clip, 0, 1); // the event on its third frame goes to its last
    CHECK(clip.frames == std::vector<i32>{4, 5, 6, 6});
    CHECK(clip.events == std::vector<AnimationClip2D::Event>{{0, "late"}, {1, "five"}, {2, "six"}, {9, "never"}});
    resizeClipBlock(clip, 1, 3);
    CHECK(clip.frames == std::vector<i32>{4, 5, 5, 5, 6, 6});
    CHECK(clip.events[2].frame == 4);
    removeClipBlock(clip, 1);
    CHECK(clip.frames == std::vector<i32>{4, 6, 6});
    CHECK(clip.events == std::vector<AnimationClip2D::Event>{{0, "late"}, {1, "six"}, {9, "never"}});
    insertClipCell(clip, 1, 7);
    CHECK(clip.frames == std::vector<i32>{4, 7, 6, 6});
    CHECK(clip.events[1].frame == 2);
    removeClipBlock(clip, 9);
    while (clipBlocks(clip).size() > 1) removeClipBlock(clip, 0);
    removeClipBlock(clip, 0);
    CHECK(clip.frames == std::vector<i32>{6, 6});
}

TEST_CASE("sprite animation: files round-trip; transitions, triggers, clip ends and events (M3-G step 18)") {
    using A = AnimatorController2D;
    std::vector<std::string> errors;
    const AnimationClip2D clip = parseClip("grid = 4 2\nframes = 0-2 7\nfps = 10\nloop = false\nevent = 3 land\n", errors);
    CHECK(errors.empty());
    CHECK(clip.frames == std::vector<i32>{0, 1, 2, 7});
    CHECK(framesText(clip.frames) == "0-2 7");
    CHECK(parseClip(writeClip(clip), errors) == clip);
    CHECK(clipFrameAt(clip, 0.25f) == 2);
    CHECK(clipFrameAt(clip, 5.0f) == 7); // not looping: stays on the last
    parseClip("fps = fast\nwobble = 1\n", errors);
    CHECK(errors.size() == 2);

    errors.clear();
    const std::string text = "param = speed float 0\nparam = go trigger\nstate = A 1 a.anim\nstate = B 2 dir/my clip.anim\n"
                             "start = A\ntransition = A -> B : go\ntransition = B -> A : end, speed <= 0.5\n";
    const A anim = parseAnimator(text, errors);
    CHECK(errors.empty());
    REQUIRE(anim.states.size() == 2);
    CHECK(anim.states[1].clip == "dir/my clip.anim"); // the rest of the line
    CHECK(anim.states[1].speed == 2.0f);
    CHECK(parseAnimator(writeAnimator(anim), errors) == anim);
    CHECK(checkAnimator(anim).empty());
    std::string error;
    CHECK_FALSE(parseConditions("speed >> 1", error));
    CHECK(conditionsText(*parseConditions("speed > 0.1, !grounded, end", error)) == "speed > 0.1, !grounded, end");

    // The runtime: B's clip is 2 frames at 4 fps played at speed 2, so it ends after 0.25 s.
    std::map<std::string, std::string> files{{"x.animator", text},
                                             {"a.anim", "frames = 0 1\nfps = 4\nevent = 1 tick\n"},
                                             {"dir/my clip.anim", "frames = 5 6\nfps = 4\nloop = false\nevent = 0 start\n"}};
    AnimatorSystem2D sys([&files](const std::string& p) -> std::optional<std::string> {
        const auto it = files.find(p);
        return it == files.end() ? std::nullopt : std::optional<std::string>(it->second);
    });
    Scene s;
    const EntityId e = s.create("Hero");
    s.set<SpriteRenderer>(e, {});
    s.set<Animator2D>(e, {.animator = "x.animator"});
    CHECK(sys.update(s, 0.0f).empty());
    CHECK(s.get<Animator2D>(e)->state == "A");
    const auto events = sys.update(s, 1.0f); // A loops through 4 steps: tick on frames 1 and 3
    CHECK(events.size() == 2);
    std::string why;
    CHECK(sys.setParam(s, e, "go", 1.0f, A::Param::Type::Trigger, why));
    CHECK_FALSE(sys.setParam(s, e, "go", 1.0f, A::Param::Type::Float, why)); // a trigger isn't a number
    const auto toB = sys.update(s, 0.0f);
    CHECK(s.get<Animator2D>(e)->state == "B");
    CHECK(*sys.param(s, e, "go", why) == 0.0f); // used up
    CHECK(toB.size() == 1);                     // B's frame 0 event
    CHECK(s.get<SpriteRenderer>(e)->firstFrame == 5);
    sys.update(s, 0.2f);
    CHECK(s.get<Animator2D>(e)->state == "B"); // its clip hasn't played through
    sys.update(s, 0.1f);
    sys.update(s, 0.0f);
    CHECK(s.get<Animator2D>(e)->state == "A"); // end, and speed 0 <= 0.5
    CHECK(sys.play(s, e, "B", why));
    CHECK_FALSE(sys.play(s, e, "C", why));
}

TEST_CASE("localization: string files, fallbacks, and the language put back when the game stops (M3-G step 19)") {
    std::vector<std::string> errors;
    const auto en = parseStrings("# c\nmenu.start = Start\nhelp = a\\nb \\\\ c\nbroken line\n = no key\nmenu.start = again\n", errors);
    CHECK(errors.size() == 3); // no '=', no key, twice
    CHECK(en.at("help") == "a\nb \\ c");
    CHECK(en.at("menu.start") == "again");
    Localization& loc = strings();
    const Localization saved = loc;
    loc.set({{"en", {{"a", "A"}, {"b", "B"}}}, {"pt", {{"a", "Á"}}}}, "en");
    CHECK(loc.get("a") == "A");
    CHECK(loc.setLanguage("pt"));
    CHECK(loc.get("a") == "Á");
    CHECK(loc.get("b") == "B");     // the default language's
    CHECK(loc.get("zz") == "zz");   // the key itself
    CHECK_FALSE(loc.setLanguage("fr"));
    CHECK(loc.language() == "pt");
    CHECK(loc.languages() == std::vector<std::string>{"en", "pt"});

    loc.setLanguage("en");
    Scene s;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    lua.execute("text.set_language('pt')");
    CHECK(loc.language() == "pt");
    lua.shutdown(); // the editor's Stop: the language Play started with
    CHECK(loc.language() == "en");
    loc = saved;
}

TEST_CASE("gameplay rewind: an object records its past, goes back to it, and shows ghosts (TODO 4.10, D-285)") {
    Files fs;
    fs.files["a.lua"] = R"(
function on_start(self) self:record(1) self:ghosts(3, 0.2, 0.6) end
function on_update(self, dt) self.position = self.position + vec(1, 0, 0) end
)";
    Scene s;
    const EntityId a = scripted(s, "A", "a.lua");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs.loader());
    lua.startScripts();
    for (int i = 0; i < 10; ++i) lua.runFrame(0.1f, physics); // x 1 to 10, a sample after each frame
    REQUIRE(s.get<scene::Rewind>(a));
    CHECK(s.transform(a).position.x == doctest::Approx(10.0f));

    // Ghosts: 0.2 s apart back from the newest, fading.
    const std::vector<scene::RewindGhost> ghosts = scene::rewindGhosts(*s.get<scene::Rewind>(a), s.transform(a).position);
    REQUIRE(ghosts.size() == 3);
    CHECK(ghosts[0].offset.x == doctest::Approx(-2.0f));
    CHECK(ghosts[2].offset.x == doctest::Approx(-6.0f));
    CHECK(ghosts[0].alpha == doctest::Approx(0.6f));
    CHECK(ghosts[2].alpha < ghosts[1].alpha);

    // Rewinding 0.2 s: back two frames; what came after is forgotten, so twice goes further back.
    lua.execute("game.state.back = scene.find('A'):rewind(0.2)");
    CHECK(lua.execute("game.state.back").text.starts_with("0.2"));
    CHECK(s.transform(a).position.x == doctest::Approx(8.0f));
    lua.execute("scene.find('A'):rewind(0.2)");
    CHECK(s.transform(a).position.x == doctest::Approx(6.0f));
    // Not further than it's kept (one second, from x 0 when it started).
    lua.execute("scene.find('A'):rewind(100)");
    CHECK(s.transform(a).position.x <= 1.0f + 1e-4f);
    CHECK_FALSE(lua.execute("scene.find('A'):record(-1)").ok);
    CHECK_FALSE(lua.execute("scene.find('A'):ghosts(2, 0)").ok);
    lua.execute("scene.find('A'):record(0)"); // stops and forgets
    CHECK(s.get<scene::Rewind>(a)->samples.empty());
}

#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/SceneFile.h>

#include <chrono>
#include <chrono>
#include <filesystem>
#include <random>
#include <thread>

TEST_CASE("world streaming: cells come in around the camera, go past the unload distance, and keep their state (TODO 4.13, D-288)") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("ayana-world-" + std::to_string(std::random_device{}()));
    fs::create_directories(dir / "World");
    for (int x = 0; x < 5; ++x) { // five cells along x, ten units each, a thing in each
        Scene cell("Cell");
        const EntityId t = cell.create(std::format("Thing {}", x));
        cell.transform(t).position = {static_cast<float>(x) * 10.0f + 5.0f, 0.0f, 5.0f};
        cell.set(t, scene::MeshRenderer{});
        cell.create("Nothing to see");
        REQUIRE(scene::saveSceneFile(cell, dir / "World" / std::format("cell_{}_0.scene", x)));
    }
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));

    Files fs2;
    Scene s;
    const EntityId world = s.create("World");
    scene::WorldStreamer streamer;
    streamer.cellSize = 10.0f;
    streamer.loadDistance = 15.0f;
    streamer.unloadDistance = 25.0f;
    streamer.around = "Eye";
    s.set(world, streamer);
    const EntityId eye = s.create("Eye");
    PhysicsSystem2D physics;
    physics.start(s);
    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, fs2.loader());
    lua.setAssets(&db);
    lua.startScripts();
    const auto find = [&](const char* name) {
        for (const EntityId e : s.all())
            if (s.name(e) == name) return e;
        return scene::kNoEntity;
    };
    const auto settle = [&] { // read on worker threads: frames until nothing more comes in
        for (int i = 0; i < 400; ++i) {
            const auto before = lua.streamingStats();
            lua.runFrame(1.0f / 60.0f, physics);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            const auto after = lua.streamingStats();
            if (i > 20 && after.loaded == before.loaded && after.unloaded == before.unloaded) return;
        }
    };

    s.transform(eye).position = {5.0f, 0.0f, 5.0f}; // over cell 0: it and cell 1 are within 15
    settle();
    CHECK(find("Thing 0") != scene::kNoEntity);
    CHECK(find("Thing 1") != scene::kNoEntity);
    CHECK(find("Thing 2") == scene::kNoEntity);
    CHECK(lua.streamingStats().in == 2);
    s.transform(find("Thing 0")).position.y = 7.0f; // something happened to it in the game

    CHECK(lua.streamingStats().seen == 0); // Far Distance is off
    s.get<scene::WorldStreamer>(world)->farDistance = 42.0f; // as far as cell 4's middle, 40 away
    settle();
    CHECK(lua.streamingStats().in == 2);
    CHECK(s.farCells().size() == 3);
    for (const auto& cell : s.farCells()) {
        REQUIRE(cell->models.size() == 1); // its model and nothing else
        CHECK(cell->models[0].place.cols[3].x > 20.0f);
    }
    CHECK(find("Thing 2") == scene::kNoEntity); // scripts don't see it
    s.transform(eye).position = {45.0f, 0.0f, 5.0f}; // cell 0 goes, and is shown as it was left
    settle();
    bool left = false;
    for (const auto& cell : s.farCells())
        for (const auto& m : cell->models) left |= m.place.cols[3].x < 10.0f && m.place.cols[3].y == 7.0f;
    CHECK(left);
    CHECK(s.farCells().size() == 3);
    s.get<scene::WorldStreamer>(world)->farDistance = 0.0f;
    s.transform(eye).position = {5.0f, 0.0f, 5.0f};
    settle();
    CHECK(s.farCells().empty());

    s.transform(eye).position = {45.0f, 0.0f, 5.0f}; // over cell 4: 0 and 1 are past 25, 3 and 4 come in
    settle();
    CHECK(find("Thing 0") == scene::kNoEntity);
    CHECK(find("Thing 4") != scene::kNoEntity);
    CHECK(lua.streamingStats().unloaded >= 2);

    s.transform(eye).position = {5.0f, 0.0f, 5.0f}; // back: cell 0 as it was when it went, not as in its file
    settle();
    REQUIRE(find("Thing 0") != scene::kNoEntity);
    CHECK(s.transform(find("Thing 0")).position.y == doctest::Approx(7.0f));
    CHECK(find("Thing 4") == scene::kNoEntity);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("sprite skins: scripts turn bones on top of the clips (D-299)") {
    Scene s;
    const EntityId e = s.create("Arm");
    SpriteSkin skin;
    skin.bones = {{"Upper", -1, {0, 0}, 90.0f, 1.0f}, {"Lower", 0, {0, 1}, 90.0f, 1.0f}};
    s.set<SpriteSkin>(e, skin);
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    CHECK(lua.execute("scene.find('Arm'):turn_bone('Lower', 30)").text == "true");
    REQUIRE(s.get<SpriteSkin>(e)->turns.size() == 1);
    CHECK(s.get<SpriteSkin>(e)->turns[0].second == doctest::Approx(30.0f));
    CHECK(lua.execute("scene.find('Arm'):turn_bone('Lower', 45)").text == "true");
    CHECK(s.get<SpriteSkin>(e)->turns[0].second == doctest::Approx(45.0f)); // set again, not added
    const auto missing = lua.execute("scene.find('Arm'):turn_bone('Tail', 10)");
    CHECK_FALSE(missing.ok); // an error naming the bone
    CHECK(missing.text.find("no bone called 'Tail'") != std::string::npos);
    CHECK(lua.execute("scene.find('Arm'):turn_bone('Lower', 0)").text == "true");
    CHECK(s.get<SpriteSkin>(e)->turns.empty()); // 0: the clips have it all again
}
