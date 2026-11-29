#pragma once

// C# gameplay scripts (M3 step 8, D-057): the project's game code, built from Assets/**/*.cs into
// Library/ScriptAssemblies/Game.dll, run on objects with a CSharpScript component. CSharpScripts rides on the
// Lua ScriptSystem (as its Listener): same frame order, same API context, same destroy queue and physics events.

#include "ayana/dotnet/DotNetHost.h"

#include <ayana/core/Diagnostic.h>
#include <ayana/scene/Components.h>
#include <ayana/scripting/ScriptSystem.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::dotnet {

// A Behaviour class in the game code and its script properties with their default values.
struct ScriptClass {
    std::string name;
    std::vector<scene::ScriptProperty> properties;
    const scene::ScriptProperty* find(std::string_view property) const;
};

// The game code compiled ahead of time (NativeAOT, D-059): one native library holding the .NET runtime, Ayana's
// runtime and engine assemblies and Game.dll, exporting the runtime's entry points (ayana_*). No .NET install needed.
class NativeLibrary {
public:
    NativeLibrary() = default;
    NativeLibrary(const NativeLibrary&) = delete;
    NativeLibrary& operator=(const NativeLibrary&) = delete;
    ~NativeLibrary(); // the library stays loaded: a NativeAOT runtime can't be unloaded
    bool open(const std::filesystem::path& path, std::string& error);
    void* symbol(const char* name) const;
    bool isOpen() const { return m_handle != nullptr; }

private:
    void* m_handle = nullptr;
};

class CSharpScripts final : public scripting::ScriptSystem::Listener {
public:
    // JIT: the game code runs on the hosted .NET runtime (hot reload available).
    explicit CSharpScripts(Host& host) : m_host(&host) {}
    // NativeAOT: the game code is compiled into `library` (loadGame ignores its path; no hot reload).
    explicit CSharpScripts(NativeLibrary& library) : m_native(&library) {}
    bool isNative() const { return m_native != nullptr; }
    ~CSharpScripts() override;
    CSharpScripts(const CSharpScripts&) = delete;
    CSharpScripts& operator=(const CSharpScripts&) = delete;

    // Loads (or reloads) the game assembly and reads its classes. Running scripts are destroyed first.
    bool loadGame(const std::filesystem::path& assembly, std::string& error);
    bool loaded() const { return m_loaded; }
    // Hot reload (D-058): swaps the game code while scripts run. Every instance keeps its fields (by name, same
    // type; enums by value) and continues without OnStart; static fields start over; scripts whose class is gone
    // are dropped (warned). If the new code can't load, the old keeps running and this returns false.
    struct ReloadStats {
        int kept = 0, dropped = 0;
    };
    bool reloadGame(const std::filesystem::path& assembly, std::string& error, ReloadStats* stats = nullptr);
    // Unloaded game-code contexts still alive after a full collection (tests: 0 = the old code went away).
    int oldContextsAlive() const;
    const std::vector<ScriptClass>& classes() const { return m_classes; }
    const ScriptClass* findClass(std::string_view name) const;

    // Play: C# acts on `scripts`' API context and follows its callbacks (scriptsStarted creates the instances).
    bool attach(scripting::ScriptSystem& scripts, std::string& error);
    // Stop: every instance goes.
    void detach();
    int instanceCount() const;

    // ScriptSystem::Listener
    void scriptsStarted() override;
    void update(float dt) override;
    void spawned(const std::vector<scene::EntityId>& created) override;
    void destroying(scene::EntityId e) override;
    void physicsEvent(scene::EntityId self, scene::EntityId other, PhysicsEvent kind) override;

private:
    bool bind(std::string& error);
    void createFor(const std::vector<scene::EntityId>& entities);

    void* resolve(std::string_view type, std::string_view method, const char* exportName, std::string& error);

    Host* m_host = nullptr;
    NativeLibrary* m_native = nullptr;
    scripting::ScriptSystem* m_scripts = nullptr;
    bool m_loaded = false;
    std::vector<ScriptClass> m_classes;
    struct Fns {
        int (*initialize)(const AyanaApi*, AyanaContext*) = nullptr;
        unsigned char* (*loadGame)(const char*) = nullptr;
        unsigned char* (*loadStaticGame)() = nullptr;
        unsigned char* (*reloadGame)(const char*) = nullptr;
        int (*oldContextsAlive)() = nullptr;
        void (*freeText)(unsigned char*) = nullptr;
        int (*create)(u64, const char*, const char*) = nullptr;
        void (*startAll)() = nullptr;
        void (*updateAll)(float) = nullptr;
        void (*physicsEvent)(u64, u64, int) = nullptr;
        void (*entityDestroyed)(u64) = nullptr;
        void (*destroyAll)() = nullptr;
        int (*instanceCount)() = nullptr;
    } m_fn;
};

// --- Building the game code ------------------------------------------------------------------------------------

struct BuildResult {
    bool ok = false;
    double milliseconds = 0.0;
    std::vector<Diagnostic> diagnostics; // errors and warnings, located
    std::string output;                  // what dotnet printed
};

// <project>/Library/ScriptAssemblies/Game.dll
std::filesystem::path gameAssembly(const std::filesystem::path& projectRoot);
// Whether the project has C# scripts (Assets/**/*.cs).
bool hasCSharpScripts(const std::filesystem::path& projectRoot);
// True when a .cs file (or Ayana.Engine.dll) is newer than Game.dll, or Game.dll is missing.
bool gameAssemblyStale(const std::filesystem::path& projectRoot, const std::filesystem::path& managedDir);
// Writes <project>/Library/Game/Game.csproj (every Assets/**/*.cs, referencing Ayana.Engine.dll in `managedDir`).
std::filesystem::path writeGameProject(const std::filesystem::path& projectRoot, const std::filesystem::path& managedDir);
// Runs `dotnet build` on it (synchronously). Needs the .NET SDK: `dotnet` is the build's (AYANA_DOTNET_EXECUTABLE)
// or the one on the PATH.
BuildResult buildGame(const std::filesystem::path& projectRoot, const std::filesystem::path& managedDir);

// --- NativeAOT (D-059) -----------------------------------------------------------------------------------------
// <project>/Library/Native/<rid>/<lib>AyanaGame<.dylib|.so|.dll>: the game code compiled ahead of time.
std::filesystem::path nativeGameLibrary(const std::filesystem::path& projectRoot);
// True when Game.dll (or the managed runtime) is newer than the native library, or it's missing.
bool nativeGameStale(const std::filesystem::path& projectRoot, const std::filesystem::path& managedDir);
// Publishes Game.dll (build it first) with NativeAOT into nativeGameLibrary(). Needs the .NET SDK, the platform's
// native toolchain, and on the first run NuGet access (the ILCompiler package). Takes about a minute the first
// time, seconds after.
BuildResult publishNativeGame(const std::filesystem::path& projectRoot, const std::filesystem::path& managedDir);

} // namespace ayana::dotnet
