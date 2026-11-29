#include "ayana/scripting/ScriptSystem.h"
#include "ayana/scripting/Api.h"
#include <ayana/generated/reflect_scripting.h>

#include "ayana/audio/AudioEngine.h"
#include "ayana/core/Log.h"
#include "ayana/platform/InputState.h"
#include "ayana/reflect/Registry.h"

#include <lua.h>
#include <luacode.h>
#include <lualib.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace ayana::scripting {

using scene::EntityId;
using scene::kNoEntity;

namespace {

constexpr const char* kEntityMeta = "Entity";
constexpr const char* kComponentMeta = "Component";
constexpr double kCallBudgetSeconds = 1.0;

struct Instance {
    EntityId entity = kNoEntity;
    std::string path;
    lua_State* thread = nullptr;
    int threadRef = LUA_NOREF;
    bool loaded = false;
    bool started = false;
    bool failed = false; // paused after an error until the file changes
};

struct EntityRef {
    EntityId id;
};

} // namespace

struct ScriptSystem::Impl final : api::Host {
    lua_State* L = nullptr;
    api::Context ctx; // what the script API acts on (Api.h)
    // While a reload runs: the errors it raises (ScriptSystem::reload's result) and the file they belong to.
    std::vector<Diagnostic>* collect = nullptr;
    std::string collectPath;
    scene::Scene* scene = nullptr;
    scene::PhysicsSystem2D* physics = nullptr;
    const platform::InputState* input = nullptr;
    SourceLoader loader;
    audio::AudioEngine* audio = nullptr;
    std::vector<std::unique_ptr<Instance>> instances;
    std::vector<EntityId> pendingDestroy;
    lua_State* console = nullptr;
    int consoleRef = LUA_NOREF;
    double deadline = 0.0; // lua_clock() limit for the running call (0 = none)
    std::function<void()> restartHandler;
    bool restartRequested = false;

    // --- api::Host ---------------------------------------------------------------------
    EntityId spawn(EntityId templ, std::optional<math::vec3> position) override { return spawnCopy(templ, position); }
    void destroy(EntityId e) override {
        if (std::find(pendingDestroy.begin(), pendingDestroy.end(), e) == pendingDestroy.end()) pendingDestroy.push_back(e);
    }
    void playSound(EntityId e) override { playSource(e); }
    void stopSound(EntityId e) override { stopSource(e); }
    void restart() override { restartRequested = true; }

    // --- Loading and calling -------------------------------------------------------

    // Compiles `source` and pushes the chunk function onto `T`. On failure returns
    // false and sets `error`.
    static bool loadChunk(lua_State* T, const std::string& chunkName, std::string_view source, std::string& error) {
        usize size = 0;
        char* bytecode = luau_compile(source.data(), source.size(), nullptr, &size);
        const int status = luau_load(T, chunkName.c_str(), bytecode, size, 0);
        std::free(bytecode);
        if (status == 0) return true;
        error = lua_tostring(T, -1);
        lua_pop(T, 1);
        return false;
    }

    // pcall with the time budget; logs and returns false on error. The error
    // message is left in `error` when given.
    bool protectedCall(lua_State* T, int nargs, int nresults, std::string* error = nullptr) {
        const double saved = deadline;
        deadline = lua_clock() + kCallBudgetSeconds;
        const int status = lua_pcall(T, nargs, nresults, 0);
        deadline = saved;
        if (status == LUA_OK) return true;
        const char* msg = lua_tostring(T, -1);
        const std::string text = msg ? msg : "unknown error";
        lua_pop(T, 1);
        if (error) *error = text;
        else reportError(text);
        return false;
    }

    // Logs a Luau error (located when it names a file) and, during a reload, records it.
    void reportError(const std::string& text) {
        log::scriptError(text);
        if (!collect) return;
        Diagnostic d = parseLuaError(text).value_or(Diagnostic{collectPath, 0, 0, DiagnosticSeverity::Error, {}, text});
        if (std::find(collect->begin(), collect->end(), d) == collect->end()) collect->push_back(std::move(d));
    }

    // Runs the script file in the instance's thread (defines its callbacks).
    bool loadInstance(Instance& inst) {
        const std::optional<std::string> source = loader ? loader(inst.path) : std::nullopt;
        if (!source) {
            log::error("Script {} not found", inst.path);
            inst.failed = true;
            return false;
        }
        std::string error;
        if (!loadChunk(inst.thread, "=" + inst.path, *source, error)) {
            reportError(error);
            inst.failed = true;
            return false;
        }
        if (!protectedCall(inst.thread, 0, 0)) {
            inst.failed = true;
            log::warn("{} is paused until the file changes", inst.path);
            return false;
        }
        inst.loaded = true;
        inst.failed = false;
        applyPropertyOverrides(inst);
        return true;
    }

    // The entity's Inspector overrides replace the defaults in the script's
    // `properties` table (D-035). Runs after every (re)load, before on_start.
    void applyPropertyOverrides(Instance& inst) {
        const scene::LuaScript* sc = scene->get<scene::LuaScript>(inst.entity);
        if (!sc || sc->properties.empty()) return;
        lua_State* T = inst.thread;
        lua_getglobal(T, "properties");
        if (!lua_istable(T, -1)) {
            lua_pop(T, 1);
            return;
        }
        for (const scene::ScriptProperty& p : sc->properties) {
            switch (p.type) {
            case scene::ScriptValueType::Number: lua_pushnumber(T, p.number); break;
            case scene::ScriptValueType::Bool: lua_pushboolean(T, p.flag); break;
            case scene::ScriptValueType::String: lua_pushlstring(T, p.text.data(), p.text.size()); break;
            case scene::ScriptValueType::Vector: lua_pushvector(T, p.vector.x, p.vector.y, p.vector.z); break;
            }
            lua_setfield(T, -2, p.name.c_str());
        }
        lua_pop(T, 1);
    }

