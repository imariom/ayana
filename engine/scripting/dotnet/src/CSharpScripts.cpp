// C# gameplay scripts (D-057). See CSharpScripts.h; the managed side is managed/Ayana.Runtime/GameScripts.cs.

#include "ayana/dotnet/CSharpScripts.h"

#include <ayana/core/Log.h>
#include <ayana/scripting/Api.h>
#include <ayana/scripting/CApi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <sstream>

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

namespace fs = std::filesystem;

namespace {

constexpr const char* kRuntimeType = "Ayana.Runtime.GameScripts, Ayana.Runtime";

std::string formatValue(const scene::ScriptProperty& p) {
    switch (p.type) {
    case scene::ScriptValueType::Number: return std::format("{}", p.number);
    case scene::ScriptValueType::Bool: return p.flag ? "true" : "false";
    case scene::ScriptValueType::String: return p.text;
    case scene::ScriptValueType::Vector: return std::format("{} {} {}", p.vector.x, p.vector.y, p.vector.z);
    }
    return {};
}

std::vector<ScriptClass> parseClasses(std::string_view text) {
    std::vector<ScriptClass> out;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("class ", 0) == 0) {
            out.push_back({line.substr(6), {}});
            continue;
        }
        if (line.rfind("prop ", 0) != 0 || out.empty()) continue;
        std::istringstream fields(line.substr(5));
        std::string name, kind;
        fields >> name >> kind;
        std::string value;
        std::getline(fields, value);
        if (!value.empty() && value.front() == ' ') value.erase(0, 1);
        scene::ScriptProperty p;
        p.name = name;
        if (kind == "number") {
            p.type = scene::ScriptValueType::Number;
            p.number = std::strtod(value.c_str(), nullptr);
        } else if (kind == "bool") {
            p.type = scene::ScriptValueType::Bool;
            p.flag = value == "true";
        } else if (kind == "string") {
            p.type = scene::ScriptValueType::String;
            p.text = value;
        } else {
            p.type = scene::ScriptValueType::Vector;
            std::istringstream v(value);
            v >> p.vector.x >> p.vector.y >> p.vector.z;
        }
        out.back().properties.push_back(std::move(p));
    }
    return out;
}

} // namespace

const scene::ScriptProperty* ScriptClass::find(std::string_view property) const {
    for (const scene::ScriptProperty& p : properties)
        if (p.name == property) return &p;
    return nullptr;
}

CSharpScripts::~CSharpScripts() { detach(); }

void* CSharpScripts::resolve(std::string_view type, std::string_view method, const char* exportName, std::string& error) {
    if (m_native) {
        void* fn = m_native->symbol(exportName);
        if (!fn) error = std::format("{} isn't exported by the native game library", exportName);
        return fn;
    }
    return m_host->function(type, method, error);
}

