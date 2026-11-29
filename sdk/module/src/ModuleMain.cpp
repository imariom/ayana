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
void run(Instance& inst, F&& f) {
    try {
        f(*inst.script);
    } catch (const std::exception& e) {
        inst.failed = true;
        report(inst, e.what());
    } catch (...) {
        inst.failed = true;
        report(inst, "an exception");
    }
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
        for (const Property& p : c.properties) out += "prop " + p.name + " " + p.kind + " " + p.get(*defaults) + "\n";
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

AYANA_MODULE_EXPORT void ayana_start_all() {
    for (size_t i = 0; i < instances().size(); ++i) {
        Instance& inst = instances()[i];
        if (inst.started) continue;
        inst.started = true;
        run(inst, [](Behaviour& b) { b.onStart(); });
    }
}

AYANA_MODULE_EXPORT void ayana_update_all(float dt) {
    const size_t count = instances().size(); // scripts spawned during the update start next frame
    for (size_t i = 0; i < count && i < instances().size(); ++i) {
        Instance& inst = instances()[i];
        if (!inst.started || inst.failed) continue;
        bool active = false;
        try {
            active = inst.script->entity.active();
        } catch (...) {
            continue;
        }
        if (active) run(inst, [dt](Behaviour& b) { b.onUpdate(dt); });
    }
}

AYANA_MODULE_EXPORT void ayana_physics_event(uint64_t entity, uint64_t other, int kind) {
    const Entity o{other};
    for (size_t i = 0; i < instances().size(); ++i) {
        Instance& inst = instances()[i];
        if (inst.entity != entity || !inst.started || inst.failed) continue;
        run(inst, [&](Behaviour& b) {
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
    std::erase_if(instances(), [entity](const Instance& i) { return i.entity == entity; });
}

AYANA_MODULE_EXPORT void ayana_destroy_all() { instances().clear(); }

AYANA_MODULE_EXPORT int ayana_instance_count() { return static_cast<int>(instances().size()); }
