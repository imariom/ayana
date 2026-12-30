#pragma once

#include <ayana/core/Types.h>
#include <ayana/math/Math.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A Flow graph (D-045, D-419, D-426): what an object does, as boxes and wires. It's a text file of its own (.flow), and a script is written from it in
// Lua, C# or C++ (FlowScript.h). Neither the editor's UI nor the engine is needed to read one. Nothing of this is in a game.
namespace ayana::flow {

enum class Language : u8 { Lua, CSharp, Cpp };
const char* languageId(Language language);   // "lua", "csharp", "cpp", as in the file
const char* languageName(Language language); // "Lua", "C#", "C++"
std::optional<Language> languageFrom(std::string_view id);

// What goes through a wire. Any: whatever the node's other values are.
enum class Type : u8 { Nothing, Bool, Number, Text, Vector, Color, Object, Objects, Any };
const char* typeId(Type type);
std::optional<Type> typeFrom(std::string_view id);

struct Value {
    Type type = Type::Nothing; // Bool, Number, Text, Vector or Color
    bool flag = false;
    double number = 0.0;
    std::string text;
    math::vec4 vector{};
    bool operator==(const Value&) const = default;
    static Value of(bool b);
    static Value of(double n);
    static Value of(std::string s);
    static Value of(math::vec3 v);
    static Value color(math::vec4 c);
};
std::string write(const Value& value);         // true, 2.5, "text", (1 2 3), (1 1 1 1)
std::optional<Value> readValue(std::string_view text);

// What the graph remembers from one moment to the next.
struct Variable {
    std::string name;
    Type type = Type::Number; // not Objects
    Value value;              // what it starts with; an object starts as none
    std::string hint;
    bool shown = false;       // in the Inspector, where each object can have its own
    double min = 0.0, max = 0.0, step = 0.0; // a slider, when min < max
    bool operator==(const Variable&) const = default;
};

struct Node {
    // Where a value comes from.
    struct From {
        int node = 0;
        std::string output;
        bool operator==(const From&) const = default;
    };
    int id = 0;
    std::string kind; // FlowNodes.h
    math::vec2 at{};
    std::string note; // written over its line in the script
    std::map<std::string, Value, std::less<>> values; // of the inputs with no wire, where they aren't what they start as
    std::map<std::string, From, std::less<>> from;    // of the inputs with one
    std::map<std::string, int, std::less<>> then;     // what comes next, for each way out
    bool operator==(const Node&) const = default;
};

struct Graph {
    Language language = Language::Lua;
    std::vector<Variable> variables;
    std::vector<Node> nodes; // by id
    bool operator==(const Graph&) const = default;

    Node* find(int id);
    const Node* find(int id) const;
    Variable* variable(std::string_view name);
    const Variable* variable(std::string_view name) const;
    int add(std::string_view kind, math::vec2 at);
    void remove(int id); // with its wires
};

struct Problem {
    int node = 0; // 0: the graph's
    std::string text;
    int line = 0; // of the file, when it can't be read
};

std::string write(const Graph& graph);
struct ReadGraph {
    Graph graph;
    std::vector<Problem> problems; // lines that can't be read. Writing it again would lose them.
};
ReadGraph readGraph(std::string_view text);

} // namespace ayana::flow
