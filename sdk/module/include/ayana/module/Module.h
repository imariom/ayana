#pragma once

// Ayana C++ gameplay modules (M3 step 11, D-060).
//
// A project's Source/ folder builds into one shared library (ayana_add_module, AyanaModuleConfig.cmake) that the
// editor and the player load. Behaviours are classes deriving from ayana::module::Behaviour, registered with
// AYANA_BEHAVIOUR, and added to objects as scripts (Inspector > Add Component > C++ Script):
//
//     #include <ayana/module/Module.h>
//     using namespace ayana::module;
//
//     struct Spinner : Behaviour {
//         float speed = 90.0f;                       // a property: shown in the Inspector, overridable per object
//         void onUpdate(float dt) override { entity.set_rotation(entity.rotation() + speed * dt); }
//     };
//     AYANA_BEHAVIOUR(Spinner, AYANA_PROPERTY(Spinner, speed));
//
// Hot reload (D-061): when the module is rebuilt while playing, every script carries its registered fields
// (AYANA_PROPERTY, and AYANA_STATE for state the Inspector doesn't show) into the new build, without onStart.
// Other members start from their initializers; statics start over (it's new code).
//
// The engine API is the generated one (Api.g.h: Entity, components, scene::, input::, physics::, game::, audio::,
// engine::), plus timer:: and events:: below (M3-G step 4). A module links no engine library: it reaches the engine only through the C ABI table handed to it
// when it loads. An engine error inside a callback (a missing component, a destroyed object), or any C++
// exception, pauses that script and is reported in the Console.

#include <ayana/module/Api.g.h>

#include <cstdio>
#include <cstdlib>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#define AYANA_MODULE_EXPORT extern "C" __declspec(dllexport)
#else
#define AYANA_MODULE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace ayana::module {

// The base class of C++ behaviours.
class Behaviour {
public:
    virtual ~Behaviour() = default;
    Entity entity; // the object this script is attached to
    std::uint64_t scriptHandle = 0; // how the engine names it (set by the module loader)

    virtual void onEnable() {}                     // each time it turns on (enabled, on an active object)
    virtual void onStart() {}                      // once, the first time it's on, before its first update
    virtual void onUpdate(float /*dt*/) {}         // every frame, before physics; dt in seconds
    virtual void onFixedUpdate(float /*step*/) {}  // before each physics step; always 1/60 s
    virtual void onLateUpdate(float /*dt*/) {}     // every frame, after physics and every onUpdate
    virtual void onDisable() {}                    // each time it turns off
    virtual void onDestroy() {}                    // removed or destroyed (if ever on); not at Stop
    virtual void onTriggerEnter(Entity /*other*/) {}
    virtual void onTriggerExit(Entity /*other*/) {}
    virtual void onCollisionEnter(Entity /*other*/) {}
    virtual void onCollisionExit(Entity /*other*/) {}
    virtual void onSceneLoaded(std::string_view /*path*/) {} // after scene::load / load_additive (M3-G step 6)
    virtual void onAnimationEvent(std::string_view /*name*/) {} // the object's animator reached a clip's event (step 18)
};

// An engine error inside a module (thrown by the generated wrappers; see ModuleMain.cpp).
struct ScriptError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A script property: a member of a behaviour the Inspector shows and objects override.
struct Property {
    std::string name;
    const char* kind = "number"; // number, bool, string, vector
    double min = 0, max = 0, step = 0; // AYANA_PROPERTY_RANGE: a slider from min to max
    bool inspector = true;       // false: AYANA_STATE (kept across hot reloads, not shown)
    std::function<std::string(const Behaviour&)> get;
    std::function<void(Behaviour&, std::string_view)> set;

