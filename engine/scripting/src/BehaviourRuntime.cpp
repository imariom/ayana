// Behaviour scripts behind the ayana_* C protocol: C# and C++ modules (D-057, D-060). See BehaviourRuntime.h.

#include "ayana/scripting/BehaviourRuntime.h"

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

BehaviourRuntime::BehaviourRuntime(std::string language, Resolver resolve, BindingReader reader)
    : m_language(std::move(language)), m_resolve(std::move(resolve)), m_reader(reader) {}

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
    m_fn.startAll = reinterpret_cast<decltype(m_fn.startAll)>(get("StartAll", "ayana_start_all"));
    m_fn.fixedUpdateAll =
        reinterpret_cast<decltype(m_fn.fixedUpdateAll)>(get("FixedUpdateAll", "ayana_fixed_update_all"));
    m_fn.lateUpdateAll = reinterpret_cast<decltype(m_fn.lateUpdateAll)>(get("LateUpdateAll", "ayana_late_update_all"));
    m_fn.updateAll = reinterpret_cast<decltype(m_fn.updateAll)>(get("UpdateAll", "ayana_update_all"));
    m_fn.physicsEvent = reinterpret_cast<decltype(m_fn.physicsEvent)>(get("PhysicsEvent", "ayana_physics_event"));
    m_fn.entityDestroyed = reinterpret_cast<decltype(m_fn.entityDestroyed)>(get("EntityDestroyed", "ayana_entity_destroyed"));
    m_fn.destroyAll = reinterpret_cast<decltype(m_fn.destroyAll)>(get("DestroyAll", "ayana_destroy_all"));
    m_fn.instanceCount = reinterpret_cast<decltype(m_fn.instanceCount)>(get("InstanceCount", "ayana_instance_count"));
    const bool ok = m_fn.initialize && m_fn.loadStaticGame && m_fn.freeText && m_fn.create && m_fn.startAll &&
                    m_fn.setEnabled && m_fn.updateAll && m_fn.fixedUpdateAll && m_fn.lateUpdateAll && m_fn.physicsEvent && m_fn.entityDestroyed && m_fn.destroyAll && m_fn.instanceCount;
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
    log::info("{}: {} script class{} in {}", m_language, m_classes.size(), m_classes.size() == 1 ? "" : "es", source);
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
        error = m_language + " code here is compiled in; it can't be loaded from a file";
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
        error = m_language + " code here can't be hot-reloaded";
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

bool BehaviourRuntime::restoreState(const std::string& state, Tracking tracking, ReloadStats& stats) {
    if (!m_fn.restoreState) return false;
    int dropped = 0;
    stats.kept = m_fn.restoreState(state.c_str(), &dropped);
    stats.dropped = dropped;
    m_tracked = std::move(tracking);
    m_fn.startAll(); // restored instances are started already; only ones captured before their onStart run it
    return true;
}

const ScriptClass* BehaviourRuntime::findClass(std::string_view name) const {
    for (const ScriptClass& c : m_classes)
        if (c.name == name) return &c;
    return nullptr;
}

bool BehaviourRuntime::attach(ScriptSystem& scripts, std::string& error) {
    if (!m_loaded) {
        error = "no " + m_language + " code loaded";
        return false;
    }
    if (!bind(error)) return false;
    if (m_fn.initialize(cApi(), toC(scripts.context())) != 0) {
        error = std::format("the {} bindings don't match this engine's API (version {})", m_language, AYANA_API_VERSION);
        return false;
    }
    m_scripts = &scripts;
    scripts.addListener(this);
    return true;
}

void BehaviourRuntime::detach() {
    if (m_fn.destroyAll) m_fn.destroyAll();
    m_tracked.clear();
    if (m_scripts) m_scripts->removeListener(this);
    m_scripts = nullptr;
}

int BehaviourRuntime::instanceCount() const { return m_fn.instanceCount ? m_fn.instanceCount() : 0; }

