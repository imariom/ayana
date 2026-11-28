#pragma once

#include <ayana/core/Guid.h>
#include <ayana/core/Types.h>
#include <ayana/ecs/Entity.h>
#include <ayana/math/Math.h>

#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ayana::ecs {
class World;
}

namespace ayana::reflect {

// Identifies a C++ type at runtime (the address of a per-type variable). The
// variable is writable so linkers can't fold two of them together.
using TypeId = const void*;
template <class T>
TypeId typeId() {
    static char tag = 0;
    return &tag;
}

enum class Kind : u8 {
    Bool,
    Int,    // any integer type; see TypeDesc::size / isSigned
    Float,  // float or double; see TypeDesc::size
    String, // std::string
    Vec2,
    Vec3,
    Vec4,
    Quat,
    Guid,
    Entity, // ecs::Entity (saved as the entity's Guid)
    Enum,   // a reflected enum; TypeDesc::type
    Struct, // a reflected struct; TypeDesc::type
    Vector, // std::vector; TypeDesc::element
};
const char* kindName(Kind kind);

struct TypeDesc;

// Type-erased access to a std::vector field.
struct VectorOps {
    usize (*size)(const void* vec) = nullptr;
    void (*resize)(void* vec, usize n) = nullptr;
    void* (*at)(void* vec, usize i) = nullptr;
};

// What a field holds, worked out by the compiler from the member's type.
struct TypeDesc {
    Kind kind = Kind::Bool;
    u8 size = 0;                       // Int, Float, Enum: bytes
    bool isSigned = false;             // Int, Enum
    TypeId type = nullptr;             // Enum, Struct: look it up in the Registry
    const TypeDesc* element = nullptr; // Vector
    VectorOps vector{};                // Vector
};

template <class T>
const TypeDesc& describe();

namespace detail {

template <class T>
struct VectorTraits : std::false_type {};
template <class E, class A>
struct VectorTraits<std::vector<E, A>> : std::true_type {
    using Element = E;
};

template <class T>
TypeDesc makeDesc() {
    if constexpr (std::is_same_v<T, bool>) {
        return {Kind::Bool, 1};
    } else if constexpr (std::is_integral_v<T>) {
        return {Kind::Int, static_cast<u8>(sizeof(T)), std::is_signed_v<T>};
    } else if constexpr (std::is_floating_point_v<T>) {
        static_assert(sizeof(T) == 4 || sizeof(T) == 8, "reflection supports float and double");
        return {Kind::Float, static_cast<u8>(sizeof(T))};
    } else if constexpr (std::is_same_v<T, std::string>) {
        return {Kind::String};
    } else if constexpr (std::is_same_v<T, math::vec2>) {
        return {Kind::Vec2};
    } else if constexpr (std::is_same_v<T, math::vec3>) {
        return {Kind::Vec3};
    } else if constexpr (std::is_same_v<T, math::vec4>) {
        return {Kind::Vec4};
    } else if constexpr (std::is_same_v<T, math::quat>) {
        return {Kind::Quat};
    } else if constexpr (std::is_same_v<T, Guid>) {
        return {Kind::Guid};
    } else if constexpr (std::is_same_v<T, ecs::Entity>) {
        return {Kind::Entity};
    } else if constexpr (std::is_enum_v<T>) {
        using U = std::underlying_type_t<T>;
        return {Kind::Enum, static_cast<u8>(sizeof(T)), std::is_signed_v<U>, typeId<T>()};
    } else if constexpr (VectorTraits<T>::value) {
        using E = typename VectorTraits<T>::Element;
        static_assert(!std::is_same_v<E, bool>, "std::vector<bool> isn't supported by reflection");
        TypeDesc d{Kind::Vector};
        d.element = &describe<E>();
        d.vector.size = [](const void* v) -> usize { return static_cast<const T*>(v)->size(); };
        d.vector.resize = [](void* v, usize n) { static_cast<T*>(v)->resize(n); };
        d.vector.at = [](void* v, usize i) -> void* { return &(*static_cast<T*>(v))[i]; };
        return d;
    } else if constexpr (std::is_class_v<T> && std::is_default_constructible_v<T> &&
                         std::is_copy_assignable_v<T>) {
        // Must be an AYANA_STRUCT; Registry::validate() reports it otherwise.
        return {Kind::Struct, 0, false, typeId<T>()};
    } else {
        static_assert(sizeof(T) == 0, "unsupported member type for reflection (mark the member AYANA_IGNORE())");
        return {};
    }
}

} // namespace detail

template <class T>
const TypeDesc& describe() {
    static const TypeDesc desc = detail::makeDesc<T>();
    return desc;
}

// ---- Attributes ----

struct Attribute {
    std::string_view key;
    std::string_view value; // empty for flags
};

class Attributes {
public:
    Attributes() = default;
    explicit Attributes(std::vector<Attribute> list) : m_list(std::move(list)) {}

