// The module side of the behaviour protocol (D-060; the engine side is scripting/BehaviourRuntime). Compiled into
// every gameplay module by ayana_add_module: it exports the ayana_* functions the engine calls.

#include <ayana/module/Module.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace ayana::module;

namespace {

struct Instance {
    std::unique_ptr<Behaviour> script;
    std::string className;
    uint64_t handle = 0; // how the engine names it
    AyanaEntity entity = AYANA_NULL_ENTITY;
    bool started = false;
    bool enabled = false; // on: onEnable ran and onDisable hasn't since
    bool wasEnabled = false;
    bool failed = false; // paused after an error, until the module is rebuilt
};

std::vector<Instance>& instances() {
    static std::vector<Instance> list;
    return list;
}

const ClassInfo* findClass(std::string_view name) {
    for (const ClassInfo& c : classes())
        if (c.name == name) return &c;
    return nullptr;
}

std::string safeName(AyanaEntity e) {
    try {
        return Entity{e}.name();
    } catch (...) {
        return "destroyed";
    }
}

void report(const Instance& inst, const char* what) {
    const std::string text = std::string("C++: ") + what + " (in " + inst.className + " on '" + safeName(inst.entity) +
                             "'; paused until the module is rebuilt)";
    try {
        engine::error_at("", 0, text);
    } catch (...) {
    }
}

// While a script's code runs, its timers and event handlers are its own (Module.h).
struct Running {
    std::uint64_t saved;
    explicit Running(std::uint64_t handle) : saved(detail::currentScript) { detail::currentScript = handle; }
    ~Running() { detail::currentScript = saved; }
    Running(const Running&) = delete;
    Running& operator=(const Running&) = delete;
};

template <typename F>
void runAt(size_t index, F&& f) {
    Behaviour& script = *instances()[index].script; // stays put if the list grows
    const Running running(instances()[index].handle);
    std::string what;
    try {
        f(script);
        return;
    } catch (const std::exception& e) {
        what = e.what();
    } catch (...) {
        what = "an exception";
    }
    instances()[index].failed = true;
    report(instances()[index], what.c_str());
}

// The engine's handle to an index, or -1: a handle the module doesn't have is ignored.
int indexOf(uint64_t handle) {
    for (size_t i = 0; i < instances().size(); ++i)
        if (instances()[i].handle == handle) return static_cast<int>(i);
    return -1;
}

// "name\tvalue" lines onto a script's members.
void assign(const ClassInfo& c, Behaviour& script, const char* values) {
    std::string_view rest = values ? values : "";
    while (!rest.empty()) {
        const size_t nl = rest.find('\n');
        const std::string_view line = rest.substr(0, nl);
        rest = nl == std::string_view::npos ? std::string_view() : rest.substr(nl + 1);
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos) continue;
        for (const Property& p : c.properties)
            if (p.name == line.substr(0, tab)) p.set(script, line.substr(tab + 1));
    }
}

unsigned char* ownedText(const std::string& s) {
    auto* out = static_cast<unsigned char*>(std::malloc(s.size() + 1));
    if (out) std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}

} // namespace

AYANA_MODULE_EXPORT int ayana_initialize(const AyanaApi* api, AyanaContext* context) {
    if (!api || api->version != AYANA_API_VERSION || api->size < sizeof(AyanaApi)) return -1;
    bind(api, context);
    detail::scriptByHandle = [](std::uint64_t handle) -> Behaviour* {
        const int i = indexOf(handle);
        return i >= 0 ? instances()[static_cast<size_t>(i)].script.get() : nullptr;
    };
    // Engine errors (a missing component, a destroyed object) become exceptions: the script pauses, like C#.
    detail::onError = [](std::string_view message) { throw ScriptError(std::string(message)); };
    return 0;
}