    Instance& createInstance(EntityId entity, const std::string& path) {
        auto inst = std::make_unique<Instance>();
        inst->entity = entity;
        inst->path = path;
        inst->thread = lua_newthread(L);
        inst->threadRef = lua_ref(L, -1);
        lua_pop(L, 1);
        luaL_sandboxthread(inst->thread); // own globals, falling back to the read-only engine globals
        instances.push_back(std::move(inst));
        Instance& ref = *instances.back();
        loadInstance(ref);
        return ref;
    }

    void releaseInstance(Instance& inst) {
        if (inst.threadRef != LUA_NOREF) lua_unref(L, inst.threadRef);
        inst.threadRef = LUA_NOREF;
        inst.thread = nullptr;
    }

    // Calls `fn(self, args...)` if the script defines it. `pushArgs` pushes the extra arguments.
    template <typename PushArgs>
    void call(Instance& inst, const char* fn, int nargs, PushArgs&& pushArgs) {
        if (!inst.loaded || inst.failed || !inst.thread || !scene->exists(inst.entity)) return;
        if (const scene::LuaScript* sc = scene->get<scene::LuaScript>(inst.entity); !sc || !sc->enabled) return;
        lua_State* T = inst.thread;
        lua_getglobal(T, fn);
        if (!lua_isfunction(T, -1)) {
            lua_pop(T, 1);
            return;
        }
        pushEntity(T, inst.entity);
        pushArgs(T);
        if (!protectedCall(T, 1 + nargs, 0)) {
            inst.failed = true;
            log::warn("{} is paused until the file changes", inst.path);
        }
    }
    void call(Instance& inst, const char* fn) {
        call(inst, fn, 0, [](lua_State*) {});
    }

    void start(Instance& inst) {
        if (inst.started || !inst.loaded) return;
        inst.started = true;
        call(inst, "on_start");
    }

    // Calls `fn(self, other)` on every instance attached to `entity`.
    void notify(EntityId entity, const char* fn, EntityId other) {
        const usize count = instances.size();
        for (usize i = 0; i < count && i < instances.size(); ++i)
            if (instances[i]->entity == entity)
                call(*instances[i], fn, 1, [other](lua_State* T) { pushEntity(T, other); });
    }

    // --- Audio sources ---------------------------------------------------------------

    void playSource(EntityId e) {
        scene::AudioSource* a = scene->get<scene::AudioSource>(e);
        if (!audio || !a || !a->enabled || a->clip.empty()) return;
        scene::AudioSource& src = *a;
        audio->stop({src.voice});
        src.voice = audio->play(src.clip, {.volume = src.volume, .pitch = src.pitch, .loop = src.loop}).id;
    }

    void stopSource(EntityId e) {
        scene::AudioSource* a = scene->get<scene::AudioSource>(e);
        if (!audio || !a) return;
        audio->stop({a->voice});
        a->voice = 0;
    }

    void startSources(const std::vector<EntityId>& ids) {
        for (EntityId id : ids)
            if (const scene::AudioSource* a = scene->get<scene::AudioSource>(id);
                a && a->enabled && a->playOnStart && scene->isActiveInHierarchy(id))
                playSource(id);
    }

    // --- Spawn / destroy ------------------------------------------------------------

    EntityId spawnCopy(EntityId templ, std::optional<math::vec3> position) {
        if (!scene->exists(templ)) return kNoEntity;
        const EntityId parent = scene->parent(templ);
        const std::string name = scene->name(templ);
        const EntityId root = scene->instantiate(scene->subtree(templ), parent);
        scene->info(root).name = scene->uniqueName(name, parent);
        scene->info(root).active = true; // templates are often kept inactive
        if (position) {
            const math::mat4 pw = parent != kNoEntity ? scene->worldMatrix(parent) : math::mat4::identity();
            scene->transform(root).position = math::transformPoint(math::inverse(pw), *position);
        }
        std::vector<EntityId> created = subtreeIds(root);
        if (physics)
            for (EntityId id : created) physics->addEntity(*scene, id);
        startSources(created);
        // Scripts on the copy start right away.
        std::vector<Instance*> fresh;
        for (EntityId id : created)
            if (const scene::LuaScript* sc = scene->get<scene::LuaScript>(id); sc && sc->enabled && !sc->path.empty())
                fresh.push_back(&createInstance(id, sc->path));
        for (Instance* inst : fresh) start(*inst);
        return root;
    }

    // The entity and its descendants, parents first.
    std::vector<EntityId> subtreeIds(EntityId root) const {
        std::vector<EntityId> out{root};
        for (usize i = 0; i < out.size(); ++i) {
            const std::vector<EntityId>& kids = scene->children(out[i]);
            out.insert(out.end(), kids.begin(), kids.end());
        }
        return out;
    }

    void flushDestroyed() {
        if (pendingDestroy.empty()) return;
        std::vector<EntityId> ids;
        ids.swap(pendingDestroy);
        for (EntityId id : ids) {
            if (!scene->exists(id)) continue;
            for (EntityId d : subtreeIds(id)) {
                if (physics) physics->removeEntity(*scene, d);
                stopSource(d);
                for (auto& inst : instances)
                    if (inst->entity == d) releaseInstance(*inst);
            }
            std::erase_if(instances, [](const std::unique_ptr<Instance>& i) { return i->thread == nullptr; });
            scene->destroy(id);
        }
    }

    // --- Lua helpers ----------------------------------------------------------------

    static Impl* from(lua_State* L) { return static_cast<Impl*>(lua_callbacks(L)->userdata); }

