// Timers and events parity (tests/gameplay/callbacks): a value as the Lua and C# versions print it.
#pragma once
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

inline std::string whole(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }

inline std::string describe(const Value& v) {
    switch (v.kind()) {
    case Value::Kind::Nil: return "nil";
    case Value::Kind::Bool: return v.as_bool() ? "true" : "false";
    case Value::Kind::Number: return whole(v.as_number());
    case Value::Kind::Vector: {
        const Vec3 p = v.as_vector();
        return "(" + whole(p.x) + "," + whole(p.y) + "," + whole(p.z) + ")";
    }
    case Value::Kind::Entity: return "entity " + v.as_entity()->name();
    case Value::Kind::String: return v.as_string();
    }
    return "?";
}

inline std::string str(bool b) { return b ? "true" : "false"; }
