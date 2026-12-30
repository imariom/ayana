#include "FlowEdit.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace ayana::flow {

namespace {

const NodeKind* kindOf(const Graph& g, const Catalog& c, int id) {
    const Node* n = g.find(id);
    return n ? c.find(n->kind) : nullptr;
}

// Whether a value of `node` is worked out from one of `of`'s. A step's results are kept, so asking for them doesn't go round.
bool dependsOn(const Graph& g, const Catalog& c, int node, int of, std::set<int>& seen) {
    if (node == of) return true;
    const NodeKind* kind = kindOf(g, c, node);
    if (!kind || kind->role != NodeKind::Role::Value || !seen.insert(node).second) return false;
    return std::ranges::any_of(g.find(node)->from, [&](const auto& f) { return dependsOn(g, c, f.second.node, of, seen); });
}

const char* named(Type t) {
    switch (t) {
    case Type::Bool: return "yes or no";
    case Type::Number: return "a number";
    case Type::Text: return "a text";
    case Type::Vector: return "a vector";
    case Type::Color: return "a color";
    case Type::Object: return "an object";
    case Type::Objects: return "a list of objects";
    default: return "nothing";
    }
}

} // namespace

std::string connect(Graph& g, const Catalog& c, int from, std::string_view output, int to, std::string_view input) {
    const NodeKind *a = kindOf(g, c, from), *b = kindOf(g, c, to);
    const NodeKind::Output* out = a ? a->output(output) : nullptr;
    const NodeKind::Input* in = b ? b->input(input) : nullptr;
    if (!out || !in || in->setting) return "That can't be connected";
    Node& n = *g.find(to);
    // Without the wire that's there: it may be what says the type.
    const auto was = n.from.find(input);
    const std::optional<Node::From> old = was == n.from.end() ? std::nullopt : std::optional(was->second);
    if (old) n.from.erase(was);
    const auto back = [&](std::string why) {
        if (old) n.from[std::string(input)] = *old;
        return why;
    };
    const Type gives = typeOf(g, c, *g.find(from), *out), takes = typeOf(g, c, n, *in);
    if (gives == Type::Nothing) return back("That message carries nothing");
    // A value that was typed into it doesn't hold a wire off: what's typed goes with the wire.
    const bool typed = in->type == Type::Any && std::ranges::none_of(b->inputs, [&](const NodeKind::Input& i) { return i.type == Type::Any && n.from.contains(i.name); }) && !n.values.contains("variable");
    if (gives != Type::Any && takes != Type::Any && !typed && !fits(gives, takes)) return back(std::format("It takes {}, not {}", named(takes), named(gives)));
    std::set<int> seen;
    if (b->role == NodeKind::Role::Value && dependsOn(g, c, from, to, seen)) return back("That would go round in a circle");
    n.from[std::string(input)] = {from, std::string(output)};
    if (typed && takes != gives)
        for (const NodeKind::Input& i : b->inputs)
            if (const auto v = n.values.find(i.name); i.type == Type::Any && v != n.values.end() && v->second.type != gives) n.values.erase(v);
    return {};
}

std::string follow(Graph& g, const Catalog& c, int from, std::string_view way, int to) {
    const NodeKind *a = kindOf(g, c, from), *b = kindOf(g, c, to);
    if (!a || !a->way(way)) return "Nothing can come after that";
    if (!b || b->role != NodeKind::Role::Step) return "Only a step can come next";
    g.find(from)->then[std::string(way)] = to; // going round is fine with a Wait in it, which is for the script to see
    return {};
}

const NodeKind::Input* inputFor(const NodeKind& kind, Type from) {
    const NodeKind::Input* loose = nullptr;
    for (const NodeKind::Input& i : kind.inputs) {
        if (i.setting) continue;
        if (i.type == from || from == Type::Any) return &i;
        if (!loose && (i.type == Type::Any || fits(from, i.type))) loose = &i;
    }
    return loose;
}
const NodeKind::Output* outputFor(const NodeKind& kind, Type to) {
    const NodeKind::Output* loose = nullptr;
    for (const NodeKind::Output& o : kind.outputs) {
        if (o.type == to || to == Type::Any) return &o;
        if (!loose && (o.type == Type::Any || fits(o.type, to))) loose = &o;
    }
    return loose;
}

std::map<int, int> duplicate(Graph& g, const std::set<int>& ids) {
    std::map<int, int> made;
    for (const int id : ids) {
        const Node* found = g.find(id);
        if (!found) continue;
        const Node from = *found; // adding one can move the others
        const int copy = g.add(from.kind, {from.at.x + 30.0f, from.at.y + 30.0f});
        Node& n = *g.find(copy);
        const math::vec2 at = n.at;
        n = from;
        n.id = copy, n.at = at;
        made[id] = copy;
    }
    for (const auto& [from, to] : made) {
        Node& n = *g.find(to);
        for (auto& [input, f] : n.from)
            if (made.contains(f.node)) f.node = made[f.node];
        std::erase_if(n.then, [&](const auto& t) { return !made.contains(t.second); });
        for (auto& [way, t] : n.then) t = made[t];
    }
    return made;
}

std::string freeVariableName(const Graph& g, std::string_view wanted, const Variable* but) {
    std::string base;
    for (const char c : wanted) { // as one word: the file has a line for each
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '_') base += c;
        else if (!base.empty() && base.back() != '_') base += '_';
    }
    while (base.ends_with('_')) base.pop_back();
    if (base.empty() || std::isdigit(static_cast<unsigned char>(base[0]))) base = "value" + (base.empty() ? base : "_" + base);
    const auto taken = [&](const std::string& name) { return std::ranges::any_of(g.variables, [&](const Variable& v) { return &v != but && v.name == name; }); };
    std::string name = base;
    for (int i = 2; taken(name); ++i) name = std::format("{}_{}", base, i);
    return name;
}

namespace {
bool names(const Node& n, std::string_view variable) {
    const auto v = n.values.find("variable");
    return (n.kind == "get" || n.kind == "set" || n.kind == "change") && v != n.values.end() && v->second.text == variable;
}
} // namespace

std::string renameVariable(Graph& g, std::string_view from, std::string_view to) {
    Variable* v = g.variable(from);
    if (!v) return {};
    const std::string was(from), name = freeVariableName(g, to, v);
    for (Node& n : g.nodes)
        if (names(n, was)) n.values["variable"] = Value::of(name);
    v->name = name;
    return name;
}

void setVariableType(Graph& g, Variable& v, Type type) {
    if (v.type == type) return;
    v.type = type;
    v.value = blank(type);
    v.min = v.max = v.step = 0.0;
    if (type == Type::Object || type == Type::Color) v.shown = false; // the Inspector has none for these
    for (Node& n : g.nodes)
        if (names(n, v.name) && n.kind == "set") n.values.erase("value");
}

Value blank(Type type) {
    switch (type) {
    case Type::Bool: return Value::of(false);
    case Type::Number: return Value::of(0.0);
    case Type::Text: return Value::of(std::string());
    case Type::Vector: return Value::of(math::vec3{});
    case Type::Color: return Value::color({1.0f, 1.0f, 1.0f, 1.0f});
    default: return {};
    }
}

Value valueOf(const Node& n, const NodeKind::Input& i) {
    const auto v = n.values.find(i.name);
    return v == n.values.end() ? i.value : v->second;
}

} // namespace ayana::flow