    bool has(std::string_view key) const { return find(key) != nullptr; }
    // Flags: present without a value, or "true".
    bool flag(std::string_view key) const {
        const Attribute* a = find(key);
        return a && (a->value.empty() || a->value == "true");
    }
    std::string_view text(std::string_view key) const {
        const Attribute* a = find(key);
        return a ? a->value : std::string_view{};
    }
    std::optional<double> number(std::string_view key) const;
    const std::vector<Attribute>& all() const { return m_list; }

private:
    const Attribute* find(std::string_view key) const {
        for (const Attribute& a : m_list) {
            if (a.key == key) return &a;
        }
        return nullptr;
    }
    std::vector<Attribute> m_list;
};

// ---- Fields, structs, enums ----

struct FieldInfo {
    std::string_view name;        // the C++ member name (used in files and scripts)
    std::string_view displayName; // for the Inspector
    const TypeDesc* type = nullptr;
    void* (*access)(void* object) = nullptr;
    Attributes attributes;

    void* get(void* object) const { return access(object); }
    const void* get(const void* object) const { return access(const_cast<void*>(object)); }
};

// Type-erased ECS operations for a component type.
struct ComponentOps {
    bool (*has)(const ecs::World&, ecs::Entity) = nullptr;
    void* (*get)(ecs::World&, ecs::Entity) = nullptr; // null if absent
    void* (*add)(ecs::World&, ecs::Entity) = nullptr; // default-constructed; the entity must not have one
    bool (*remove)(ecs::World&, ecs::Entity) = nullptr;
};

struct TypeInfo {
    TypeId id = nullptr;
    std::string_view name;          // short name: unique, used in files and scripts
    std::string_view qualifiedName; // C++ name without the leading ::
    std::string_view displayName;
    usize size = 0;
    usize align = 0;
    std::vector<FieldInfo> fields;
    Attributes attributes;
    std::optional<ComponentOps> component; // set for AYANA_COMPONENT types

    void (*construct)(void* memory) = nullptr; // default-construct in place
    void (*destruct)(void* object) = nullptr;
    void (*copy)(void* dst, const void* src) = nullptr; // copy-assign
    // The type's own operator== when it has one (it can see what reflection can't,
    // e.g. private members); otherwise null and objectsEqual() compares the fields.
    bool (*equal)(const void* a, const void* b) = nullptr;

    bool isComponent() const { return component.has_value(); }
    const FieldInfo* field(std::string_view fieldName) const;
};

struct EnumInfo {
    TypeId id = nullptr;
    std::string_view name;
    std::string_view qualifiedName;
    std::vector<std::pair<std::string_view, i64>> values; // declaration order
    Attributes attributes;
    u8 size = 0;
    bool isSigned = false;

    // Empty if the value has no name.
    std::string_view nameOf(i64 value) const;
    std::optional<i64> valueOf(std::string_view valueName) const;
};

// ---- Comparing values generically ----

// Field by field (recursing into structs and lists), or the type's operator==.
// Floats compare exactly: this answers "did anything change?".
bool valuesEqual(const TypeDesc& type, const void* a, const void* b);
bool objectsEqual(const TypeInfo& type, const void* a, const void* b);
// Assigns one value to another of the same type (structs and lists deeply).
void copyValue(const TypeDesc& type, void* dst, const void* src);

// ---- Reading and writing values generically ----

// Int, Enum (its underlying integer) and Bool.
i64 readInt(const TypeDesc& type, const void* value);
void writeInt(const TypeDesc& type, void* value, i64 v);
// Float (float or double).
double readFloat(const TypeDesc& type, const void* value);
void writeFloat(const TypeDesc& type, void* value, double v);

} // namespace ayana::reflect