    static void pushEntity(lua_State* L, EntityId id) {
        if (id == kNoEntity) {
            lua_pushnil(L);
            return;
        }
        auto* ref = static_cast<EntityRef*>(lua_newuserdata(L, sizeof(EntityRef)));
        ref->id = id;
        luaL_getmetatable(L, kEntityMeta);
        lua_setmetatable(L, -2);
    }

    static EntityId checkEntityId(lua_State* L, int idx) {
        return static_cast<EntityRef*>(luaL_checkudata(L, idx, kEntityMeta))->id;
    }

    // The entity at `idx`; raises a Lua error if it was destroyed.
    static EntityId checkEntity(lua_State* L, int idx) {
        const EntityId id = checkEntityId(L, idx);
        if (!from(L)->scene->exists(id)) luaL_error(L, "the entity was destroyed");
        return id;
    }

    static math::vec3 checkVec(lua_State* L, int idx) {
        const float* v = luaL_checkvector(L, idx);
        return {v[0], v[1], v[2]};
    }
};

namespace {

using Impl = ScriptSystem::Impl;

// --- Entity userdata ------------------------------------------------------------------


// --- Components (D-035): any reflected component, field by field -------------------------

// A component of an entity, or a struct inside one (`path` walks nested struct
// fields). Every access looks the component up again, so a reference never
// dangles: it errors once the entity or the component is gone.
struct ComponentRef {
    EntityId entity;
    const reflect::TypeInfo* type;
    u8 depth;
    const reflect::FieldInfo* path[6];
};

// The component types scripts may use: reflected components, except the
// Scene-managed Hierarchy (Transient).
const reflect::TypeInfo* scriptableComponent(const char* name) { return api::scriptableComponent(name); }

void pushComponent(lua_State* L, EntityId e, const reflect::TypeInfo* type, const ComponentRef* parent = nullptr,
                   const reflect::FieldInfo* field = nullptr) {
    auto* ref = static_cast<ComponentRef*>(lua_newuserdata(L, sizeof(ComponentRef)));
    *ref = parent ? *parent : ComponentRef{e, type, 0, {}};
    if (field) ref->path[ref->depth++] = field;
    luaL_getmetatable(L, kComponentMeta);
    lua_setmetatable(L, -2);
}

ComponentRef& checkComponent(lua_State* L, int idx) {
    return *static_cast<ComponentRef*>(luaL_checkudata(L, idx, kComponentMeta));
}

// The object a reference points at, and its type.
std::pair<void*, const reflect::TypeInfo*> resolve(lua_State* L, const ComponentRef& ref) {
    scene::Scene& s = *Impl::from(L)->scene;
    if (!s.exists(ref.entity)) luaL_error(L, "the entity was destroyed");
    void* obj = ref.type->component->get(s.world(), ref.entity);
    if (!obj)
        luaL_error(L, "'%s' no longer has a %s", s.name(ref.entity).c_str(), std::string(ref.type->name).c_str());
    const reflect::TypeInfo* type = ref.type;
    for (u8 i = 0; i < ref.depth; ++i) {
        obj = ref.path[i]->get(obj);
        type = reflect::registry().find(ref.path[i]->type->type);
    }
    return {obj, type};
}

void pushValue(lua_State* L, const reflect::TypeDesc& t, void* v, const ComponentRef* owner, const reflect::FieldInfo* f);

void pushStructTable(lua_State* L, const reflect::TypeInfo& type, void* obj) {
    lua_createtable(L, 0, static_cast<int>(type.fields.size()));
    for (const reflect::FieldInfo& f : type.fields) {
        pushValue(L, *f.type, f.get(obj), nullptr, &f);
        const std::string key(f.name);
        lua_setfield(L, -2, key.c_str());
    }
}

void pushQuad(lua_State* L, const float* q) {
    lua_createtable(L, 0, 4);
    const char* keys[4] = {"x", "y", "z", "w"};
    for (int i = 0; i < 4; ++i) {
        lua_pushnumber(L, q[i]);
        lua_setfield(L, -2, keys[i]);
    }
}

// Pushes a field value. Nested structs inside a component are pushed as live
// references when `owner` is given, otherwise (inside lists) as plain tables.
void pushValue(lua_State* L, const reflect::TypeDesc& t, void* v, const ComponentRef* owner, const reflect::FieldInfo* f) {
    using reflect::Kind;
    switch (t.kind) {
    case Kind::Bool: lua_pushboolean(L, *static_cast<bool*>(v)); return;
    case Kind::Int: lua_pushnumber(L, static_cast<double>(reflect::readInt(t, v))); return;
    case Kind::Float: lua_pushnumber(L, reflect::readFloat(t, v)); return;
    case Kind::String: lua_pushstring(L, static_cast<std::string*>(v)->c_str()); return;
    case Kind::Vec2: {
        const auto& a = *static_cast<math::vec2*>(v);
        lua_pushvector(L, a.x, a.y, 0.0f);
        return;
    }
    case Kind::Vec3: {
        const auto& a = *static_cast<math::vec3*>(v);
        lua_pushvector(L, a.x, a.y, a.z);
        return;
    }
    case Kind::Vec4: pushQuad(L, &static_cast<math::vec4*>(v)->x); return;
    case Kind::Quat: pushQuad(L, &static_cast<math::quat*>(v)->x); return;
    case Kind::Guid: lua_pushstring(L, static_cast<Guid*>(v)->toString().c_str()); return;
    case Kind::Entity: Impl::pushEntity(L, *static_cast<EntityId*>(v)); return;
    case Kind::Enum: {
        const i64 n = reflect::readInt(t, v);
        const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
        const std::string_view name = info ? info->nameOf(n) : std::string_view{};
        if (name.empty()) lua_pushnumber(L, static_cast<double>(n));
        else lua_pushlstring(L, name.data(), name.size());
        return;
    }
    case Kind::Struct: {
        const reflect::TypeInfo* st = reflect::registry().find(t.type);
        if (!st) {
            lua_pushnil(L);
        } else if (owner && f && owner->depth < std::size(owner->path)) {
            pushComponent(L, owner->entity, owner->type, owner, f);
        } else {
            pushStructTable(L, *st, v);
        }
        return;
    }
    case Kind::Vector: { // a copy: assign the whole list to change it
        const usize n = t.vector.size(v);
        lua_createtable(L, static_cast<int>(n), 0);
        for (usize i = 0; i < n; ++i) {
            pushValue(L, *t.element, t.vector.at(v, i), nullptr, f);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        return;
    }
    }
}

void setValue(lua_State* L, int idx, const reflect::TypeDesc& t, void* v, const char* what);

void setStructFromTable(lua_State* L, int idx, const reflect::TypeInfo& type, void* obj) {
    luaL_checktype(L, idx, LUA_TTABLE);
    for (const reflect::FieldInfo& f : type.fields) {
        const std::string key(f.name);
        lua_getfield(L, idx, key.c_str());
        if (!lua_isnil(L, -1)) setValue(L, lua_gettop(L), *f.type, f.get(obj), key.c_str());
        lua_pop(L, 1);
    }
}

void readQuad(lua_State* L, int idx, float* out, const char* what) {
    if (!lua_istable(L, idx)) luaL_error(L, "%s: expected a table {x=, y=, z=, w=}", what);
    const char* keys[4] = {"x", "y", "z", "w"};
    for (int i = 0; i < 4; ++i) {
        lua_getfield(L, idx, keys[i]);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_rawgeti(L, idx, i + 1); // or {a, b, c, d}
        }
        if (!lua_isnumber(L, -1)) luaL_error(L, "%s: missing component %s", what, keys[i]);
        out[i] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
}

void setValue(lua_State* L, int idx, const reflect::TypeDesc& t, void* v, const char* what) {
    using reflect::Kind;
    switch (t.kind) {
    case Kind::Bool:
        if (!lua_isboolean(L, idx)) luaL_error(L, "%s: expected a boolean", what);
        *static_cast<bool*>(v) = lua_toboolean(L, idx) != 0;
        return;
    case Kind::Int:
        if (!lua_isnumber(L, idx)) luaL_error(L, "%s: expected a number", what);
        reflect::writeInt(t, v, static_cast<i64>(std::llround(lua_tonumber(L, idx))));
        return;
    case Kind::Float:
        if (!lua_isnumber(L, idx)) luaL_error(L, "%s: expected a number", what);
        reflect::writeFloat(t, v, lua_tonumber(L, idx));
        return;
    case Kind::String:
        if (!lua_isstring(L, idx)) luaL_error(L, "%s: expected a string", what);
        *static_cast<std::string*>(v) = lua_tostring(L, idx);
        return;
    case Kind::Vec2: {
        const float* a = luaL_checkvector(L, idx);
        *static_cast<math::vec2*>(v) = {a[0], a[1]};
        return;
    }
    case Kind::Vec3: {
        const float* a = luaL_checkvector(L, idx);
        *static_cast<math::vec3*>(v) = {a[0], a[1], a[2]};
        return;
    }
    case Kind::Vec4: readQuad(L, idx, &static_cast<math::vec4*>(v)->x, what); return;
    case Kind::Quat: readQuad(L, idx, &static_cast<math::quat*>(v)->x, what); return;
    case Kind::Guid: {
        const auto g = Guid::parse(luaL_checkstring(L, idx));
        if (!g) luaL_error(L, "%s: not a Guid", what);
        *static_cast<Guid*>(v) = *g;
        return;
    }
    case Kind::Entity:
        *static_cast<EntityId*>(v) = lua_isnil(L, idx) ? kNoEntity : Impl::checkEntityId(L, idx);
        return;
    case Kind::Enum: {
        const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
        if (lua_type(L, idx) == LUA_TNUMBER) {
            reflect::writeInt(t, v, static_cast<i64>(lua_tonumber(L, idx)));
            return;
        }
        const char* name = luaL_checkstring(L, idx);
        const auto e = info ? info->valueOf(name) : std::nullopt;
        if (!e) luaL_error(L, "%s: unknown value '%s'", what, name);
        reflect::writeInt(t, v, *e);
        return;
    }
    case Kind::Struct: {
        const reflect::TypeInfo* st = reflect::registry().find(t.type);
        if (!st) luaL_error(L, "%s: unreflected struct", what);
        setStructFromTable(L, idx, *st, v);
        return;
    }
    case Kind::Vector: {
        luaL_checktype(L, idx, LUA_TTABLE);
        const usize n = static_cast<usize>(lua_objlen(L, idx));
        t.vector.resize(v, 0); // elements start from their defaults
        t.vector.resize(v, n);
        for (usize i = 0; i < n; ++i) {
            lua_rawgeti(L, idx, static_cast<int>(i + 1));
            setValue(L, lua_gettop(L), *t.element, t.vector.at(v, i), what);
            lua_pop(L, 1);
        }
        return;
    }
    }
}

int componentIndex(lua_State* L) {
    const ComponentRef& ref = checkComponent(L, 1);
    const char* key = luaL_checkstring(L, 2);
    auto [obj, type] = resolve(L, ref);
    const reflect::FieldInfo* f = type ? type->field(key) : nullptr;
    if (!f) luaL_error(L, "%s has no field '%s'", type ? std::string(type->name).c_str() : "?", key);
    pushValue(L, *f->type, f->get(obj), &ref, f);
    return 1;
}

int componentNewIndex(lua_State* L) {
    const ComponentRef& ref = checkComponent(L, 1);
    const char* key = luaL_checkstring(L, 2);
    auto [obj, type] = resolve(L, ref);
    const reflect::FieldInfo* f = type ? type->field(key) : nullptr;
    if (!f) luaL_error(L, "%s has no field '%s'", type ? std::string(type->name).c_str() : "?", key);
    if (f->attributes.flag("ReadOnly")) luaL_error(L, "%s.%s is read-only", std::string(type->name).c_str(), key);
    setValue(L, 3, *f->type, f->get(obj), key);
    return 0;
}

int componentToString(lua_State* L) {
    const ComponentRef& ref = checkComponent(L, 1);
    const scene::Scene& s = *Impl::from(L)->scene;
    const std::string type(ref.type->name);
    lua_pushfstring(L, "%s(%s)", type.c_str(), s.exists(ref.entity) ? s.name(ref.entity).c_str() : "destroyed");
    return 1;
}

// --- Entity and library bindings: thin calls into the script API (Api.h, D-053) ------------------------------

// Raises the API's error, if the call failed, as a Lua error (with the script's file and line).
void raise(lua_State* L, Impl* m) {
    if (!m->ctx.failed()) return;
    const std::string error = m->ctx.takeError();
    luaL_error(L, "%s", error.c_str());
}

void pushOptEntity(lua_State* L, const std::optional<EntityId>& e) { Impl::pushEntity(L, e.value_or(kNoEntity)); }

// e:has("Light")
int entityHas(lua_State* L) {
    Impl* m = Impl::from(L);
    const bool has = api::entity_has(m->ctx, Impl::checkEntity(L, 1), luaL_checkstring(L, 2));
    raise(L, m);
    lua_pushboolean(L, has);
    return 1;
}

// e:add("Light"): the component (the existing one if there is one)
int entityAdd(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    const char* name = luaL_checkstring(L, 2);
    api::entity_add(m->ctx, e, name);
    raise(L, m);
    pushComponent(L, e, scriptableComponent(name));
    return 1;
}

// e:remove("Light"): true if it had one
int entityRemove(lua_State* L) {
    Impl* m = Impl::from(L);
    const bool had = api::entity_remove(m->ctx, Impl::checkEntity(L, 1), luaL_checkstring(L, 2));
    raise(L, m);
    lua_pushboolean(L, had);
    return 1;
}

int entityApplyImpulse(lua_State* L) {
    Impl* m = Impl::from(L);
    api::entity_apply_impulse(m->ctx, Impl::checkEntity(L, 1), Impl::checkVec(L, 2));
    raise(L, m);
    return 0;
}

int entityDestroy(lua_State* L) {
    Impl* m = Impl::from(L);
    api::entity_destroy(m->ctx, Impl::checkEntity(L, 1));
    return 0;
}

int entityPlay(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    const i32 first = luaL_checkinteger(L, 2);
    const i32 count = luaL_optinteger(L, 3, 1);
    std::optional<float> fps;
    if (!lua_isnoneornil(L, 4)) fps = static_cast<float>(luaL_checknumber(L, 4));
    api::entity_play(m->ctx, e, first, count, fps);
    raise(L, m);
    return 0;
}

int entityPlaySound(lua_State* L) {
    Impl* m = Impl::from(L);
    api::entity_play_sound(m->ctx, Impl::checkEntity(L, 1));
    raise(L, m);
    return 0;
}

int entityStopSound(lua_State* L) {
    Impl* m = Impl::from(L);
    api::entity_stop_sound(m->ctx, Impl::checkEntity(L, 1));
    return 0;
}

int entityFindChild(lua_State* L) {
    Impl* m = Impl::from(L);
    pushOptEntity(L, api::entity_find_child(m->ctx, Impl::checkEntity(L, 1), luaL_checkstring(L, 2)));
    return 1;
}

void pushVec3(lua_State* L, const math::vec3& v) { lua_pushvector(L, v.x, v.y, v.z); }

int entityIndex(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    const char* key = luaL_checkstring(L, 2);
    api::Context& c = m->ctx;
    if (!std::strcmp(key, "name")) lua_pushstring(L, api::entity_name(c, e).c_str());
    else if (!std::strcmp(key, "id")) lua_pushnumber(L, static_cast<double>(api::entity_id(c, e)));
    else if (!std::strcmp(key, "tag")) lua_pushstring(L, api::entity_tag(c, e).c_str());
    else if (!std::strcmp(key, "active")) lua_pushboolean(L, api::entity_active(c, e));
    else if (!std::strcmp(key, "position")) pushVec3(L, api::entity_position(c, e));
    else if (!std::strcmp(key, "local_position")) pushVec3(L, api::entity_local_position(c, e));
    else if (!std::strcmp(key, "rotation")) lua_pushnumber(L, api::entity_rotation(c, e));
    else if (!std::strcmp(key, "scale")) pushVec3(L, api::entity_scale(c, e));
    else if (!std::strcmp(key, "velocity")) pushVec3(L, api::entity_velocity(c, e));
    else if (!std::strcmp(key, "flip_x")) lua_pushboolean(L, api::entity_flip_x(c, e));
    else if (!std::strcmp(key, "parent")) pushOptEntity(L, api::entity_parent(c, e));
    else if (!std::strcmp(key, "apply_impulse")) lua_pushcfunction(L, entityApplyImpulse, "apply_impulse");
    else if (!std::strcmp(key, "destroy")) lua_pushcfunction(L, entityDestroy, "destroy");
    else if (!std::strcmp(key, "play")) lua_pushcfunction(L, entityPlay, "play");
    else if (!std::strcmp(key, "find_child")) lua_pushcfunction(L, entityFindChild, "find_child");
    else if (!std::strcmp(key, "play_sound")) lua_pushcfunction(L, entityPlaySound, "play_sound");
    else if (!std::strcmp(key, "stop_sound")) lua_pushcfunction(L, entityStopSound, "stop_sound");
    else if (!std::strcmp(key, "has")) lua_pushcfunction(L, entityHas, "has");
    else if (!std::strcmp(key, "add")) lua_pushcfunction(L, entityAdd, "add");
    else if (!std::strcmp(key, "remove")) lua_pushcfunction(L, entityRemove, "remove");
    else if (const reflect::TypeInfo* ct = scriptableComponent(key)) { // e.SpriteRenderer: the component or nil
        if (ct->component->has(m->scene->world(), e)) pushComponent(L, e, ct);
        else lua_pushnil(L);
    } else luaL_error(L, "Entity has no member '%s'", key);
    raise(L, m);
    return 1;
}

int entityNewIndex(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    const char* key = luaL_checkstring(L, 2);
    api::Context& c = m->ctx;
    if (!std::strcmp(key, "name")) api::entity_set_name(c, e, luaL_checkstring(L, 3));
    else if (!std::strcmp(key, "tag")) api::entity_set_tag(c, e, luaL_checkstring(L, 3));
    else if (!std::strcmp(key, "active")) api::entity_set_active(c, e, luaL_checkboolean(L, 3) != 0);
    else if (!std::strcmp(key, "position")) api::entity_set_position(c, e, Impl::checkVec(L, 3));
    else if (!std::strcmp(key, "local_position")) api::entity_set_local_position(c, e, Impl::checkVec(L, 3));
    else if (!std::strcmp(key, "rotation")) api::entity_set_rotation(c, e, static_cast<float>(luaL_checknumber(L, 3)));
    else if (!std::strcmp(key, "scale")) api::entity_set_scale(c, e, Impl::checkVec(L, 3));
    else if (!std::strcmp(key, "velocity")) api::entity_set_velocity(c, e, Impl::checkVec(L, 3));
    else if (!std::strcmp(key, "flip_x")) api::entity_set_flip_x(c, e, luaL_checkboolean(L, 3) != 0);
    else luaL_error(L, "Entity member '%s' can't be set", key);
    raise(L, m);
    return 0;
}

int entityEq(lua_State* L) {
    lua_pushboolean(L, Impl::checkEntityId(L, 1) == Impl::checkEntityId(L, 2));
    return 1;
}

int entityToString(lua_State* L) {
    const EntityId id = Impl::checkEntityId(L, 1);
    const scene::Scene& s = *Impl::from(L)->scene;
    lua_pushfstring(L, "Entity(%s #%d)", s.exists(id) ? s.name(id).c_str() : "destroyed", static_cast<int>(id.index));
    return 1;
}

// --- Globals --------------------------------------------------------------------------

std::string joinArgs(lua_State* L) {
    std::string out;
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        usize len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (i > 1) out += ' ';
        out.append(s, len);
        lua_pop(L, 1);
    }
    return out;
}

int luaPrint(lua_State* L) {
    api::log_print(Impl::from(L)->ctx, joinArgs(L));
    return 0;
}

int luaWarn(lua_State* L) {
    api::log_warn(Impl::from(L)->ctx, joinArgs(L));
    return 0;
}

// vec(x, y, z): Luau's vector type (a Lua helper, not part of the API).
int luaVec(lua_State* L) {
    lua_pushvector(L, static_cast<float>(luaL_optnumber(L, 1, 0.0)), static_cast<float>(luaL_optnumber(L, 2, 0.0)),
                   static_cast<float>(luaL_optnumber(L, 3, 0.0)));
    return 1;
}

int luaTime(lua_State* L) {
    lua_pushnumber(L, api::time(Impl::from(L)->ctx));
    return 1;
}

int inputDown(lua_State* L) {
    Impl* m = Impl::from(L);
    const bool down = api::input_down(m->ctx, luaL_checkstring(L, 1));
    raise(L, m);
    lua_pushboolean(L, down);
    return 1;
}

int inputPressed(lua_State* L) {
    Impl* m = Impl::from(L);
    const bool pressed = api::input_pressed(m->ctx, luaL_checkstring(L, 1));
    raise(L, m);
    lua_pushboolean(L, pressed);
    return 1;
}

int inputAxis(lua_State* L) {
    Impl* m = Impl::from(L);
    const float v = api::input_axis(m->ctx, luaL_checkstring(L, 1));
    raise(L, m);
    lua_pushnumber(L, v);
    return 1;
}

int sceneFind(lua_State* L) {
    pushOptEntity(L, api::scene_find(Impl::from(L)->ctx, luaL_checkstring(L, 1)));
    return 1;
}

// scene.find_all(tag): every active entity with that tag, as an array.
int sceneFindAll(lua_State* L) {
    const std::vector<EntityId> found = api::scene_find_all(Impl::from(L)->ctx, luaL_checkstring(L, 1));
    lua_createtable(L, static_cast<int>(found.size()), 0);
    int n = 0;
    for (const EntityId id : found) {
        Impl::pushEntity(L, id);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

// scene.find_tag(tag): the first entity with that tag, or nil.
int sceneFindTag(lua_State* L) {
    pushOptEntity(L, api::scene_find_tag(Impl::from(L)->ctx, luaL_checkstring(L, 1)));
    return 1;
}

int sceneSpawn(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId templ = Impl::checkEntity(L, 1);
    std::optional<math::vec3> at;
    if (!lua_isnoneornil(L, 2)) at = Impl::checkVec(L, 2);
    pushOptEntity(L, api::scene_spawn(m->ctx, templ, at));
    raise(L, m);
    return 1;
}

int physicsRaycast(lua_State* L) {
    const std::optional<api::RaycastHit> hit =
        api::physics_raycast(Impl::from(L)->ctx, Impl::checkVec(L, 1), Impl::checkVec(L, 2));
    if (!hit) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 4);
    Impl::pushEntity(L, hit->entity);
    lua_setfield(L, -2, "entity");
    pushVec3(L, hit->point);
    lua_setfield(L, -2, "point");
    pushVec3(L, hit->normal);
    lua_setfield(L, -2, "normal");
    lua_pushnumber(L, hit->fraction);
    lua_setfield(L, -2, "fraction");
    return 1;
}

int gameViewSize(lua_State* L) {
    const math::vec2 v = api::game_view_size(Impl::from(L)->ctx);
    lua_pushvector(L, v.x, v.y, 0.0f);
    return 1;
}

int gameRestart(lua_State* L) {
    api::game_restart(Impl::from(L)->ctx);
    return 0;
}

int audioPlay(lua_State* L) {
    api::audio_play(Impl::from(L)->ctx, luaL_checkstring(L, 1), static_cast<float>(luaL_optnumber(L, 2, 1.0)),
                    static_cast<float>(luaL_optnumber(L, 3, 1.0)));
    return 0;
}

int audioStopAll(lua_State* L) {
    api::audio_stop_all(Impl::from(L)->ctx);
    return 0;
}

void registerLib(lua_State* L, const char* name, std::initializer_list<luaL_Reg> fns) {
    lua_createtable(L, 0, static_cast<int>(fns.size()));
    for (const luaL_Reg& r : fns) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_setreadonly(L, -1, true);
    lua_setglobal(L, name);
}

void interrupt(lua_State* L, int gc) {
    if (gc >= 0) return; // GC safepoints
    Impl* m = Impl::from(L);
    if (m->deadline > 0.0 && lua_clock() > m->deadline) {
        m->deadline = 0.0;
        luaL_error(L, "script ran for more than %.0f s (endless loop?)", kCallBudgetSeconds);
    }
}

} // namespace

// --- ScriptSystem ----------------------------------------------------------------------

ScriptSystem::ScriptSystem() = default;
ScriptSystem::~ScriptSystem() { shutdown(); }

bool ScriptSystem::initialized() const { return m && m->L; }

void ScriptSystem::init(scene::Scene& scene, scene::PhysicsSystem2D* physics, const platform::InputState* input,
                        SourceLoader loader, audio::AudioEngine* audio) {
    shutdown();
    m = std::make_unique<Impl>();
    m->scene = &scene;
    m->physics = physics;
    m->input = input;
    m->loader = std::move(loader);
    m->audio = audio;
    m->ctx.scene = &scene;
    m->ctx.physics = physics;
    m->ctx.input = input;
    m->ctx.audio = audio;
    m->ctx.host = m.get();
    m->ctx.startTime = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    lua_State* L = m->L = luaL_newstate();
    lua_callbacks(L)->userdata = m.get();
    lua_callbacks(L)->interrupt = interrupt;
    luaL_openlibs(L);

    luaL_newmetatable(L, kEntityMeta);
    for (const luaL_Reg& r : {luaL_Reg{"__index", entityIndex}, luaL_Reg{"__newindex", entityNewIndex},
                              luaL_Reg{"__eq", entityEq}, luaL_Reg{"__tostring", entityToString}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_pushstring(L, kEntityMeta);
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);

    luaL_newmetatable(L, kComponentMeta);
    for (const luaL_Reg& r : {luaL_Reg{"__index", componentIndex}, luaL_Reg{"__newindex", componentNewIndex},
                              luaL_Reg{"__tostring", componentToString}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_pushstring(L, kComponentMeta);
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);
    scene::registerReflection();
    reflect::generated::register_scripting(reflect::registry()); // api::RaycastHit

    lua_pushcfunction(L, luaPrint, "print");
    lua_setglobal(L, "print");
    lua_pushcfunction(L, luaPrint, "log");
    lua_setglobal(L, "log");
    lua_pushcfunction(L, luaWarn, "warn");
    lua_setglobal(L, "warn");
    lua_pushcfunction(L, luaVec, "vec");
    lua_setglobal(L, "vec");
    lua_pushcfunction(L, luaTime, "time");
    lua_setglobal(L, "time");
    registerLib(L, "input", {{"down", inputDown}, {"pressed", inputPressed}, {"axis", inputAxis}});
    registerLib(L, "scene", {{"find", sceneFind}, {"find_tag", sceneFindTag}, {"find_all", sceneFindAll}, {"spawn", sceneSpawn}});
    registerLib(L, "physics", {{"raycast", physicsRaycast}});
    registerLib(L, "audio", {{"play", audioPlay}, {"stop_all", audioStopAll}});
    // game: view_size(), restart(), and `state`, a table every script shares (score, flags, ...).
    lua_createtable(L, 0, 3);
    lua_pushcfunction(L, gameViewSize, "view_size");
    lua_setfield(L, -2, "view_size");
    lua_pushcfunction(L, gameRestart, "restart");
    lua_setfield(L, -2, "restart");
    lua_newtable(L);
    lua_setfield(L, -2, "state"); // stays writable: luaL_sandbox only freezes the globals and libraries
    lua_setglobal(L, "game");
    luaL_sandbox(L); // engine globals become read-only; scripts get their own via sandboxed threads

    m->console = lua_newthread(L);
    m->consoleRef = lua_ref(L, -1);
    lua_pop(L, 1);
    luaL_sandboxthread(m->console);
}

void ScriptSystem::shutdown() {
    if (!m) return;
    if (m->L) lua_close(m->L);
    m.reset();
}

void ScriptSystem::startScripts() {
    if (!initialized()) return;
    const std::vector<EntityId> all = m->scene->all();
    m->startSources(all);
    std::vector<std::pair<EntityId, std::string>> todo;
    for (const EntityId id : all)
        if (const scene::LuaScript* sc = m->scene->get<scene::LuaScript>(id);
            sc && sc->enabled && !sc->path.empty() && m->scene->isActiveInHierarchy(id))
            todo.emplace_back(id, sc->path);
    for (const auto& [id, path] : todo) m->createInstance(id, path);
    // on_start after every script is loaded, so scripts can find each other.
    const usize count = m->instances.size();
    for (usize i = 0; i < count && i < m->instances.size(); ++i) m->start(*m->instances[i]);
    m->flushDestroyed();
    if (!todo.empty()) log::info("Scripts started: {}", todo.size());
}

void ScriptSystem::update(float dt) {
    if (!initialized()) return;
    const usize count = m->instances.size();
    for (usize i = 0; i < count && i < m->instances.size(); ++i) {
        Instance& inst = *m->instances[i];
        if (!m->scene->isActiveInHierarchy(inst.entity)) continue;
        m->call(inst, "on_update", 1, [dt](lua_State* T) { lua_pushnumber(T, dt); });
    }
    m->flushDestroyed();
    lua_gc(m->L, LUA_GCSTEP, 0);
}

void ScriptSystem::dispatchPhysicsEvents() {
    if (!initialized() || !m->physics || !m->physics->world()) return;
    const physics::World2D& world = *m->physics->world();
    // Copy first: callbacks may spawn or destroy bodies.
    const std::vector<physics::SensorEvent> sensors = world.sensorEvents();
    const std::vector<physics::ContactEvent> contacts = world.contactEvents();
    for (const physics::SensorEvent& ev : sensors) {
        const EntityId a = m->physics->entityOf(ev.sensor), b = m->physics->entityOf(ev.visitor);
        const char* fn = ev.begin ? "on_trigger_enter" : "on_trigger_exit";
        if (a != kNoEntity) m->notify(a, fn, b);
        if (b != kNoEntity) m->notify(b, fn, a);
    }
    for (const physics::ContactEvent& ev : contacts) {
        const EntityId a = m->physics->entityOf(ev.a), b = m->physics->entityOf(ev.b);
        const char* fn = ev.begin ? "on_collision_enter" : "on_collision_exit";
        if (a != kNoEntity) m->notify(a, fn, b);
        if (b != kNoEntity) m->notify(b, fn, a);
    }
    m->flushDestroyed();
}

ScriptSystem::ReloadResult ScriptSystem::reload(const std::string& path) {
    ReloadResult result;
    if (!initialized()) return result;
    m->collect = &result.diagnostics;
    m->collectPath = path;
    const usize count = m->instances.size();
    for (usize i = 0; i < count && i < m->instances.size(); ++i) {
        Instance& inst = *m->instances[i];
        if (inst.path != path) continue;
        ++result.instances;
        // Re-running the file redefines the callbacks; the instance's globals stay.
        if (m->loadInstance(inst) && !inst.started) m->start(inst);
    }
    m->collect = nullptr;
    if (result.instances) {
        if (result.ok()) log::info("Reloaded {}", path);
        else log::warn("Reloaded {} with {} error(s)", path, result.diagnostics.size());
    }
    return result;
}

std::optional<Diagnostic> ScriptSystem::checkSyntax(const std::string& path, std::string_view source) {
    lua_State* L = luaL_newstate();
    std::string error;
    const bool ok = Impl::loadChunk(L, "=" + path, source, error);
    lua_close(L);
    if (ok) return std::nullopt;
    return parseLuaError(error).value_or(Diagnostic{path, 0, 0, DiagnosticSeverity::Error, {}, error});
}

void ScriptSystem::reloadAll() {
    if (!initialized()) return;
    std::vector<std::string> paths;
    for (const auto& inst : m->instances)
        if (std::find(paths.begin(), paths.end(), inst->path) == paths.end()) paths.push_back(inst->path);
    for (const std::string& p : paths) reload(p);
}

void ScriptSystem::setViewSize(math::vec2 size) {
    if (m) m->ctx.viewSize = size;
}

void ScriptSystem::setRestartHandler(std::function<void()> handler) {
    if (m) m->restartHandler = std::move(handler);
}

void ScriptSystem::processRequests() {
    if (!m || !m->restartRequested) return;
    m->restartRequested = false;
    if (m->restartHandler) m->restartHandler(); // may shut this system down: nothing after this line
}

void ScriptSystem::setInputEnabled(bool enabled) {
    if (m) m->ctx.inputEnabled = enabled;
}

ScriptSystem::Result ScriptSystem::execute(std::string_view source) {
    if (!initialized()) return {false, "scripting is not initialized"};
    lua_State* T = m->console;
    std::string error;
    // An expression first ("1 + 2", "scene.find('Cube').position"), then a statement.
    const std::string expr = "return " + std::string(source);
    const int top = lua_gettop(T);
    if (!Impl::loadChunk(T, "=console", expr, error) && !Impl::loadChunk(T, "=console", source, error))
        return {false, error};
    if (!m->protectedCall(T, 0, LUA_MULTRET, &error)) return {false, error};
    std::string text;
    const int n = lua_gettop(T) - top;
    for (int i = 1; i <= n; ++i) {
        usize len = 0;
        const char* s = luaL_tolstring(T, top + i, &len);
        if (i > 1) text += '\t';
        text.append(s, len);
        lua_pop(T, 1);
    }
    lua_settop(T, top);
    m->flushDestroyed();
    return {true, text};
}

usize ScriptSystem::instanceCount() const { return m ? m->instances.size() : 0; }

} // namespace ayana::scripting
