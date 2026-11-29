#pragma once

// C++ gameplay modules (M3 step 11, D-060): a project's Source/ folder (a CMakeLists.txt calling ayana_add_module,
// against the staged module SDK) builds into <project>/Library/Modules/<lib>Game<ext>. NativeModule loads a copy of
// it under a unique name (so the next build can replace the file while this one is loaded) and runs its
// behaviours with a BehaviourRuntime on NativeScript components.

#include "ayana/scripting/BehaviourRuntime.h"

#include <ayana/core/Diagnostic.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ayana::scripting {

struct BuildResult {
    bool ok = false;
    double milliseconds = 0.0;
    std::vector<Diagnostic> diagnostics; // errors and warnings, located
    std::string output;                  // what the tools printed
};

// Runs a command (stdout and stderr captured); returns its exit status.
int runProcess(std::string command, std::string& output);

// Whether the project has a C++ module (Source/CMakeLists.txt).
bool hasNativeModule(const std::filesystem::path& projectRoot);
// <project>/Library/Modules/<lib>Game<.dylib|.so|.dll>
std::filesystem::path nativeModuleLibrary(const std::filesystem::path& projectRoot);
// True when a file under Source/ (or the SDK) is newer than the library, or it's missing.
bool nativeModuleStale(const std::filesystem::path& projectRoot);
// The newest write time under Source/ (to notice edits after a failed build).
std::filesystem::file_time_type nativeModuleSourceTime(const std::filesystem::path& projectRoot);
// Configures (first time) and builds Source/ with CMake into Library/Modules. Needs CMake and a C++ compiler: the
// engine build's (AYANA_CMAKE_COMMAND, its generator and compiler).
BuildResult buildNativeModule(const std::filesystem::path& projectRoot);

class NativeModule {
public:
    NativeModule() = default;
    ~NativeModule();
    NativeModule(const NativeModule&) = delete;
    NativeModule& operator=(const NativeModule&) = delete;

    // Loads the project's built module (a uniquely named copy) and reads its classes. Unloads the previous one.
    bool load(const std::filesystem::path& projectRoot, std::string& error);
    // Destroys every instance and unloads the library.
    void unload();
    bool loaded() const { return m_runtime && m_runtime->loaded(); }
    BehaviourRuntime& runtime() { return *m_runtime; }
    const std::filesystem::path& loadedCopy() const { return m_copy; }

private:
    NativeLibrary m_library;
    std::unique_ptr<BehaviourRuntime> m_runtime;
    std::filesystem::path m_copy;
};

} // namespace ayana::scripting
