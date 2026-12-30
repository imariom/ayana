#pragma once

#include "ayana/math/Math.h"
#include "ayana/scene/Scene.h"

struct lua_State;

// For a program that gives the scripts it runs a library of its own (ScriptSystem::setHostLibrary): the editor's extensions
// (D-407). What uses it includes <lua.h> itself.
namespace ayana::scripting::lua {

scene::EntityId checkEntity(lua_State* L, int idx); // a live entity (an error otherwise)
void pushEntity(lua_State* L, scene::EntityId e);   // nil for no entity
math::vec3 checkVec(lua_State* L, int idx);
void pushVec(lua_State* L, const math::vec3& v);

} // namespace ayana::scripting::lua
