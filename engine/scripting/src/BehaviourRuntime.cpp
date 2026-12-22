// Behaviour scripts behind the ayana_* C protocol: C# and C++ modules (D-057, D-060). See BehaviourRuntime.h.

#include "ayana/scripting/BehaviourRuntime.h"

#include "ayana/scripting/Api.h"
#include "ayana/scripting/CApi.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>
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

namespace ayana::scripting {

namespace fs = std::filesystem;

namespace {

std::string formatValue(const scene::ScriptProperty& p) {
    switch (p.type) {
    case scene::ScriptValueType::Number: return std::format("{}", p.number);
    case scene::ScriptValueType::Bool: return p.flag ? "true" : "false";
    case scene::ScriptValueType::String: return p.text;
    case scene::ScriptValueType::Vector: return std::format("{} {} {}", p.vector.x, p.vector.y, p.vector.z);
    }
    return {};
}

// "name\tvalue" lines, as the entry points take them.
std::string lines(std::span<const scene::ScriptProperty> values) {
    std::string out;
    for (const scene::ScriptProperty& p : values) out += p.name + '\t' + formatValue(p) + '\n';
    return out;
}

// The other way: `p` has its type.
void parseValue(scene::ScriptProperty& p, const std::string& value) {
    switch (p.type) {
    case scene::ScriptValueType::Number: p.number = std::strtod(value.c_str(), nullptr); break;
    case scene::ScriptValueType::Bool: p.flag = value == "true"; break;
    case scene::ScriptValueType::String: p.text = value; break;
    case scene::ScriptValueType::Vector: std::istringstream(value) >> p.vector.x >> p.vector.y >> p.vector.z; break;
    }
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
        if (line.rfind("range ", 0) == 0 && !out.empty() && !out.back().properties.empty()) { // of the property before it
            PropertyDecl& p = out.back().properties.back();
            std::istringstream(line.substr(6)) >> p.min >> p.max >> p.step;
            continue;
        }
        if (line.rfind("prop ", 0) != 0 || out.empty()) continue;
        std::istringstream fields(line.substr(5));
        std::string name, kind;
        fields >> name >> kind;
        std::string value;
        std::getline(fields, value);
        if (!value.empty() && value.front() == ' ') value.erase(0, 1);
        PropertyDecl p;
        p.name = name;
        p.type = kind == "number" ? scene::ScriptValueType::Number : kind == "bool" ? scene::ScriptValueType::Bool
                 : kind == "string" ? scene::ScriptValueType::String : scene::ScriptValueType::Vector;
        parseValue(p, value);
        out.back().properties.push_back(std::move(p));
    }
    return out;
}

} // namespace

const PropertyDecl* ScriptClass::find(std::string_view property) const {
    for (const PropertyDecl& p : properties)
        if (p.name == property) return &p;
    return nullptr;
}

// --- NativeLibrary ------------------------------------------------------------------------------------------------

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

void NativeLibrary::close() {
    if (!m_handle) return;
#if defined(_WIN32)
    ::FreeLibrary(static_cast<HMODULE>(m_handle));
#else
    ::dlclose(m_handle);
#endif
    m_handle = nullptr;
}

void* NativeLibrary::symbol(const char* name) const {
    if (!m_handle) return nullptr;
#if defined(_WIN32)
    return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(m_handle), name));
#else
    return ::dlsym(m_handle, name);
#endif
}

// --- BehaviourRuntime ---------------------------------------------------------------------------------------------

BehaviourRuntime::BehaviourRuntime(scene::ScriptLanguage language, Resolver resolve)
    : m_language(language), m_languageName(language == scene::ScriptLanguage::CSharp ? "C#" : "C++"),
      m_resolve(std::move(resolve)) {}

BehaviourRuntime::~BehaviourRuntime() { detach(); }

