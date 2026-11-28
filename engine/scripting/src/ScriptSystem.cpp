#include "ayana/scripting/ScriptSystem.h"

#include "ayana/audio/AudioEngine.h"
#include "ayana/core/Log.h"
#include "ayana/platform/InputState.h"

#include <lua.h>
#include <luacode.h>
#include <lualib.h>

#include <algorithm>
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

struct ScriptSystem::Impl {
    lua_State* L = nullptr;
    scene::Scene* scene = nullptr;
    scene::PhysicsSystem2D* physics = nullptr;
    const platform::InputState* input = nullptr;
    bool inputEnabled = true;
    SourceLoader loader;
    audio::AudioEngine* audio = nullptr;
    std::vector<std::unique_ptr<Instance>> instances;
    std::vector<EntityId> pendingDestroy;
    lua_State* console = nullptr;
    int consoleRef = LUA_NOREF;
    double deadline = 0.0; // lua_clock() limit for the running call (0 = none)
    math::vec2 viewSize{16.0f, 9.0f};
    std::function<void()> restartHandler;
    bool restartRequested = false;
    double startTime = 0.0;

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
        else log::error("{}", text);
        return false;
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
            log::error("{}", error);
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
        return true;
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
        if (!inst.loaded || inst.failed || !inst.thread || !scene->get(inst.entity)) return;
        if (const scene::Entity* e = scene->get(inst.entity); !e->script || !e->script->enabled) return;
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

    void playSource(scene::Entity& e) {
        if (!audio || !e.audioSource || !e.audioSource->enabled || e.audioSource->clip.empty()) return;
        scene::AudioSource& src = *e.audioSource;
        audio->stop({src.voice});
        src.voice = audio->play(src.clip, {.volume = src.volume, .pitch = src.pitch, .loop = src.loop}).id;
    }

    void stopSource(scene::Entity& e) {
        if (!audio || !e.audioSource) return;
        audio->stop({e.audioSource->voice});
        e.audioSource->voice = 0;
    }

    void startSources(const std::vector<EntityId>& ids) {
        for (EntityId id : ids)
            if (scene::Entity* e = scene->get(id);
                e && e->audioSource && e->audioSource->enabled && e->audioSource->playOnStart &&
                scene->isActiveInHierarchy(id))
                playSource(*e);
    }

    // --- Spawn / destroy ------------------------------------------------------------

    EntityId spawn(EntityId templ, std::optional<math::vec3> position) {
        const scene::Entity* src = scene->get(templ);
        if (!src) return kNoEntity;
        const EntityId parent = src->parent;
        const std::string name = src->name; // `src` dangles once instantiate() grows the entity list
        const EntityId root = scene->instantiate(scene->subtree(templ), parent);
        scene->get(root)->name = scene->uniqueName(name, parent);
        scene->get(root)->active = true; // templates are often kept inactive
        if (position) {
            scene::Entity& e = *scene->get(root);
            const math::mat4 pw = parent != kNoEntity ? scene->worldMatrix(parent) : math::mat4::identity();
            e.transform.position = math::transformPoint(math::inverse(pw), *position);
        }
        std::vector<EntityId> created;
        for (const scene::Entity& e : scene->subtree(root)) created.push_back(e.id);
        if (physics)
            for (EntityId id : created) physics->addEntity(*scene, id);
        startSources(created);
        // Scripts on the copy start right away.
        std::vector<Instance*> fresh;
        for (EntityId id : created)
            if (const scene::Entity* e = scene->get(id); e && e->script && e->script->enabled && !e->script->path.empty())
                fresh.push_back(&createInstance(id, e->script->path));
        for (Instance* inst : fresh) start(*inst);
        return root;
    }

