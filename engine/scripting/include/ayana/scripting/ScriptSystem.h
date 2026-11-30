#pragma once

#include "ayana/core/Diagnostic.h"
#include "ayana/core/Types.h"
#include "ayana/scene/PhysicsSystem2D.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::platform {
class InputState;
}
namespace ayana::audio {
class AudioEngine;
}

namespace ayana::scripting {

namespace api {
struct Context;
}

// Runs Luau scripts against a scene (docs/SCRIPTING.md has the Lua API).
//
// One Luau VM per system. Every LuaScript component gets its own sandboxed
// thread, so a script's globals belong to its entity. Callbacks (D-094):
// on_enable, on_start, on_fixed_update(step), on_update(dt), on_late_update(dt),
// on_disable, on_destroy, on_trigger_enter/exit(other) and
// on_collision_enter/exit(other); each gets `self` first. A script that raises an error is
// paused (logged once) until its file changes. Each call has a 1 s budget so
// an endless loop can't freeze the editor.
class ScriptSystem {
public:
    // Other script runtimes riding on this one's lifecycle: C# (D-057), C++ modules (D-060). Calls come in the same
    // order as the Lua callbacks, so every language sees the same frame; listeners in the order they were added.
    class Listener {
    public:
        enum class PhysicsEvent : u8 { TriggerEnter, TriggerExit, CollisionEnter, CollisionExit };
        virtual ~Listener() = default;
        virtual void scriptsStarted() {}  // after the Lua scripts' on_start (startScripts)
        // Make the instances match the scene: create, enable, start, disable and remove (D-094).
        virtual void sync() {}
        virtual void update(float /*dt*/) {} // after the Lua scripts' on_update, before destroyed objects go
        virtual void fixedUpdate(float /*step*/) {}
        virtual void lateUpdate(float /*dt*/) {}
        virtual void spawned(const std::vector<scene::EntityId>& /*created*/) {} // scene.spawn copies
        virtual void destroying(scene::EntityId /*e*/) {} // each object (and descendant) about to be destroyed
        virtual void physicsEvent(scene::EntityId /*self*/, scene::EntityId /*other*/, PhysicsEvent /*kind*/) {}
    };
    void addListener(Listener* listener);
    void removeListener(Listener* listener);
    // What the script API acts on; the C ABI (C#, C++ modules) uses the same context.
    api::Context& context();

    // Returns the source of a script asset, or nullopt if it can't be read.
    using SourceLoader = std::function<std::optional<std::string>(const std::string& path)>;

    ScriptSystem();
    ~ScriptSystem();
    ScriptSystem(const ScriptSystem&) = delete;
    ScriptSystem& operator=(const ScriptSystem&) = delete;

    // Creates the VM bound to `scene`. `physics`, `input` and `audio` are optional
    // (the editor's Console VM runs on the edit scene without physics or input).
    void init(scene::Scene& scene, scene::PhysicsSystem2D* physics, const platform::InputState* input,
              SourceLoader loader, audio::AudioEngine* audio = nullptr);
    void shutdown();
    bool initialized() const;

    // Starts Audio Sources marked "play on start", loads every enabled
    // LuaScript in the scene and calls on_start.
    void startScripts();
    // One frame of a running game, in order: sync, on_update, then each physics step with on_fixed_update before
    // it, trigger / collision callbacks, on_late_update, and the game.restart() request.
    void runFrame(float dt, scene::PhysicsSystem2D& physics);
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
    // Runs a pending restart request. Call after update() / dispatchPhysicsEvents().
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

    // Deterministic runs (headless playtests): time() returns `seconds` instead of the clock, and
    // math.random starts from `seed`.
    void setSimulatedTime(std::optional<double> seconds);
    void seedRandom(i32 seed);

    usize instanceCount() const;

    struct Impl; // opaque (the Lua bindings in ScriptSystem.cpp use it)

private:
    std::unique_ptr<Impl> m;
};

} // namespace ayana::scripting
