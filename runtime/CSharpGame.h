#pragma once

// The player's C# game code (D-057): loads <project>/Library/ScriptAssemblies/Game.dll when the project has one
// and attaches it to the Lua ScriptSystem (C# rides on its lifecycle). Without .NET support built in, a project
// with C# scripts runs its Lua scripts only, with a warning.

#include <ayana/core/Log.h>
#include <ayana/scripting/ScriptSystem.h>

#include <filesystem>
#include <memory>
#include <string>

#if AYANA_HAS_DOTNET
#include <ayana/dotnet/CSharpScripts.h>
#endif

namespace ayana::runtime {

class CSharpGame {
public:
    // How C# runs (ayana-player --csharp): Auto uses the NativeAOT library when it's there and up to date, else
    // the hosted .NET runtime (JIT; D-059).
    enum class Mode { Auto, Jit, Aot };

    // `build`: rebuild Game.dll first when it's stale, and in Aot mode publish the native library when it is
    // (needs the .NET SDK; ayana-player --build-scripts).
    bool load(const std::filesystem::path& projectRoot, bool build, Mode mode = Mode::Auto) {
#if AYANA_HAS_DOTNET
        if (!dotnet::hasCSharpScripts(projectRoot)) return false;
        if (build && dotnet::gameAssemblyStale(projectRoot, dotnet::managedFolder())) {
            const dotnet::BuildResult r = dotnet::buildGame(projectRoot, dotnet::managedFolder());
            for (const Diagnostic& d : r.diagnostics)
                log::diagnostic(std::format("{}({},{}): {} {}: {}", d.file, d.line, d.column, toString(d.severity), d.code, d.message), d);
            if (!r.ok) {
                log::error("C# build failed; the C# scripts won't run");
                return false;
            }
        }
        const std::filesystem::path dll = dotnet::gameAssembly(projectRoot);
        std::error_code ec;
        if (!std::filesystem::exists(dll, ec)) {
            log::warn("The project has C# scripts but no {} (open it in the editor, or run with --build-scripts)",
                      dll.string());
            return false;
        }
        if (dotnet::gameAssemblyStale(projectRoot, dotnet::managedFolder()))
            log::warn("C# scripts changed since Game.dll was built; running the old build");
        std::string error;
        if (mode == Mode::Aot && build && dotnet::nativeGameStale(projectRoot, dotnet::managedFolder())) {
            log::info("Publishing the C# game code with NativeAOT...");
            const dotnet::BuildResult r = dotnet::publishNativeGame(projectRoot, dotnet::managedFolder());
            if (!r.ok) {
                log::error("NativeAOT publish failed:\n{}", r.output);
                return false;
            }
            log::info("NativeAOT publish: {:.0f} ms", r.milliseconds);
        }
        const std::filesystem::path native = dotnet::nativeGameLibrary(projectRoot);
        const bool useNative = mode == Mode::Aot ||
                               (mode == Mode::Auto && !dotnet::nativeGameStale(projectRoot, dotnet::managedFolder()));
        if (useNative) return openNative(native);
        if (!m_host.start(dotnet::managedFolder(), error)) {
            log::error("C#: {}", error);
            return false;
        }
        m_scripts = std::make_unique<dotnet::CSharpScripts>(m_host);
        if (!m_scripts->loadGame(dll, error)) {
            log::error("C#: {}", error);
            m_scripts.reset();
            return false;
        }
        return true;
#else
        std::error_code ec;
        bool any = false;
        for (const char* folder : {"Assets", "Packages"})
            for (std::filesystem::recursive_directory_iterator it(projectRoot / folder, ec), end; !any && !ec && it != end; it.increment(ec)) any = it->path().extension() == ".cs";
        if (any) log::warn("This build has no .NET support: the project's C# scripts won't run");
        (void)build;
        (void)mode;
        return false;
#endif
    }

    // A packaged game's C# code, compiled ahead of time, if it has any (D-207).
    bool loadPackaged(const std::filesystem::path& libraries) {
#if AYANA_HAS_DOTNET
        const std::filesystem::path library = libraries / dotnet::nativeGameLibrary({}).filename();
        std::error_code ec;
        return std::filesystem::exists(library, ec) && openNative(library);
#else
        (void)libraries;
        return false;
#endif
    }

    // After scripts.init(), before scripts.startScripts().
    void attach(scripting::ScriptSystem& scripts) {
#if AYANA_HAS_DOTNET
        std::string error;
        if (m_scripts && !m_scripts->attach(scripts, error)) log::error("C#: {}", error);
#else
        (void)scripts;
#endif
    }
    // A managed debugger is attached (Debugger.IsAttached; false without C#).
    bool debuggerAttached() const {
#if AYANA_HAS_DOTNET
        return m_scripts && m_scripts->debuggerAttached();
#else
        return false;
#endif
    }
    // Before scripts.shutdown().
    void detach() {
#if AYANA_HAS_DOTNET
        if (m_scripts) m_scripts->detach();
#endif
    }

private:
#if AYANA_HAS_DOTNET
    bool openNative(const std::filesystem::path& library) {
        std::string error;
        if (m_native.open(library, error)) {
            m_scripts = std::make_unique<dotnet::CSharpScripts>(m_native);
            if (m_scripts->loadGame({}, error)) return true;
            m_scripts.reset();
        }
        log::error("C# (NativeAOT): {}", error);
        return false;
    }

    dotnet::Host m_host;
    dotnet::NativeLibrary m_native;
    std::unique_ptr<dotnet::CSharpScripts> m_scripts;
#endif
};

} // namespace ayana::runtime
