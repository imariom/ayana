#include "LuaGlue.h"

#include <format>
#include <string>

// ai.set and ai.get (D-411): any value, on the Internal ai_put and ai_take. The rest of ai is generated.

namespace ayana::scripting::lua {

using K = api::CallbackValue::Kind;

int aiSet(lua_State* L) {
    const LuaValue v = checkValue(L, "ai.set", 3);
    const scene::EntityId e = checkEntity(L, 1);
    size_t length = 0;
    const char* key = luaL_checklstring(L, 2, &length);
    api::ai_put(context(L), static_cast<i64>(e.bits()), std::string_view(key, length), static_cast<i32>(v.kind), v.number, v.vector,
                static_cast<i64>(v.entity.bits()), v.text);
    raise(L);
    return 0;
}

int aiGet(lua_State* L) {
    const scene::EntityId e = checkEntity(L, 1);
    size_t length = 0;
    const char* key = luaL_checklstring(L, 2, &length);
    api::Context& ctx = context(L);
    const auto kind = static_cast<K>(api::ai_take(ctx, static_cast<i64>(e.bits()), std::string_view(key, length)));
    raise(L);
    if (!pushTaken(L, ctx, kind)) lua_pushnil(L);
    return 1;
}

// flow.at(object, graph, node) and flow.value(object, graph, node, output, value), which gives the value back: what the copy of a script that's
// watched calls (D-429).
int flowAt(lua_State* L) {
    api::Context& ctx = context(L);
    if (!ctx.flow) return 0;
    size_t length = 0;
    const char* graph = luaL_checklstring(L, 2, &length);
    api::flow_at(ctx, static_cast<i64>(checkEntity(L, 1).bits()), std::string_view(graph, length), luaL_checkinteger(L, 3));
    return 0;
}

int flowValue(lua_State* L) {
    api::Context& ctx = context(L);
    lua_settop(L, 5);
    if (!ctx.flow) return 1;
    size_t length = 0, named = 0;
    const char *graph = luaL_checklstring(L, 2, &length), *output = luaL_checklstring(L, 4, &named);
    LuaValue v;
    std::string text;
    if (lua_istable(L, 5)) { // a color, or a list of objects
        v.kind = K::String;
        lua_getfield(L, 5, "w");
        if (lua_isnumber(L, -1)) {
            for (const char* part : {"x", "y", "z", "w"}) {
                lua_getfield(L, 5, part);
                text += std::format("{}{:.3g}", text.empty() ? "" : ", ", lua_tonumber(L, -1));
                lua_pop(L, 1);
            }
        } else {
            text = std::format("{} objects", lua_objlen(L, 5));
        }
        lua_pop(L, 1);
        v.text = text;
    } else if (!lua_isfunction(L, 5)) {
        v = checkValue(L, "flow.value", 5);
    }
    api::flow_value(ctx, static_cast<i64>(checkEntity(L, 1).bits()), std::string_view(graph, length), luaL_checkinteger(L, 3), std::string_view(output, named),
                    static_cast<i32>(v.kind), v.number, v.vector, static_cast<i64>(v.entity.bits()), v.text);
    return 1;
}

} // namespace ayana::scripting::lua
