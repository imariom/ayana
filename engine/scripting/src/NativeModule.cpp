// C++ gameplay modules (D-060). See NativeModule.h.

#include "ayana/scripting/NativeModule.h"

#include <ayana/core/Log.h>

#include <chrono>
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
    return newestUnder(projectRoot / "Source") > built || writeTime(fs::path(AYANA_MODULE_SDK) / ".staged") > built;
}

BuildResult buildNativeModule(const fs::path& projectRoot) {
    BuildResult r;
    const auto start = std::chrono::steady_clock::now();
    const fs::path buildDir = projectRoot / "Library" / "Build" / "Native";
    std::error_code ec;
    fs::create_directories(buildDir, ec);
    if (!fs::exists(projectRoot / "Library" / ".gitignore", ec))
        std::ofstream(projectRoot / "Library" / ".gitignore") << "# Ayana editor cache (per machine)\n*\n";
    int status = 0;
    if (!fs::exists(buildDir / "CMakeCache.txt", ec)) {
        status = runProcess(std::format("{} -S {} -B {} -G Ninja -DCMAKE_MAKE_PROGRAM={} -DCMAKE_CXX_COMPILER={} "
                                        "-DCMAKE_BUILD_TYPE=RelWithDebInfo -DAyanaModule_DIR={} -DAYANA_MODULE_OUTPUT_DIR={}",
                                        quoted(AYANA_CMAKE_COMMAND), quoted(projectRoot / "Source"), quoted(buildDir),
                                        quoted(AYANA_MAKE_PROGRAM), quoted(AYANA_CXX_COMPILER),
                                        quoted(fs::path(AYANA_MODULE_SDK) / "cmake"),
                                        quoted(projectRoot / "Library" / "Modules")),
                            r.output);
    }
    if (status == 0) status = runProcess(std::format("{} --build {}", quoted(AYANA_CMAKE_COMMAND), quoted(buildDir)), r.output);
    r.diagnostics = parseCompilerOutput(r.output);
    r.ok = status == 0 && fs::exists(nativeModuleLibrary(projectRoot), ec);
    if (r.ok) fs::last_write_time(nativeModuleLibrary(projectRoot), fs::file_time_type::clock::now(), ec); // newer than Source/
    r.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return r;
}

// --- NativeModule ---------------------------------------------------------------------------------------------

NativeModule::~NativeModule() { unload(); }

bool NativeModule::load(const fs::path& projectRoot, std::string& error) {
    unload();
    const fs::path lib = nativeModuleLibrary(projectRoot);
    std::error_code ec;
    if (!fs::exists(lib, ec)) {
        error = lib.string() + " isn't built";
        return false;
    }
    // A copy under a unique name: the build can replace the original (and a later copy load) while this one runs.
    static int counter = 0;
    const fs::path dir = projectRoot / "Library" / "Modules" / "Loaded";
    fs::create_directories(dir, ec);
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) fs::remove(e.path(), ec); // earlier runs' copies
    m_copy = dir / std::format("Game-{}-{}{}", processId(), ++counter, lib.extension().string());
    fs::copy_file(lib, m_copy, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        error = std::format("can't copy {}: {}", lib.string(), ec.message());
        return false;
    }
    if (!m_library.open(m_copy, error)) return false;
    m_runtime = std::make_unique<BehaviourRuntime>(
        "C++",
        [this](std::string_view, const char* exportName, std::string& err) {
            void* fn = m_library.symbol(exportName);
            if (!fn) err = std::format("{} isn't exported by the module (was it built with ayana_add_module?)", exportName);
            return fn;
        },
        readNativeScript);
    if (!m_runtime->loadStatic(error)) {
        unload();
        return false;
    }
    return true;
}

void NativeModule::unload() {
    if (m_runtime) m_runtime->unbind(); // instances go while their code is still loaded
    m_runtime.reset();
    m_library.close();
    std::error_code ec;
    if (!m_copy.empty()) fs::remove(m_copy, ec);
    m_copy.clear();
}

} // namespace ayana::scripting
