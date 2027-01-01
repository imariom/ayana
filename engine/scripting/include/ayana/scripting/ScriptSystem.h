#pragma once

#include "ayana/core/Diagnostic.h"
#include "ayana/assets/Mods.h"
#include "ayana/assets/Project.h"
#include "ayana/core/Types.h"
#include "ayana/scene/DebugDraw.h"
#include "ayana/scene/Simulation.h"
#include "ayana/scene/AssetPreloader.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/Ui.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace ayana::scene {
class SenseSystem;
class BehaviorSystem;
}
namespace ayana::platform {
class InputState;
}
namespace ayana::audio {
class AudioEngine;
}

namespace ayana::scripting {

namespace api {
struct Context;
struct CallbackValue;
struct DisplaySettings;
}

// Runs a scene's scripts (docs/SCRIPTING.md). It runs the Luau ones itself, and decides for every language which
// scripts exist and in what order they are called: the objects in Hierarchy order, and on each object the order
// of its Scripts list, whatever the language (D-096). C# and C++ plug in as Backends.
//
// One Luau VM per system. Every Lua script gets its own sandboxed thread, so a script's globals belong to it.
// Callbacks (D-094): on_enable, on_start, on_fixed_update(step), on_update(dt), on_late_update(dt),
// on_disable, on_destroy, on_trigger_enter/exit(other), on_collision_enter/exit(other) and
// on_scene_loaded(path); each gets `self` first. A script that raises an error is paused (logged once) until its
// file changes. Each call has a 1 s budget so an endless loop can't freeze the editor.
// World streaming (D-288): how many cells came in and went since Play started, and how many are in now.
struct StreamingStats {
    u64 loaded = 0, unloaded = 0;
    u32 in = 0;
    u32 seen = 0; // not in, but shown far away (D-467)
    double longestMs = 0.0; // the most a frame spent on it: deciding, and putting a cell in or taking one out
};

class Online; // Online.h

class ScriptSystem {
public:
    // Another script language: C# (D-057), C++ modules (D-060). A script is known by a handle that this system
    // gives it; calls for a handle the backend no longer has (or never made) are ignored.
    class Backend {
    public:
        enum class Phase : u8 { Start, Update, FixedUpdate, LateUpdate }; // the values the C protocol uses
        enum class PhysicsEvent : u8 { TriggerEnter, TriggerExit, CollisionEnter, CollisionExit };
        virtual ~Backend() = default;
        virtual scene::ScriptLanguage language() const = 0;
        // Makes the script's object, switched off. False if it can't (unknown class, a throwing constructor):
        // it isn't tried again while the entry stays the same.
        virtual bool createScript(u64 handle, scene::EntityId e, const scene::ScriptEntry& entry) = 0;
        virtual void setScriptEnabled(u64 handle, bool on) = 0; // OnEnable / OnDisable
        // Calls the phase's callback on each of these, in order, skipping the ones that can't take it (off,
        // paused, not started; for Start, already started).
        virtual void runScripts(Phase phase, std::span<const u64> handles, float dt) = 0;
        virtual void destroyScript(u64 handle) = 0; // OnDisable, OnDestroy, and it's gone
        virtual void scriptPhysicsEvent(u64 handle, scene::EntityId other, PhysicsEvent kind) = 0;
        // Calls a method by name with the element that sent it (game UI events, D-108). False if the script has none.
        virtual bool callMethod(u64 /*handle*/, std::string_view /*method*/, scene::EntityId /*sender*/) { return false; }
        // A timer or event handler the script registered (M3-G step 4, D-176), by the id the engine gave it; `last`:
        // the engine forgets it after this call (a one-shot timer). Unknown if the script has nothing under that id
        // (the code was reloaded): the engine drops it. Skipped: the script is paused after an error.
        enum class CallbackResult : int { Unknown = 0, Ran = 1, Skipped = 2 }; // the C protocol's values
        virtual CallbackResult invokeCallback(u64 /*handle*/, i64 /*id*/, const api::CallbackValue& /*value*/,
                                              bool /*last*/) {
            return CallbackResult::Unknown;
        }
        // OnSceneLoaded(path) on a started script that is on (M3-G step 6, D-178).
        virtual void sceneLoaded(u64 /*handle*/, std::string_view /*path*/) {}
        // OnAnimationEvent(name) on a started script that is on: its object's animator reached a clip's event
        // (M3-G step 18, D-190).
        virtual void animationEvent(u64 /*handle*/, std::string_view /*name*/) {}
        // A running script's properties (D-317): what the Inspector changed, and what they are now (`source`: its class).
        virtual void setScriptProperties(u64 /*handle*/, std::span<const scene::ScriptProperty> /*values*/) {}
        virtual std::vector<scene::ScriptProperty> scriptProperties(u64 /*handle*/, std::string_view /*source*/) { return {}; }
        virtual void beginUpdate() {}    // once a frame, before any OnUpdate
        virtual void scriptsStarted(usize /*count*/) {} // after startScripts, with how many of its scripts run
    };
    // The properties of a running script, by its entry's id: the editor's Inspector sets them and shows them (D-317).
    // Empty when it doesn't run.
    void setScriptProperties(scene::EntityId entity, const Guid& script, std::span<const scene::ScriptProperty> values);
    std::vector<scene::ScriptProperty> scriptProperties(scene::EntityId entity, const Guid& script);
    // Adding one makes its language's scripts exist from the next sync() (or startScripts()). Removing one
    // forgets its scripts without calling them: the backend destroys its own.
    void addBackend(Backend* backend);
    void removeBackend(Backend* backend);
    // A new build of a backend takes over the running scripts, with their handles (C++ hot reload).
    void replaceBackend(Backend* from, Backend* to);
    // OnStart on the scripts that are on and haven't started.
    void startPending();
    // Game UI events (D-108), delivered at the start of the next update, after new scripts are made: a button's
    // click calls its On Click method on the target's scripts, every language, in the list's order.
    void queueUiEvents(const std::vector<scene::UiEvent>& events);
    // Plays the UI's sounds (buttons' state sounds, polish 3.16) on the game's audio engine.
    void playUiSounds(const std::vector<std::string>& sounds);
    // What the script API acts on; the C ABI (C#, C++ modules) uses the same context.
    api::Context& context();