    template <typename T, typename V>
    Property(const char* propertyName, V T::*member) : name(propertyName) {
        static_assert(std::is_base_of_v<Behaviour, T>, "AYANA_PROPERTY: the class must derive from Behaviour");
        if constexpr (std::is_same_v<V, bool>) {
            kind = "bool";
            get = [member](const Behaviour& b) { return std::string(static_cast<const T&>(b).*member ? "true" : "false"); };
            set = [member](Behaviour& b, std::string_view v) { static_cast<T&>(b).*member = v == "true"; };
        } else if constexpr (std::is_arithmetic_v<V>) {
            get = [member](const Behaviour& b) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%.17g", static_cast<double>(static_cast<const T&>(b).*member));
                return std::string(buf);
            };
            set = [member](Behaviour& b, std::string_view v) {
                static_cast<T&>(b).*member = static_cast<V>(std::strtod(std::string(v).c_str(), nullptr));
            };
        } else if constexpr (std::is_same_v<V, std::string>) {
            kind = "string";
            get = [member](const Behaviour& b) { return static_cast<const T&>(b).*member; };
            set = [member](Behaviour& b, std::string_view v) { static_cast<T&>(b).*member = std::string(v); };
        } else if constexpr (std::is_same_v<V, Vec3>) {
            kind = "vector";
            get = [member](const Behaviour& b) {
                const Vec3& v = static_cast<const T&>(b).*member;
                char buf[128];
                std::snprintf(buf, sizeof(buf), "%.9g %.9g %.9g", static_cast<double>(v.x), static_cast<double>(v.y),
                              static_cast<double>(v.z));
                return std::string(buf);
            };
            set = [member](Behaviour& b, std::string_view v) {
                Vec3& out = static_cast<T&>(b).*member;
                const std::string text(v);
                const char* at = text.c_str();
                for (float* part : {&out.x, &out.y, &out.z}) { // not sscanf: Microsoft's compiler warns of it in every project
                    char* end = nullptr;
                    const float value = std::strtof(at, &end);
                    if (end == at) break;
                    *part = value, at = end;
                }
            };
        } else {
            static_assert(sizeof(V) == 0, "AYANA_PROPERTY: use float, double, int, bool, std::string or Vec3");
        }
    }
};

// A method game UI can call by name (D-108): `void name()` or `void name(Entity sender)`.
struct Method {
    std::string name;
    std::function<void(Behaviour&, Entity)> call;

    template <typename T>
    Method(const char* methodName, void (T::*fn)()) : name(methodName) {
        call = [fn](Behaviour& b, Entity) { (static_cast<T&>(b).*fn)(); };
    }
    template <typename T>
    Method(const char* methodName, void (T::*fn)(Entity)) : name(methodName) {
        call = [fn](Behaviour& b, Entity sender) { (static_cast<T&>(b).*fn)(sender); };
    }
};

struct ClassInfo {
    std::string name;
    std::function<std::unique_ptr<Behaviour>()> create;
    std::vector<Property> properties;
    const std::type_info* type = nullptr;
    std::vector<Method> methods;
};

// Every behaviour class the module registers (AYANA_BEHAVIOUR).
inline std::vector<ClassInfo>& classes() {
    static std::vector<ClassInfo> list;
    return list;
}

template <typename T>
struct Registration {
    // Its properties (AYANA_PROPERTY, AYANA_STATE) and methods (AYANA_METHOD), in any order.
    template <typename... Members>
    Registration(const char* name, Members&&... members) { // not explicit: AYANA_BEHAVIOUR list-initializes it
        static_assert(std::is_base_of_v<Behaviour, T>, "AYANA_BEHAVIOUR: the class must derive from Behaviour");
        ClassInfo info{name, [] { return std::make_unique<T>(); }, {}, &typeid(T), {}};
        (add(info, std::forward<Members>(members)), ...);
        classes().push_back(std::move(info));
    }

private:
    static void add(ClassInfo& info, Property p) { info.properties.push_back(std::move(p)); }
    static void add(ClassInfo& info, Method m) { info.methods.push_back(std::move(m)); }
};

// --- Scripts finding each other (D-097) -----------------------------------------------------------------------
// C++ scripts find C++ scripts. The pointer is good until that script is removed or the module is rebuilt, so
// ask again where you use it rather than keeping it: a hot reload doesn't run onStart again.

