#include "LuaGlue.h"

// net.set, get, send, send_to, send_all, set_input and input (D-401): any value, on the Internal net_put and net_take. The rest of net is
// generated.

namespace ayana::scripting::lua {

using K = api::CallbackValue::Kind;

LuaValue checkValue(lua_State* L, const char* called, int at) {
    LuaValue v;
    auto& [kind, number, vector, value, text] = v;
    switch (lua_type(L, at)) {
    case LUA_TNONE:
    case LUA_TNIL: break;
    case LUA_TBOOLEAN:
        kind = K::Bool;
        number = lua_toboolean(L, at) ? 1.0 : 0.0;
        break;
    case LUA_TNUMBER:
        kind = K::Number;
        number = lua_tonumber(L, at);
        break;
    case LUA_TSTRING: {
        kind = K::String;
        size_t n = 0;
        const char* s = lua_tolstring(L, at, &n);
        text = std::string_view(s, n);
        break;
    }
    case LUA_TVECTOR:
        kind = K::Vector;
        vector = checkVec(L, at);
        break;
    case LUA_TUSERDATA:
        kind = K::Entity;
        value = checkEntity(L, at);
        break;
    default:
        luaL_error(L, "%s: a value is nil, a boolean, a number, a string, a vector or an entity (got a %s; send a table as json.encode(t))", called,
                   luaL_typename(L, at));
    }
    return v;
}

bool pushTaken(lua_State* L, api::Context& ctx, K kind) {
    switch (kind) {
    case K::Bool: lua_pushboolean(L, api::net_taken_number(ctx) != 0.0); return true;
    case K::Number: lua_pushnumber(L, api::net_taken_number(ctx)); return true;
    case K::String: {
        const std::string text = api::net_taken_text(ctx);
        lua_pushlstring(L, text.data(), text.size());
        return true;
    }
    case K::Vector: pushVec(L, api::net_taken_vector(ctx)); return true;
    case K::Entity: pushEntity(L, scene::EntityId::fromBits(static_cast<u64>(api::ai_taken_entity(ctx)))); return true;
    default: return false;
    }
}

namespace {

// The value at `at`, given to net_put.
void put(lua_State* L, const char* called, int what, scene::EntityId entity, i32 player, int name, int at) {
    size_t length = 0;
    const char* key = luaL_checklstring(L, name, &length);
    const LuaValue v = checkValue(L, called, at);
    api::net_put(context(L), what, static_cast<i64>(entity.bits()), player, std::string_view(key, length), static_cast<i32>(v.kind), v.number, v.vector,
                 static_cast<i64>(v.entity.bits()), v.text);
    raise(L);
}

int take(lua_State* L, int what) {
    const scene::EntityId e = checkEntity(L, 1);
    size_t length = 0;
    const char* key = luaL_checklstring(L, 2, &length);
    api::Context& ctx = context(L);
    const auto kind = static_cast<K>(api::net_take(ctx, what, static_cast<i64>(e.bits()), std::string_view(key, length)));
    raise(L);
    if (!pushTaken(L, ctx, kind)) lua_settop(L, 3); // the default, or nil
    return 1;
}

} // namespace

int netSet(lua_State* L) {
    const scene::EntityId e = checkEntity(L, 1);
    put(L, "net.set", 0, e, 0, 2, 3);
    return 0;
}
int netGet(lua_State* L) { return take(L, 0); }
int netSend(lua_State* L) {
    put(L, "net.send", 1, scene::kNoEntity, 0, 1, 2);
    return 0;
}
int netSendTo(lua_State* L) {
    put(L, "net.send_to", 2, scene::kNoEntity, luaL_checkinteger(L, 1), 2, 3);
    return 0;
}
int netSendAll(lua_State* L) {
    put(L, "net.send_all", 3, scene::kNoEntity, 0, 1, 2);
    return 0;
}
int netSetInput(lua_State* L) {
    put(L, "net.set_input", 4, scene::kNoEntity, 0, 1, 2);
    return 0;
}
int netInput(lua_State* L) { return take(L, 4); }

} // namespace ayana::scripting::lua
