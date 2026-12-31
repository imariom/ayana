#include "FlowGraph.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <utility>

namespace ayana::flow {
namespace {

constexpr int kFormat = 1;
constexpr std::array<std::pair<Type, const char*>, 9> kTypes{{{Type::Nothing, "nothing"}, {Type::Bool, "bool"}, {Type::Number, "number"}, {Type::Text, "text"},
    {Type::Vector, "vector"}, {Type::Color, "color"}, {Type::Object, "object"}, {Type::Objects, "objects"}, {Type::Any, "any"}}};

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}
// The next word, taken off.
std::string_view word(std::string_view& s) {
    s = trim(s);
    const std::string_view w = s.substr(0, s.find(' '));
    s = trim(s.substr(w.size()));
    return w;
}
bool number(std::string_view s, int& out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return !s.empty() && r.ec == std::errc{} && r.ptr == s.data() + s.size();
}
bool finite(std::string_view s, double& out) { // strtod: Apple's from_chars for these needs macOS 26
    const std::string w(s);
    char* end = nullptr;
    out = std::strtod(w.c_str(), &end);
    return !w.empty() && *end == '\0' && std::isfinite(out);
}
bool finite(std::string_view s, float& out) {
    double d = 0.0;
    const bool ok = finite(s, d);
    out = static_cast<float>(d);
    return ok;
}

std::string quoted(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') out += "\\n";
        else if (c != '\r') out += c;
    }
    return out + '"';
}
std::optional<std::string> unquoted(std::string_view s) {
    if (s.size() < 2 || s.front() != '"' || s.back() != '"') return std::nullopt;
    s = s.substr(1, s.size() - 2);
    std::string out;
    for (usize i = 0; i < s.size(); ++i) {
        if (s[i] == '"') return std::nullopt;
        if (s[i] != '\\') {
            out += s[i];
            continue;
        }
        if (++i == s.size()) return std::nullopt;
        out += s[i] == 'n' ? '\n' : s[i];
    }
    return out;
}

} // namespace

const char* languageId(Language l) { return l == Language::Lua ? "lua" : l == Language::CSharp ? "csharp" : "cpp"; }
const char* languageName(Language l) { return l == Language::Lua ? "Lua" : l == Language::CSharp ? "C#" : "C++"; }
std::optional<Language> languageFrom(std::string_view id) {
    for (const Language l : {Language::Lua, Language::CSharp, Language::Cpp})
        if (id == languageId(l)) return l;
    return std::nullopt;
}
const char* typeId(Type type) {
    for (const auto& [t, name] : kTypes)
        if (t == type) return name;
    return "nothing";
}
std::optional<Type> typeFrom(std::string_view id) {
    for (const auto& [t, name] : kTypes)
        if (id == name) return t;
    return std::nullopt;
}

Value Value::of(bool b) {
    Value v;
    v.type = Type::Bool, v.flag = b;
    return v;
}
Value Value::of(double n) {
    Value v;
    v.type = Type::Number, v.number = n;
    return v;
}
Value Value::of(std::string s) {
    Value v;
    v.type = Type::Text, v.text = std::move(s);
    return v;
}
Value Value::of(math::vec3 p) {
    Value v;
    v.type = Type::Vector, v.vector = {p.x, p.y, p.z, 0.0f};
    return v;
}
Value Value::color(math::vec4 c) {
    Value v;
    v.type = Type::Color, v.vector = c;
    return v;
}

std::string write(const Value& v) {
    switch (v.type) {
    case Type::Bool: return v.flag ? "true" : "false";
    case Type::Number: return std::format("{}", v.number);
    case Type::Text: return quoted(v.text);
    case Type::Vector: return std::format("({} {} {})", v.vector.x, v.vector.y, v.vector.z);
    case Type::Color: return std::format("({} {} {} {})", v.vector.x, v.vector.y, v.vector.z, v.vector.w);
    default: return "none";
    }
}

