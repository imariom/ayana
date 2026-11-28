#include <ayana/reflect/Registry.h>

#include <cstdlib>
#include <cstring>
#include <format>

namespace ayana::reflect {

const char* kindName(Kind kind) {
    switch (kind) {
    case Kind::Bool: return "bool";
    case Kind::Int: return "int";
    case Kind::Float: return "float";
    case Kind::String: return "string";
    case Kind::Vec2: return "vec2";
    case Kind::Vec3: return "vec3";
    case Kind::Vec4: return "vec4";
    case Kind::Quat: return "quat";
    case Kind::Guid: return "guid";
    case Kind::Entity: return "entity";
    case Kind::Enum: return "enum";
    case Kind::Struct: return "struct";
    case Kind::Vector: return "vector";
    }
    return "?";
}

std::optional<double> Attributes::number(std::string_view key) const {
    const Attribute* a = find(key);
    if (!a || a->value.empty()) return std::nullopt;
    std::string text(a->value);
    while (!text.empty() && (text.back() == 'f' || text.back() == 'F')) text.pop_back();
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0') return std::nullopt;
    return v;
}

const FieldInfo* TypeInfo::field(std::string_view fieldName) const {
    for (const FieldInfo& f : fields) {
        if (f.name == fieldName) return &f;
    }
    return nullptr;
}

std::string_view EnumInfo::nameOf(i64 value) const {
    for (const auto& [n, v] : values) {
        if (v == value) return n;
    }
    return {};
}

std::optional<i64> EnumInfo::valueOf(std::string_view valueName) const {
    for (const auto& [n, v] : values) {
        if (n == valueName) return v;
    }
    return std::nullopt;
}

// ---- Generic values ----

i64 readInt(const TypeDesc& type, const void* value) {
    AYANA_ASSERT(type.kind == Kind::Int || type.kind == Kind::Enum || type.kind == Kind::Bool, "not an integer");
    if (type.kind == Kind::Bool) return *static_cast<const bool*>(value) ? 1 : 0;
    switch (type.size) {
    case 1: {
        u8 v;
        std::memcpy(&v, value, 1);
        return type.isSigned ? static_cast<i64>(static_cast<i8>(v)) : static_cast<i64>(v);
    }
    case 2: {
        u16 v;
        std::memcpy(&v, value, 2);
        return type.isSigned ? static_cast<i64>(static_cast<i16>(v)) : static_cast<i64>(v);
    }
    case 4: {
        u32 v;
        std::memcpy(&v, value, 4);
        return type.isSigned ? static_cast<i64>(static_cast<i32>(v)) : static_cast<i64>(v);
    }
    case 8: {
        i64 v;
        std::memcpy(&v, value, 8);
        return v;
    }
    default: AYANA_UNREACHABLE();
    }
}

void writeInt(const TypeDesc& type, void* value, i64 v) {
    AYANA_ASSERT(type.kind == Kind::Int || type.kind == Kind::Enum || type.kind == Kind::Bool, "not an integer");
    if (type.kind == Kind::Bool) {
        *static_cast<bool*>(value) = v != 0;
        return;
    }
    switch (type.size) {
    case 1: {
        const u8 x = static_cast<u8>(v);
        std::memcpy(value, &x, 1);
        return;
    }
    case 2: {
        const u16 x = static_cast<u16>(v);
        std::memcpy(value, &x, 2);
        return;
    }
    case 4: {
        const u32 x = static_cast<u32>(v);
        std::memcpy(value, &x, 4);
        return;
    }
    case 8: std::memcpy(value, &v, 8); return;
    default: AYANA_UNREACHABLE();
    }
}

double readFloat(const TypeDesc& type, const void* value) {
    AYANA_ASSERT(type.kind == Kind::Float, "not a float");
    return type.size == 4 ? static_cast<double>(*static_cast<const float*>(value)) : *static_cast<const double*>(value);
}

void writeFloat(const TypeDesc& type, void* value, double v) {
    AYANA_ASSERT(type.kind == Kind::Float, "not a float");
    if (type.size == 4) *static_cast<float*>(value) = static_cast<float>(v);
    else *static_cast<double*>(value) = v;
}

// ---- Comparing ----

bool objectsEqual(const TypeInfo& type, const void* a, const void* b) {
    if (type.equal) return type.equal(a, b);
    for (const FieldInfo& f : type.fields)
        if (!valuesEqual(*f.type, f.get(a), f.get(b))) return false;
    return true;
}

bool valuesEqual(const TypeDesc& t, const void* a, const void* b) {
    switch (t.kind) {
    case Kind::Bool:
    case Kind::Int:
    case Kind::Enum: return readInt(t, a) == readInt(t, b);
    case Kind::Float: return readFloat(t, a) == readFloat(t, b);
    case Kind::String: return *static_cast<const std::string*>(a) == *static_cast<const std::string*>(b);
    case Kind::Vec2: return std::memcmp(a, b, sizeof(math::vec2)) == 0;
    case Kind::Vec3: return std::memcmp(a, b, sizeof(math::vec3)) == 0;
    case Kind::Vec4: return std::memcmp(a, b, sizeof(math::vec4)) == 0;
    case Kind::Quat: return std::memcmp(a, b, sizeof(math::quat)) == 0;
    case Kind::Guid: return *static_cast<const Guid*>(a) == *static_cast<const Guid*>(b);
    case Kind::Entity: return *static_cast<const ecs::Entity*>(a) == *static_cast<const ecs::Entity*>(b);
    case Kind::Struct: {
        const TypeInfo* st = registry().find(t.type);
        return st && objectsEqual(*st, a, b);
    }
    case Kind::Vector: {
        const usize n = t.vector.size(a);
        if (n != t.vector.size(b)) return false;
        void* va = const_cast<void*>(a); // VectorOps::at isn't const; we only read
        void* vb = const_cast<void*>(b);
        for (usize i = 0; i < n; ++i)
            if (!valuesEqual(*t.element, t.vector.at(va, i), t.vector.at(vb, i))) return false;
        return true;
    }
    }
    return false;
}

void copyValue(const TypeDesc& t, void* dst, const void* src) {
    switch (t.kind) {
    case Kind::Bool:
    case Kind::Int:
    case Kind::Enum: writeInt(t, dst, readInt(t, src)); return;
    case Kind::Float: writeFloat(t, dst, readFloat(t, src)); return;
    case Kind::String: *static_cast<std::string*>(dst) = *static_cast<const std::string*>(src); return;
    case Kind::Vec2: std::memcpy(dst, src, sizeof(math::vec2)); return;
    case Kind::Vec3: std::memcpy(dst, src, sizeof(math::vec3)); return;
    case Kind::Vec4: std::memcpy(dst, src, sizeof(math::vec4)); return;
    case Kind::Quat: std::memcpy(dst, src, sizeof(math::quat)); return;
    case Kind::Guid: *static_cast<Guid*>(dst) = *static_cast<const Guid*>(src); return;
    case Kind::Entity: *static_cast<ecs::Entity*>(dst) = *static_cast<const ecs::Entity*>(src); return;
    case Kind::Struct:
        if (const TypeInfo* st = registry().find(t.type)) st->copy(dst, src);
        return;
    case Kind::Vector: {
        const usize n = t.vector.size(src);
        t.vector.resize(dst, n);
        void* s = const_cast<void*>(src); // VectorOps::at isn't const; we only read
        for (usize i = 0; i < n; ++i) copyValue(*t.element, t.vector.at(dst, i), t.vector.at(s, i));
        return;
    }
    }
}

// ---- Registry ----

TypeInfo& Registry::insert(std::unique_ptr<TypeInfo> info) {
    if (auto it = m_typeById.find(info->id); it != m_typeById.end()) return *it->second; // registered already
    TypeInfo* raw = info.get();
    m_types.push_back(std::move(info));
    m_typeById.emplace(raw->id, raw);
    m_typeByName.emplace(raw->name, raw); // a duplicate short name is reported by validate()
    m_typeByName.emplace(raw->qualifiedName, raw);
    return *raw;
}

EnumInfo& Registry::insertEnum(std::unique_ptr<EnumInfo> info) {
    if (auto it = m_enumById.find(info->id); it != m_enumById.end()) return *it->second;
    EnumInfo* raw = info.get();
    m_enums.push_back(std::move(info));
    m_enumById.emplace(raw->id, raw);
    m_enumByName.emplace(raw->name, raw);
    m_enumByName.emplace(raw->qualifiedName, raw);
    return *raw;
}

const TypeInfo* Registry::find(TypeId id) const {
    const auto it = m_typeById.find(id);
    return it == m_typeById.end() ? nullptr : it->second;
}

const TypeInfo* Registry::find(std::string_view name) const {
    const auto it = m_typeByName.find(name);
    return it == m_typeByName.end() ? nullptr : it->second;
}

const EnumInfo* Registry::findEnum(TypeId id) const {
    const auto it = m_enumById.find(id);
    return it == m_enumById.end() ? nullptr : it->second;
}

const EnumInfo* Registry::findEnum(std::string_view name) const {
    const auto it = m_enumByName.find(name);
    return it == m_enumByName.end() ? nullptr : it->second;
}

std::vector<const TypeInfo*> Registry::components() const {
    std::vector<const TypeInfo*> out;
    for (const auto& t : m_types) {
        if (t->isComponent()) out.push_back(t.get());
    }
    return out;
}

std::vector<std::string> Registry::validate() const {
    std::vector<std::string> problems;
    auto check = [&](const TypeInfo& owner, const FieldInfo& f, const TypeDesc* d) {
        while (d && d->kind == Kind::Vector) d = d->element;
        if (!d) return;
        if (d->kind == Kind::Struct && !find(d->type)) {
            problems.push_back(std::format("{}.{}: its struct type isn't reflected (add AYANA_STRUCT() to it, or "
                                           "AYANA_IGNORE() the member)",
                                           owner.name, f.name));
        } else if (d->kind == Kind::Enum && !findEnum(d->type)) {
            problems.push_back(std::format("{}.{}: its enum type isn't reflected (add AYANA_ENUM() to it, or "
                                           "AYANA_IGNORE() the member)",
                                           owner.name, f.name));
        }
    };
    std::unordered_map<std::string_view, int> names;
    for (const auto& t : m_types) {
        for (const FieldInfo& f : t->fields) check(*t, f, f.type);
        ++names[t->name];
    }
    for (const auto& e : m_enums) ++names[e->name];
    for (const auto& [n, count] : names) {
        if (count > 1) problems.push_back(std::format("the type name '{}' is used by {} reflected types", n, count));
    }
    return problems;
}

Registry& registry() {
    static Registry r;
    return r;
}

} // namespace ayana::reflect