AYANA_MODULE_EXPORT unsigned char* ayana_load_static_game() {
    instances().clear();
    std::string out;
    for (const ClassInfo& c : classes()) {
        out += "class " + c.name + "\n";
        std::unique_ptr<Behaviour> defaults = c.create();
        for (const Property& p : c.properties)
            if (p.inspector) {
                out += "prop " + p.name + " " + p.kind + " " + p.get(*defaults) + "\n";
                if (p.min < p.max) {
                    char range[96];
                    std::snprintf(range, sizeof(range), "range %.17g %.17g %.17g\n", p.min, p.max, p.step);
                    out += range;
                }
            }
    }
    return ownedText(out);
}

AYANA_MODULE_EXPORT void ayana_free_text(unsigned char* t) { std::free(t); }

// The Inspector changed a running script's properties, or asks what they are now (D-317).
AYANA_MODULE_EXPORT void ayana_set_properties(uint64_t handle, const char* values) {
    const int i = indexOf(handle);
    if (i < 0) return;
    const Instance& inst = instances()[static_cast<size_t>(i)];
    if (const ClassInfo* c = findClass(inst.className)) assign(*c, *inst.script, values);
}

AYANA_MODULE_EXPORT unsigned char* ayana_get_properties(uint64_t handle) {
    const int i = indexOf(handle);
    if (i < 0) return nullptr;
    const Instance& inst = instances()[static_cast<size_t>(i)];
    std::string out;
    if (const ClassInfo* c = findClass(inst.className))
        for (const Property& p : c->properties)
            if (p.inspector) out += p.name + "\t" + p.get(*inst.script) + "\n";
    return ownedText(out);
}

AYANA_MODULE_EXPORT int ayana_create(uint64_t handle, uint64_t entity, const char* className, const char* overrides) {
    const ClassInfo* c = findClass(className ? className : "");
    if (!c) {
        try {
            engine::warn(std::string("C++: no behaviour class '") + (className ? className : "") + "'");
        } catch (...) {
        }
        return -1;
    }
    Instance inst;
    inst.script = c->create();
    inst.script->entity = Entity{entity};
    inst.script->scriptHandle = handle;
    inst.className = c->name;
    inst.handle = handle;
    inst.entity = entity;
    // "name\tvalue" lines: the object's Inspector values.
    assign(*c, *inst.script, overrides);
    instances().push_back(std::move(inst));
    return 0;
}

namespace {

// A callback can create instances (spawn), which moves the list: instances are reached by index, and a script
// object keeps its address.
void switchScript(size_t index, bool on) {
    Instance& inst = instances()[index];
    if (inst.enabled == on) return;
    inst.enabled = on;
    if (on) inst.wasEnabled = true;
    if (inst.failed) return;
    runAt(index, [on](Behaviour& b) { on ? b.onEnable() : b.onDisable(); });
}

} // namespace

AYANA_MODULE_EXPORT void ayana_set_enabled(uint64_t handle, int on) {
    if (const int i = indexOf(handle); i >= 0) switchScript(static_cast<size_t>(i), on != 0);
}

// One phase on these scripts, in this order: 0 onStart (enabled ones that haven't started), 1 onUpdate,
// 2 onFixedUpdate, 3 onLateUpdate (started, enabled ones on active objects).
AYANA_MODULE_EXPORT void ayana_run(const uint64_t* handles, int count, int phase, float dt) {
    for (int n = 0; n < count; ++n) {
        const int found = indexOf(handles[n]);
        if (found < 0) continue;
        const size_t i = static_cast<size_t>(found);
        Instance& inst = instances()[i];
        if (!inst.enabled || inst.failed) continue;
        if (phase == 0) {
            if (inst.started) continue;
            inst.started = true;
            runAt(i, [](Behaviour& b) { b.onStart(); });
            continue;
        }
        if (!inst.started) continue;
        bool active = false;
        try {
            active = inst.script->entity.active();
        } catch (...) {
            continue;
        }
        if (!active) continue;
        runAt(i, [phase, dt](Behaviour& b) {
            if (phase == 1) b.onUpdate(dt);
            else if (phase == 2) b.onFixedUpdate(dt);
            else b.onLateUpdate(dt);
        });
    }
}