bool CSharpScripts::bind(std::string& error) {
    if (m_fn.loadGame) return true;
    constexpr const char* kHost = "Ayana.Runtime.Host, Ayana.Runtime";
    const auto get = [&](const char* method, const char* exportName) {
        return resolve(kRuntimeType, method, exportName, error);
    };
    m_fn.initialize = reinterpret_cast<decltype(m_fn.initialize)>(resolve(kHost, "Initialize", "ayana_initialize", error));
    m_fn.loadGame = reinterpret_cast<decltype(m_fn.loadGame)>(get("LoadGame", "ayana_load_game"));
    m_fn.loadStaticGame = reinterpret_cast<decltype(m_fn.loadStaticGame)>(get("LoadStaticGame", "ayana_load_static_game"));
    m_fn.reloadGame = reinterpret_cast<decltype(m_fn.reloadGame)>(get("ReloadGame", "ayana_reload_game"));
    m_fn.oldContextsAlive = reinterpret_cast<decltype(m_fn.oldContextsAlive)>(get("OldContextsAlive", "ayana_old_contexts_alive"));
    m_fn.freeText = reinterpret_cast<decltype(m_fn.freeText)>(get("FreeText", "ayana_free_text"));
    m_fn.create = reinterpret_cast<decltype(m_fn.create)>(get("Create", "ayana_create"));
    m_fn.startAll = reinterpret_cast<decltype(m_fn.startAll)>(get("StartAll", "ayana_start_all"));
    m_fn.updateAll = reinterpret_cast<decltype(m_fn.updateAll)>(get("UpdateAll", "ayana_update_all"));
    m_fn.physicsEvent = reinterpret_cast<decltype(m_fn.physicsEvent)>(get("PhysicsEvent", "ayana_physics_event"));
    m_fn.entityDestroyed = reinterpret_cast<decltype(m_fn.entityDestroyed)>(get("EntityDestroyed", "ayana_entity_destroyed"));
    m_fn.destroyAll = reinterpret_cast<decltype(m_fn.destroyAll)>(get("DestroyAll", "ayana_destroy_all"));
    m_fn.instanceCount = reinterpret_cast<decltype(m_fn.instanceCount)>(get("InstanceCount", "ayana_instance_count"));
    const bool ok = m_fn.initialize && m_fn.loadGame && m_fn.loadStaticGame && m_fn.reloadGame && m_fn.oldContextsAlive &&
                    m_fn.freeText && m_fn.create && m_fn.startAll && m_fn.updateAll && m_fn.physicsEvent &&
                    m_fn.entityDestroyed && m_fn.destroyAll && m_fn.instanceCount;
    if (!ok) m_fn = {};
    return ok;
}

bool CSharpScripts::loadGame(const fs::path& assembly, std::string& error) {
    if (!bind(error)) return false;
    detach();
    m_loaded = false;
    m_classes.clear();
    const std::string path = assembly.string();
    unsigned char* text = m_native ? m_fn.loadStaticGame() : m_fn.loadGame(path.c_str());
    if (!text) {
        error = m_native ? std::string("couldn't start the native game code (see the Console)")
                         : "couldn't load " + path + " (see the Console)";
        return false;
    }
    m_classes = parseClasses(reinterpret_cast<const char*>(text));
    m_fn.freeText(text);
    m_loaded = true;
    log::info("C#: {} script class{} in {}", m_classes.size(), m_classes.size() == 1 ? "" : "es",
              m_native ? std::string("the native game library (NativeAOT)") : assembly.filename().string());
    return true;
}

bool CSharpScripts::reloadGame(const fs::path& assembly, std::string& error, ReloadStats* stats) {
    if (m_native) {
        error = "the native (NativeAOT) game code can't be reloaded";
        return false;
    }
    if (!m_loaded || !m_scripts) return loadGame(assembly, error); // nothing running: a plain load
    if (!bind(error)) return false;
    const std::string path = assembly.string();
    unsigned char* text = m_fn.reloadGame(path.c_str());
    if (!text) {
        error = "couldn't load the new " + assembly.filename().string() + "; the old code keeps running";
        return false;
    }
    std::string_view all(reinterpret_cast<const char*>(text));
    const usize nl = all.find('\n');
    ReloadStats s;
    if (std::sscanf(std::string(all.substr(0, nl)).c_str(), "reloaded %d %d", &s.kept, &s.dropped) != 2) s = {};
    m_classes = parseClasses(nl == std::string_view::npos ? std::string_view() : all.substr(nl + 1));
    m_fn.freeText(text);
    if (stats) *stats = s;
    return true;
}

int CSharpScripts::oldContextsAlive() const { return m_fn.oldContextsAlive ? m_fn.oldContextsAlive() : 0; }

const ScriptClass* CSharpScripts::findClass(std::string_view name) const {
    for (const ScriptClass& c : m_classes)
        if (c.name == name) return &c;
    return nullptr;
}

