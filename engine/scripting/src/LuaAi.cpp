#include "LuaGlue.h"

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

} // namespace ayana::scripting::lua
