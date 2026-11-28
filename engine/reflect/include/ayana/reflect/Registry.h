#pragma once

#include <ayana/ecs/World.h>
#include <ayana/reflect/Type.h>

#include <concepts>
#include <initializer_list>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ayana::reflect {

namespace detail {
template <class M>
struct MemberTraits;
template <class C, class F>
struct MemberTraits<F C::*> {
    using Class = C;
    using Field = F;
};
} // namespace detail

// All reflected types. The generated register_<module>() functions fill it
// (see tools/reflect/ayana_reflect.py); the serializer, the Inspector and the
// scripting bindings read it. Pointers it hands out stay valid for its lifetime.
class Registry {
public:
    Registry() = default;
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    // ---- Lookup ----

    const TypeInfo* find(TypeId id) const;
    // By short name ("TestBody") or qualified name ("ayana::test::TestBody").
    const TypeInfo* find(std::string_view name) const;
    // Without this, a string literal would pick find(TypeId) (const char* -> const void*).
    const TypeInfo* find(const char* name) const { return find(std::string_view(name)); }
    template <class T>
    const TypeInfo* get() const {
        return find(typeId<T>());
    }

    const EnumInfo* findEnum(TypeId id) const;
    const EnumInfo* findEnum(std::string_view name) const;
    const EnumInfo* findEnum(const char* name) const { return findEnum(std::string_view(name)); }
    template <class E>
    const EnumInfo* getEnum() const {
        return findEnum(typeId<E>());
    }

    // Registration order.
    const std::vector<std::unique_ptr<TypeInfo>>& types() const { return m_types; }
    const std::vector<std::unique_ptr<EnumInfo>>& enums() const { return m_enums; }
    std::vector<const TypeInfo*> components() const;

    // Problems a build can't catch: fields whose struct/enum type was never
    // registered, and short names used twice. Empty when everything is fine.
    std::vector<std::string> validate() const;

    // ---- Registration (called by generated code) ----

    // Returns false if the module was registered already.
    bool beginModule(std::string_view module) { return m_modules.emplace(module).second; }

    template <class T>
    TypeInfo& addStruct(std::string_view name, std::string_view qualifiedName, std::string_view displayName,
                        std::initializer_list<Attribute> attributes, bool isComponent) {
        static_assert(std::is_default_constructible_v<T> && std::is_copy_assignable_v<T>,
                      "reflected structs must be default-constructible and copyable");
        auto info = std::make_unique<TypeInfo>();
        info->id = typeId<T>();
        info->name = name;
        info->qualifiedName = qualifiedName;
        info->displayName = displayName;
        info->size = sizeof(T);
        info->align = alignof(T);
        info->attributes = Attributes(attributes);
        info->construct = [](void* memory) { ::new (memory) T(); };
        info->destruct = [](void* object) { static_cast<T*>(object)->~T(); };
        info->copy = [](void* dst, const void* src) { *static_cast<T*>(dst) = *static_cast<const T*>(src); };
        if constexpr (std::equality_comparable<T>)
            info->equal = [](const void* a, const void* b) { return *static_cast<const T*>(a) == *static_cast<const T*>(b); };
        if (isComponent) {
            if constexpr (ecs::Component<T>) {
                ComponentOps ops;
                ops.has = [](const ecs::World& w, ecs::Entity e) { return w.has<T>(e); };
                ops.get = [](ecs::World& w, ecs::Entity e) -> void* { return w.tryGet<T>(e); };
                ops.add = [](ecs::World& w, ecs::Entity e) -> void* { return &w.add<T>(e); };
                ops.remove = [](ecs::World& w, ecs::Entity e) { return w.remove<T>(e); };
                info->component = ops;
            }
        }
        return insert(std::move(info));
    }

    template <auto Member>
    void addField(TypeInfo& type, std::string_view name, std::string_view displayName,
                  std::initializer_list<Attribute> attributes) {
        using Traits = detail::MemberTraits<decltype(Member)>;
        using Class = typename Traits::Class;
        using Field = typename Traits::Field;
        AYANA_VERIFY(type.id == typeId<Class>(), "addField(): member of another type");
        FieldInfo f;
        f.name = name;
        f.displayName = displayName;
        f.type = &describe<Field>();
        f.access = [](void* object) -> void* { return &(static_cast<Class*>(object)->*Member); };
        f.attributes = Attributes(attributes);
        type.fields.push_back(std::move(f));
    }

    template <class E>
    EnumInfo& addEnum(std::string_view name, std::string_view qualifiedName,
                      std::initializer_list<Attribute> attributes,
                      std::initializer_list<std::pair<std::string_view, E>> values) {
        static_assert(std::is_enum_v<E>);
        auto info = std::make_unique<EnumInfo>();
        info->id = typeId<E>();
        info->name = name;
        info->qualifiedName = qualifiedName;
        info->attributes = Attributes(attributes);
        info->size = static_cast<u8>(sizeof(E));
        info->isSigned = std::is_signed_v<std::underlying_type_t<E>>;
        for (const auto& [n, v] : values) {
            info->values.emplace_back(n, static_cast<i64>(static_cast<std::underlying_type_t<E>>(v)));
        }
        return insertEnum(std::move(info));
    }

private:
    TypeInfo& insert(std::unique_ptr<TypeInfo> info);
    EnumInfo& insertEnum(std::unique_ptr<EnumInfo> info);

    std::vector<std::unique_ptr<TypeInfo>> m_types;
    std::vector<std::unique_ptr<EnumInfo>> m_enums;
    std::unordered_map<TypeId, TypeInfo*> m_typeById;
    std::unordered_map<std::string_view, TypeInfo*> m_typeByName;
    std::unordered_map<TypeId, EnumInfo*> m_enumById;
    std::unordered_map<std::string_view, EnumInfo*> m_enumByName;
    std::unordered_set<std::string> m_modules;
};

// The engine-wide registry.
Registry& registry();

} // namespace ayana::reflect