    // Returns the source of a script asset, or nullopt if it can't be read.
    using SourceLoader = std::function<std::optional<std::string>(const std::string& path)>;

    ScriptSystem();
    ~ScriptSystem();
    ScriptSystem(const ScriptSystem&) = delete;
    ScriptSystem& operator=(const ScriptSystem&) = delete;

    // Creates the VM bound to `scene`. `simulation` is a scene::Simulation, or a single system such as
    // scene::PhysicsSystem2D (D-240). It, `input` and `audio` are optional
    // (the editor's Console VM runs on the edit scene without physics or input).
    void init(scene::Scene& scene, scene::SimulationSystem* simulation, const platform::InputState* input,
              SourceLoader loader, audio::AudioEngine* audio = nullptr);
    // `restarting`: another init() follows, of the same game (game.restart): a multiplayer session goes on through it (D-401).
    void shutdown(bool restarting = false);
    bool initialized() const;

    // Multiplayer from the start, without the game's own menu (D-401): the player's --host, --join and --server, the editor's Play with several
    // players. Before startScripts(); once, not again after a restart.
    struct OnlineStart {
        enum class Kind : u8 { Alone, Host, Server, Join } kind = Kind::Alone;
        std::string address; // Join
        u16 port = 7777;     // Host, Server
        u32 players = 8;
        std::string name, password;
        bool local = false; // only programs on this computer can join
    };
    void setOnlineStart(OnlineStart start);
    // What a panel shows of the session.
    struct OnlineStatus {
        bool online = false, hosting = false, joining = false;
        u16 port = 0;  // the host's
        u32 self = 0;  // this computer's player
        struct Player {
            u32 id = 0;
            std::string name;
            int pingMs = -1;
            float lost = 0.0f;
        };
        std::vector<Player> players;
        usize objects = 0;
        u64 bytesIn = 0, bytesOut = 0; // so far, of the shared scene
        float error = 0.0f; // how far this player's own objects were off at the host's last answer
        std::string problem;
    };
    OnlineStatus onlineStatus() const;
    bool online() const; // in a session, or on the way into one

