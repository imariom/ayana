// .NET hosting through nethost + hostfxr (D-056). See DotNetHost.h.

#include "ayana/dotnet/DotNetHost.h"

#include <ayana/core/Paths.h>
#include <ayana/core/Log.h>

#include <coreclr_delegates.h>
#include <hostfxr.h>
#include <nethost.h>

#include <cstdint>
#include <format>
#include <mutex>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ayana::dotnet {

namespace {

using string_t = std::basic_string<char_t>;

string_t widen(std::string_view s) { return string_t(s.begin(), s.end()); } // type / method names are ASCII

std::string narrow(const char_t* s) {
    std::string out;
    for (; s && *s; ++s) out += static_cast<char>(*s);
    return out;
}

void* openLibrary(const char_t* path) {
#if defined(_WIN32)
    return static_cast<void*>(::LoadLibraryW(path));
#else
    return ::dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
}

void* symbol(void* lib, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(lib), name));
#else
    return ::dlsym(lib, name);
#endif
}

// The runtime, shared by every Host in the process.
struct Runtime {
    std::mutex mutex;
    bool started = false;
    std::filesystem::path managedDir;
    load_assembly_and_get_function_pointer_fn load = nullptr;
} g_runtime;

std::string hresult(int32_t rc) { return std::format("0x{:08x}", static_cast<u32>(rc)); }

} // namespace

bool Host::start(const std::filesystem::path& managedDir, std::string& error) {
    std::scoped_lock lock(g_runtime.mutex);
    if (g_runtime.started) {
        if (std::filesystem::equivalent(g_runtime.managedDir, managedDir)) {
            m_started = true;
            m_managedDir = g_runtime.managedDir;
            return true;
        }
        error = "a .NET runtime for another managed folder is already running";
        return false;
    }
    const std::filesystem::path config = managedDir / "Ayana.Runtime.runtimeconfig.json";
    std::error_code ec;
    if (!std::filesystem::exists(config, ec)) {
        error = std::format("{} is missing (build the managed projects)", config.string());
        return false;
    }

    // 1. hostfxr: nethost finds it (DOTNET_ROOT, the global install location); else the .NET the build used
    //    (e.g. a per-user install in ~/.dotnet, D-049).
    char_t buffer[4096];
    size_t size = sizeof(buffer) / sizeof(char_t);
    int rc = get_hostfxr_path(buffer, &size, nullptr);
    if (rc != 0) {
        std::filesystem::path buildRoot = AYANA_DOTNET_ROOT;
        if (!std::filesystem::exists(buildRoot / "host", ec)) { // not the machine Ayana was built on
            const std::filesystem::path found = std::filesystem::canonical(findTool({}, "dotnet"), ec);
            buildRoot = found.parent_path();
        }
        get_hostfxr_parameters params{sizeof(get_hostfxr_parameters), nullptr, buildRoot.c_str()};
        size = sizeof(buffer) / sizeof(char_t);
        rc = get_hostfxr_path(buffer, &size, &params);
    }
    if (rc != 0) {
        error = std::format("no .NET runtime found (get_hostfxr_path {}); install .NET 11 or set DOTNET_ROOT", hresult(rc));
        return false;
    }
    void* fxr = openLibrary(buffer);
    if (!fxr) {
        error = "can't load " + narrow(buffer);
        return false;
    }
    auto init = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(symbol(fxr, "hostfxr_initialize_for_runtime_config"));
    auto getDelegate = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(symbol(fxr, "hostfxr_get_runtime_delegate"));
    auto close = reinterpret_cast<hostfxr_close_fn>(symbol(fxr, "hostfxr_close"));
    if (!init || !getDelegate || !close) {
        error = narrow(buffer) + " doesn't export the hosting API";
        return false;
    }

    // 2. The runtime, from the runtime config (framework-dependent: the installed Microsoft.NETCore.App 11).
    hostfxr_handle handle = nullptr;
    const int32_t irc = init(config.c_str(), nullptr, &handle);
    if (irc < 0 || !handle) { // 1 and 2 are "already initialized" successes
        if (handle) close(handle);
        error = std::format("hostfxr_initialize_for_runtime_config failed ({})", hresult(irc));
        return false;
    }

    // 3. The loader for [UnmanagedCallersOnly] methods.
    void* load = nullptr;
    const int32_t drc = getDelegate(handle, hdt_load_assembly_and_get_function_pointer, &load);
    close(handle);
    if (drc != 0 || !load) {
        error = std::format("hostfxr_get_runtime_delegate failed ({})", hresult(drc));
        return false;
    }
    g_runtime.load = reinterpret_cast<load_assembly_and_get_function_pointer_fn>(load);
    g_runtime.managedDir = std::filesystem::absolute(managedDir);
    g_runtime.started = true;
    m_started = true;
    m_managedDir = g_runtime.managedDir;
    log::info(".NET started ({})", m_managedDir.string());
    return true;
}

bool Host::running() {
    std::scoped_lock lock(g_runtime.mutex);
    return g_runtime.started;
}

void* Host::function(std::string_view typeName, std::string_view method, std::string& error,
                     const std::filesystem::path& assembly) {
    if (!m_started || !g_runtime.load) {
        error = ".NET isn't started";
        return nullptr;
    }
    const std::filesystem::path path = assembly.empty() ? m_managedDir / "Ayana.Runtime.dll" : assembly;
    void* fn = nullptr;
    const string_t type = widen(typeName), name = widen(method);
    // UNMANAGEDCALLERSONLY_METHOD, without the header's C-style cast.
    const auto* unmanagedCallersOnly = reinterpret_cast<const char_t*>(static_cast<std::intptr_t>(-1));
    const int rc = g_runtime.load(path.c_str(), type.c_str(), name.c_str(), unmanagedCallersOnly, nullptr, &fn);
    if (rc != 0 || !fn) {
        error = std::format("{}.{} not found in {} ({})", typeName, method, path.filename().string(), hresult(rc));
        return nullptr;
    }
    return fn;
}

bool Host::connect(const AyanaApi* api, AyanaContext* context, std::string& error) {
    using InitializeFn = int(CORECLR_DELEGATE_CALLTYPE*)(const AyanaApi*, AyanaContext*);
    auto initialize = reinterpret_cast<InitializeFn>(function("Ayana.Runtime.Host, Ayana.Runtime", "Initialize", error));
    if (!initialize) return false;
    if (initialize(api, context) != 0) {
        error = std::format("the managed bindings don't match this engine's API (version {})", AYANA_API_VERSION);
        return false;
    }
    return true;
}

} // namespace ayana::dotnet
