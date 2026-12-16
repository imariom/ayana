#pragma once

// The player's C++ gameplay module (D-060): loads <project>/Library/Modules/<lib>Game<ext> when the project has a
// Source/ folder and attaches it to the Lua ScriptSystem. `build` (ayana-player --build-scripts) builds it first
// when it's stale (needs CMake and a C++ compiler).

#include <ayana/core/Log.h>
#include <ayana/scripting/NativeModule.h>
#include <ayana/scripting/ScriptSystem.h>

#include <filesystem>
#include <string>

namespace ayana::runtime {

class CppGame {
public:
    bool load(const std::filesystem::path& projectRoot, bool build) {
        if (!scripting::hasNativeModule(projectRoot)) return false;
        if (build && scripting::nativeModuleStale(projectRoot)) {
            const scripting::BuildResult r = scripting::buildNativeModule(projectRoot);
            for (const Diagnostic& d : r.diagnostics)
                log::diagnostic(std::format("{}:{}:{}: {}: {}", d.file, d.line, d.column, toString(d.severity), d.message), d);
            if (!r.ok) {
                log::error("C++ module build failed; the C++ scripts won't run\n{}", r.output);
                return false;
            }
        } else if (scripting::nativeModuleStale(projectRoot)) {
            std::error_code ec;
            if (!std::filesystem::exists(scripting::nativeModuleLibrary(projectRoot), ec)) {
                log::warn("The project has a C++ module but it isn't built (open it in the editor, or run with --build-scripts)");
                return false;
            }
            log::warn("Source/ changed since the C++ module was built; running the old build");
        }
        std::string error;
        if (!m_module.load(projectRoot, error)) {
            log::error("C++: {}", error);
            return false;
        }
        return true;
    }
    // A packaged game's module, if it has one (D-207).
    bool loadPackaged(const std::filesystem::path& libraries) {
        const std::filesystem::path library = libraries / scripting::nativeModuleLibrary({}).filename();
        std::error_code ec;
        if (!std::filesystem::exists(library, ec)) return false;
        std::string error;
        if (m_module.loadPackaged(library, error)) return true;
        log::error("C++: {}", error);
        return false;
    }
    void attach(scripting::ScriptSystem& scripts) {
        std::string error;
        if (m_module.loaded() && !m_module.runtime().attach(scripts, error)) log::error("C++: {}", error);
    }
    void detach() {
        if (m_module.loaded()) m_module.runtime().detach();
    }

private:
    scripting::NativeModule m_module;
};

} // namespace ayana::runtime
