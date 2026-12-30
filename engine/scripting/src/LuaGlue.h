#pragma once

// What the generated Lua bindings (LuaApi.g.cpp, from the manifest; D-054) need from ScriptSystem.cpp, and
// what they give back. Internal to the scripting module.

#include "ayana/scripting/Api.h"
#include "ayana/scripting/LuaHost.h"

#include <lua.h>
#include <lualib.h>

#include <string>

namespace ayana::scripting::lua {

// --- Implemented in ScriptSystem.cpp ---
api::Context& context(lua_State* L);
// checkEntity, pushEntity, checkVec and pushVec: LuaHost.h
math::vec2 checkVec2(lua_State* L, int idx);
void pushVec2(lua_State* L, const math::vec2& v); // a vector with z = 0
// Raises the API's error, if the last call failed, as a Lua error.
void raise(lua_State* L);
// Every argument from `first` on, tostring'd and joined with spaces (print(a, b)).
std::string joinArgs(lua_State* L, int first);
// Hand-written bindings of CustomLua functions.
int custom_entity_add(lua_State* L); // e:add("Light") returns the component

// --- Implemented in LuaSave.cpp (M3-G step 8) ---
int jsonEncode(lua_State* L);
int jsonDecode(lua_State* L);
int saveSet(lua_State* L);
int saveGet(lua_State* L);

// --- Implemented in LuaNet.cpp (D-401) ---
struct LuaValue { // what a script gives where any value may be
    api::CallbackValue::Kind kind = api::CallbackValue::Kind::Nil;
    double number = 0.0;
    math::vec3 vector{};
    scene::EntityId entity = scene::kNoEntity;
    std::string_view text; // the stack's
};
LuaValue checkValue(lua_State* L, const char* called, int at);                  // raises an error for a table or a function
bool pushTaken(lua_State* L, api::Context& ctx, api::CallbackValue::Kind kind); // ctx.taken; false if it's nothing
int netSet(lua_State* L);
int netGet(lua_State* L);
int netSend(lua_State* L);
int netSendTo(lua_State* L);
int netSendAll(lua_State* L);
int netSetInput(lua_State* L);
int netInput(lua_State* L);

// --- Implemented in LuaAi.cpp (D-411) ---
int aiSet(lua_State* L);
int aiGet(lua_State* L);
int flowAt(lua_State* L); // D-429
int flowValue(lua_State* L);

// --- Generated (LuaApi.g.cpp) ---
// e.<key>: pushes an API property's value or method and returns true; false if `key` isn't one.
bool entityIndex(lua_State* L, scene::EntityId self, const char* key);
// e.<key> = <value at index 3>; false if `key` isn't a settable property.
bool entityNewIndex(lua_State* L, scene::EntityId self, const char* key);
// The library tables and global functions.
void registerApi(lua_State* L);
extern const char* const kLibraries[]; // null-terminated

} // namespace ayana::scripting::lua
