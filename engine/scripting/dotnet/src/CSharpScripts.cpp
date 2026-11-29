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

bool CSharpScripts::bind(std::string& error) {
    if (m_fn.loadGame) return true;
    const auto get = [&](const char* name) { return m_host.function(kRuntimeType, name, error); };
    m_fn.loadGame = reinterpret_cast<decltype(m_fn.loadGame)>(get("LoadGame"));
    m_fn.reloadGame = reinterpret_cast<decltype(m_fn.reloadGame)>(get("ReloadGame"));
    m_fn.oldContextsAlive = reinterpret_cast<decltype(m_fn.oldContextsAlive)>(get("OldContextsAlive"));
    m_fn.freeText = reinterpret_cast<decltype(m_fn.freeText)>(get("FreeText"));
    m_fn.create = reinterpret_cast<decltype(m_fn.create)>(get("Create"));
    m_fn.startAll = reinterpret_cast<decltype(m_fn.startAll)>(get("StartAll"));
    m_fn.updateAll = reinterpret_cast<decltype(m_fn.updateAll)>(get("UpdateAll"));
    m_fn.physicsEvent = reinterpret_cast<decltype(m_fn.physicsEvent)>(get("PhysicsEvent"));
    m_fn.entityDestroyed = reinterpret_cast<decltype(m_fn.entityDestroyed)>(get("EntityDestroyed"));
    m_fn.destroyAll = reinterpret_cast<decltype(m_fn.destroyAll)>(get("DestroyAll"));
    m_fn.instanceCount = reinterpret_cast<decltype(m_fn.instanceCount)>(get("InstanceCount"));
    const bool ok = m_fn.loadGame && m_fn.reloadGame && m_fn.oldContextsAlive && m_fn.freeText && m_fn.create && m_fn.startAll && m_fn.updateAll && m_fn.physicsEvent &&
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
    unsigned char* text = m_fn.loadGame(path.c_str());
    if (!text) {
        error = "couldn't load " + path + " (see the Console)";
        return false;
    }
    m_classes = parseClasses(reinterpret_cast<const char*>(text));
    m_fn.freeText(text);
    m_loaded = true;
    log::info("C#: {} script class{} in {}", m_classes.size(), m_classes.size() == 1 ? "" : "es", assembly.filename().string());
    return true;
}

bool CSharpScripts::reloadGame(const fs::path& assembly, std::string& error, ReloadStats* stats) {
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
    if (!m_host.connect(scripting::cApi(), scripting::toC(scripts.context()), error)) return false;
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

} // namespace ayana::dotnet