bool BehaviourRuntime::bind(std::string& error) {
    if (m_fn.initialize) return true;
    std::string optional; // missing optional entry points aren't errors
    const auto get = [&](const char* method, const char* exportName) { return m_resolve(method, exportName, error); };
    m_fn.initialize = reinterpret_cast<decltype(m_fn.initialize)>(get("Initialize", "ayana_initialize"));
    m_fn.loadStaticGame = reinterpret_cast<decltype(m_fn.loadStaticGame)>(get("LoadStaticGame", "ayana_load_static_game"));
    m_fn.loadGame = reinterpret_cast<decltype(m_fn.loadGame)>(m_resolve("LoadGame", "ayana_load_game", optional));
    m_fn.reloadGame = reinterpret_cast<decltype(m_fn.reloadGame)>(m_resolve("ReloadGame", "ayana_reload_game", optional));
    m_fn.oldContextsAlive =
        reinterpret_cast<decltype(m_fn.oldContextsAlive)>(m_resolve("OldContextsAlive", "ayana_old_contexts_alive", optional));
    m_fn.captureState = reinterpret_cast<decltype(m_fn.captureState)>(m_resolve("CaptureState", "ayana_capture_state", optional));
    m_fn.restoreState = reinterpret_cast<decltype(m_fn.restoreState)>(m_resolve("RestoreState", "ayana_restore_state", optional));
    m_fn.debuggerAttached =
        reinterpret_cast<decltype(m_fn.debuggerAttached)>(m_resolve("DebuggerAttached", "ayana_debugger_attached", optional));
    m_fn.freeText = reinterpret_cast<decltype(m_fn.freeText)>(get("FreeText", "ayana_free_text"));
    m_fn.create = reinterpret_cast<decltype(m_fn.create)>(get("Create", "ayana_create"));
    m_fn.setEnabled = reinterpret_cast<decltype(m_fn.setEnabled)>(get("SetEnabled", "ayana_set_enabled"));
    m_fn.run = reinterpret_cast<decltype(m_fn.run)>(get("Run", "ayana_run"));
    m_fn.beginUpdate = reinterpret_cast<decltype(m_fn.beginUpdate)>(m_resolve("BeginUpdate", "ayana_begin_update", optional));
    m_fn.call = reinterpret_cast<decltype(m_fn.call)>(m_resolve("CallMethod", "ayana_call", optional));
    m_fn.invoke = reinterpret_cast<decltype(m_fn.invoke)>(m_resolve("InvokeCallback", "ayana_invoke", optional));
    m_fn.sceneLoaded = reinterpret_cast<decltype(m_fn.sceneLoaded)>(m_resolve("SceneLoaded", "ayana_scene_loaded", optional));
    m_fn.animationEvent =
        reinterpret_cast<decltype(m_fn.animationEvent)>(m_resolve("AnimationEvent", "ayana_animation_event", optional));
    m_fn.setProperties = reinterpret_cast<decltype(m_fn.setProperties)>(m_resolve("SetProperties", "ayana_set_properties", optional));
    m_fn.getProperties = reinterpret_cast<decltype(m_fn.getProperties)>(m_resolve("GetProperties", "ayana_get_properties", optional));
    m_fn.physicsEvent = reinterpret_cast<decltype(m_fn.physicsEvent)>(get("PhysicsEvent", "ayana_physics_event"));
    m_fn.destroy = reinterpret_cast<decltype(m_fn.destroy)>(get("Destroy", "ayana_destroy"));
    m_fn.destroyAll = reinterpret_cast<decltype(m_fn.destroyAll)>(get("DestroyAll", "ayana_destroy_all"));
    m_fn.instanceCount = reinterpret_cast<decltype(m_fn.instanceCount)>(get("InstanceCount", "ayana_instance_count"));
    const bool ok = m_fn.initialize && m_fn.loadStaticGame && m_fn.freeText && m_fn.create && m_fn.setEnabled &&
                    m_fn.run && m_fn.physicsEvent && m_fn.destroy && m_fn.destroyAll && m_fn.instanceCount;
    if (!ok) m_fn = {};
    return ok;
}

