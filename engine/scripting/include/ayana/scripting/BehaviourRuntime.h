#pragma once

// Behaviour scripts that live in a native-code boundary (D-057, D-060): C# (through hostfxr or a NativeAOT
// library) and C++ gameplay modules. They all speak the same small C protocol, exported as ayana_* functions:
//
//   ayana_initialize(const AyanaApi*, AyanaContext*)   connect to the engine (the generated C ABI, D-054)
//   ayana_load_static_game()                           describe the compiled-in classes ("class"/"prop" lines)
//   ayana_load_game(path) / ayana_reload_game(path)    load / hot-reload code from a file (C#, optional)
//   ayana_create(entity, class, overrides)             a script instance; overrides are "name\tvalue" lines
//   ayana_set_enabled(entity, on)                      switch its script on or off (OnEnable / OnDisable)
//   ayana_start_all                                    OnStart on enabled scripts that haven't started
//   ayana_update_all / fixed_update_all / late_update_all
//   ayana_entity_destroyed(entity)                     its script goes (OnDisable, OnDestroy)
//   ayana_physics_event / destroy_all / instance_count / free_text
//   ayana_debugger_attached()                          1 while a managed debugger is attached (C#, optional)
//
// BehaviourRuntime drives one such library on a ScriptSystem's lifecycle (as its Listener): same frame order as
// Lua, the same API context, destroy queue and physics events.

#include "ayana/scripting/ScriptSystem.h"

#include <ayana/ayana_api.h>
#include <ayana/scene/Components.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::scripting {

// A Behaviour class and its script properties with their default values.
struct ScriptClass {
    std::string name;
    std::vector<scene::ScriptProperty> properties;
    const scene::ScriptProperty* find(std::string_view property) const;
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

// What a runtime reads from an object: its script component's class, enabled flag and Inspector overrides.
struct ScriptBinding {
    std::string_view className;
    bool enabled = false;
    const std::vector<scene::ScriptProperty>* properties = nullptr;
};
using BindingReader = std::optional<ScriptBinding> (*)(const scene::Scene&, scene::EntityId);

class BehaviourRuntime : public ScriptSystem::Listener {
public:
    // `resolve(method, exportName, error)`: the entry point's function pointer (method: the C# method name, e.g.
    // "LoadGame"; exportName: "ayana_load_game").
    using Resolver = std::function<void*(std::string_view method, const char* exportName, std::string& error)>;
    BehaviourRuntime(std::string language, Resolver resolve, BindingReader reader);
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
    // What this runtime has made of each object's script, so sync() can see what changed.
    struct Tracked {
        std::string className;
        bool created = false; // false: it couldn't be (unknown class, a throwing constructor); not retried
        bool on = false;
    };
    using Tracking = std::unordered_map<u64, Tracked>;
    // C++ module hot reload (D-061): the running instances as text (ayana_capture_state; "" if unsupported), and
    // recreating them from that text in this (new) code without OnStart (ayana_restore_state). The old runtime's
    // tracking() comes along, or sync() would create every script a second time.
    std::string captureState();
    Tracking tracking() const { return m_tracked; }
    bool restoreState(const std::string& state, Tracking tracking, ReloadStats& stats);
    ScriptSystem* attachedTo() const { return m_scripts; }
    // A debugger the runtime can see is attached (C#: Debugger.IsAttached). False without the entry point.
    bool debuggerAttached() const { return m_fn.debuggerAttached && m_fn.debuggerAttached() != 0; }

    bool loaded() const { return m_loaded; }
    const std::vector<ScriptClass>& classes() const { return m_classes; }
    const ScriptClass* findClass(std::string_view name) const;
    const std::string& language() const { return m_language; }

    // Play: the scripts act on `scripts`' API context and follow its callbacks (scriptsStarted creates them).
    bool attach(ScriptSystem& scripts, std::string& error);
    // Stop: every instance goes.
    void detach();
    bool attached() const { return m_scripts != nullptr; }
    int instanceCount() const;
    // Forgets the entry points (the library is about to be unloaded: C++ module reload). Instances go first.
    void unbind();

    // ScriptSystem::Listener
    void scriptsStarted() override;
    void sync() override;
    void update(float dt) override;
    void fixedUpdate(float step) override;
    void lateUpdate(float dt) override;
    void spawned(const std::vector<scene::EntityId>& created) override;
    void destroying(scene::EntityId e) override;
    void physicsEvent(scene::EntityId self, scene::EntityId other, PhysicsEvent kind) override;

private:
    bool bind(std::string& error);
    bool describe(unsigned char* text, const std::string& source, std::string& error);
    // Creates and enables scripts for those of `entities` that want one and have none, then starts them.
    void createFor(const std::vector<scene::EntityId>& entities);
    Tracking m_tracked;

    std::string m_language;
    Resolver m_resolve;
    BindingReader m_reader;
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
        int (*create)(u64, const char*, const char*) = nullptr;
        void (*setEnabled)(u64, int) = nullptr;
        void (*startAll)() = nullptr;
        void (*updateAll)(float) = nullptr;
        void (*fixedUpdateAll)(float) = nullptr;
        void (*lateUpdateAll)(float) = nullptr;
        void (*physicsEvent)(u64, u64, int) = nullptr;
        void (*entityDestroyed)(u64) = nullptr;
        void (*destroyAll)() = nullptr;
        int (*instanceCount)() = nullptr;
    } m_fn;
};

// The component readers for the built-in script components.
std::optional<ScriptBinding> readCSharpScript(const scene::Scene& scene, scene::EntityId e);
std::optional<ScriptBinding> readNativeScript(const scene::Scene& scene, scene::EntityId e);

} // namespace ayana::scripting
