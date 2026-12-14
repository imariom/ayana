#include "ValueJson.h"

#include <ayana/reflect/Registry.h>

#include <cmath>
#include <format>
#include <limits>

namespace ayana::editor::assist {

namespace {

// Fields an agent never sees or sets: internal (Hidden) and runtime state (Transient).
bool skipped(const reflect::FieldInfo& f) { return f.attributes.flag("Hidden") || f.attributes.flag("Transient"); }

template <usize N>
Json floats(const float* v) {
    Json a = Json::array();
    for (usize i = 0; i < N; ++i) a.push_back(v[i]);
    return a;
}

template <usize N>
bool readFloats(const Json& j, float* out, std::string& error) {
    if (!j.is_array() || j.size() != N) {
        error = std::format("expected an array of {} numbers", N);
        return false;
    }
    for (usize i = 0; i < N; ++i) {
        if (!j[i].is_number()) {
            error = std::format("expected an array of {} numbers", N);
            return false;
        }
        const double d = j[i].get<double>();
        if (!std::isfinite(d)) {
            error = "numbers must be finite";
            return false;
        }
        out[i] = static_cast<float>(d);
    }
    return true;
}

// The range an integer of this size and sign holds.
std::pair<i64, i64> intRange(const reflect::TypeDesc& t) {
    if (t.size >= 8) return {t.isSigned ? std::numeric_limits<i64>::min() : 0, std::numeric_limits<i64>::max()};
    const int bits = t.size * 8;
    if (t.isSigned) return {-(i64{1} << (bits - 1)), (i64{1} << (bits - 1)) - 1};
    return {0, (i64{1} << bits) - 1};
}

} // namespace

Json valueToJson(const reflect::TypeDesc& type, const void* value, const scene::Scene& scene) {
    using reflect::Kind;
    switch (type.kind) {
    case Kind::Bool: return *static_cast<const bool*>(value);
    case Kind::Int: return reflect::readInt(type, value);
    case Kind::Float: return reflect::readFloat(type, value);
    case Kind::String: return *static_cast<const std::string*>(value);
    case Kind::Vec2: return floats<2>(&static_cast<const math::vec2*>(value)->x);
    case Kind::Vec3: return floats<3>(&static_cast<const math::vec3*>(value)->x);
    case Kind::Vec4: return floats<4>(&static_cast<const math::vec4*>(value)->x);
    case Kind::Quat: return floats<4>(&static_cast<const math::quat*>(value)->x);
    case Kind::Guid: {
        const Guid& g = *static_cast<const Guid*>(value);
        return g ? Json(g.toString()) : Json(nullptr);
    }
    case Kind::Entity: {
        const ecs::Entity e = *static_cast<const ecs::Entity*>(value);
        return scene.exists(e) ? Json(scene.guid(e).toString()) : Json(nullptr);
    }
    case Kind::Enum: {
        const i64 v = reflect::readInt(type, value);
        if (const reflect::EnumInfo* info = reflect::registry().findEnum(type.type))
            if (const std::string_view name = info->nameOf(v); !name.empty()) return std::string(name);
        return v;
    }
    case Kind::Struct: {
        const reflect::TypeInfo* info = reflect::registry().find(type.type);
        return info ? componentToJson(*info, value, scene) : Json::object();
    }
    case Kind::Vector: {
        Json a = Json::array();
        const usize n = type.vector.size(value);
        for (usize i = 0; i < n; ++i)
            a.push_back(valueToJson(*type.element, type.vector.at(const_cast<void*>(value), i), scene));
        return a;
    }
    }
    return nullptr;
}

Json componentToJson(const reflect::TypeInfo& type, const void* component, const scene::Scene& scene) {
    Json o = Json::object();
    for (const reflect::FieldInfo& f : type.fields)
        if (!skipped(f)) o[std::string(f.name)] = valueToJson(*f.type, f.get(component), scene);
    return o;
}

bool valueFromJson(const reflect::TypeDesc& type, void* value, const Json& j, const EntityResolver& resolve,
                   std::string& error) {
    using reflect::Kind;
    switch (type.kind) {
    case Kind::Bool:
        if (!j.is_boolean()) return error = "expected true or false", false;
        *static_cast<bool*>(value) = j.get<bool>();
        return true;
    case Kind::Int: {
        if (!j.is_number_integer() && !(j.is_number_float() && std::trunc(j.get<double>()) == j.get<double>()))
            return error = "expected a whole number", false;
        const double d = j.get<double>();
        const auto [lo, hi] = intRange(type);
        if (d < static_cast<double>(lo) || d > static_cast<double>(hi))
            return error = std::format("expected a whole number from {} to {}", lo, hi), false;
        reflect::writeInt(type, value, j.is_number_float() ? static_cast<i64>(d) : j.get<i64>());
        return true;
    }
    case Kind::Float: {
        if (!j.is_number()) return error = "expected a number", false;
        const double d = j.get<double>();
        if (!std::isfinite(d)) return error = "numbers must be finite", false;
        reflect::writeFloat(type, value, d);
        return true;
    }
    case Kind::String:
        if (!j.is_string()) return error = "expected a string", false;
        *static_cast<std::string*>(value) = j.get<std::string>();
        return true;
    case Kind::Vec2: return readFloats<2>(j, &static_cast<math::vec2*>(value)->x, error);
    case Kind::Vec3: return readFloats<3>(j, &static_cast<math::vec3*>(value)->x, error);
    case Kind::Vec4: return readFloats<4>(j, &static_cast<math::vec4*>(value)->x, error);
    case Kind::Quat: return readFloats<4>(j, &static_cast<math::quat*>(value)->x, error);
    case Kind::Guid: {
        if (j.is_null()) return *static_cast<Guid*>(value) = Guid{}, true;
        const std::optional<Guid> g = j.is_string() ? Guid::parse(j.get<std::string>()) : std::nullopt;
        if (!g) return error = "expected a Guid (32 hex digits) or null", false;
        *static_cast<Guid*>(value) = *g;
        return true;
    }
    case Kind::Entity: {
        if (j.is_null()) return *static_cast<ecs::Entity*>(value) = scene::kNoEntity, true;
        if (!j.is_string()) return error = "expected an object's Guid, \"$name\" or null", false;
        const scene::EntityId e = resolve(j.get<std::string>(), error);
        if (e == scene::kNoEntity) return false;
        *static_cast<ecs::Entity*>(value) = e;
        return true;
    }
    case Kind::Enum: {
        const reflect::EnumInfo* info = reflect::registry().findEnum(type.type);
        if (!info) return error = "unknown enum", false;
        std::optional<i64> v;
        if (j.is_string()) v = info->valueOf(j.get<std::string>());
        if (!v) {
            std::string names;
            for (const auto& [name, _] : info->values) names += (names.empty() ? "" : ", ") + std::string(name);
            return error = "expected one of: " + names, false;
        }
        reflect::writeInt(type, value, *v);
        return true;
    }
    case Kind::Struct: {
        const reflect::TypeInfo* info = reflect::registry().find(type.type);
        if (!info) return error = "unknown struct", false;
        return fieldsFromJson(*info, value, j, resolve, error);
    }
    case Kind::Vector: {
        if (!j.is_array()) return error = "expected an array", false;
        type.vector.resize(value, j.size());
        for (usize i = 0; i < j.size(); ++i) {
            std::string inner;
            if (!valueFromJson(*type.element, type.vector.at(value, i), j[i], resolve, inner))
                return error = std::format("[{}]: {}", i, inner), false;
        }
        return true;
    }
    }
    return error = "unsupported value", false;
}

bool fieldsFromJson(const reflect::TypeInfo& type, void* object, const Json& fields, const EntityResolver& resolve,
                    std::string& error) {
    if (!fields.is_object()) return error = "expected an object of fields", false;
    for (const auto& [name, j] : fields.items()) {
        const reflect::FieldInfo* f = type.field(name);
        if (!f || skipped(*f)) {
            std::string known;
            for (const reflect::FieldInfo& k : type.fields)
                if (!skipped(k)) known += (known.empty() ? "" : ", ") + std::string(k.name);
            return error = std::format("{} has no field '{}' (fields: {})", type.name, name, known), false;
        }
        std::string inner;
        if (!valueFromJson(*f->type, f->get(object), j, resolve, inner)) return error = name + ": " + inner, false;
        // The Inspector's limits hold for agents too.
        if (f->type->kind == reflect::Kind::Int || f->type->kind == reflect::Kind::Float) {
            const double v = f->type->kind == reflect::Kind::Int ? static_cast<double>(reflect::readInt(*f->type, f->get(object)))
                                                                 : reflect::readFloat(*f->type, f->get(object));
            const std::optional<double> lo = f->attributes.number("Min"), hi = f->attributes.number("Max");
            if ((lo && v < *lo) || (hi && v > *hi))
                return error = std::format("{}: {} is outside {} to {}", name, v, lo ? std::format("{}", *lo) : "-inf",
                                           hi ? std::format("{}", *hi) : "inf"),
                       false;
        }
    }
    return true;
}

Json schemaOf(const reflect::TypeDesc& type) {
    using reflect::Kind;
    auto numbers = [](int n) {
        return Json{{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", n}, {"maxItems", n}};
    };
    switch (type.kind) {
    case Kind::Bool: return {{"type", "boolean"}};
    case Kind::Int: return {{"type", "integer"}};
    case Kind::Float: return {{"type", "number"}};
    case Kind::String: return {{"type", "string"}};
    case Kind::Vec2: return numbers(2);
    case Kind::Vec3: return numbers(3);
    case Kind::Vec4:
    case Kind::Quat: return numbers(4);
    case Kind::Guid: return {{"type", {"string", "null"}}, {"description", "a Guid (32 hex digits)"}};
    case Kind::Entity: return {{"type", {"string", "null"}}, {"description", "an object's Guid, or \"$name\""}};
    case Kind::Enum: {
        Json values = Json::array();
        if (const reflect::EnumInfo* info = reflect::registry().findEnum(type.type))
            for (const auto& [name, _] : info->values) values.push_back(std::string(name));
        return {{"type", "string"}, {"enum", values}};
    }
    case Kind::Struct: {
        const reflect::TypeInfo* info = reflect::registry().find(type.type);
        return info ? schemaOf(*info) : Json{{"type", "object"}};
    }
    case Kind::Vector: return {{"type", "array"}, {"items", schemaOf(*type.element)}};
    }
    return Json::object();
}

Json schemaOf(const reflect::TypeInfo& type) {
    Json props = Json::object();
    for (const reflect::FieldInfo& f : type.fields) {
        if (skipped(f)) continue;
        Json s = schemaOf(*f.type);
        if (const std::string_view tip = f.attributes.text("Tooltip"); !tip.empty()) s["description"] = std::string(tip);
        if (const std::optional<double> lo = f.attributes.number("Min")) s["minimum"] = *lo;
        if (const std::optional<double> hi = f.attributes.number("Max")) s["maximum"] = *hi;
        props[std::string(f.name)] = std::move(s);
    }
    return {{"type", "object"}, {"properties", props}, {"additionalProperties", false}};
}

} // namespace ayana::editor::assist