AYANA_MODULE_EXPORT void ayana_physics_event(uint64_t handle, uint64_t other, int kind) {
    const int found = indexOf(handle);
    if (found < 0) return;
    const size_t i = static_cast<size_t>(found);
    if (!instances()[i].enabled || instances()[i].failed) return;
    const Entity o{other};
    runAt(i, [&](Behaviour& b) {
        switch (kind) {
        case 0: b.onTriggerEnter(o); break;
        case 1: b.onTriggerExit(o); break;
        case 2: b.onCollisionEnter(o); break;
        default: b.onCollisionExit(o); break;
        }
    });
}

// After scene.load / load_additive (M3-G step 6, D-178): onSceneLoaded on a started script that is on.
AYANA_MODULE_EXPORT void ayana_scene_loaded(uint64_t handle, const char* path, int length) {
    const int found = indexOf(handle);
    if (found < 0) return;
    const size_t i = static_cast<size_t>(found);
    if (!instances()[i].enabled || !instances()[i].started || instances()[i].failed) return;
    const std::string text(path ? path : "", path && length > 0 ? static_cast<size_t>(length) : 0);
    runAt(i, [&](Behaviour& b) { b.onSceneLoaded(text); });
}

// An animator clip's event (M3-G step 18, D-190): onAnimationEvent on a started script that is on.
AYANA_MODULE_EXPORT void ayana_animation_event(uint64_t handle, const char* name, int length) {
    const int found = indexOf(handle);
    if (found < 0) return;
    const size_t i = static_cast<size_t>(found);
    if (!instances()[i].enabled || !instances()[i].started || instances()[i].failed) return;
    const std::string text(name ? name : "", name && length > 0 ? static_cast<size_t>(length) : 0);
    runAt(i, [&](Behaviour& b) { b.onAnimationEvent(text); });
}

AYANA_MODULE_EXPORT void ayana_destroy(uint64_t handle) {
    int i = indexOf(handle);
    if (i < 0) return;
    switchScript(static_cast<size_t>(i), false);
    if (instances()[static_cast<size_t>(i)].wasEnabled && !instances()[static_cast<size_t>(i)].failed)
        runAt(static_cast<size_t>(i), [](Behaviour& b) { b.onDestroy(); });
    if (i = indexOf(handle); i >= 0) instances().erase(instances().begin() + i);
    std::erase_if(detail::callbacks(), [handle](const auto& entry) { return entry.second.owner == handle; });
}

// A timer or event handler a script registered (Module.h; M3-G step 4), by the engine's id. `last`: the engine
// forgets it after this call. 1: it ran; 2: skipped (the script is paused); 0: the module doesn't have it (it was
// rebuilt since), so the engine drops it.
AYANA_MODULE_EXPORT int ayana_invoke(uint64_t handle, int64_t id, int kind, double number, float x, float y, float z,
                                     uint64_t entity, const char* text, int textLength, int last) {
    const auto it = detail::callbacks().find(id);
    if (it == detail::callbacks().end() || it->second.owner != handle) return 0;
    const int found = indexOf(handle);
    if (found < 0) return 0;
    std::function<void(const Value&)> fn = it->second.fn; // the call may add or remove callbacks
    if (last) detail::callbacks().erase(it);
    const size_t i = static_cast<size_t>(found);
    if (instances()[i].failed) return 2; // paused until the module is rebuilt: skipped
    const Value value = Value::fromParts(kind, number, Vec3{x, y, z}, entity,
                                         kind == static_cast<int>(Value::Kind::String) && text
                                             ? std::string(text, static_cast<size_t>(textLength > 0 ? textLength : 0))
                                             : std::string());
    runAt(i, [&](Behaviour&) { fn(value); });
    return 1;
}