std::optional<Value> readValue(std::string_view s) {
    s = trim(s);
    if (s == "none") return Value{};
    if (s == "true" || s == "false") return Value::of(s == "true");
    if (!s.empty() && s.front() == '"') {
        auto text = unquoted(s);
        return text ? std::optional(Value::of(std::move(*text))) : std::nullopt;
    }
    if (s.size() > 2 && s.front() == '(' && s.back() == ')') {
        s = s.substr(1, s.size() - 2);
        std::array<double, 4> part{};
        usize n = 0;
        while (!trim(s).empty()) {
            if (n == part.size() || !finite(word(s), part[n])) return std::nullopt;
            ++n;
        }
        const math::vec4 v{static_cast<float>(part[0]), static_cast<float>(part[1]), static_cast<float>(part[2]), static_cast<float>(part[3])};
        if (n == 3) return Value::of(math::vec3{v.x, v.y, v.z});
        return n == 4 ? std::optional(Value::color(v)) : std::nullopt;
    }
    double d = 0.0;
    return finite(s, d) ? std::optional(Value::of(d)) : std::nullopt;
}

Node* Graph::find(int id) { return const_cast<Node*>(std::as_const(*this).find(id)); }
const Node* Graph::find(int id) const {
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& n) { return n.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}
Variable* Graph::variable(std::string_view name) { return const_cast<Variable*>(std::as_const(*this).variable(name)); }
const Variable* Graph::variable(std::string_view name) const {
    const auto it = std::find_if(variables.begin(), variables.end(), [&](const Variable& v) { return v.name == name; });
    return it == variables.end() ? nullptr : &*it;
}
int Graph::add(std::string_view kind, math::vec2 at) {
    Node n;
    for (const Node& o : nodes) n.id = std::max(n.id, o.id);
    ++n.id;
    n.kind = kind;
    n.at = at;
    nodes.push_back(std::move(n));
    return nodes.back().id;
}
void Graph::remove(int id) {
    std::erase_if(nodes, [&](const Node& n) { return n.id == id; });
    for (Node& n : nodes) {
        std::erase_if(n.from, [&](const auto& f) { return f.second.node == id; });
        std::erase_if(n.then, [&](const auto& t) { return t.second == id; });
    }
}

// flow 1
// language lua
// variable speed number 6
//   hint How fast it goes
//   shown
//   range 0 20 1
// node 3 if 240 0
//   note "Only the player"
//   condition <- 2 result
//   then -> 4
// node 4 print 480 0
//   text = "Hello"
std::string write(const Graph& g) {
    std::string out = std::format("# A Flow graph. The Flow panel changes it.\nflow {}\nlanguage {}\n", kFormat, languageId(g.language));
    for (const Variable& v : g.variables) {
        out += std::format("\nvariable {} {} {}\n", v.name, typeId(v.type), write(v.value));
        if (!v.hint.empty()) out += std::format("  hint {}\n", quoted(v.hint));
        if (v.shown) out += "  shown\n";
        if (v.min < v.max) out += std::format("  range {} {} {}\n", v.min, v.max, v.step);
    }
    std::vector<const Node*> nodes;
    for (const Node& n : g.nodes) nodes.push_back(&n);
    std::stable_sort(nodes.begin(), nodes.end(), [](const Node* a, const Node* b) { return a->id < b->id; });
    for (const Node* n : nodes) {
        out += std::format("\nnode {} {} {} {}\n", n->id, n->kind, n->at.x, n->at.y);
        if (!n->note.empty()) out += std::format("  note {}\n", quoted(n->note));
        for (const auto& [input, value] : n->values)
            if (!n->from.contains(input)) out += std::format("  {} = {}\n", input, write(value));
        for (const auto& [input, from] : n->from) out += std::format("  {} <- {} {}\n", input, from.node, from.output);
        for (const auto& [way, to] : n->then) out += std::format("  {} -> {}\n", way, to);
    }
    return out;
}

