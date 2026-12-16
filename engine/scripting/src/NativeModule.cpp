// C++ gameplay modules (D-060). See NativeModule.h.

#include "ayana/scripting/NativeModule.h"

#include <ayana/core/Paths.h>
#include <ayana/core/Log.h>

#include <atomic>
#include <chrono>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace ayana::scripting {

namespace fs = std::filesystem;

namespace {

// The folder a CMake build directory was configured for (its cache's CMAKE_HOME_DIRECTORY), or "" without one.
std::string configuredSource(const fs::path& buildDir) {
    std::ifstream cache(buildDir / "CMakeCache.txt");
    constexpr std::string_view key = "CMAKE_HOME_DIRECTORY:INTERNAL=";
    for (std::string line; std::getline(cache, line);)
        if (line.starts_with(key)) return line.substr(key.size());
    return {};
}

bool sameFolder(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    const bool same = fs::equivalent(a, b, ec);
    return !ec && same;
}

#if defined(_WIN32)
constexpr const char* kLibPrefix = "";
constexpr const char* kLibSuffix = ".dll";
#elif defined(__APPLE__)
constexpr const char* kLibPrefix = "lib";
constexpr const char* kLibSuffix = ".dylib";
#else
constexpr const char* kLibPrefix = "lib";
constexpr const char* kLibSuffix = ".so";
#endif

fs::file_time_type writeTime(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    return ec ? fs::file_time_type::min() : t;
}

fs::file_time_type newestUnder(const fs::path& dir) {
    fs::file_time_type newest = fs::file_time_type::min();
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) newest = std::max(newest, writeTime(it->path()));
    return newest;
}

std::string quoted(const fs::path& p) { return "\"" + p.string() + "\""; }

int processId() {
#if defined(_WIN32)
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}

} // namespace

int runProcess(std::string command, std::string& output) {
#if defined(_WIN32)
    command = "\"" + command + " 2>&1\"";
    FILE* pipe = _popen(command.c_str(), "r");
#else
    command += " 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (!pipe) {
        output += "couldn't run: " + command;
        return -1;
    }
    char buffer[4096];
    while (const usize n = std::fread(buffer, 1, sizeof(buffer), pipe)) output.append(buffer, n);
#if defined(_WIN32)
    return _pclose(pipe);
#else
    return pclose(pipe);
#endif
}

namespace {
#if defined(_WIN32)
constexpr const char* kCompiler = "cl";
#else
constexpr const char* kCompiler = "c++";
#endif

// The staged C++ module SDK (D-060): in an installed copy, share/ayana/sdk (D-203).
fs::path moduleSdk() { return installedData().empty() ? fs::path(AYANA_MODULE_SDK) : installedData() / "sdk"; }
} // namespace

bool hasNativeModule(const fs::path& projectRoot) {
    std::error_code ec;
    return fs::exists(projectRoot / "Source" / "CMakeLists.txt", ec);
}

fs::path nativeModuleLibrary(const fs::path& projectRoot) {
    return projectRoot / "Library" / "Modules" / (std::string(kLibPrefix) + "Game" + kLibSuffix);
}

fs::file_time_type nativeModuleSourceTime(const fs::path& projectRoot) { return newestUnder(projectRoot / "Source"); }

bool nativeModuleStale(const fs::path& projectRoot) {
    const fs::path lib = nativeModuleLibrary(projectRoot);
    std::error_code ec;
    if (!fs::exists(lib, ec)) return true;
    const auto built = writeTime(lib);
    return newestUnder(projectRoot / "Source") > built || writeTime(moduleSdk() / ".staged") > built;
}

BuildResult buildNativeModule(const fs::path& projectRoot) {
    BuildResult r;
    const auto start = std::chrono::steady_clock::now();
    const fs::path buildDir = projectRoot / "Library" / "Build" / "Native";
    std::error_code ec;
    // A project copied or moved keeps its Library/ cache, configured for the old place: CMake and Ninja can't use it
    // ("build.ninja still dirty"). Start that build folder again.
    const std::string configured = configuredSource(buildDir);
    if (!configured.empty() && !sameFolder(configured, projectRoot / "Source")) {
        log::info("C++: the build folder was made for {}; configuring it again here", configured);
        fs::remove_all(buildDir, ec);
    }
    fs::create_directories(buildDir, ec);
    if (!fs::exists(projectRoot / "Library" / ".gitignore", ec))
        std::ofstream(projectRoot / "Library" / ".gitignore") << "# Ayana editor cache (per machine)\n*\n";
    int status = 0;
    if (!fs::exists(buildDir / "CMakeCache.txt", ec)) {
        status = runProcess(std::format("{} -S {} -B {} -G Ninja -DCMAKE_MAKE_PROGRAM={} -DCMAKE_CXX_COMPILER={} "
                                        "-DCMAKE_BUILD_TYPE=RelWithDebInfo -DAyanaModule_DIR={} -DAYANA_MODULE_OUTPUT_DIR={}",
                                        quoted(fs::path(findTool(AYANA_CMAKE_COMMAND, "cmake"))), quoted(projectRoot / "Source"), quoted(buildDir),
                                        quoted(fs::path(findTool(AYANA_MAKE_PROGRAM, "ninja"))), quoted(fs::path(findTool(AYANA_CXX_COMPILER, kCompiler))),
                                        quoted(moduleSdk() / "cmake"),
                                        quoted(projectRoot / "Library" / "Modules")),
                            r.output);
    }
#if defined(_WIN32)
    const std::string lowPriority;
#else
    const std::string lowPriority = "nice -n 10 "; // the compiler yields to the running game (D-061)
#endif
    if (status == 0)
        status = runProcess(std::format("{}{} --build {}", lowPriority, quoted(fs::path(findTool(AYANA_CMAKE_COMMAND, "cmake"))), quoted(buildDir)), r.output);
    r.diagnostics = parseCompilerOutput(r.output);
    r.ok = status == 0 && fs::exists(nativeModuleLibrary(projectRoot), ec);
    if (r.ok) fs::last_write_time(nativeModuleLibrary(projectRoot), fs::file_time_type::clock::now(), ec); // newer than Source/
    r.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return r;
}

