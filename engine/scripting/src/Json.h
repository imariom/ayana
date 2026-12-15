#pragma once

// A small JSON reader and writer for save data and Lua's json library (M3-G step 8, D-180). Internal to the
// scripting module: the engine and the player don't link a JSON library (nlohmann/json is editor-only, D-166).

#include "ayana/core/Types.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::scripting::json {

// An object's field. Not a std::pair: a pair of a type still being defined isn't allowed (libstdc++ refuses it), while
// std::vector of one is.
struct Field;

struct Value {
    enum class Kind : u8 { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Value> items;  // Array
    std::vector<Field> fields; // Object, in the file's order
    const Value* field(std::string_view name) const;
};

struct Field {
    std::string first; // the name
    Value second;      // the value
    Field(std::string name, Value value) : first(std::move(name)), second(std::move(value)) {}
};

inline constexpr int kMaxDepth = 200;

// The value in `text` (one, with only whitespace around it), or nullopt with `error` ("line 3, column 7: ...").
std::optional<Value> parse(std::string_view text, std::string& error);

void appendString(std::string& out, std::string_view s); // quoted and escaped
void appendNumber(std::string& out, double v);          // integers without a fraction; callers refuse NaN/inf
std::string write(const Value& v, bool pretty = false);

} // namespace ayana::scripting::json