bool CSharpScripts::attach(scripting::ScriptSystem& scripts, std::string& error) {
    if (!m_loaded) {
        error = "no game code loaded";
        return false;
    }
    if (!bind(error)) return false;
    if (m_fn.initialize(scripting::cApi(), scripting::toC(scripts.context())) != 0) {
        error = std::format("the managed bindings don't match this engine's API (version {})", AYANA_API_VERSION);
        return false;
    }
    m_scripts = &scripts;
    scripts.setListener(this);
    return true;
}

void CSharpScripts::detach() {
    if (m_fn.destroyAll) m_fn.destroyAll();
    if (m_scripts) m_scripts->setListener(nullptr);
    m_scripts = nullptr;
}

int CSharpScripts::instanceCount() const { return m_fn.instanceCount ? m_fn.instanceCount() : 0; }

void CSharpScripts::createFor(const std::vector<scene::EntityId>& entities) {
    if (!m_scripts) return;
    const scene::Scene& s = *m_scripts->context().scene;
    int created = 0;
    for (const scene::EntityId e : entities) {
        const scene::CSharpScript* cs = s.get<scene::CSharpScript>(e);
        if (!cs || !cs->enabled || cs->className.empty() || !s.isActiveInHierarchy(e)) continue;
        std::string overrides;
        for (const scene::ScriptProperty& p : cs->properties) overrides += p.name + '\t' + formatValue(p) + '\n';
        created += m_fn.create(e.bits(), cs->className.c_str(), overrides.c_str()) == 0;
    }
    if (created) m_fn.startAll();
}

void CSharpScripts::scriptsStarted() {
    if (!m_scripts) return;
    createFor(m_scripts->context().scene->all());
    if (const int n = instanceCount()) log::info("C# scripts started: {}", n);
}

void CSharpScripts::update(float dt) {
    if (m_scripts) m_fn.updateAll(dt);
}

void CSharpScripts::spawned(const std::vector<scene::EntityId>& created) { createFor(created); }

void CSharpScripts::destroying(scene::EntityId e) {
    if (m_scripts) m_fn.entityDestroyed(e.bits());
}

void CSharpScripts::physicsEvent(scene::EntityId self, scene::EntityId other, PhysicsEvent kind) {
    if (m_scripts) m_fn.physicsEvent(self.bits(), other.bits(), static_cast<int>(kind));
}

// --- Building the game code ------------------------------------------------------------------------------------

fs::path gameAssembly(const fs::path& projectRoot) { return projectRoot / "Library" / "ScriptAssemblies" / "Game.dll"; }