namespace detail {
// The script object with this handle (set by the module loader).
inline Behaviour* (*scriptByHandle)(std::uint64_t handle) = nullptr;
inline constexpr std::int32_t kCppScripts = 2; // scene::ScriptLanguage::Cpp
} // namespace detail

template <typename T>
std::vector<T*> Entity::get_scripts() const {
    std::vector<T*> out;
    for (std::int32_t i = 0;; ++i) {
        const auto handle = detail::api->entity_script_handle(detail::ctx, bits, detail::kCppScripts, i);
        detail::check();
        if (!handle) return out;
        if (T* script = dynamic_cast<T*>(detail::scriptByHandle(static_cast<std::uint64_t>(handle))))
            out.push_back(script);
    }
}

template <typename T>
T* Entity::get_script() const {
    const std::vector<T*> found = get_scripts<T>();
    return found.empty() ? nullptr : found.front();
}

template <typename T>
T* Entity::add_script() const {
    static_assert(std::is_base_of_v<Behaviour, T>, "add_script: the class must derive from Behaviour");
    for (const ClassInfo& c : classes()) {
        if (*c.type != typeid(T)) continue;
        const auto handle = detail::api->entity_add_script(detail::ctx, bits, detail::kCppScripts,
                                                          AyanaString{c.name.data(), c.name.size()});
        detail::check();
        return handle ? static_cast<T*>(detail::scriptByHandle(static_cast<std::uint64_t>(handle))) : nullptr;
    }
    throw ScriptError("add_script: the class isn't registered with AYANA_BEHAVIOUR");
}

inline bool Entity::remove_script(const Behaviour* script) const {
    if (!script) return false;
    const bool removed = detail::api->entity_remove_script(detail::ctx, bits, static_cast<std::int64_t>(script->scriptHandle));
    detail::check();
    return removed;
}

// --- Timers and events (M3-G step 4, D-170, D-176) ---------------------------------------------------------------
// The engine keeps the timers and handlers; the functions live here, under the id the engine gave them, and the
// engine calls the owning script back through ayana_invoke (ModuleMain.cpp). Lua has timer.* and events.*, C#
// Timers and Events.
//
//     timer::after(2.0, [] { engine::print("two seconds of game time later"); });
//     timer::until([this] { return done; }, [] { engine::print("done"); });
//     events::on("coin", [this](const Value& v) { score += static_cast<int>(v.as_number()); });
//     events::emit("coin", 10);

// A value an event carries, between scripts of every language: nothing, a bool, a number, a string, a vector or
// an entity.
class Value {
public:
    enum class Kind : int { Nil = 0, Bool = 1, Number = 2, String = 3, Vector = 4, Entity = 5 };
    Value() = default;
    Value(bool b) : m_kind(Kind::Bool), m_number(b ? 1.0 : 0.0) {}
    Value(double d) : m_kind(Kind::Number), m_number(d) {}
    Value(float f) : m_kind(Kind::Number), m_number(f) {}
    Value(int i) : m_kind(Kind::Number), m_number(i) {}
    Value(const char* s) : m_kind(Kind::String), m_text(s ? s : "") {}
    Value(std::string s) : m_kind(Kind::String), m_text(std::move(s)) {}
    Value(std::string_view s) : m_kind(Kind::String), m_text(s) {}
    Value(Vec3 v) : m_kind(Kind::Vector), m_vector(v) {}
    Value(Entity e) : m_kind(Kind::Entity), m_entity(e.bits) {}

    Kind kind() const { return m_kind; }
    bool is_nil() const { return m_kind == Kind::Nil; }
    bool as_bool() const { return m_kind == Kind::Bool && m_number != 0.0; }      // false otherwise
    double as_number() const { return m_kind == Kind::Number ? m_number : 0.0; }  // 0 otherwise
    const std::string& as_string() const { return m_text; }                       // "" otherwise
    Vec3 as_vector() const { return m_kind == Kind::Vector ? m_vector : Vec3{}; } // zero otherwise
    std::optional<Entity> as_entity() const {
        return m_kind == Kind::Entity ? std::optional<Entity>(Entity{m_entity}) : std::nullopt;
    }

