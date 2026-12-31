#pragma once

// Hosts .NET in the engine (M3 step 7, D-056): finds hostfxr with nethost, starts the runtime from
// Ayana.Runtime.runtimeconfig.json and returns function pointers to [UnmanagedCallersOnly] C# methods. C# reaches
// the engine through the generated C ABI (ayana_api.h, D-054), handed over by connect().
//
// .NET can't be unloaded from a process: the first start() wins and later ones reuse it. Game code is reloaded
// in collectible AssemblyLoadContexts instead (M3 step 9).

#include <ayana/ayana_api.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace ayana::dotnet {

class Host {
public:
    // Starts .NET (once per process) for the managed assemblies in `managedDir` (Ayana.Runtime.dll,
    // Ayana.Engine.dll and Ayana.Runtime.runtimeconfig.json). False and `error` on failure.
    bool start(const std::filesystem::path& managedDir, std::string& error);
    bool started() const { return m_started; }
    static bool running(); // the runtime, whichever Host started it
    const std::filesystem::path& managedDir() const { return m_managedDir; }

    // A static C# method marked [UnmanagedCallersOnly], e.g. ("Ayana.Runtime.Host, Ayana.Runtime", "Ping") from
    // Ayana.Runtime.dll; `assembly` defaults to Ayana.Runtime.dll in the managed folder. Null and `error` on failure.
    void* function(std::string_view typeName, std::string_view method, std::string& error,
                   const std::filesystem::path& assembly = {});

    // Ayana.Runtime.Host.Initialize(api, context): C# now calls the engine through `api`.
    bool connect(const AyanaApi* api, AyanaContext* context, std::string& error);

private:
    bool m_started = false;
    std::filesystem::path m_managedDir;
};

} // namespace ayana::dotnet
