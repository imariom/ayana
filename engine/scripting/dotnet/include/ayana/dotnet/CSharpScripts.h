#pragma once

// C# gameplay scripts (M3 steps 8-10, D-057 - D-059): the project's game code, built from Assets/**/*.cs into
// Library/ScriptAssemblies/Game.dll (or compiled ahead of time), run for the C# entries of objects' Scripts lists through
// the shared behaviour protocol (scripting/BehaviourRuntime.h).

#include "ayana/dotnet/DotNetHost.h"

#include <ayana/core/Diagnostic.h>
#include <ayana/scene/Components.h>
#include <ayana/scripting/BehaviourRuntime.h>
#include <ayana/scripting/ScriptSystem.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::dotnet {

using scripting::NativeLibrary;
using scripting::ScriptClass;

// C# scripts: a BehaviourRuntime whose entry points come from the hosted .NET runtime (JIT: hot reload) or from
// the NativeAOT library (D-059).
class CSharpScripts final : public scripting::BehaviourRuntime {
public:
    // JIT: the game code runs on the hosted .NET runtime (hot reload available).
    explicit CSharpScripts(Host& host);
    // NativeAOT: the game code is compiled into `library` (loadGame ignores its path; no hot reload).
    explicit CSharpScripts(NativeLibrary& library);
    bool isNative() const { return m_native; }

    // Loads (or reloads) the game assembly and reads its classes. Running scripts are destroyed first.
    bool loadGame(const std::filesystem::path& assembly, std::string& error) {
        return m_native ? loadStatic(error) : loadAssembly(assembly, error);
    }
    // Hot reload (D-058): swaps the game code while scripts run; see BehaviourRuntime::reloadAssembly.
    bool reloadGame(const std::filesystem::path& assembly, std::string& error, ReloadStats* stats = nullptr) {
        if (m_native) {
            error = "the native (NativeAOT) game code can't be reloaded";
            return false;
        }
        return reloadAssembly(assembly, error, stats);
    }

private:
    bool m_native = false;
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
// Ayana's managed assemblies (Ayana.Runtime.dll, ...): managed/ next to the executable, else the build's folder.
std::filesystem::path managedFolder();
// Writes <project>/Library/Game/Game.csproj (every Assets/**/*.cs, referencing Ayana.Engine.dll in `managedDir`).
std::filesystem::path writeGameProject(const std::filesystem::path& projectRoot, const std::filesystem::path& managedDir);
// <project>/<folder name>.sln referencing Library/Game/Game.csproj, so an IDE opening the project folder (VS Code's
// C# Dev Kit, Rider, Visual Studio) loads the game code. Written with the .csproj; unchanged files keep their time.
std::filesystem::path gameSolution(const std::filesystem::path& projectRoot);
// Runs `dotnet build` on it (synchronously). Needs the .NET SDK: `dotnet` is the build's (AYANA_DOTNET_EXECUTABLE)
// or the one findTool() finds (core/Paths.h).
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