    // The parts, as the C ABI passes them.
    double number() const { return m_number; }
    std::uint64_t entityBits() const { return m_entity; }
    static Value fromParts(int kind, double number, Vec3 vector, std::uint64_t entity, std::string text) {
        Value v;
        v.m_kind = static_cast<Kind>(kind);
        v.m_number = number;
        v.m_vector = vector;
        v.m_entity = entity;
        v.m_text = std::move(text);
        return v;
    }

private:
    Kind m_kind = Kind::Nil;
    double m_number = 0.0;
    Vec3 m_vector{};
    std::uint64_t m_entity = AYANA_NULL_ENTITY;
    std::string m_text;
};

namespace detail {
// The script whose code is running (set by ModuleMain.cpp around every call into a script); 0 outside one.
inline std::uint64_t currentScript = 0;
struct Callback {
    std::uint64_t owner = 0;
    std::function<void(const Value&)> fn;
};
// By the engine's id.
inline std::unordered_map<std::int64_t, Callback>& callbacks() {
    static std::unordered_map<std::int64_t, Callback> map;
    return map;
}
inline std::uint64_t owner(const char* what) {
    if (!currentScript) throw ScriptError(std::string(what) + ": only a script can do this (from its callbacks, or code they call)");
    return currentScript;
}
} // namespace detail

namespace timer {
// A timer from after() or every().
struct Handle {
    std::int64_t id = 0;
    bool cancel() const; // stops it; true if it was still waiting
};

inline Handle start(double seconds, bool repeat, std::function<void()> fn, const char* what) {
    if (!fn) throw ScriptError(std::string(what) + ": no function");
    const std::uint64_t owner = detail::owner(what);
    const std::int64_t id = detail::api->timer_start(detail::ctx, static_cast<std::int64_t>(owner), seconds, repeat, 0);
    detail::check();
    if (id) detail::callbacks()[id] = {owner, [f = std::move(fn)](const Value&) { f(); }};
    return {id};
}
// Calls `fn` once, `seconds` of game time from now (0: at the start of the next frame). Game time slows with
// game::set_time_scale and stops while paused. The timer belongs to this script and ends with it.
inline Handle after(double seconds, std::function<void()> fn) { return start(seconds, false, std::move(fn), "timer::after"); }
// Calls `fn` every `seconds` of game time, at most once a frame, until cancelled.
inline Handle every(double seconds, std::function<void()> fn) { return start(seconds, true, std::move(fn), "timer::every"); }
// Calls `fn` at the start of the update `count` frames from now (1: the next one), whatever the time scale.
inline Handle frames(std::int64_t count, std::function<void()> fn) {
    if (!fn) throw ScriptError("timer::frames: no function");
    const std::uint64_t owner = detail::owner("timer::frames");
    const std::int64_t id = detail::api->timer_frames(detail::ctx, static_cast<std::int64_t>(owner), count, 0);
    detail::check();
    if (id) detail::callbacks()[id] = {owner, [f = std::move(fn)](const Value&) { f(); }};
    return {id};
}
// Calls `fn` once `condition()` is true, checking at the start of each update: what Lua's wait_until and C#'s
// Wait.Until do (C++20 coroutines may come later). If it already is true, `fn` runs now.
inline void until(std::function<bool()> condition, std::function<void()> fn) {
    if (!condition || !fn) throw ScriptError("timer::until: no function");
    if (condition()) {
        fn();
        return;
    }
    frames(1, [c = std::move(condition), f = std::move(fn)]() mutable { until(std::move(c), std::move(f)); });
}
// Stops a timer. True if it was still waiting.
inline bool cancel(Handle timer) {
    if (!timer.id) return false;
    detail::callbacks().erase(timer.id);
    const bool r = detail::api->timer_cancel(detail::ctx, timer.id);
    detail::check();
    return r;
}
inline bool Handle::cancel() const { return timer::cancel(*this); }
} // namespace timer

