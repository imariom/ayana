#include "ayana/multiplayer/Values.h"

#include "ayana/net/Session.h"

#include "ayana/reflect/Registry.h"
#include "ayana/scene/Components.h"

#include <algorithm>
#include <cmath>

namespace ayana::net {

using reflect::Kind;

namespace {

bool skipped(const reflect::FieldInfo& f) { return f.attributes.flag("Transient") || f.attributes.flag("ReadOnly"); }

template <class V, int N>
void writeReals(Writer& out, const void* value) {
    const auto* f = reinterpret_cast<const float*>(static_cast<const V*>(value));
    for (int i = 0; i < N; ++i) out.real(f[i]);
}
template <class V, int N>
bool readReals(Reader& in, void* value) {
    auto* f = reinterpret_cast<float*>(static_cast<V*>(value));
    for (int i = 0; i < N; ++i) {
        f[i] = in.real();
        if (!std::isfinite(f[i])) return false;
    }
    return in.ok();
}

// Small numbers of either sign in few bytes.
u64 folded(i64 v) { return (static_cast<u64>(v) << 1) ^ static_cast<u64>(v >> 63); }
i64 unfolded(u64 v) { return static_cast<i64>(v >> 1) ^ -static_cast<i64>(v & 1); }

bool fits(const reflect::TypeDesc& type, i64 v) {
    const int bits = type.size * 8;
    if (bits >= 64) return true;
    return type.isSigned ? v >= -(i64{1} << (bits - 1)) && v < (i64{1} << (bits - 1)) : v >= 0 && v < (i64{1} << bits);
}

} // namespace

bool safeAssetPath(std::string_view path) {
    return !path.starts_with('/') && path.find("..") == std::string_view::npos && path.find_first_of("\\:") == std::string_view::npos &&
           std::ranges::none_of(path, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
}

void writeValue(Writer& out, const scene::Scene& scene, const reflect::TypeDesc& type, const void* value) {
    switch (type.kind) {
    case Kind::Bool: out.number<u8>(*static_cast<const bool*>(value)); break;
    case Kind::Int:
    case Kind::Enum: out.count(folded(reflect::readInt(type, value))); break;
    case Kind::Float:
        if (type.size == 8) out.number(std::bit_cast<u64>(*static_cast<const double*>(value)));
        else out.real(*static_cast<const float*>(value));
        break;
    case Kind::String: out.text(*static_cast<const std::string*>(value)); break;
    case Kind::Vec2: writeReals<math::vec2, 2>(out, value); break;
    case Kind::Vec3: writeReals<math::vec3, 3>(out, value); break;
    case Kind::Vec4: writeReals<math::vec4, 4>(out, value); break;
    case Kind::Quat: writeReals<math::quat, 4>(out, value); break;
    case Kind::Guid:
    case Kind::Entity: {
        const Guid g = type.kind == Kind::Guid ? *static_cast<const Guid*>(value)
                       : scene.exists(*static_cast<const ecs::Entity*>(value)) ? scene.guid(*static_cast<const ecs::Entity*>(value))
                                                                               : Guid{};
        out.number(g.hi);
        out.number(g.lo);
        break;
    }
    case Kind::Struct:
        if (const reflect::TypeInfo* info = reflect::registry().find(type.type))
            for (const reflect::FieldInfo& f : info->fields) writeValue(out, scene, *f.type, f.get(value));
        break;
    case Kind::Vector: {
        const usize n = type.vector.size(value);
        out.count(n);
        for (usize i = 0; i < n; ++i) writeValue(out, scene, *type.element, type.vector.at(const_cast<void*>(value), i));
        break;
    }
    }
}

bool readValue(Reader& in, const scene::Scene& scene, const reflect::TypeDesc& type, void* value) {
    switch (type.kind) {
    case Kind::Bool: {
        const u8 v = in.number<u8>();
        *static_cast<bool*>(value) = v != 0;
        return in.ok() && v <= 1;
    }
    case Kind::Int:
    case Kind::Enum: {
        const i64 v = unfolded(in.count());
        if (!in.ok() || !fits(type, v)) return false;
        if (type.kind == Kind::Enum) {
            const reflect::EnumInfo* e = reflect::registry().findEnum(type.type);
            if (!e || e->nameOf(v).empty()) return false;
        }
        reflect::writeInt(type, value, v);
        return true;
    }
    case Kind::Float: {
        const double v = type.size == 8 ? std::bit_cast<double>(in.number<u64>()) : static_cast<double>(in.real());
        if (!in.ok() || !std::isfinite(v)) return false;
        reflect::writeFloat(type, value, v);
        return true;
    }
    case Kind::String: *static_cast<std::string*>(value) = in.text(kMostBytes); return in.ok();
    case Kind::Vec2: return readReals<math::vec2, 2>(in, value);
    case Kind::Vec3: return readReals<math::vec3, 3>(in, value);
    case Kind::Vec4: return readReals<math::vec4, 4>(in, value);
    case Kind::Quat: return readReals<math::quat, 4>(in, value);
    case Kind::Guid:
    case Kind::Entity: {
        Guid g;
        g.hi = in.number<u64>();
        g.lo = in.number<u64>();
        if (type.kind == Kind::Guid) *static_cast<Guid*>(value) = g;
        else *static_cast<ecs::Entity*>(value) = g == Guid{} ? scene::kNoEntity : scene.find(g);
        return in.ok();
    }
    case Kind::Struct: {
        const reflect::TypeInfo* info = reflect::registry().find(type.type);
        if (!info) return false;
        for (const reflect::FieldInfo& f : info->fields) {
            if (!readValue(in, scene, *f.type, f.get(value))) return false;
            if (f.attributes.has("Asset") && f.type->kind == Kind::String && !safeAssetPath(*static_cast<const std::string*>(f.get(value)))) return false;
        }
        return true;
    }
    case Kind::Vector: {
        const u64 n = in.count();
        if (!in.ok() || n > in.left()) return false; // each takes a byte at least: a liar can't have room made for millions
        type.vector.resize(value, static_cast<usize>(n));
        for (usize i = 0; i < n; ++i)
            if (!readValue(in, scene, *type.element, type.vector.at(value, i))) return false;
        return true;
    }
    }
    return false;
}

SharedPart sharedPart(std::string_view name) {
    const usize dot = name.find('.');
    const reflect::TypeInfo* type = reflect::registry().find(name.substr(0, dot));
    if (!type || !type->isComponent() || type->attributes.flag("Transient") || type->attributes.flag("NoScript") ||
        type->id == reflect::typeId<scene::Transform>() || type->id == reflect::typeId<scene::NetworkObject>())
        return {};
    if (dot == std::string_view::npos) return {type, nullptr};
    const reflect::FieldInfo* field = type->field(name.substr(dot + 1));
    return field ? SharedPart{type, field} : SharedPart{};
}

void SharedPart::write(Writer& out, scene::Scene& scene, scene::EntityId e) const {
    const void* at = component->component->get(scene.world(), e);
    out.number<u8>(at != nullptr);
    if (!at) return;
    if (field) return writeValue(out, scene, *field->type, field->get(at));
    for (const reflect::FieldInfo& f : component->fields)
        if (!skipped(f)) writeValue(out, scene, *f.type, f.get(at));
}

bool SharedPart::read(Reader& in, scene::Scene& scene, scene::EntityId e) const {
    const u8 there = in.number<u8>();
    if (!in.ok() || there > 1) return false;
    void* at = component->component->get(scene.world(), e);
    if (!there) return in.done();
    const auto one = [&](const reflect::FieldInfo& f) {
        if (!readValue(in, scene, *f.type, f.get(at))) return false;
        return !f.attributes.has("Asset") || f.type->kind != Kind::String || safeAssetPath(*static_cast<const std::string*>(f.get(at)));
    };
    if (!at) return true; // only here is it missing: nothing to write to
    if (field) return one(*field) && in.done();
    for (const reflect::FieldInfo& f : component->fields)
        if (!skipped(f) && !one(f)) return false;
    return in.done();
}

} // namespace ayana::net