void BehaviourRuntime::createFor(const std::vector<scene::EntityId>& entities) {
    if (!m_scripts) return;
    const scene::Scene& s = *m_scripts->context().scene;
    std::vector<u64> created;
    for (const scene::EntityId e : entities) {
        if (!s.exists(e) || m_tracked.contains(e.bits())) continue;
        const std::optional<ScriptBinding> b = m_reader(s, e);
        if (!b || !b->enabled || b->className.empty() || !s.isActiveInHierarchy(e)) continue;
        std::string overrides;
        if (b->properties)
            for (const scene::ScriptProperty& p : *b->properties) overrides += p.name + '\t' + formatValue(p) + '\n';
        const std::string name(b->className);
        // Tracked before the constructor runs: it may spawn, and come back here.
        m_tracked[e.bits()] = {name, false, false};
        const bool ok = m_fn.create(e.bits(), name.c_str(), overrides.c_str()) == 0;
        if (const auto it = m_tracked.find(e.bits()); it != m_tracked.end()) it->second.created = ok;
        if (ok) created.push_back(e.bits());
    }
    // Every OnEnable before any OnStart, so scripts can find each other.
    for (const u64 e : created)
        if (const auto it = m_tracked.find(e); it != m_tracked.end() && !it->second.on) {
            it->second.on = true;
            m_fn.setEnabled(e, 1);
        }
    if (!created.empty()) m_fn.startAll();
}

void BehaviourRuntime::sync() {
    if (!m_scripts) return;
    scene::Scene& s = *m_scripts->context().scene;
    // What changed since last time. Collected first: the callbacks below can change the scene again.
    std::vector<u64> gone;
    std::vector<std::pair<u64, bool>> switched;
    for (const auto& [bits, tracked] : m_tracked) {
        const scene::EntityId e = scene::EntityId::fromBits(bits);
        const std::optional<ScriptBinding> b = s.exists(e) ? m_reader(s, e) : std::nullopt;
        if (!b || b->className != tracked.className) {
            gone.push_back(bits);
            continue;
        }
        const bool on = b->enabled && s.isActiveInHierarchy(e);
        if (tracked.created && on != tracked.on) switched.emplace_back(bits, on);
    }
    std::sort(gone.begin(), gone.end()); // a fixed order: runs repeat exactly
    std::sort(switched.begin(), switched.end());
    for (const u64 e : gone) {
        const bool created = m_tracked[e].created;
        m_tracked.erase(e);
        if (created) m_fn.entityDestroyed(e);
    }
    for (const auto& [e, on] : switched)
        if (const auto it = m_tracked.find(e); it != m_tracked.end() && it->second.on != on) {
            it->second.on = on;
            m_fn.setEnabled(e, on ? 1 : 0);
        }
    // New on an active object: activated, or the component added, during Play.
    std::vector<scene::EntityId> wanted;
    for (const scene::EntityId e : s.all()) {
        if (m_tracked.contains(e.bits())) continue;
        const std::optional<ScriptBinding> b = m_reader(s, e);
        if (b && b->enabled && !b->className.empty() && s.isActiveInHierarchy(e)) wanted.push_back(e);
    }
    createFor(wanted);
    if (!switched.empty()) m_fn.startAll(); // switched on before their first start
}

void BehaviourRuntime::scriptsStarted() {
    if (!m_scripts) return;
    createFor(m_scripts->context().scene->all());
    if (const int n = instanceCount()) log::info("{} scripts started: {}", m_language, n);
}

void BehaviourRuntime::update(float dt) {
    if (m_scripts) m_fn.updateAll(dt);
}

void BehaviourRuntime::fixedUpdate(float step) {
    if (m_scripts) m_fn.fixedUpdateAll(step);
}

void BehaviourRuntime::lateUpdate(float dt) {
    if (m_scripts) m_fn.lateUpdateAll(dt);
}

void BehaviourRuntime::spawned(const std::vector<scene::EntityId>& created) { createFor(created); }

void BehaviourRuntime::destroying(scene::EntityId e) {
    if (!m_scripts) return;
    m_tracked.erase(e.bits());
    m_fn.entityDestroyed(e.bits());
}

void BehaviourRuntime::physicsEvent(scene::EntityId self, scene::EntityId other, PhysicsEvent kind) {
    if (m_scripts) m_fn.physicsEvent(self.bits(), other.bits(), static_cast<int>(kind));
}

// --- Component readers -----------------------------------------------------------------------------------------

std::optional<ScriptBinding> readCSharpScript(const scene::Scene& scene, scene::EntityId e) {
    const scene::CSharpScript* c = scene.get<scene::CSharpScript>(e);
    if (!c) return std::nullopt;
    return ScriptBinding{c->className, c->enabled, &c->properties};
}

std::optional<ScriptBinding> readNativeScript(const scene::Scene& scene, scene::EntityId e) {
    const scene::NativeScript* c = scene.get<scene::NativeScript>(e);
    if (!c) return std::nullopt;
    return ScriptBinding{c->className, c->enabled, &c->properties};
}

} // namespace ayana::scripting