// path::find (M3-G step 17, D-189): a way across a map's Tilemap around its solid tiles, as the cells' middles after
// the start's; empty when there's none. On the Internal path_find / path_point; the same as Lua's path.find and C#'s
// Pathfinding.Find.
namespace path {
inline std::vector<Vec3> find(const Entity& map, Vec3 from, Vec3 to, bool diagonal = true) {
    const std::int32_t n = detail::api->path_find(detail::ctx, map.bits, from, to, diagonal);
    detail::check();
    std::vector<Vec3> points;
    for (std::int32_t i = 1; i <= n; ++i) points.push_back(detail::api->path_point(detail::ctx, i));
    detail::check();
    return points;
}
} // namespace path

// tween::to (M3-G step 12, D-184): a field of an object goes to a value over game time, on the Internal
// tween_start; the rest of tween:: (stop, finish, running, stop_all) is generated. The same as Lua's tween.to and
// C#'s Tween.To.
//
//     tween::to(entity, "position", Vec3{4, 2, 0}, 0.5, {.ease = "out"});
//     tween::to(coin, "SpriteRenderer.color.a", 0.0f, 0.3, {.on_done = [coin] { coin.destroy(); }});
namespace tween {
struct Options {
    std::string ease = "linear"; // linear, in, out, in_out, back, bounce, elastic
    double delay = 0.0;
    int plays = 1;               // 0: forever
    bool yoyo = false;           // every other play backwards
    std::function<void()> on_done{};
};
// A tween from to().
struct Handle {
    std::int64_t id = 0;
    bool stop() const;   // where it is; true if it was still running
    bool finish() const; // jumps to the end and calls on_done now
    bool running() const;
};
namespace detail {
inline Handle start(const Entity& target, std::string_view field, bool isVector, double number, Vec3 vector, double seconds,
                    Options options) {
    const std::uint64_t owner = module::detail::owner("tween::to");
    const bool call = static_cast<bool>(options.on_done);
    const std::int64_t id = module::detail::api->tween_start(
        module::detail::ctx, static_cast<std::int64_t>(owner), target.bits, AyanaString{field.data(), field.size()}, isVector,
        number, vector, seconds, AyanaString{options.ease.data(), options.ease.size()}, options.delay, options.plays,
        options.yoyo, call ? 1 : 0);
    module::detail::check();
    if (id && call)
        module::detail::callbacks()[id] = {owner, [f = std::move(options.on_done)](const Value&) { f(); }};
    return {id};
}
} // namespace detail
// Moves a number field (or one part of a vector: "position.x", "SpriteRenderer.color.a") to `value` over `seconds`.
inline Handle to(const Entity& target, std::string_view field, float value, double seconds, Options options = {}) {
    return detail::start(target, field, false, value, Vec3{}, seconds, std::move(options));
}
// Moves a vector field ("position", "scale", "SpriteRenderer.color" keeps its alpha) to `value`.
inline Handle to(const Entity& target, std::string_view field, Vec3 value, double seconds, Options options = {}) {
    return detail::start(target, field, true, 0.0, value, seconds, std::move(options));
}
inline bool Handle::stop() const {
    module::detail::callbacks().erase(id);
    return id && tween::stop(id);
}
inline bool Handle::finish() const { return id && tween::finish(id); }
inline bool Handle::running() const { return id && tween::running(id); }
} // namespace tween

// Objects reused instead of made and destroyed (M3-G step 7, D-179): bullets, coins, effects. The same as Lua's
// pool.new and C#'s Pool. A released object is switched off; get() switches it back on (its scripts' onEnable runs
// again at the next frame, not onStart).
//
//     Pool bullets{"Prefabs/Bullet.prefab"};
//     if (auto b = bullets.get(entity.position())) ...
//     bullets.release(*b);
class Pool {
public:
    explicit Pool(std::string prefabPath) : m_prefab(std::move(prefabPath)) {}
    explicit Pool(Entity templ) : m_template(templ) {}