// A method registered with AYANA_METHOD, by name (game UI events, D-108). 1 if the script's class has it.
AYANA_MODULE_EXPORT int ayana_call(uint64_t handle, const char* method, uint64_t sender) {
    const int found = indexOf(handle);
    if (found < 0 || !method) return 0;
    const size_t i = static_cast<size_t>(found);
    if (!instances()[i].enabled || instances()[i].failed) return 0;
    const ClassInfo* c = findClass(instances()[i].className);
    if (!c) return 0;
    for (const Method& m : c->methods)
        if (m.name == method) {
            const Entity from{sender};
            runAt(i, [&](Behaviour& b) { m.call(b, from); });
            return 1;
        }
    return 0;
}

AYANA_MODULE_EXPORT void ayana_destroy_all() {
    instances().clear();
    detail::callbacks().clear();
}

AYANA_MODULE_EXPORT int ayana_instance_count() { return static_cast<int>(instances().size()); }

// --- Hot reload (D-061) -------------------------------------------------------------------------------------------
// The old build captures its instances as text; the new build restores them. Lines:
//   instance <handle> <entity> <started 0|1> <enabled 0|1> <ever enabled 0|1> <class>
//   field <name>\t<value>          (registered fields: AYANA_PROPERTY and AYANA_STATE)

AYANA_MODULE_EXPORT unsigned char* ayana_capture_state() {
    std::string out;
    for (const Instance& inst : instances()) {
        out += "instance " + std::to_string(inst.handle) + " " + std::to_string(inst.entity) + " " +
               (inst.started ? "1" : "0") + " " +
               (inst.enabled ? "1" : "0") + " " + (inst.wasEnabled ? "1" : "0") + " " + inst.className + "\n";
        const ClassInfo* c = findClass(inst.className);
        if (!c) continue;
        for (const Property& p : c->properties) {
            std::string value = p.get(*inst.script);
            std::replace(value.begin(), value.end(), '\n', ' ');
            out += "field " + p.name + "\t" + value + "\n";
        }
    }
    return ownedText(out);
}

AYANA_MODULE_EXPORT int ayana_restore_state(const char* state, int* dropped) {
    int kept = 0, gone = 0;
    Instance* current = nullptr;
    const ClassInfo* cls = nullptr;
    std::string_view rest = state ? state : "";
    while (!rest.empty()) {
        const size_t nl = rest.find('\n');
        const std::string_view line = rest.substr(0, nl);
        rest = nl == std::string_view::npos ? std::string_view() : rest.substr(nl + 1);
        if (line.rfind("instance ", 0) == 0) {
            current = nullptr;
            const std::string fields(line.substr(9));
            // Five numbers, then the class's name.
            unsigned long long numbers[5] = {};
            const char* at = fields.c_str();
            bool whole = true;
            for (unsigned long long& number : numbers) {
                char* end = nullptr;
                number = std::strtoull(at, &end, 10);
                whole = whole && end != at;
                at = end;
            }
            if (!whole) continue;
            while (*at == ' ') ++at;
            const auto [handle, entity, started, enabled, wasEnabled] = numbers;
            const std::string name(at);
            cls = findClass(name);
            if (!cls) {
                ++gone;
                try {
                    engine::warn("C++: '" + name + "' is gone from the module; '" + safeName(entity) +
                                 "' runs without it until Stop");
                } catch (...) {
                }
                continue;
            }
            Instance inst;
            inst.script = cls->create();
            inst.script->entity = Entity{entity};
            inst.script->scriptHandle = handle;
            inst.className = cls->name;
            inst.handle = handle;
            inst.entity = entity;
            inst.started = started != 0; // no onStart or onEnable again
            inst.enabled = enabled != 0;
            inst.wasEnabled = wasEnabled != 0;
            instances().push_back(std::move(inst));
            current = &instances().back();
            ++kept;
        } else if (line.rfind("field ", 0) == 0 && current && cls) {
            const std::string_view rest2 = line.substr(6);
            const size_t tab = rest2.find('\t');
            if (tab == std::string_view::npos) continue;
            for (const Property& p : cls->properties)
                if (p.name == rest2.substr(0, tab)) p.set(*current->script, rest2.substr(tab + 1));
        }
    }
    if (dropped) *dropped = gone;
    return kept;
}