    void flushDestroyed() {
        if (pendingDestroy.empty()) return;
        std::vector<EntityId> ids;
        ids.swap(pendingDestroy);
        for (EntityId id : ids) {
            if (!scene->get(id)) continue;
            std::vector<EntityId> doomed;
            for (const scene::Entity& e : scene->subtree(id)) doomed.push_back(e.id);
            for (EntityId d : doomed) {
                if (physics) physics->removeEntity(*scene, d);
                if (scene::Entity* e = scene->get(d)) stopSource(*e);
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

    static scene::Entity& checkEntity(lua_State* L, int idx) {
        const EntityId id = checkEntityId(L, idx);
        scene::Entity* e = from(L)->scene->get(id);
        if (!e) luaL_error(L, "the entity was destroyed");
        return *e;
    }

    static math::vec3 checkVec(lua_State* L, int idx) {
        const float* v = luaL_checkvector(L, idx);
        return {v[0], v[1], v[2]};
    }
};

namespace {

using Impl = ScriptSystem::Impl;

// --- Entity userdata ------------------------------------------------------------------

float worldAngle(const math::mat4& w) { return std::atan2(w.cols[0].y, w.cols[0].x); }

int entityApplyImpulse(lua_State* L) {
    Impl* m = Impl::from(L);
    const scene::Entity& e = Impl::checkEntity(L, 1);
    const math::vec3 v = Impl::checkVec(L, 2);
    if (!m->physics || !e.rigidBody2D || !e.rigidBody2D->body.valid())
        luaL_error(L, "apply_impulse: '%s' has no Rigidbody 2D", e.name.c_str());
    m->physics->world()->applyImpulse(e.rigidBody2D->body, {v.x, v.y});
    return 0;
}

int entityDestroy(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId id = Impl::checkEntity(L, 1).id;
    if (std::find(m->pendingDestroy.begin(), m->pendingDestroy.end(), id) == m->pendingDestroy.end())
        m->pendingDestroy.push_back(id);
    return 0;
}

int entityPlay(lua_State* L) {
    scene::Entity& e = Impl::checkEntity(L, 1);
    if (!e.sprite) luaL_error(L, "play: '%s' has no Sprite Renderer", e.name.c_str());
    const i32 first = luaL_checkinteger(L, 2);
    const i32 count = luaL_optinteger(L, 3, 1);
    const float fps = static_cast<float>(luaL_optnumber(L, 4, e.sprite->fps));
    scene::SpriteRenderer& s = *e.sprite;
    if (s.firstFrame != first || s.frameCount != count) s.time = 0.0f; // restart only on change
    s.firstFrame = first;
    s.frameCount = std::max(1, count);
    s.fps = fps;
    return 0;
}

int entityPlaySound(lua_State* L) {
    scene::Entity& e = Impl::checkEntity(L, 1);
    if (!e.audioSource) luaL_error(L, "play_sound: '%s' has no Audio Source", e.name.c_str());
    Impl::from(L)->playSource(e);
    return 0;
}

int entityStopSound(lua_State* L) {
    scene::Entity& e = Impl::checkEntity(L, 1);
    Impl::from(L)->stopSource(e);
    return 0;
}

int entityFindChild(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId id = Impl::checkEntity(L, 1).id;
    const char* name = luaL_checkstring(L, 2);
    for (EntityId c : m->scene->children(id))
        if (m->scene->get(c)->name == name) {
            Impl::pushEntity(L, c);
            return 1;
        }
    lua_pushnil(L);
    return 1;
}

int entityIndex(lua_State* L) {
    Impl* m = Impl::from(L);
    scene::Entity& e = Impl::checkEntity(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const math::mat4 w = m->scene->worldMatrix(e.id);
    if (!std::strcmp(key, "name")) lua_pushstring(L, e.name.c_str());
    else if (!std::strcmp(key, "id")) lua_pushnumber(L, e.id);
    else if (!std::strcmp(key, "tag")) lua_pushstring(L, e.tag.c_str());
    else if (!std::strcmp(key, "active")) lua_pushboolean(L, e.active);
    else if (!std::strcmp(key, "position")) lua_pushvector(L, w.cols[3].x, w.cols[3].y, w.cols[3].z);
    else if (!std::strcmp(key, "local_position"))
        lua_pushvector(L, e.transform.position.x, e.transform.position.y, e.transform.position.z);
    else if (!std::strcmp(key, "rotation")) lua_pushnumber(L, math::degrees(worldAngle(w)));
    else if (!std::strcmp(key, "scale")) lua_pushvector(L, e.transform.scale.x, e.transform.scale.y, e.transform.scale.z);
    else if (!std::strcmp(key, "velocity")) {
        math::vec2 v{};
        if (m->physics && e.rigidBody2D && e.rigidBody2D->body.valid()) v = m->physics->world()->velocity(e.rigidBody2D->body);
        lua_pushvector(L, v.x, v.y, 0.0f);
    } else if (!std::strcmp(key, "flip_x")) lua_pushboolean(L, e.sprite && e.sprite->flipX);
    else if (!std::strcmp(key, "parent")) Impl::pushEntity(L, e.parent);
    else if (!std::strcmp(key, "apply_impulse")) lua_pushcfunction(L, entityApplyImpulse, "apply_impulse");
    else if (!std::strcmp(key, "destroy")) lua_pushcfunction(L, entityDestroy, "destroy");
    else if (!std::strcmp(key, "play")) lua_pushcfunction(L, entityPlay, "play");
    else if (!std::strcmp(key, "find_child")) lua_pushcfunction(L, entityFindChild, "find_child");
    else if (!std::strcmp(key, "play_sound")) lua_pushcfunction(L, entityPlaySound, "play_sound");
    else if (!std::strcmp(key, "stop_sound")) lua_pushcfunction(L, entityStopSound, "stop_sound");
    else luaL_error(L, "Entity has no member '%s'", key);
    return 1;
}

int entityNewIndex(lua_State* L) {
    Impl* m = Impl::from(L);
    scene::Entity& e = Impl::checkEntity(L, 1);
    const char* key = luaL_checkstring(L, 2);
    scene::Scene& s = *m->scene;
    auto syncBody = [&] {
        if (m->physics) m->physics->syncTransform(s, e.id);
    };
    if (!std::strcmp(key, "name")) e.name = luaL_checkstring(L, 3);
    else if (!std::strcmp(key, "tag")) e.tag = luaL_checkstring(L, 3);
    else if (!std::strcmp(key, "active")) e.active = luaL_checkboolean(L, 3) != 0;
    else if (!std::strcmp(key, "position")) {
        const math::vec3 p = Impl::checkVec(L, 3);
        const math::mat4 pw = e.parent != kNoEntity ? s.worldMatrix(e.parent) : math::mat4::identity();
        e.transform.position = math::transformPoint(math::inverse(pw), p);
        syncBody();
    } else if (!std::strcmp(key, "local_position")) {
        e.transform.position = Impl::checkVec(L, 3);
        syncBody();
    } else if (!std::strcmp(key, "rotation")) {
        const math::mat4 w = s.worldMatrix(e.id);
        s.setWorldPose2D(e.id, {w.cols[3].x, w.cols[3].y}, math::radians(static_cast<float>(luaL_checknumber(L, 3))));
        syncBody();
    } else if (!std::strcmp(key, "scale")) e.transform.scale = Impl::checkVec(L, 3);
    else if (!std::strcmp(key, "velocity")) {
        const math::vec3 v = Impl::checkVec(L, 3);
        if (!m->physics || !e.rigidBody2D || !e.rigidBody2D->body.valid())
            luaL_error(L, "velocity: '%s' has no Rigidbody 2D (or Play mode is off)", e.name.c_str());
        m->physics->world()->setVelocity(e.rigidBody2D->body, {v.x, v.y});
    } else if (!std::strcmp(key, "flip_x")) {
        if (!e.sprite) luaL_error(L, "flip_x: '%s' has no Sprite Renderer", e.name.c_str());
        e.sprite->flipX = luaL_checkboolean(L, 3) != 0;
    } else luaL_error(L, "Entity member '%s' can't be set", key);
    return 0;
}

int entityEq(lua_State* L) {
    lua_pushboolean(L, Impl::checkEntityId(L, 1) == Impl::checkEntityId(L, 2));
    return 1;
}

int entityToString(lua_State* L) {
    const EntityId id = Impl::checkEntityId(L, 1);
    const scene::Entity* e = Impl::from(L)->scene->get(id);
    lua_pushfstring(L, "Entity(%s #%d)", e ? e->name.c_str() : "destroyed", static_cast<int>(id));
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
    log::info("{}", joinArgs(L));
    return 0;
}

int luaWarn(lua_State* L) {
    log::warn("{}", joinArgs(L));
    return 0;
}

int luaVec(lua_State* L) {
    lua_pushvector(L, static_cast<float>(luaL_optnumber(L, 1, 0.0)), static_cast<float>(luaL_optnumber(L, 2, 0.0)),
                   static_cast<float>(luaL_optnumber(L, 3, 0.0)));
    return 1;
}

int luaTime(lua_State* L) {
    lua_pushnumber(L, lua_clock() - Impl::from(L)->startTime);
    return 1;
}

std::optional<platform::Key> keyFromName(std::string name) {
    using platform::Key;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
        return static_cast<Key>(static_cast<int>(Key::A) + (name[0] - 'a'));
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9')
        return static_cast<Key>(static_cast<int>(Key::Num0) + (name[0] - '0'));
    static const std::pair<const char*, Key> named[] = {
        {"space", Key::Space}, {"enter", Key::Enter},       {"escape", Key::Escape},  {"tab", Key::Tab},
        {"left", Key::Left},   {"right", Key::Right},       {"up", Key::Up},          {"down", Key::Down},
        {"shift", Key::LeftShift}, {"ctrl", Key::LeftCtrl}, {"alt", Key::LeftAlt},    {"backspace", Key::Backspace}};
    for (const auto& [n, k] : named)
        if (name == n) return k;
    return std::nullopt;
}

bool inputActive(Impl* m) { return m->input && m->inputEnabled; }

bool keyDownAny(const platform::InputState& in, platform::Key k) {
    if (in.keyDown(k)) return true;
    // Modifier names cover both sides.
    if (k == platform::Key::LeftShift) return in.keyDown(platform::Key::RightShift);
    if (k == platform::Key::LeftCtrl) return in.keyDown(platform::Key::RightCtrl);
    if (k == platform::Key::LeftAlt) return in.keyDown(platform::Key::RightAlt);
    return false;
}

int inputDown(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* name = luaL_checkstring(L, 1);
    const auto key = keyFromName(name);
    if (!key) luaL_error(L, "input.down: unknown key '%s'", name);
    lua_pushboolean(L, inputActive(m) && keyDownAny(*m->input, *key));
    return 1;
}

int inputPressed(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* name = luaL_checkstring(L, 1);
    const auto key = keyFromName(name);
    if (!key) luaL_error(L, "input.pressed: unknown key '%s'", name);
    lua_pushboolean(L, inputActive(m) && m->input->keyPressed(*key));
    return 1;
}

// "horizontal" / "vertical": arrows, WASD and the left stick, in [-1, 1].
int inputAxis(lua_State* L) {
    using platform::Key;
    Impl* m = Impl::from(L);
    const std::string name = luaL_checkstring(L, 1);
    float v = 0.0f;
    if (inputActive(m)) {
        const platform::InputState& in = *m->input;
        auto stick = [&](platform::GamepadAxis a) {
            const float x = in.gamepadAxis(a);
            return std::abs(x) > 0.2f ? x : 0.0f;
        };
        if (name == "horizontal") {
            v = static_cast<float>((in.keyDown(Key::D) || in.keyDown(Key::Right)) - (in.keyDown(Key::A) || in.keyDown(Key::Left)));
            v += stick(platform::GamepadAxis::LeftX);
        } else if (name == "vertical") {
            v = static_cast<float>((in.keyDown(Key::W) || in.keyDown(Key::Up)) - (in.keyDown(Key::S) || in.keyDown(Key::Down)));
            v -= stick(platform::GamepadAxis::LeftY); // stick y points down
        } else {
            luaL_error(L, "input.axis: unknown axis '%s' (use \"horizontal\" or \"vertical\")", name.c_str());
        }
    }
    lua_pushnumber(L, std::clamp(v, -1.0f, 1.0f));
    return 1;
}

int sceneFind(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* name = luaL_checkstring(L, 1);
    for (const scene::Entity& e : m->scene->entities())
        if (e.name == name) {
            Impl::pushEntity(L, e.id);
            return 1;
        }
    lua_pushnil(L);
    return 1;
}

// scene.find_all(tag): every active entity with that tag, as an array.
int sceneFindAll(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* tag = luaL_checkstring(L, 1);
    lua_newtable(L);
    int n = 0;
    for (const scene::Entity& e : m->scene->entities())
        if (e.tag == tag && m->scene->isActiveInHierarchy(e.id)) {
            Impl::pushEntity(L, e.id);
            lua_rawseti(L, -2, ++n);
        }
    return 1;
}

// scene.find_tag(tag): the first entity with that tag, or nil.
int sceneFindTag(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* tag = luaL_checkstring(L, 1);
    for (const scene::Entity& e : m->scene->entities())
        if (e.tag == tag) {
            Impl::pushEntity(L, e.id);
            return 1;
        }
    lua_pushnil(L);
    return 1;
}

int sceneSpawn(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId templ = Impl::checkEntity(L, 1).id;
    std::optional<math::vec3> at;
    if (!lua_isnoneornil(L, 2)) at = Impl::checkVec(L, 2);
    Impl::pushEntity(L, m->spawn(templ, at));
    return 1;
}

int physicsRaycast(lua_State* L) {
    Impl* m = Impl::from(L);
    const math::vec3 from = Impl::checkVec(L, 1);
    const math::vec3 to = Impl::checkVec(L, 2);
    if (!m->physics || !m->physics->world()) {
        lua_pushnil(L);
        return 1;
    }
    const auto hit = m->physics->world()->raycast({from.x, from.y}, {to.x, to.y});
    if (!hit) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 4);
    Impl::pushEntity(L, m->physics->entityOf(hit->body));
    lua_setfield(L, -2, "entity");
    lua_pushvector(L, hit->point.x, hit->point.y, 0.0f);
    lua_setfield(L, -2, "point");
    lua_pushvector(L, hit->normal.x, hit->normal.y, 0.0f);
    lua_setfield(L, -2, "normal");
    lua_pushnumber(L, hit->fraction);
    lua_setfield(L, -2, "fraction");
    return 1;
}

int gameViewSize(lua_State* L) {
    const math::vec2 v = Impl::from(L)->viewSize;
    lua_pushvector(L, v.x, v.y, 0.0f);
    return 1;
}

int gameRestart(lua_State* L) {
    Impl::from(L)->restartRequested = true;
    return 0;
}

int audioPlay(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* path = luaL_checkstring(L, 1);
    const float volume = static_cast<float>(luaL_optnumber(L, 2, 1.0));
    const float pitch = static_cast<float>(luaL_optnumber(L, 3, 1.0));
    if (m->audio) m->audio->play(path, {.volume = volume, .pitch = pitch});
    return 0;
}

int audioStopAll(lua_State* L) {
    if (Impl* m = Impl::from(L); m->audio) m->audio->stopAll();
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
    lua_State* L = m->L = luaL_newstate();
    lua_callbacks(L)->userdata = m.get();
    lua_callbacks(L)->interrupt = interrupt;
    m->startTime = lua_clock();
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
    std::vector<EntityId> all;
    for (const scene::Entity& e : m->scene->entities()) all.push_back(e.id);
    m->startSources(all);
    std::vector<std::pair<EntityId, std::string>> todo;
    for (const scene::Entity& e : m->scene->entities())
        if (e.script && e.script->enabled && !e.script->path.empty() && m->scene->isActiveInHierarchy(e.id))
            todo.emplace_back(e.id, e.script->path);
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

void ScriptSystem::reload(const std::string& path) {
    if (!initialized()) return;
    bool any = false;
    const usize count = m->instances.size();
    for (usize i = 0; i < count && i < m->instances.size(); ++i) {
        Instance& inst = *m->instances[i];
        if (inst.path != path) continue;
        any = true;
        // Re-running the file redefines the callbacks; the instance's globals stay.
        if (m->loadInstance(inst) && !inst.started) m->start(inst);
    }
    if (any) log::info("Reloaded {}", path);
}

void ScriptSystem::reloadAll() {
    if (!initialized()) return;
    std::vector<std::string> paths;
    for (const auto& inst : m->instances)
        if (std::find(paths.begin(), paths.end(), inst->path) == paths.end()) paths.push_back(inst->path);
    for (const std::string& p : paths) reload(p);
}

void ScriptSystem::setViewSize(math::vec2 size) {
    if (m) m->viewSize = size;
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
    if (m) m->inputEnabled = enabled;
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
