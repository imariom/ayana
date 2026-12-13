#pragma once

// Reflected values as JSON, for the tools outside agents call (M3-B0, D-163). Booleans, numbers and strings are
// themselves; vectors and quaternions are arrays ([x, y, z]); enums are their value names; Guids are strings; an
// entity reference is its object's Guid (null for none); structs are objects; lists are arrays.

#include <ayana/reflect/Type.h>
#include <ayana/scene/Scene.h>

#include <nlohmann/json.hpp>

#include <functional>
#include <string>

namespace ayana::editor::assist {

using Json = nlohmann::json;

// An object reference in a request: a Guid, or "$name" for an object an earlier operation of the same Proposal
// creates. Returns kNoEntity (and an error) when it names nothing.
using EntityResolver = std::function<scene::EntityId(const std::string& ref, std::string& error)>;

Json valueToJson(const reflect::TypeDesc& type, const void* value, const scene::Scene& scene);
// The component's fields (those not marked Hidden), by C++ name.
Json componentToJson(const reflect::TypeInfo& type, const void* component, const scene::Scene& scene);

// Writes `json` into `value`. A struct takes only the fields `json` names. Returns false with `error` saying which
// part was wrong ("position: expected an array of 3 numbers"). `value` may be partly written on failure, so callers
// convert into a copy.
bool valueFromJson(const reflect::TypeDesc& type, void* value, const Json& json, const EntityResolver& resolve,
                   std::string& error);
bool fieldsFromJson(const reflect::TypeInfo& type, void* object, const Json& fields, const EntityResolver& resolve,
                    std::string& error);

// A short description of what a value of this type looks like in JSON, for tool schemas and error messages.
Json schemaOf(const reflect::TypeDesc& type);
Json schemaOf(const reflect::TypeInfo& type);

} // namespace ayana::editor::assist
