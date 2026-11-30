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
// engine::). A module links no engine library: it reaches the engine only through the C ABI table handed to it
// when it loads. An engine error inside a callback (a missing component, a destroyed object), or any C++
// exception, pauses that script and is reported in the Console.

#include <ayana/module/Api.g.h>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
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
};

// An engine error inside a module (thrown by the generated wrappers; see ModuleMain.cpp).
struct ScriptError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A script property: a member of a behaviour the Inspector shows and objects override.
struct Property {
    std::string name;
    const char* kind = "number"; // number, bool, string, vector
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
                std::sscanf(std::string(v).c_str(), "%f %f %f", &out.x, &out.y, &out.z);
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

} // namespace ayana::module

// Registers a behaviour class and its script properties (AYANA_PROPERTY), once, at namespace scope.
#define AYANA_BEHAVIOUR(Type, ...)                                                                                 \
    static const ::ayana::module::Registration<Type> ayana_registration_##Type { #Type, __VA_ARGS__ } /* a braced list may end in a comma */
#define AYANA_PROPERTY(Type, member) ::ayana::module::Property(#member, &Type::member)
// A method game UI can call by name (a button's On Click): void Type::method() or void Type::method(Entity).
#define AYANA_METHOD(Type, method) ::ayana::module::Method(#method, &Type::method)
// A field kept across hot reloads but not shown in the Inspector.
#define AYANA_STATE(Type, member) ::ayana::module::statePropertyOf(::ayana::module::Property(#member, &Type::member))

namespace ayana::module {
inline Property statePropertyOf(Property p) {
    p.inspector = false;
    return p;
}
} // namespace ayana::module