    // A released object switched back on (moved to `at`), else a new one.
    std::optional<Entity> get(std::optional<Vec3> at = std::nullopt) {
        while (!m_free.empty()) {
            const Entity e = m_free.back();
            m_free.pop_back();
            if (!e.exists()) continue; // destroyed meanwhile (a scene load)
            if (at) e.set_position(*at);
            e.set_active(true);
            return e;
        }
        if (m_template) return scene::spawn(*m_template, at);
        return scene::instantiate(m_prefab, at);
    }
    // Switches the object off and keeps it for the next get().
    void release(Entity e) {
        if (!e.exists()) return;
        for (const Entity& f : m_free)
            if (f.bits == e.bits) return; // already released
        e.set_active(false);
        m_free.push_back(e);
    }
    // How many released objects wait for get().
    int available() const {
        int n = 0;
        for (const Entity& e : m_free) n += e.exists() ? 1 : 0;
        return n;
    }

private:
    std::string m_prefab;
    std::optional<Entity> m_template;
    std::vector<Entity> m_free;
};

namespace events {
// An event handler from on().
struct Subscription {
    std::int64_t id = 0;
    bool off() const; // stops it; true if it was still on
};

// Calls `fn(value)` whenever `name` is emitted (by a script of any language), until off(). The handler belongs to
// this script and ends with it.
inline Subscription on(std::string_view name, std::function<void(const Value&)> fn) {
    if (!fn) throw ScriptError("events::on: no function");
    const std::uint64_t owner = detail::owner("events::on");
    const std::int64_t id = detail::api->events_on(detail::ctx, static_cast<std::int64_t>(owner),
                                                   AyanaString{name.data(), name.size()}, 0);
    detail::check();
    if (id) detail::callbacks()[id] = {owner, std::move(fn)};
    return {id};
}
inline Subscription on(std::string_view name, std::function<void()> fn) {
    if (!fn) throw ScriptError("events::on: no function");
    return on(name, std::function<void(const Value&)>([f = std::move(fn)](const Value&) { f(); }));
}
// Stops a handler. True if it was still on.
inline bool off(Subscription handler) {
    if (!handler.id) return false;
    detail::callbacks().erase(handler.id);
    const bool r = detail::api->events_off(detail::ctx, handler.id);
    detail::check();
    return r;
}
inline bool Subscription::off() const { return events::off(*this); }
// Calls every handler of `name` now, in the order they were added, in every language. How many ran.
inline int emit(std::string_view name, const Value& value = {}) {
    const std::string& text = value.as_string();
    const int ran = detail::api->events_emit(detail::ctx, AyanaString{name.data(), name.size()},
                                             static_cast<std::int32_t>(value.kind()), value.number(), value.as_vector(),
                                             value.entityBits(), AyanaString{text.data(), text.size()});
    detail::check();
    return ran;
}
} // namespace events

// save::set / save::get (M3-G step 8, D-180): any Value, on the Internal save_* functions; the rest of save::
// (has, remove, flush, write, read, remove_file) is generated. The same as Lua's save.set / get and C#'s Save.
namespace save {
// Saves a bool, number, string or vector under `key` (nil removes it); written by flush() and when the game stops.
inline void set(std::string_view key, const Value& value) {
    const std::string& text = value.as_string();
    detail::api->save_set(detail::ctx, AyanaString{key.data(), key.size()}, static_cast<std::int32_t>(value.kind()),
                          value.number(), value.as_vector(), AyanaString{text.data(), text.size()});
    detail::check();
}
// The value saved under `key`, or `fallback` (nil) if there's none.
inline Value get(std::string_view key, const Value& fallback = {}) {
    const AyanaString k{key.data(), key.size()};
    const std::int32_t kind = detail::api->save_kind(detail::ctx, k);
    detail::check();
    if (kind == 0) return fallback;
    const double number = detail::api->save_number(detail::ctx, k);
    const Vec3 vector = detail::api->save_vector(detail::ctx, k);
    const AyanaString text = detail::api->save_text(detail::ctx, k);
    detail::check();
    return Value::fromParts(kind, number, vector, 0, std::string(text.data, text.size));
}
} // namespace save

