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
    // `build`: rebuild Game.dll first when it's stale (needs the .NET SDK; ayana-player --build-scripts).
    bool load(const std::filesystem::path& projectRoot, bool build) {
#if AYANA_HAS_DOTNET
        if (!dotnet::hasCSharpScripts(projectRoot)) return false;
        if (build && dotnet::gameAssemblyStale(projectRoot, AYANA_MANAGED_DIR)) {
            const dotnet::BuildResult r = dotnet::buildGame(projectRoot, AYANA_MANAGED_DIR);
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
        if (dotnet::gameAssemblyStale(projectRoot, AYANA_MANAGED_DIR))
            log::warn("C# scripts changed since Game.dll was built; running the old build");
        std::string error;
        if (!m_host.start(AYANA_MANAGED_DIR, error)) {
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
        for (std::filesystem::recursive_directory_iterator it(projectRoot / "Assets", ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".cs") {
                log::warn("This build has no .NET support: the project's C# scripts won't run");
                break;
            }
        (void)build;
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
    // Before scripts.shutdown().
    void detach() {
#if AYANA_HAS_DOTNET
        if (m_scripts) m_scripts->detach();
#endif
    }

private:
#if AYANA_HAS_DOTNET
    dotnet::Host m_host;
    std::unique_ptr<dotnet::CSharpScripts> m_scripts;
#endif
};

} // namespace ayana::runtime
