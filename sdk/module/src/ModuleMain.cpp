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

template <typename F>
void runAt(size_t index, F&& f) {
    Behaviour& script = *instances()[index].script; // stays put if the list grows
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

unsigned char* text(const std::string& s) {
    auto* out = static_cast<unsigned char*>(std::malloc(s.size() + 1));
    if (out) std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}

} // namespace

AYANA_MODULE_EXPORT int ayana_initialize(const AyanaApi* api, AyanaContext* context) {
    if (!api || api->version != AYANA_API_VERSION || api->size < sizeof(AyanaApi)) return -1;
    bind(api, context);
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
            if (p.inspector) out += "prop " + p.name + " " + p.kind + " " + p.get(*defaults) + "\n";
    }
    return text(out);
}

AYANA_MODULE_EXPORT void ayana_free_text(unsigned char* t) { std::free(t); }

AYANA_MODULE_EXPORT int ayana_create(uint64_t entity, const char* className, const char* overrides) {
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
    inst.className = c->name;
    inst.entity = entity;
    // "name\tvalue" lines: the object's Inspector values.
    std::string_view rest = overrides ? overrides : "";
    while (!rest.empty()) {
        const size_t nl = rest.find('\n');
        const std::string_view line = rest.substr(0, nl);
        rest = nl == std::string_view::npos ? std::string_view() : rest.substr(nl + 1);
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos) continue;
        for (const Property& p : c->properties)
            if (p.name == line.substr(0, tab)) p.set(*inst.script, line.substr(tab + 1));
    }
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

template <typename F>
void callRunning(F&& f) {
    const size_t count = instances().size(); // scripts created during the loop wait for the next call
    for (size_t i = 0; i < count && i < instances().size(); ++i) {
        const Instance& inst = instances()[i];
        if (!inst.started || !inst.enabled || inst.failed) continue;
        bool active = false;
        try {
            active = inst.script->entity.active();
        } catch (...) {
            continue;
        }
        if (active) runAt(i, f);
    }
}

} // namespace

AYANA_MODULE_EXPORT void ayana_set_enabled(uint64_t entity, int on) {
    for (size_t i = 0; i < instances().size(); ++i)
        if (instances()[i].entity == entity) switchScript(i, on != 0);
}

AYANA_MODULE_EXPORT void ayana_start_all() {
    for (size_t i = 0; i < instances().size(); ++i) {
        Instance& inst = instances()[i];
        if (inst.started || !inst.enabled || inst.failed) continue;
        inst.started = true;
        runAt(i, [](Behaviour& b) { b.onStart(); });
    }
}

AYANA_MODULE_EXPORT void ayana_update_all(float dt) {
    callRunning([dt](Behaviour& b) { b.onUpdate(dt); });
}

AYANA_MODULE_EXPORT void ayana_fixed_update_all(float step) {
    callRunning([step](Behaviour& b) { b.onFixedUpdate(step); });
}

AYANA_MODULE_EXPORT void ayana_late_update_all(float dt) {
    callRunning([dt](Behaviour& b) { b.onLateUpdate(dt); });
}

AYANA_MODULE_EXPORT void ayana_physics_event(uint64_t entity, uint64_t other, int kind) {
    const Entity o{other};
    for (size_t i = 0; i < instances().size(); ++i) {
        const Instance& inst = instances()[i];
        if (inst.entity != entity || !inst.enabled || inst.failed) continue;
        runAt(i, [&](Behaviour& b) {
            switch (kind) {
            case 0: b.onTriggerEnter(o); break;
            case 1: b.onTriggerExit(o); break;
            case 2: b.onCollisionEnter(o); break;
            default: b.onCollisionExit(o); break;
            }
        });
    }
}

AYANA_MODULE_EXPORT void ayana_entity_destroyed(uint64_t entity) {
    for (size_t i = 0; i < instances().size(); ++i) {
        if (instances()[i].entity != entity) continue;
        switchScript(i, false);
        if (instances()[i].wasEnabled && !instances()[i].failed) runAt(i, [](Behaviour& b) { b.onDestroy(); });
    }
    std::erase_if(instances(), [entity](const Instance& i) { return i.entity == entity; });
}

AYANA_MODULE_EXPORT void ayana_destroy_all() { instances().clear(); }

AYANA_MODULE_EXPORT int ayana_instance_count() { return static_cast<int>(instances().size()); }

// --- Hot reload (D-061) -------------------------------------------------------------------------------------------
// The old build captures its instances as text; the new build restores them. Lines:
//   instance <entity> <started 0|1> <enabled 0|1> <ever enabled 0|1> <class>
//   field <name>\t<value>          (registered fields: AYANA_PROPERTY and AYANA_STATE)

AYANA_MODULE_EXPORT unsigned char* ayana_capture_state() {
    std::string out;
    for (const Instance& inst : instances()) {
        out += "instance " + std::to_string(inst.entity) + " " + (inst.started ? "1" : "0") + " " +
               (inst.enabled ? "1" : "0") + " " + (inst.wasEnabled ? "1" : "0") + " " + inst.className + "\n";
        const ClassInfo* c = findClass(inst.className);
        if (!c) continue;
        for (const Property& p : c->properties) {
            std::string value = p.get(*inst.script);
            std::replace(value.begin(), value.end(), '\n', ' ');
            out += "field " + p.name + "\t" + value + "\n";
        }
    }
    return text(out);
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
            unsigned long long entity = 0;
            int started = 0, enabled = 0, wasEnabled = 0;
            int consumed = 0;
            if (std::sscanf(fields.c_str(), "%llu %d %d %d %n", &entity, &started, &enabled, &wasEnabled, &consumed) < 4)
                continue;
            const std::string name = fields.substr(static_cast<size_t>(consumed));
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
            inst.className = cls->name;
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
