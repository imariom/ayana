#pragma once

#include "FlowGraph.h"

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// What a node can be: Flow's own (events, If, math), and everything a script can call or read, from the reflection manifest, so what's new in the
// engine is a node too, with nothing written for it here (D-045, D-426).
namespace ayana::flow {

// A value's type as the script API has it.
struct ApiType {
    enum class Kind : u8 { Void, Bool, Int, Long, UInt, ULong, Float, Double, Text, Vec2, Vec3, Vec4, Entity, Entities, Enum, Struct };
    Kind kind = Kind::Void;
    std::string ref;       // an Enum's or a Struct's name
    bool optional = false; // it can be nothing
};
struct ApiField {
    std::string name, title, doc;
    ApiType type;
};
struct ApiFunction {
    struct Param {
        std::string name;
        ApiType type;
        bool optional = false; // it can be left out
        std::string start;     // what it is then, as C++
    };
    std::string name;   // spawn, position
    std::string group;  // scene; Entity; global
    std::string doc;
    bool property = false, setter = false, method = false, step = false;
    ApiType returns;
    std::vector<Param> params; // an Entity's own comes first
};

struct NodeKind {
    enum class Role : u8 { Event, Step, Value };
    struct Input {
        std::string name, title;
        Type type = Type::Number;
        Value value;                      // when nothing is connected
        bool setting = false;             // chosen in the node: nothing can be connected
        bool needed = false;              // something has to be
        bool self = false;                // this object, when nothing is
        bool open = false;                // left out when it isn't set
        std::vector<std::string> choices; // of a text
    };
    struct Output {
        std::string name, title;
        Type type = Type::Number;
    };
    struct Way { // what can come next
        std::string name, title;
    };
    std::string id, title, group, hint;
    Role role = Role::Value;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::vector<Way> ways;
    const ApiFunction* api = nullptr; // it's this one of the script API; a property's getter or setter
    const ApiField* field = nullptr;  // it's this field of `component`
    std::string component;
    bool sets = false; // it changes `field`
    std::shared_ptr<const Graph> inside; // it's a node of the project's own, and this is what it does (FlowOwn.h)

    const Input* input(std::string_view name) const;
    const Output* output(std::string_view name) const;
    bool way(std::string_view name) const;
};

class Catalog {
public:
    Catalog(); // Flow's own nodes
    Catalog(const Catalog&) = delete;
    Catalog& operator=(const Catalog&) = delete;
    // Adds the script API of an ayana-manifest.json (or of a project's, which has the engine's in it). False: it can't be read.
    bool addManifest(std::string_view json);

    // The project's own nodes, in place of those it had: the files' names, and what's in them. Those that aren't nodes are left out.
    void setOwn(const std::vector<std::pair<std::string, Graph>>& nodes);

    const NodeKind* find(std::string_view id) const;
    const std::deque<NodeKind>& kinds() const { return m_kinds; }
    const std::vector<std::string>* enumValues(std::string_view name) const;
    const std::vector<ApiField>* structFields(std::string_view name) const;
    const std::vector<std::string>& groups() const { return m_groups; } // of the API: names a script can't use for its own

private:
    void add(NodeKind kind);
    void addOwn();
    std::deque<NodeKind> m_kinds; // the project's own come last
    usize m_own = 0;              // how many of them
    std::map<std::string, const NodeKind*, std::less<>> m_byId;
    std::deque<ApiFunction> m_functions;
    std::deque<ApiField> m_fields;
    std::map<std::string, std::vector<std::string>, std::less<>> m_enums;
    std::map<std::string, std::vector<ApiField>, std::less<>> m_structs;
    std::vector<std::string> m_groups;
};

// What an input takes and an output gives in this graph, with Any and the variables looked up. Any: nothing says yet.
Type typeOf(const Graph& graph, const Catalog& catalog, const Node& node, const NodeKind::Input& input);
Type typeOf(const Graph& graph, const Catalog& catalog, const Node& node, const NodeKind::Output& output);
bool fits(Type from, Type to); // the same, or it can be written as text

// A graph with every node there is, each with what it needs, in functions that nothing calls: a test compiles it in each language.
Graph everyNode(const Catalog& catalog);

std::string titleOf(std::string_view name); // play_sound: Play Sound

} // namespace ayana::flow