// --- NativeModule ---------------------------------------------------------------------------------------------

NativeModule::~NativeModule() { unload(); }

NativeModule::Prepared::~Prepared() {
    runtime.reset();
    if (library) library->close();
    std::error_code ec;
    if (!copy.empty()) fs::remove(copy, ec);
}

std::unique_ptr<NativeModule::Prepared> NativeModule::prepare(const fs::path& projectRoot, std::string& error) {
    const fs::path lib = nativeModuleLibrary(projectRoot);
    std::error_code ec;
    if (!fs::exists(lib, ec)) {
        error = lib.string() + " isn't built";
        return nullptr;
    }
    // A copy under a unique name: the build can replace the original (and a later copy load) while this one runs.
    static std::atomic<int> counter = 0;
    const fs::path dir = projectRoot / "Library" / "Modules" / "Loaded";
    fs::create_directories(dir, ec);
    auto p = std::make_unique<Prepared>();
    p->copy = dir / std::format("Game-{}-{}{}", processId(), ++counter, lib.extension().string());
    fs::copy_file(lib, p->copy, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        error = std::format("can't copy {}: {}", lib.string(), ec.message());
        p->copy.clear();
        return nullptr;
    }
    return openLibrary(*p, p->copy, error) ? std::move(p) : nullptr;
}

bool NativeModule::loadPackaged(const fs::path& library, std::string& error) {
    auto p = std::make_unique<Prepared>();
    return openLibrary(*p, library, error) && load(std::move(p), error);
}

bool NativeModule::openLibrary(Prepared& p, const fs::path& library, std::string& error) {
    p.library = std::make_unique<NativeLibrary>();
    if (!p.library->open(library, error)) return false;
    NativeLibrary* opened = p.library.get();
    p.runtime = std::make_unique<BehaviourRuntime>(
        scene::ScriptLanguage::Cpp, [opened](std::string_view, const char* exportName, std::string& err) {
            void* fn = opened->symbol(exportName);
            if (!fn) err = std::format("{} isn't exported by the module (was it built with ayana_add_module?)", exportName);
            return fn;
        });
    return p.runtime->loadStatic(error);
}

bool NativeModule::load(const fs::path& projectRoot, std::string& error) {
    unload();
    std::error_code ec;
    const fs::path dir = projectRoot / "Library" / "Modules" / "Loaded";
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) fs::remove(e.path(), ec); // earlier runs' copies
    return load(prepare(projectRoot, error), error);
}

bool NativeModule::load(std::unique_ptr<Prepared> prepared, std::string& error) {
    if (!prepared) {
        if (error.empty()) error = "no build to load";
        return false;
    }
    unload();
    m_library = std::move(prepared->library);
    m_runtime = std::move(prepared->runtime);
    m_copy = std::exchange(prepared->copy, {});
    return true;
}

bool NativeModule::reload(const fs::path& projectRoot, std::string& error, BehaviourRuntime::ReloadStats* stats) {
    if (!m_runtime || !m_runtime->attachedTo()) return load(projectRoot, error);
    std::unique_ptr<Prepared> prepared = prepare(projectRoot, error);
    if (!prepared) {
        error += " (the old build keeps running)";
        return false;
    }
    return reload(std::move(prepared), error, stats);
}

bool NativeModule::reload(std::unique_ptr<Prepared> prepared, std::string& error, BehaviourRuntime::ReloadStats* stats) {
    if (!m_runtime || !m_runtime->attachedTo()) return load(std::move(prepared), error);
    if (!prepared) {
        error = "the new build couldn't load (the old build keeps running)";
        return false;
    }
    // The running instances, as text; then the new build takes over the same game and the old one goes.
    const std::string state = m_runtime->captureState();
    BehaviourRuntime::ReloadStats s;
    bool restored = false;
    if (!prepared->runtime->takeOver(*m_runtime, state, s, restored, error)) {
        error += " (the old build keeps running)";
        return false;
    }
    unload(); // the old one: detached already
    m_library = std::move(prepared->library);
    m_runtime = std::move(prepared->runtime);
    m_copy = std::exchange(prepared->copy, {});
    if (!restored) log::warn("C++: the new build can't restore state (built without ModuleMain?)");
    if (stats) *stats = s;
    return true;
}

void NativeModule::unload() {
    if (m_runtime) m_runtime->unbind(); // instances go while their code is still loaded
    m_runtime.reset();
    if (m_library) m_library->close();
    m_library.reset();
    std::error_code ec;
    if (!m_copy.empty()) fs::remove(m_copy, ec);
    m_copy.clear();
}

} // namespace ayana::scripting