void BehaviourRuntime::unbind() {
    detach();
    m_fn = {};
    m_loaded = false;
    m_classes.clear();
}

bool BehaviourRuntime::describe(unsigned char* text, const std::string& source, std::string& error) {
    if (!text) {
        error = std::format("couldn't load {} (see the Console)", source);
        return false;
    }
    m_classes = parseClasses(reinterpret_cast<const char*>(text));
    m_fn.freeText(text);
    m_loaded = true;
    log::info("{}: {} script class{} in {}", m_languageName, m_classes.size(), m_classes.size() == 1 ? "" : "es", source);
    return true;
}

bool BehaviourRuntime::loadStatic(std::string& error) {
    if (!bind(error)) return false;
    detach();
    m_loaded = false;
    m_classes.clear();
    return describe(m_fn.loadStaticGame(), "the native library", error);
}

bool BehaviourRuntime::loadAssembly(const fs::path& path, std::string& error) {
    if (!bind(error)) return false;
    if (!m_fn.loadGame) {
        error = m_languageName + " code here is compiled in; it can't be loaded from a file";
        return false;
    }
    detach();
    m_loaded = false;
    m_classes.clear();
    return describe(m_fn.loadGame(path.string().c_str()), path.filename().string(), error);
}

bool BehaviourRuntime::reloadAssembly(const fs::path& path, std::string& error, ReloadStats* stats) {
    if (!bind(error)) return false;
    if (!m_fn.reloadGame) {
        error = m_languageName + " code here can't be hot-reloaded";
        return false;
    }
    if (!m_loaded || !m_scripts) return loadAssembly(path, error); // nothing running: a plain load
    unsigned char* text = m_fn.reloadGame(path.string().c_str());
    if (!text) {
        error = "couldn't load the new " + path.filename().string() + "; the old code keeps running";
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

int BehaviourRuntime::oldContextsAlive() const { return m_fn.oldContextsAlive ? m_fn.oldContextsAlive() : 0; }

std::string BehaviourRuntime::captureState() {
    if (!m_fn.captureState) return {};
    unsigned char* text = m_fn.captureState();
    if (!text) return {};
    std::string out(reinterpret_cast<const char*>(text));
    m_fn.freeText(text);
    return out;
}

bool BehaviourRuntime::takeOver(BehaviourRuntime& old, const std::string& state, ReloadStats& stats, bool& restored,
                                std::string& error) {
    ScriptSystem* scripts = old.m_scripts;
    if (!scripts || !m_loaded || !bind(error) || !initialize(*scripts, error)) return false;
    scripts->replaceBackend(&old, this);
    m_scripts = scripts;
    old.m_scripts = nullptr; // so that its detach() leaves the scripts alone
    old.detach();            // its instances go, without callbacks
    restored = m_fn.restoreState != nullptr;
    if (restored) {
        int dropped = 0;
        stats.kept = m_fn.restoreState(state.c_str(), &dropped);
        stats.dropped = dropped;
    }
    scripts->startPending(); // restored instances are started already; only ones captured before OnStart run it
    return true;
}

const ScriptClass* BehaviourRuntime::findClass(std::string_view name) const {
    for (const ScriptClass& c : m_classes)
        if (c.name == name) return &c;
    return nullptr;
}

bool BehaviourRuntime::initialize(ScriptSystem& scripts, std::string& error) {
    if (m_fn.initialize(cApi(), toC(scripts.context())) == 0) return true;
    error = std::format("the {} bindings don't match this engine's API (version {})", m_languageName, AYANA_API_VERSION);
    return false;
}

bool BehaviourRuntime::attach(ScriptSystem& scripts, std::string& error) {
    if (!m_loaded) {
        error = "no " + m_languageName + " code loaded";
        return false;
    }
    if (!bind(error) || !initialize(scripts, error)) return false;
    m_scripts = &scripts;
    scripts.addBackend(this);
    return true;
}

void BehaviourRuntime::detach() {
    if (m_fn.destroyAll) m_fn.destroyAll();
    if (m_scripts) m_scripts->removeBackend(this);
    m_scripts = nullptr;
}

int BehaviourRuntime::instanceCount() const { return m_fn.instanceCount ? m_fn.instanceCount() : 0; }

bool BehaviourRuntime::createScript(u64 handle, scene::EntityId e, const scene::ScriptEntry& entry) {
    return m_fn.create(handle, e.bits(), entry.className.c_str(), lines(entry.properties).c_str()) == 0;
}

void BehaviourRuntime::setScriptProperties(u64 handle, std::span<const scene::ScriptProperty> values) {
    if (m_fn.setProperties) m_fn.setProperties(handle, lines(values).c_str());
}

std::vector<scene::ScriptProperty> BehaviourRuntime::scriptProperties(u64 handle, std::string_view className) {
    std::vector<scene::ScriptProperty> out;
    const ScriptClass* c = findClass(className);
    unsigned char* text = c && m_fn.getProperties ? m_fn.getProperties(handle) : nullptr;
    if (!text) return out;
    std::istringstream in(reinterpret_cast<const char*>(text));
    m_fn.freeText(text);
    std::string line;
    while (std::getline(in, line)) {
        const usize tab = line.find('\t');
        if (tab == std::string::npos) continue;
        if (const PropertyDecl* d = c->find(line.substr(0, tab))) {
            scene::ScriptProperty p = *d;
            parseValue(p, line.substr(tab + 1));
            out.push_back(std::move(p));
        }
    }
    return out;
}

void BehaviourRuntime::setScriptEnabled(u64 handle, bool on) { m_fn.setEnabled(handle, on ? 1 : 0); }

void BehaviourRuntime::runScripts(Phase phase, std::span<const u64> handles, float dt) {
    m_fn.run(handles.data(), static_cast<int>(handles.size()), static_cast<int>(phase), dt);
}

void BehaviourRuntime::destroyScript(u64 handle) { m_fn.destroy(handle); }

void BehaviourRuntime::scriptPhysicsEvent(u64 handle, scene::EntityId other, PhysicsEvent kind) {
    m_fn.physicsEvent(handle, other.bits(), static_cast<int>(kind));
}

bool BehaviourRuntime::callMethod(u64 handle, std::string_view method, scene::EntityId sender) {
    if (!m_fn.call) return false;
    const std::string name(method);
    return m_fn.call(handle, name.c_str(), sender.bits()) != 0;
}

ScriptSystem::Backend::CallbackResult BehaviourRuntime::invokeCallback(u64 handle, i64 id, const api::CallbackValue& v,
                                                                      bool last) {
    if (!m_fn.invoke) return CallbackResult::Unknown;
    const int r = m_fn.invoke(handle, id, static_cast<int>(v.kind), v.number, v.vector.x, v.vector.y, v.vector.z,
                              v.entity.bits(), v.text.c_str(), static_cast<int>(v.text.size()), last ? 1 : 0);
    return r == 1 ? CallbackResult::Ran : r == 2 ? CallbackResult::Skipped : CallbackResult::Unknown;
}

void BehaviourRuntime::animationEvent(u64 handle, std::string_view name) {
    if (m_fn.animationEvent) m_fn.animationEvent(handle, name.data(), static_cast<int>(name.size()));
}

void BehaviourRuntime::sceneLoaded(u64 handle, std::string_view path) {
    if (m_fn.sceneLoaded) m_fn.sceneLoaded(handle, path.data(), static_cast<int>(path.size()));
}

void BehaviourRuntime::beginUpdate() {
    if (m_fn.beginUpdate) m_fn.beginUpdate();
}

void BehaviourRuntime::scriptsStarted(usize count) {
    if (count) log::info("{} scripts started: {}", m_languageName, count);
}

} // namespace ayana::scripting
