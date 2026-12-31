#pragma once

// C++ gameplay modules (M3 step 11, D-060): a project's Source/ folder (a CMakeLists.txt calling ayana_add_module,
// against the staged module SDK) builds into <project>/Library/Modules/<lib>Game<ext>. NativeModule loads a copy of
// it under a unique name (so the next build can replace the file while this one is loaded) and runs its
// behaviours with a BehaviourRuntime for the C++ entries of objects' Scripts lists.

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
// The headers and CMake files that a module is built with: the installed editor's, else the build's.
std::filesystem::path moduleSdk();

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
    // A build copied and opened, ready to swap in (prepare() may run on a background thread: opening a newly
    // written library is slow the first time, D-061).
    struct Prepared {
        std::unique_ptr<NativeLibrary> library;
        std::unique_ptr<BehaviourRuntime> runtime;
        std::filesystem::path copy;
        ~Prepared();
    };
    static std::unique_ptr<Prepared> prepare(const std::filesystem::path& projectRoot, std::string& error);

    // Loads `library` itself, not a copy: a packaged game's (D-207), which no build replaces.
    bool loadPackaged(const std::filesystem::path& library, std::string& error);

    NativeModule() = default;
    ~NativeModule();
    NativeModule(const NativeModule&) = delete;
    NativeModule& operator=(const NativeModule&) = delete;

    // Loads the project's built module (a uniquely named copy) and reads its classes. Unloads the previous one.
    bool load(const std::filesystem::path& projectRoot, std::string& error);
    // Hot reload (D-061): loads the project's new build next to the running one; if it loads, the running
    // instances move into it (registered fields kept, no onStart) and the old build is unloaded. If it doesn't,
    // the old build keeps running and this returns false. Not attached to a game: a plain load().
    bool reload(const std::filesystem::path& projectRoot, std::string& error, BehaviourRuntime::ReloadStats* stats = nullptr);
    // The same with a build prepare()d earlier (the swap itself is quick).
    bool load(std::unique_ptr<Prepared> prepared, std::string& error);
    bool reload(std::unique_ptr<Prepared> prepared, std::string& error, BehaviourRuntime::ReloadStats* stats = nullptr);
    // Destroys every instance and unloads the library.
    void unload();
    bool loaded() const { return m_runtime && m_runtime->loaded(); }
    BehaviourRuntime& runtime() { return *m_runtime; }
    const std::filesystem::path& loadedCopy() const { return m_copy; }

private:
    static bool openLibrary(Prepared& p, const std::filesystem::path& library, std::string& error);

    std::unique_ptr<NativeLibrary> m_library;
    std::unique_ptr<BehaviourRuntime> m_runtime;
    std::filesystem::path m_copy;
};

} // namespace ayana::scripting