namespace {

template <typename F>
void forEachScript(const fs::path& projectRoot, F&& f) {
    std::error_code ec;
    const fs::path assets = projectRoot / "Assets";
    for (fs::recursive_directory_iterator it(assets, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && it->path().extension() == ".cs") f(it->path());
}

fs::file_time_type writeTime(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    return ec ? fs::file_time_type::min() : t;
}

std::string xmlEscape(std::string_view s) {
    std::string out;
    for (const char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

} // namespace

bool hasCSharpScripts(const fs::path& projectRoot) {
    bool any = false;
    forEachScript(projectRoot, [&](const fs::path&) { any = true; });
    return any;
}

bool gameAssemblyStale(const fs::path& projectRoot, const fs::path& managedDir) {
    const fs::path dll = gameAssembly(projectRoot);
    std::error_code ec;
    if (!fs::exists(dll, ec)) return true;
    const auto built = writeTime(dll);
    bool stale = writeTime(managedDir / "Ayana.Engine.dll") > built;
    forEachScript(projectRoot, [&](const fs::path& p) { stale |= writeTime(p) > built; });
    return stale;
}

fs::path writeGameProject(const fs::path& projectRoot, const fs::path& managedDir) {
    const fs::path dir = projectRoot / "Library" / "Game";
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!fs::exists(projectRoot / "Library" / ".gitignore", ec))
        std::ofstream(projectRoot / "Library" / ".gitignore") << "# Ayana editor cache (per machine)\n*\n";
    const fs::path csproj = dir / "Game.csproj";
    const std::string engine = xmlEscape(fs::absolute(managedDir / "Ayana.Engine.dll").generic_string());
    const std::string text = std::format(
        R"(<!-- Generated by Ayana for this project's C# scripts (D-057); rewritten on every build. -->
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net11.0</TargetFramework>
    <AssemblyName>Game</AssemblyName>
    <RootNamespace>Game</RootNamespace>
    <Nullable>enable</Nullable>
    <ImplicitUsings>enable</ImplicitUsings>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <OutputPath>../ScriptAssemblies/</OutputPath>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    <GenerateDependencyFile>false</GenerateDependencyFile>
    <DebugType>portable</DebugType>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="../../Assets/**/*.cs" />
  </ItemGroup>
  <ItemGroup>
    <Reference Include="Ayana.Engine">
      <HintPath>{}</HintPath>
      <Private>false</Private>
    </Reference>
  </ItemGroup>
</Project>
)",
        engine);
    std::ifstream current(csproj, std::ios::binary);
    const std::string old((std::istreambuf_iterator<char>(current)), {});
    if (old != text) std::ofstream(csproj, std::ios::binary) << text; // unchanged: no restore
    return csproj;
}

BuildResult buildGame(const fs::path& projectRoot, const fs::path& managedDir) {
    BuildResult r;
    const auto start = std::chrono::steady_clock::now();
    const fs::path csproj = writeGameProject(projectRoot, managedDir);
#ifdef AYANA_DOTNET_EXECUTABLE
    const std::string dotnet = AYANA_DOTNET_EXECUTABLE;
#else
    const std::string dotnet = "dotnet";
#endif
    std::string command = std::format("\"{}\" build \"{}\" --nologo -v:q -clp:NoSummary 2>&1", dotnet, csproj.string());
#if defined(_WIN32)
    command = "\"" + command + "\""; // cmd.exe strips the outer quotes
    _putenv("DOTNET_CLI_TELEMETRY_OPTOUT=1");
    _putenv("DOTNET_NOLOGO=1");
    FILE* pipe = _popen(command.c_str(), "r");
#else
    setenv("DOTNET_CLI_TELEMETRY_OPTOUT", "1", 1);
    setenv("DOTNET_NOLOGO", "1", 1);
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (!pipe) {
        r.output = "couldn't run " + dotnet;
        return r;
    }
    char buffer[4096];
    while (const usize n = std::fread(buffer, 1, sizeof(buffer), pipe)) r.output.append(buffer, n);
#if defined(_WIN32)
    const int status = _pclose(pipe);
#else
    const int status = pclose(pipe);
#endif
    r.diagnostics = parseCompilerOutput(r.output);
    r.ok = status == 0 && std::none_of(r.diagnostics.begin(), r.diagnostics.end(),
                                       [](const Diagnostic& d) { return d.severity == DiagnosticSeverity::Error; });
    r.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return r;
}

// --- NativeAOT (D-059) -----------------------------------------------------------------------------------------

NativeLibrary::~NativeLibrary() = default;

bool NativeLibrary::open(const fs::path& path, std::string& error) {
#if defined(_WIN32)
    m_handle = static_cast<void*>(::LoadLibraryW(path.c_str()));
#else
    m_handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
    if (!m_handle) {
#if defined(_WIN32)
        error = std::format("can't load {} (error {})", path.string(), ::GetLastError());
#else
        const char* why = ::dlerror();
        error = std::format("can't load {}: {}", path.string(), why ? why : "unknown error");
#endif
        return false;
    }
    return true;
}

void* NativeLibrary::symbol(const char* name) const {
    if (!m_handle) return nullptr;
#if defined(_WIN32)
    return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(m_handle), name));
#else
    return ::dlsym(m_handle, name);
#endif
}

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

fs::path nativeDir(const fs::path& projectRoot) { return projectRoot / "Library" / "Native"; }