    // Starts Audio Sources marked "play on start", creates every enabled script in the scene, enables them all
    // and then starts them all.
    void startScripts();
    // One frame of a running game, in order: sync, on_update, then each physics step with on_fixed_update before
    // it, trigger / collision callbacks, on_late_update, and the game.restart() / game.quit() request. `dt` is real
    // seconds; the frame runs on game time (dt times the time scale, 0 while paused, D-175), which it returns: pass
    // that to Scene::update.
    float runFrame(float dt, scene::SimulationSystem& simulation);
    // The time scale the current frame runs at: 0 while paused, 1 when there are no scripts.
    float gameTimeScale() const;
    // The parts of a frame (runFrame calls them; tests may call them alone).
    void sync(); // scripts match the scene: new ones start, switched off ones are disabled, removed ones destroyed
    // sync(), then on_update on every script, then destroy() requests.
    void update(float dt);
    void fixedUpdate(float step);
    void lateUpdate(float dt);
    // Calls trigger / collision callbacks for the last physics step.
    void dispatchPhysicsEvents();
    // What a reload did: how many objects run the file, and the errors it raised (compile errors, and
    // runtime errors from re-running the file or a first on_start). Errors are logged as well.
    struct ReloadResult {
        usize instances = 0;
        std::vector<Diagnostic> diagnostics;
        bool ok() const { return diagnostics.empty(); }
    };
    // Reloads a changed script file in every instance that uses it (state kept).
    ReloadResult reload(const std::string& path);
    // Compiles `source` without running it: the syntax error, if any, located in `path`.
    static std::optional<Diagnostic> checkSyntax(const std::string& path, std::string_view source);
    // Reloads every script file in use.
    void reloadAll();

    // When false, input.* reports nothing (e.g. while typing in an editor field).
    void setInputEnabled(bool enabled);
    // The game camera's visible size in world units (game.view_size() in Lua).
    void setViewSize(math::vec2 size);
    // Called (once, after the current update) when a script calls game.restart().
    void setRestartHandler(std::function<void()> handler);
    // Called (once, after the current update) when a script calls game.quit().
    void setQuitHandler(std::function<void()> handler);
    // Reads a scene asset for scene.load (M3-G step 6, D-178): the scene, or nullopt with `error` set.
    using SceneLoader = std::function<std::optional<scene::Scene>(const std::string& path, std::string& error)>;
    // Lets scripts load scenes; `current` is the asset path of the scene the game started in (scene.current()).
    // Without a loader, scene.load is an error. Call after init().
    void setSceneLoader(SceneLoader loader, std::string current);
    // What assets.preload and assets.progress use (D-206). Null: preloading is an error. Call after init().
    void setPreloader(scene::AssetPreloader* preloader);
    // Where the tilesets' terrains come from (set_terrain, D-222). Null: tilesets have none. Call after init().
    void setAssets(const assets::AssetDatabase* database);
    // The textures that scripts made (D-375), before the scene is drawn; without a running game, none.
    void showPictures(render::TextureCache& textures) const;
    StreamingStats streamingStats() const; // D-288
    // Called after scene.load / load_additive / unload switched the scene, before on_scene_loaded: the host
    // refreshes what it took from the scene (the game camera's view size, ...).
    void setSceneChangedHandler(std::function<void()> handler);
    // Where save.* keeps its data (M3-G step 8, D-180): SaveData::userFolder in a shipped game, projectFolder in the
    // editor and playtests. Without it, values live in memory only. Call after init(); shutdown() writes them.
    void setSaveFolder(const std::filesystem::path& folder);
    // analytics.* (D-383): the project's address. `send`: a finished game; otherwise events are only logged. After setSaveFolder.
    void setAnalytics(const assets::Project& project, bool send);
    // mods.* (D-408): the player's, where the game allows them, and then other players need the same ones. Before setInputActions.
    void setMods(assets::Mods* mods);
    const scene::SenseSystem* senses() const; // who notices whom (D-410), for the editor to draw
    const scene::BehaviorSystem* behaviors() const; // and what they're doing (D-411)
    // The main scene's asset path (scene.current()).
    std::string currentScene() const;
    // The game's screen (M3-G step 9, D-181): its size in pixels, pixels per point, and the mouse in pixels from the
    // top left. input.mouse_position / mouse_world read it. Call each frame before update().
    void setScreen(math::vec2 sizePixels, float density, math::vec2 pointerPixels);
    // What scripts asked of the mouse cursor (input.set_cursor_visible / set_cursor_locked); the host applies it.
    struct CursorRequest {
        bool visible = true;
        bool locked = false;
    };
    CursorRequest cursor() const;
    // Starts a rumble on the gamepad with this platform id (input.rumble): true if the pad can rumble.
    using RumbleHandler = std::function<bool(u32 gamepadId, float low, float high, float seconds)>;
    void setRumbleHandler(RumbleHandler handler);
    // The project's input actions (Project Settings > Input, M3-G step 10, D-182) plus the built-in ones, with the
    // player's rebinds read back from save data. Without a project, the built-ins only (init() starts there). Call
    // after setSaveFolder.
    void setInputActions(const assets::Project* project);
    // The screen fade now (screen.fade, M3-G step 11): linear color and alpha (0: nothing to draw).
    math::vec4 screenFade() const;
    // Debug drawing (draw.*, M3-G step 14, D-186): on by default in a debug build, off in a release one; the player
    // turns it on with --debug-draw, the editor and headless playtests always.
    void setDebugDrawing(bool on);
    // Adds the debug shapes to a 2D view's `world`, through its camera (call after the game UI, with the fade).
    void drawDebug(render::RenderWorld& world, const render::Camera2D& camera, math::vec2 viewportPixels, float density,
                   render::TextureCache* textures, render::FontCache* fonts) const;
    void drawDebug(render::RenderWorld& world, const render::Camera& camera, math::vec2 viewportPixels, float density,
                   render::FontCache* fonts) const; // a 3D view
    const scene::DebugDraw* debugDraw() const;
    // Display settings (M3-G step 19, D-191). The host reports what it shows (after init, and whenever no request
    // waits); scripts' setters raise displayVersion; the host applies display() when it differs from the last
    // version it applied.
    void setDisplay(const api::DisplaySettings& actual);
    api::DisplaySettings display() const;
    u32 displayVersion() const;
    // Forgets an animator or clip file read before (the editor saved it), so Play uses the new one.
    void invalidateAnimation(std::string_view path);
    // Adds the fade over everything in `world` (after the game UI), for a screen of this many pixels, in the cache's
    // white texture (without a cache, nothing is drawn).
    void drawScreenFade(render::RenderWorld& world, math::vec2 screenPixels, render::TextureCache* textures) const;
    // Runs a pending quit, restart or scene request (in that order of precedence). Call after update() /
    // dispatchPhysicsEvents().
    void processRequests();

