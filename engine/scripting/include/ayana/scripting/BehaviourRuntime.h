#pragma once

// Behaviour scripts that live in a native-code boundary (D-057, D-060): C# (through hostfxr or a NativeAOT
// library) and C++ gameplay modules. They all speak the same small C protocol, exported as ayana_* functions:
//
//   ayana_initialize(const AyanaApi*, AyanaContext*)   connect to the engine (the generated C ABI, D-054)
//   ayana_load_static_game()                           describe the compiled-in classes ("class"/"prop" lines)
//   ayana_load_game(path) / ayana_reload_game(path)    load / hot-reload code from a file (C#, optional)
//   ayana_create(script, entity, class, overrides)     a script instance, known by the handle `script` from
//                                                      now on; overrides are "name\tvalue" lines
//   ayana_set_enabled(script, on)                      switch it on or off (OnEnable / OnDisable)
//   ayana_run(scripts, count, phase, dt)               OnStart (phase 0), OnUpdate (1), OnFixedUpdate (2) or
//                                                      OnLateUpdate (3) on these, in this order
//   ayana_begin_update()                               once a frame, before any OnUpdate (C#, optional)
//   ayana_call(script, method, sender)                 a method by name (game UI events); 1 if it has it
//   ayana_invoke(script, id, kind, number, x, y, z,    a timer or event handler the script registered (M3-G
//                entity, text, length, last)           step 4, D-176) with its value: 1 ran, 2 skipped (paused),
//                                                      0 unknown
//   ayana_scene_loaded(script, path, length)           OnSceneLoaded(path) after a scene load (M3-G step 6,
//                                                      D-178; optional)
//   ayana_set_properties(script, "name\tvalue" lines)  the Inspector changed them while playing (D-317, optional)
//   ayana_get_properties(script)                       what they are now, the same way (D-317, optional)
//   ayana_animation_event(script, name, length)        OnAnimationEvent(name) at an animator clip's event (M3-G
//                                                      step 18, D-190; optional)
//   ayana_destroy(script)                              it goes (OnDisable, OnDestroy)
//   ayana_physics_event(script, other, kind) / destroy_all / instance_count / free_text
//   ayana_debugger_attached()                          1 while a managed debugger is attached (C#, optional)
//
// BehaviourRuntime plugs one such library into a ScriptSystem (as its Backend). The ScriptSystem decides which
// scripts exist and in what order they run, together with the Lua ones; they share the API context, destroy
// queue and physics events.

#include "ayana/scripting/ScriptProperties.h"
#include "ayana/scripting/ScriptSystem.h"

#include <ayana/ayana_api.h>
#include <ayana/scene/Components.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::scripting {

// A Behaviour class and its script properties with their default values.
struct ScriptClass {
    std::string name;
    std::vector<PropertyDecl> properties;
    const PropertyDecl* find(std::string_view property) const;
};

// A native library (dlopen / LoadLibrary).
class NativeLibrary {
public:
    NativeLibrary() = default;
    NativeLibrary(const NativeLibrary&) = delete;
    NativeLibrary& operator=(const NativeLibrary&) = delete;
    ~NativeLibrary(); // doesn't close: call close() for libraries that may be unloaded (not NativeAOT ones)
    bool open(const std::filesystem::path& path, std::string& error);
    void close();
    void* symbol(const char* name) const;
    bool isOpen() const { return m_handle != nullptr; }

private:
    void* m_handle = nullptr;
};

class BehaviourRuntime : public ScriptSystem::Backend {
public:
    // `resolve(method, exportName, error)`: the entry point's function pointer (method: the C# method name, e.g.
    // "LoadGame"; exportName: "ayana_load_game").
    using Resolver = std::function<void*(std::string_view method, const char* exportName, std::string& error)>;
    BehaviourRuntime(scene::ScriptLanguage language, Resolver resolve);
    ~BehaviourRuntime() override;
    BehaviourRuntime(const BehaviourRuntime&) = delete;
    BehaviourRuntime& operator=(const BehaviourRuntime&) = delete;

