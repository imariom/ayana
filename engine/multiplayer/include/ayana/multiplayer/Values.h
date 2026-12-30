#pragma once

#include "ayana/net/Bytes.h"
#include "ayana/reflect/Type.h"
#include "ayana/scene/Scene.h"

#include <string_view>

// Reflected values as bytes for the other players (D-399). Reading trusts nothing: false when it isn't a value of that type.

namespace ayana::net {

void writeValue(Writer& out, const scene::Scene& scene, const reflect::TypeDesc& type, const void* value);
// `value` may be half changed when this is false. An object that isn't here is read as none.
bool readValue(Reader& in, const scene::Scene& scene, const reflect::TypeDesc& type, void* value);

// A whole component or one of its fields, by the name in a Network Object's list: "SpriteRenderer", "SpriteRenderer.color".
struct SharedPart {
    const reflect::TypeInfo* component = nullptr;
    const reflect::FieldInfo* field = nullptr; // null: every field that is saved and isn't read-only

    explicit operator bool() const { return component != nullptr; }
    void write(Writer& out, scene::Scene& scene, scene::EntityId e) const; // also when the object doesn't have the component
    bool read(Reader& in, scene::Scene& scene, scene::EntityId e) const;
};
// Nothing if there's no such component or field, or it can't be shared (scripts, the hierarchy, the Transform: movement is that).
SharedPart sharedPart(std::string_view name);

// A path in the project, not a way out of it.
bool safeAssetPath(std::string_view path);

} // namespace ayana::net