// net::set, get, send, send_to, send_all, set_input and input (D-401): any Value, on the Internal net_put and net_take; the rest of net::
// (host, join, is_host, player, mine, ...) is generated. The same as Lua's net.set and C#'s Net.Set.
namespace net {
namespace detail_net {
inline void put(std::int32_t what, std::uint64_t entity, std::int32_t player, std::string_view name, const Value& value) {
    const std::string& text = value.as_string();
    detail::api->net_put(detail::ctx, what, static_cast<std::int64_t>(entity), player, AyanaString{name.data(), name.size()},
                         static_cast<std::int32_t>(value.kind()), value.number(), value.as_vector(), static_cast<std::int64_t>(value.entityBits()),
                         AyanaString{text.data(), text.size()});
    detail::check();
}
inline Value take(std::int32_t what, std::uint64_t entity, std::string_view name, const Value& fallback) {
    const std::int32_t kind = detail::api->net_take(detail::ctx, what, static_cast<std::int64_t>(entity), AyanaString{name.data(), name.size()});
    detail::check();
    if (kind == 0) return fallback;
    const double number = detail::api->net_taken_number(detail::ctx);
    const Vec3 vector = detail::api->net_taken_vector(detail::ctx);
    const AyanaString text = detail::api->net_taken_text(detail::ctx);
    return Value::fromParts(kind, number, vector, 0, std::string(text.data, text.size));
}
} // namespace detail_net
// Gives a value to an object with a Network Object, which every player sees. The host's does; elsewhere nothing happens. nil takes it away.
inline void set(const Entity& entity, std::string_view name, const Value& value) { detail_net::put(0, entity.bits, 0, name, value); }
// An object's shared value, or `fallback` (nil) if there's none.
inline Value get(const Entity& entity, std::string_view name, const Value& fallback = {}) { return detail_net::take(0, entity.bits, name, fallback); }
// Tells the host something. There, events::on("net:" + name, ...) hears it, and net::sender() is who said it.
inline void send(std::string_view name, const Value& value = {}) { detail_net::put(1, 0, 0, name, value); }
// Tells one player something. Only the host can.
inline void send_to(int player, std::string_view name, const Value& value = {}) { detail_net::put(2, 0, player, name, value); }
// Tells everyone something, the host too. Only the host can.
inline void send_all(std::string_view name, const Value& value = {}) { detail_net::put(3, 0, 0, name, value); }
// Gives the host more of this player's input than keys and actions: where they look, say. Read it with input().
inline void set_input(std::string_view name, const Value& value) { detail_net::put(4, 0, 0, name, value); }
// What the player whose object it is gave with set_input, the same at the host as for the player, or `fallback`.
inline Value input(const Entity& entity, std::string_view name, const Value& fallback = {}) { return detail_net::take(4, entity.bits, name, fallback); }
} // namespace net