    struct Result {
        bool ok = true;
        std::string text; // returned values (tostring'd, tab separated) or the error
    };
    // Runs a chunk in a shared Console environment. An expression is
    // evaluated and its value returned ("1 + 2" -> "3").
    Result execute(std::string_view source);

    // Values as JSON (headless playtest reports, D-055): the value of a Lua expression in the Console
    // environment ("scene.find('Player').position", "game.state.score"), and a script's own top-level
    // variable on an object. Vectors are [x, y, z], entities {"entity": name}, tables objects or arrays;
    // `text` holds the JSON (or the error).
    Result evaluateJson(std::string_view expression);
    Result scriptVariableJson(scene::EntityId entity, std::string_view variable);

    // For a host with a library of its own for the scripts it runs: the editor's extensions (D-407, LuaHost.h).
    // `open` leaves the library, a table, on the stack; init() puts it in as `name`. Kept across init().
    void setHostLibrary(std::string name, std::function<void(lua_State*)> open);
    // Runs a whole file in the Console environment: what's wrong with it, if anything ("path:line: ...").
    std::optional<std::string> runFile(const std::string& path, std::string_view source);
    lua_State* hostState(); // the Console environment's; null before init()
    // Calls the function below its `arguments` on that stack, within the time and memory a script has. Its error, if it raised one.
    std::optional<std::string> call(lua_State* L, int arguments, int results);
    u64 sceneWrites() const; // how many times Lua has set something of an object or a component

    // Deterministic runs (headless playtests): time() returns `seconds` instead of the clock, and
    // math.random starts from `seed`.
    void setSimulatedTime(std::optional<double> seconds);
    void seedRandom(i32 seed);

    usize instanceCount() const; // Lua scripts that exist

    // The Lua scripts' memory, all together (D-098). A script that needs more than the limit gets an error, is
    // paused, and what it held is freed. (C# and C++ memory isn't limited.)
    static constexpr usize kLuaMemoryLimit = usize{512} << 20;
    void setLuaMemoryLimit(usize bytes); // for tests; kept across init()
    usize luaMemory() const;             // bytes in use

    struct Impl; // opaque (the Lua bindings in ScriptSystem.cpp use it)

private:
    std::unique_ptr<Impl> m;
    std::unique_ptr<Online> m_online; // outlives a run: game.restart isn't leaving
    OnlineStart m_onlineStart;
    usize m_luaMemoryLimit = kLuaMemoryLimit;
    std::string m_hostLibrary; // setHostLibrary
    std::function<void(lua_State*)> m_openHostLibrary;
    std::optional<bool> m_debugDrawing; // setDebugDrawing; unset: the build's default
    static constexpr int kMaxQuickRestarts = 10;
    int m_quickRestarts = 0; // restarts in a row that came as a run started
};

} // namespace ayana::scripting