ReadGraph readGraph(std::string_view text) {
    ReadGraph r;
    Graph& g = r.graph;
    int line = 0, node = 0; // the node its lines belong to
    bool variable = false, begun = false;
    const auto wrong = [&](std::string what) { r.problems.push_back({node, std::move(what), line}); };
    while (!text.empty()) {
        const usize end = text.find('\n');
        std::string_view raw = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        ++line;
        if (line == 1 && raw.starts_with("\xEF\xBB\xBF")) raw.remove_prefix(3);
        std::string_view s = trim(raw);
        if (s.empty() || s.front() == '#') continue;
        const bool under = raw.front() == ' ' || raw.front() == '\t';
        const std::string_view all = s, first = word(s);
        if (!under) {
            node = 0, variable = false;
            if (first == "flow") {
                int version = 0;
                if (!number(s, version) || version < 1) wrong("this isn't a Flow graph's first line");
                else if (version > kFormat) wrong("this graph is from a newer Ayana");
                begun = true;
            } else if (!begun) {
                wrong("a Flow graph begins with \"flow 1\"");
                return r;
            } else if (first == "language") {
                if (const auto l = languageFrom(s)) g.language = *l;
                else wrong(std::format("there's no language \"{}\": lua, csharp or cpp", s));
            } else if (first == "variable") {
                Variable v;
                v.name = word(s);
                const auto type = typeFrom(word(s));
                const auto value = readValue(s);
                if (v.name.empty() || !type || !value || *type == Type::Nothing || *type == Type::Any || *type == Type::Objects) {
                    wrong(std::format("can't read \"{}\"", all));
                    continue;
                }
                if (g.variable(v.name)) {
                    wrong(std::format("there are two variables called {}", v.name));
                    continue;
                }
                v.type = *type, v.value = *value;
                g.variables.push_back(std::move(v));
                variable = true;
            } else if (first == "node") {
                Node n;
                const std::string_view id = word(s);
                n.kind = word(s);
                const std::string_view x = word(s), y = word(s);
                if (!number(id, n.id) || n.id < 1 || n.kind.empty() || !finite(x, n.at.x) || !finite(y, n.at.y)) {
                    wrong(std::format("can't read \"{}\"", all));
                    continue;
                }
                if (g.find(n.id)) {
                    wrong(std::format("there are two nodes with the number {}", n.id));
                    continue;
                }
                node = n.id;
                g.nodes.push_back(std::move(n));
            } else {
                wrong(std::format("can't read \"{}\"", all));
            }
            continue;
        }
        if (variable) {
            Variable& v = g.variables.back();
            if (first == "shown" && s.empty()) {
                v.shown = true;
            } else if (first == "hint") {
                if (auto hint = unquoted(s)) v.hint = std::move(*hint);
                else wrong(std::format("can't read \"{}\"", all));
            } else if (first == "range") {
                const std::string_view a = word(s), b = word(s);
                if (!finite(a, v.min) || !finite(b, v.max) || !finite(s, v.step)) wrong(std::format("can't read \"{}\"", all));
            } else {
                wrong(std::format("can't read \"{}\"", all));
            }
            continue;
        }
        Node* n = g.find(node);
        if (!n) {
            wrong(std::format("\"{}\" belongs to no node", all));
            continue;
        }
        if (first == "note" && s.starts_with('"')) {
            if (auto note = unquoted(s)) n->note = std::move(*note);
            else wrong(std::format("can't read \"{}\"", all));
            continue;
        }
        const std::string_view how = word(s);
        if (how == "=") {
            if (auto value = readValue(s)) n->values[std::string(first)] = std::move(*value);
            else wrong(std::format("can't read \"{}\"", all));
        } else if (how == "<-") {
            Node::From from;
            const std::string_view id = word(s);
            from.output = s;
            if (number(id, from.node) && !from.output.empty()) n->from[std::string(first)] = std::move(from);
            else wrong(std::format("can't read \"{}\"", all));
        } else if (how == "->") {
            int to = 0;
            if (number(s, to)) n->then[std::string(first)] = to;
            else wrong(std::format("can't read \"{}\"", all));
        } else {
            wrong(std::format("can't read \"{}\"", all));
        }
    }
    if (!begun) r.problems.push_back({0, "a Flow graph begins with \"flow 1\"", 1});
    std::stable_sort(g.nodes.begin(), g.nodes.end(), [](const Node& a, const Node& b) { return a.id < b.id; });
    return r;
}

} // namespace ayana::flow