    // The compiled-in classes (a C++ module, a NativeAOT library). Running scripts are destroyed first.
    bool loadStatic(std::string& error);
    // Code from a file (C#: Game.dll). Running scripts are destroyed first.
    bool loadAssembly(const std::filesystem::path& path, std::string& error);
    struct ReloadStats {
        int kept = 0, dropped = 0;
    };
    // Hot reload from a file while scripts run (C#, D-058): instances keep their fields.
    bool reloadAssembly(const std::filesystem::path& path, std::string& error, ReloadStats* stats = nullptr);
    // Code that was unloaded and is still alive after a full collection (C# tests; 0 elsewhere).
    int oldContextsAlive() const;
    // C++ module hot reload (D-061): the running instances as text (ayana_capture_state; "" if unsupported).
    std::string captureState();
    // This build takes over `old`'s running game: its place in the ScriptSystem, with the same script handles,
    // and the instances recreated from `state` without OnStart (ayana_restore_state). `old` ends up detached.
    // False (and `old` untouched) if this build can't join the game; `restored` is false if it can't restore.
    bool takeOver(BehaviourRuntime& old, const std::string& state, ReloadStats& stats, bool& restored,
                  std::string& error);
    ScriptSystem* attachedTo() const { return m_scripts; }
    // A debugger the runtime can see is attached (C#: Debugger.IsAttached). False without the entry point.
    bool debuggerAttached() const { return m_fn.debuggerAttached && m_fn.debuggerAttached() != 0; }

    bool loaded() const { return m_loaded; }
    const std::vector<ScriptClass>& classes() const { return m_classes; }
    const ScriptClass* findClass(std::string_view name) const;
    const std::string& languageName() const { return m_languageName; }

    // Play: the scripts act on `scripts`' API context and follow its callbacks (scriptsStarted creates them).
    bool attach(ScriptSystem& scripts, std::string& error);
    // Stop: every instance goes.
    void detach();
    bool attached() const { return m_scripts != nullptr; }
    int instanceCount() const;
    // Forgets the entry points (the library is about to be unloaded: C++ module reload). Instances go first.
    void unbind();

    // ScriptSystem::Backend
    scene::ScriptLanguage language() const override { return m_language; }
    bool createScript(u64 handle, scene::EntityId e, const scene::ScriptEntry& entry) override;
    void setScriptEnabled(u64 handle, bool on) override;
    void runScripts(Phase phase, std::span<const u64> handles, float dt) override;
    void destroyScript(u64 handle) override;
    void scriptPhysicsEvent(u64 handle, scene::EntityId other, PhysicsEvent kind) override;
    void beginUpdate() override;
    bool callMethod(u64 handle, std::string_view method, scene::EntityId sender) override;
    CallbackResult invokeCallback(u64 handle, i64 id, const api::CallbackValue& value, bool last) override;
    void sceneLoaded(u64 handle, std::string_view path) override;
    void animationEvent(u64 handle, std::string_view name) override;
    void setScriptProperties(u64 handle, std::span<const scene::ScriptProperty> values) override;
    std::vector<scene::ScriptProperty> scriptProperties(u64 handle, std::string_view className) override;
    void scriptsStarted(usize count) override;

private:
    bool bind(std::string& error);
    bool describe(unsigned char* text, const std::string& source, std::string& error);
    // Connects the library to `scripts`' API context.
    bool initialize(ScriptSystem& scripts, std::string& error);

    scene::ScriptLanguage m_language;
    std::string m_languageName;
    Resolver m_resolve;
    ScriptSystem* m_scripts = nullptr;
    bool m_loaded = false;
    std::vector<ScriptClass> m_classes;
    struct Fns {
        int (*initialize)(const AyanaApi*, AyanaContext*) = nullptr;
        unsigned char* (*loadStaticGame)() = nullptr;
        unsigned char* (*loadGame)(const char*) = nullptr;   // optional
        unsigned char* (*reloadGame)(const char*) = nullptr; // optional
        int (*oldContextsAlive)() = nullptr;                 // optional
        unsigned char* (*captureState)() = nullptr;          // optional (C++ modules)
        int (*restoreState)(const char*, int*) = nullptr;    // optional (C++ modules)
        int (*debuggerAttached)() = nullptr;                 // optional (C#)
        void (*freeText)(unsigned char*) = nullptr;
        int (*create)(u64, u64, const char*, const char*) = nullptr;
        void (*setEnabled)(u64, int) = nullptr;
        void (*run)(const u64*, int, int, float) = nullptr;
        void (*beginUpdate)() = nullptr; // optional (C#)
        int (*call)(u64, const char*, u64) = nullptr; // optional (modules built before D-108)
        // optional (built before M3-G step 4)
        int (*invoke)(u64, i64, int, double, float, float, float, u64, const char*, int, int) = nullptr;
        void (*sceneLoaded)(u64, const char*, int) = nullptr; // optional (built before M3-G step 6)
        void (*animationEvent)(u64, const char*, int) = nullptr; // optional (built before M3-G step 18)
        // optional (built before D-317)
        void (*setProperties)(u64, const char*) = nullptr;
        unsigned char* (*getProperties)(u64) = nullptr;
        void (*physicsEvent)(u64, u64, int) = nullptr;
        void (*destroy)(u64) = nullptr;
        void (*destroyAll)() = nullptr;
        int (*instanceCount)() = nullptr;
    } m_fn;
};

} // namespace ayana::scripting