// Runs a command, capturing stdout and stderr; returns its exit status.
int run(std::string command, std::string& output) {
#if defined(_WIN32)
    command = "\"" + command + " 2>&1\"";
    _putenv("DOTNET_CLI_TELEMETRY_OPTOUT=1");
    _putenv("DOTNET_NOLOGO=1");
    FILE* pipe = _popen(command.c_str(), "r");
#else
    command += " 2>&1";
    setenv("DOTNET_CLI_TELEMETRY_OPTOUT", "1", 1);
    setenv("DOTNET_NOLOGO", "1", 1);
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (!pipe) {
        output = "couldn't run: " + command;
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

std::string dotnetExecutable() {
#ifdef AYANA_DOTNET_EXECUTABLE
    return AYANA_DOTNET_EXECUTABLE;
#else
    return "dotnet";
#endif
}

} // namespace

fs::path nativeGameLibrary(const fs::path& projectRoot) {
    return nativeDir(projectRoot) / AYANA_DOTNET_RID / (std::string(kLibPrefix) + "AyanaGame" + kLibSuffix);
}

bool nativeGameStale(const fs::path& projectRoot, const fs::path& managedDir) {
    const fs::path lib = nativeGameLibrary(projectRoot);
    std::error_code ec;
    if (!fs::exists(lib, ec)) return true;
    const auto built = writeTime(lib);
    return writeTime(gameAssembly(projectRoot)) > built || writeTime(managedDir / "Ayana.Runtime.dll") > built ||
           writeTime(managedDir / "Ayana.Engine.dll") > built;
}

BuildResult publishNativeGame(const fs::path& projectRoot, const fs::path& managedDir) {
    BuildResult r;
    const auto start = std::chrono::steady_clock::now();
    const fs::path dir = nativeDir(projectRoot);
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto hint = [&](const fs::path& p) { return xmlEscape(fs::absolute(p).generic_string()); };
    const std::string text = std::format(
        R"(<!-- Generated by Ayana: the game code compiled ahead of time (NativeAOT, D-059); rewritten on every publish. -->
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net11.0</TargetFramework>
    <OutputType>Library</OutputType>
    <AssemblyName>AyanaGame</AssemblyName>
    <PublishAot>true</PublishAot>
    <NativeLib>Shared</NativeLib>
    <InvariantGlobalization>true</InvariantGlobalization>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <!-- Game is rooted below, so the runtime's reflection over it is safe. -->
    <NoWarn>$(NoWarn);IL2104</NoWarn>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="Ayana.Engine"><HintPath>{}</HintPath></Reference>
    <Reference Include="Ayana.Runtime"><HintPath>{}</HintPath></Reference>
    <Reference Include="Game"><HintPath>{}</HintPath></Reference>
    <!-- Every script class and field survives trimming (they're found by reflection). -->
    <TrimmerRootAssembly Include="Game" />
    <!-- Export the runtime's [UnmanagedCallersOnly(EntryPoint = "ayana_...")] methods. -->
    <UnmanagedEntryPointsAssembly Include="Ayana.Runtime" />
  </ItemGroup>
</Project>
)",
        hint(managedDir / "Ayana.Engine.dll"), hint(managedDir / "Ayana.Runtime.dll"), hint(gameAssembly(projectRoot)));
    const fs::path csproj = dir / "AyanaGame.csproj";
    std::ofstream(csproj, std::ios::binary) << text;
    const fs::path out = nativeGameLibrary(projectRoot).parent_path();
    const int status = run(std::format("\"{}\" publish \"{}\" -c Release -r {} -o \"{}\" --nologo -v:q -clp:NoSummary",
                                       dotnetExecutable(), csproj.string(), AYANA_DOTNET_RID, out.string()),
                           r.output);
    r.diagnostics = parseCompilerOutput(r.output);
    r.ok = status == 0 && fs::exists(nativeGameLibrary(projectRoot), ec);
    r.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return r;
}

} // namespace ayana::dotnet