// ai::set and get (D-411): any Value of an object's Behavior Tree, on the Internal ai_put and ai_take; the rest of ai:: (step, finish,
// restart, stop) is generated. The same as Lua's ai.set and C#'s Ai.Set.
namespace ai {
// Changes one of the values of the object's Behavior Tree.
inline void set(const Entity& entity, std::string_view name, const Value& value) {
    const std::string& text = value.as_string();
    detail::api->ai_put(detail::ctx, static_cast<std::int64_t>(entity.bits), AyanaString{name.data(), name.size()}, static_cast<std::int32_t>(value.kind()),
                        value.number(), value.as_vector(), static_cast<std::int64_t>(value.entityBits()), AyanaString{text.data(), text.size()});
    detail::check();
}
// One of the values of the object's Behavior Tree. nil: none, or an object that's gone.
inline Value get(const Entity& entity, std::string_view name) {
    const std::int32_t kind = detail::api->ai_take(detail::ctx, static_cast<std::int64_t>(entity.bits), AyanaString{name.data(), name.size()});
    detail::check();
    if (kind == 0) return {};
    const double number = detail::api->net_taken_number(detail::ctx);
    const Vec3 vector = detail::api->net_taken_vector(detail::ctx);
    const std::int64_t object = detail::api->ai_taken_entity(detail::ctx);
    const AyanaString text = detail::api->net_taken_text(detail::ctx);
    return Value::fromParts(kind, number, vector, static_cast<std::uint64_t>(object), std::string(text.data, text.size));
}
} // namespace ai

// What the copy of a script that runs while its Flow graph is watched calls (TODO 8.7, D-429). Not for scripts of one's own.
namespace flow {
// The script came to this node.
inline void at(const Entity& entity, std::string_view graph, int node) {
    detail::api->flow_at(detail::ctx, static_cast<std::int64_t>(entity.bits), AyanaString{graph.data(), graph.size()}, node);
}
// What a node gave, which it gives back.
template <typename T>
T value(const Entity& entity, std::string_view graph, int node, std::string_view output, T given) {
    Value v;
    if constexpr (std::is_constructible_v<Value, const T&>) v = Value(given);
    else if constexpr (std::is_arithmetic_v<T>) v = Value(static_cast<double>(given));
    else if constexpr (requires { given.w; }) v = Value(std::format("{:.3g}, {:.3g}, {:.3g}, {:.3g}", given.x, given.y, given.z, given.w));
    else if constexpr (requires { given.x; given.y; }) v = Value(Vec3{given.x, given.y, 0.0f});
    else if constexpr (requires { given.size(); }) v = Value(std::format("{} objects", given.size()));
    const std::string& text = v.as_string();
    detail::api->flow_value(detail::ctx, static_cast<std::int64_t>(entity.bits), AyanaString{graph.data(), graph.size()}, node, AyanaString{output.data(), output.size()},
                            static_cast<std::int32_t>(v.kind()), v.number(), v.as_vector(), static_cast<std::int64_t>(v.entityBits()), AyanaString{text.data(), text.size()});
    return given;
}
} // namespace flow

} // namespace ayana::module

// Registers a behaviour class and its script properties (AYANA_PROPERTY), once, at namespace scope.
#define AYANA_BEHAVIOUR(Type, ...)                                                                                 \
    static const ::ayana::module::Registration<Type> ayana_registration_##Type { #Type, __VA_ARGS__ } /* a braced list may end in a comma */
#define AYANA_PROPERTY(Type, member) ::ayana::module::Property(#member, &Type::member)
// A number with a range: the Inspector shows a slider from `min` to `max` (whole numbers for an int). It doesn't limit
// what code sets.
#define AYANA_PROPERTY_RANGE(Type, member, min, max)                                                               \
    ::ayana::module::rangedPropertyOf(::ayana::module::Property(#member, &Type::member), min, max,                 \
                                      std::is_integral_v<decltype(Type::member)> ? 1.0 : 0.0)
// A method game UI can call by name (a button's On Click): void Type::method() or void Type::method(Entity).
#define AYANA_METHOD(Type, method) ::ayana::module::Method(#method, &Type::method)
// A field kept across hot reloads but not shown in the Inspector.
#define AYANA_STATE(Type, member) ::ayana::module::statePropertyOf(::ayana::module::Property(#member, &Type::member))

namespace ayana::module {
inline Property rangedPropertyOf(Property p, double min, double max, double step) {
    p.min = min;
    p.max = max;
    p.step = step;
    return p;
}
inline Property statePropertyOf(Property p) {
    p.inspector = false;
    return p;
}
} // namespace ayana::module
