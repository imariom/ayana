// Lua's save.set / save.get and json library (M3-G step 8, D-180). save.set / save.get sit on the Internal
// save_* functions, like C#'s Save (Ayana.Engine/Save.cs) and C++'s save:: (Module.h); json is Lua's own (C# has
// System.Text.Json, C++ any library).

#include "Json.h"
#include "LuaGlue.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ayana::scripting::lua {

namespace {

using K = api::CallbackValue::Kind;

constexpr int kMaxEncodeDepth = 100;

void encodeValue(lua_State* L, int idx, json::Value& out, int depth) {
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL: return; // null
    case LUA_TBOOLEAN:
        out.kind = json::Value::Kind::Bool;
        out.boolean = lua_toboolean(L, idx) != 0;
        return;
    case LUA_TNUMBER: {
        const double n = lua_tonumber(L, idx);
        if (!std::isfinite(n)) luaL_error(L, "json.encode: a number isn't finite (NaN or infinity)");
        out.kind = json::Value::Kind::Number;
        out.number = n;
        return;
    }
    case LUA_TSTRING: {
        size_t n = 0;
        const char* s = lua_tolstring(L, idx, &n);
        out.kind = json::Value::Kind::String;
        out.text.assign(s, n);
        return;
    }
    case LUA_TVECTOR: { // [x, y, z]
        const float* v = lua_tovector(L, idx);
        out.kind = json::Value::Kind::Array;
        for (int i = 0; i < 3; ++i) {
            json::Value c;
            c.kind = json::Value::Kind::Number;
            c.number = static_cast<double>(v[i]);
            out.items.push_back(c);
        }
        return;
    }
    case LUA_TTABLE: {
        if (depth >= kMaxEncodeDepth) luaL_error(L, "json.encode: nested too deep (a table that contains itself?)");
        luaL_checkstack(L, 4, "json.encode");
        const int n = lua_objlen(L, idx);
        int count = 0;
        bool stringKeys = true;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            ++count;
            stringKeys = stringKeys && lua_type(L, -2) == LUA_TSTRING;
            lua_pop(L, 1);
        }
        if (count == 0 || (n > 0 && count == n)) { // an array (an empty table too)
            out.kind = json::Value::Kind::Array;
            for (int i = 1; i <= n; ++i) {
                lua_rawgeti(L, idx, i);
                encodeValue(L, -1, out.items.emplace_back(), depth + 1);
                lua_pop(L, 1);
            }
            return;
        }
        if (!stringKeys)
            luaL_error(L, "json.encode: a table is an array (keys 1 to n, no gaps) or has only string keys");
        std::vector<std::string> keys;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            size_t len = 0;
            const char* k = lua_tolstring(L, -2, &len);
            keys.emplace_back(k, len);
            lua_pop(L, 1);
        }
        std::sort(keys.begin(), keys.end()); // the same text every time
        out.kind = json::Value::Kind::Object;
        for (const std::string& k : keys) {
            lua_pushlstring(L, k.data(), k.size());
            lua_rawget(L, idx);
            json::Value item;
            encodeValue(L, -1, item, depth + 1);
            out.fields.emplace_back(k, std::move(item));
            lua_pop(L, 1);
        }
        return;
    }
    default:
        luaL_error(L, "json.encode: a %s can't be written as JSON (only nil, booleans, numbers, strings, vectors and "
                      "tables)",
                   luaL_typename(L, idx));
    }
}

void pushDecoded(lua_State* L, const json::Value& v) {
    luaL_checkstack(L, 3, "json.decode");
    switch (v.kind) {
    case json::Value::Kind::Null: lua_pushnil(L); return;
    case json::Value::Kind::Bool: lua_pushboolean(L, v.boolean); return;
    case json::Value::Kind::Number: lua_pushnumber(L, v.number); return;
    case json::Value::Kind::String: lua_pushlstring(L, v.text.data(), v.text.size()); return;
    case json::Value::Kind::Array:
        lua_createtable(L, static_cast<int>(v.items.size()), 0);
        for (usize i = 0; i < v.items.size(); ++i) {
            pushDecoded(L, v.items[i]);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        return;
    case json::Value::Kind::Object:
        lua_createtable(L, 0, static_cast<int>(v.fields.size()));
        for (const auto& [k, item] : v.fields) {
            lua_pushlstring(L, k.data(), k.size());
            pushDecoded(L, item);
            lua_rawset(L, -3);
        }
        return;
    }
}

} // namespace

// json.encode(value, pretty?): JSON text. Arrays are tables with keys 1 to n; objects have string keys (written
// sorted); vectors are [x, y, z]; an empty table is [].
int jsonEncode(lua_State* L) {
    json::Value v;
    encodeValue(L, 1, v, 0);
    const std::string text = json::write(v, lua_toboolean(L, 2) != 0);
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

// json.decode(text): the value; null is nil. An error says where the text is wrong.
int jsonDecode(lua_State* L) {
    size_t n = 0;
    const char* s = luaL_checklstring(L, 1, &n);
    std::string error;
    const std::optional<json::Value> v = json::parse(std::string_view(s, n), error);
    if (!v) luaL_error(L, "json.decode: %s", error.c_str());
    pushDecoded(L, *v);
    return 1;
}

// save.set(key, value): a boolean, number, string or vector; nil removes the key.
int saveSet(lua_State* L) {
    size_t n = 0;
    const char* key = luaL_checklstring(L, 1, &n);
    K kind = K::Nil;
    double number = 0.0;
    math::vec3 vector{};
    std::string_view text;
    switch (lua_type(L, 2)) {
    case LUA_TNONE:
    case LUA_TNIL: break;
    case LUA_TBOOLEAN:
        kind = K::Bool;
        number = lua_toboolean(L, 2) ? 1.0 : 0.0;
        break;
    case LUA_TNUMBER:
        kind = K::Number;
        number = lua_tonumber(L, 2);
        break;
    case LUA_TSTRING: {
        kind = K::String;
        size_t len = 0;
        const char* str = lua_tolstring(L, 2, &len);
        text = std::string_view(str, len);
        break;
    }
    case LUA_TVECTOR:
        kind = K::Vector;
        vector = checkVec(L, 2);
        break;
    case LUA_TTABLE: luaL_error(L, "save.set: a table can't be saved as a value; save json.encode(t), or use save.write");
    default: luaL_error(L, "save.set: a %s can't be saved (booleans, numbers, strings and vectors can)", luaL_typename(L, 2));
    }
    api::save_set(context(L), std::string_view(key, n), static_cast<i32>(kind), number, vector, text);
    raise(L);
    return 0;
}

// save.get(key, default?): the saved value, or `default` (nil) if there's none.
int saveGet(lua_State* L) {
    size_t n = 0;
    const char* key = luaL_checklstring(L, 1, &n);
    api::Context& ctx = context(L);
    const std::string_view k(key, n);
    switch (static_cast<K>(api::save_kind(ctx, k))) {
    case K::Bool: lua_pushboolean(L, api::save_number(ctx, k) != 0.0); break;
    case K::Number: lua_pushnumber(L, api::save_number(ctx, k)); break;
    case K::String: {
        const std::string s = api::save_text(ctx, k);
        lua_pushlstring(L, s.data(), s.size());
        break;
    }
    case K::Vector: pushVec(L, api::save_vector(ctx, k)); break;
    default: lua_pushvalue(L, 2); break; // none (nil when not given)
    }
    return 1;
}

} // namespace ayana::scripting::lua
