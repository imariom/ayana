#include "FlowScript.h"

#include "FlowOwn.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>

namespace ayana::flow {
namespace {

using Role = NodeKind::Role;
using Input = NodeKind::Input;

// --- What's done, in order: the same whatever the language ---------------------------------------------------------------------

struct Block;
struct Step {
    const Node* node = nullptr;
    const NodeKind* kind = nullptr;
    int jump = 0;                                              // or: do what begins at this node, which has a function of its own
    std::map<std::string, Block, std::less<>> inside;          // what's done inside it: If's Yes and No, what comes after a Wait
};
struct Block {
    std::vector<Step> steps;
};
struct Place { // where something is done: a block, and how far down in it, from the outermost
    std::vector<std::pair<int, int>> path;
    // What's made here is still known there.
    bool reaches(const Place& there) const {
        if (path.empty() || there.path.size() < path.size()) return false;
        const usize last = path.size() - 1;
        for (usize i = 0; i < last; ++i)
            if (path[i] != there.path[i]) return false;
        return path[last].first == there.path[last].first && path[last].second < there.path[last].second;
    }
};
struct Function { // an event's, or one for the steps that several others lead to
    const Node* node = nullptr;
    const NodeKind* kind = nullptr; // null: `node` is the first of those steps
    Block block;
};

// --- Names -----------------------------------------------------------------------------------------------------------------------

std::vector<std::string> wordsOf(std::string_view name) {
    std::vector<std::string> words;
    bool fresh = true;
    for (usize i = 0; i < name.size(); ++i) {
        const char c = name[i];
        const bool upper = c >= 'A' && c <= 'Z', lower = c >= 'a' && c <= 'z', digit = c >= '0' && c <= '9';
        if (!upper && !lower && !digit) {
            fresh = true;
            continue;
        }
        if (upper && i > 0 && ((name[i - 1] >= 'a' && name[i - 1] <= 'z') || (name[i - 1] >= '0' && name[i - 1] <= '9'))) fresh = true;
        if (fresh) words.emplace_back();
        words.back() += upper ? static_cast<char>(c - 'A' + 'a') : c;
        fresh = false;
    }
    return words;
}
enum class Case : u8 { Snake, Camel, Pascal };
std::string cased(std::string_view name, Case how) {
    std::string out;
    for (std::string w : wordsOf(name)) {
        if (how == Case::Snake && !out.empty()) out += '_';
        if ((how == Case::Pascal || (how == Case::Camel && !out.empty())) && w[0] >= 'a' && w[0] <= 'z') w[0] = static_cast<char>(w[0] - 'a' + 'A');
        out += w;
    }
    if (out.empty()) out = how == Case::Pascal ? "Unnamed" : "unnamed";
    return out[0] >= '0' && out[0] <= '9' ? "_" + out : out;
}
// As tools/bindgen writes the API's names in C#.
std::string apiPascal(std::string_view name) {
    std::string out;
    bool first = true;
    for (const char c : name) {
        if (c == '_' || c == ' ') {
            first = true;
            continue;
        }
        out += first && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        first = false;
    }
    return out;
}

const std::set<std::string, std::less<>>& keywords(Language l) {
    static const std::set<std::string, std::less<>> lua{"and", "break", "continue", "do", "else", "elseif", "end", "export", "false", "for", "function", "if", "in", "local",
        "nil", "not", "or", "repeat", "return", "then", "true", "type", "typeof", "until", "while", "self", "properties", "vec", "range", "print", "log", "warn", "error", "assert",
        "pcall", "pairs", "ipairs", "next", "select", "tostring", "tonumber", "math", "string", "table", "vector", "bit32", "buffer", "coroutine", "debug", "os", "utf8", "json",
        "run", "wait", "wait_frames", "wait_until", "timer", "events", "pool", "require", "time", "unit", "toward", "toward_vector", "remainder", "game", "script",
        "on_start", "on_update", "on_fixed_update", "on_late_update", "on_enable", "on_disable", "on_destroy", "on_trigger_enter", "on_trigger_exit", "on_collision_enter",
        "on_collision_exit", "on_scene_loaded", "on_animation_event", "flow"};
    static const std::set<std::string, std::less<>> cs{"abstract", "as", "async", "await", "base", "bool", "break", "byte", "case", "catch", "char", "checked", "class", "const",
        "continue", "decimal", "default", "delegate", "do", "double", "else", "enum", "event", "explicit", "extern", "false", "finally", "fixed", "float", "for", "foreach", "goto",
        "if", "implicit", "in", "int", "interface", "internal", "is", "lock", "long", "namespace", "new", "null", "object", "operator", "out", "override", "params", "private",
        "protected", "public", "readonly", "ref", "return", "sbyte", "sealed", "short", "sizeof", "stackalloc", "static", "string", "struct", "switch", "this", "throw", "true",
        "try", "typeof", "uint", "ulong", "unchecked", "unsafe", "ushort", "using", "var", "virtual", "void", "volatile", "while", "Name", "Position", "Entity", "Unit", "Toward",
        "TowardVector", "Remainder", "WaitUntil", "OnStart", "OnUpdate", "OnFixedUpdate", "OnLateUpdate", "OnEnable", "OnDisable", "OnDestroy", "OnTriggerEnter", "OnTriggerExit",
        "OnCollisionEnter", "OnCollisionExit", "OnSceneLoaded", "OnAnimationEvent", "Vector2", "Vector3", "Vector4", "Math", "System", "Ayana", "Timers", "Events",
        "Behaviour", "Engine", "UI", "Equals", "GetType", "ToString", "GetHashCode", "Finalize", "MemberwiseClone", "ReferenceEquals", "Expose", "Hide", "Range"};
    static const std::set<std::string, std::less<>> cpp{"alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char", "class", "concept", "const",
        "constexpr", "continue", "decltype", "default", "delete", "do", "double", "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if",
        "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "nullptr", "operator", "or", "private", "protected", "public", "register", "requires", "return",
        "short", "signed", "sizeof", "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using",
        "virtual", "void", "volatile", "while", "xor", "entity", "scriptHandle", "std", "engine", "timer", "events", "rest_of", "toward", "unit", "distance", "length", "dot",
        "detail", "to_vec2", "to_vec3", "onStart", "onUpdate", "onFixedUpdate", "onLateUpdate", "onEnable", "onDisable", "onDestroy", "onTriggerEnter", "onTriggerExit",
        "onCollisionEnter", "onCollisionExit", "onSceneLoaded", "onAnimationEvent", "Entity", "Vec2", "Vec3", "Vec4", "Value", "Behaviour", "Property", "Method", "Pool"};
    return l == Language::Lua ? lua : l == Language::CSharp ? cs : cpp;
}

struct EventForm {
    const char *id, *snake, *pascal;
    const char* cpp;        // its parameters' types
    const char* output;     // what the parameter is on the node
    const char *lua, *name; // what it's called in Lua, and elsewhere
    const char* cs;
};
constexpr std::array<EventForm, 13> kEvents{{
    {"enable", "on_enable", "OnEnable", "", "", "", "", ""},
    {"start", "on_start", "OnStart", "", "", "", "", ""},
    {"update", "on_update", "OnUpdate", "float", "seconds", "dt", "dt", "float dt"},
    {"fixed_update", "on_fixed_update", "OnFixedUpdate", "float", "seconds", "step", "step", "float step"},
    {"late_update", "on_late_update", "OnLateUpdate", "float", "seconds", "dt", "dt", "float dt"},
    {"trigger_enter", "on_trigger_enter", "OnTriggerEnter", "Entity", "other", "other", "other", "Entity other"},
    {"trigger_exit", "on_trigger_exit", "OnTriggerExit", "Entity", "other", "other", "other", "Entity other"},
    {"collision_enter", "on_collision_enter", "OnCollisionEnter", "Entity", "other", "other", "other", "Entity other"},
    {"collision_exit", "on_collision_exit", "OnCollisionExit", "Entity", "other", "other", "other", "Entity other"},
    {"scene_loaded", "on_scene_loaded", "OnSceneLoaded", "std::string_view", "path", "path", "path", "string path"},
    {"animation_event", "on_animation_event", "OnAnimationEvent", "std::string_view", "name", "name", "name", "string name"},
    {"disable", "on_disable", "OnDisable", "", "", "", "", ""},
    {"destroy", "on_destroy", "OnDestroy", "", "", "", "", ""},
}};
// Those that are part of another event: a handler that's set up at the start, or a question asked every frame.
bool atStart(std::string_view kind) { return kind == "message" || kind == "every"; }
bool eachFrame(std::string_view kind) { return kind == "key_pressed" || kind == "action_pressed"; }

u64 hashOf(std::string_view s) { // FNV-1a
    u64 h = 14695981039346656037ull;
    for (const char c : s)
        if (c != '\r') h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}
constexpr std::string_view kMark = " Written by Flow from ";

// How tightly a piece of code holds together: what's looser than its place needs parentheses.
enum Hold : int { Loose, Either, Both, Compare, Join, Sum, Product, Sign, Tight };
struct Code {
    std::string text;
    int hold = Tight;
    enum class Number : u8 { Literal, Int, Long, Float, Double } number = Number::Double; // what C# and C++ have it as
    double value = 0.0;   // a Literal's
    bool quoted = false;  // a text as it stands in the code
    bool name = false;    // a variable: C# can set its properties
    bool two = false;     // a vector of two numbers
};

class Writer {
public:
    Writer(const Graph& g, const Catalog& c, std::string_view name, Language l, std::string_view watched = {}, const Expanded* own = nullptr)
        : m_graph(g), m_catalog(c), m_l(l), m_name(name), m_watched(watched), m_own(own), m_class(flow::className(name)) {}

    Script write() {
        reserve();
        check();
        order();
        nameThings();
        if (m_l == Language::Lua) lua();
        else if (m_l == Language::CSharp) csharp();
        else cpp();
        Script s;
        for (const auto& [words, node] : m_lines) {
            s.text += words + "\n";
            s.nodes.push_back(node);
        }
        const std::string first = watched() ? std::format("{} What runs while {}.flow is watched: its script, with each node it comes to and each value it works out reported to the Flow panel.\n", isLua() ? "--" : "//", m_name)
                                            : std::format("{}{}{}.flow. Change the graph: what's changed here is lost. {:016x}\n", m_l == Language::Lua ? "--" : "//", kMark, m_name, hashOf(s.text));
        s.text = first + s.text;
        s.nodes.insert(s.nodes.begin(), 0);
        for (const Variable& v : m_graph.variables)
            if (v.shown) s.shown[v.name] = m_variables[v.name];
        s.problems = std::move(m_problems);
        return s;
    }

private:
    const Graph& m_graph;
    const Catalog& m_catalog;
    const Language m_l;
    const std::string m_name;
    const std::string m_watched; // the graph's path, in the copy that's watched
    const Expanded* m_own; // what of the graph came from nodes of one's own
    std::string m_class;
    std::vector<Problem> m_problems;
    std::vector<std::pair<std::string, int>> m_lines;
    int m_in = 0; // how far the next line is moved in

    std::vector<Function> m_functions;
    std::map<int, int> m_leads;               // how many lead to a step
    std::map<int, Place> m_places;            // where each step and event is
    std::map<int, Place> m_insides;           // and what's inside it, for what a loop gives
    int m_blocks = 0;
    std::set<int> m_waiting;                  // functions being followed
    std::set<std::pair<int, std::string>> m_used, m_kept; // what others ask of steps and events; those that have to be kept for the whole script
    std::set<std::string, std::less<>> m_taken;           // names
    std::map<std::string, std::string, std::less<>> m_variables; // the graph's name for one: the script's
    std::map<int, std::string> m_functionNames;                  // of a "function" event, or a step with one of its own
    std::map<std::pair<int, std::string>, std::string> m_names;  // of what a step gives. "": of what the API gave, whole
    std::set<std::string, std::less<>> m_helpers;
    std::vector<int> m_asking; // values being written: one that's asked for again goes round in a circle

    bool watched() const { return !m_watched.empty(); }
    bool isLua() const { return m_l == Language::Lua; }
    bool isCs() const { return m_l == Language::CSharp; }
    bool isCpp() const { return m_l == Language::Cpp; }
    std::string say(std::string_view inLua, std::string_view cs, std::string_view inCpp) const { return std::string(isLua() ? inLua : isCs() ? cs : inCpp); }

    void problem(int node, std::string what) {
        for (const Problem& p : m_problems)
            if (p.node == node && p.text == what) return;
        m_problems.push_back({node, std::move(what), 0});
    }
    void line(int node, std::string words) { m_lines.emplace_back(words.empty() ? words : std::string(static_cast<usize>(m_in) * 4, ' ') + words, node); }
    void begin(int node, std::string words) { // a block: "if x then", or "if (x)" and "{"
        if (isCpp()) words += words.empty() ? "{" : " {";
        line(node, std::move(words));
        if (isCs()) line(node, "{");
        ++m_in;
    }
    void end(int node, std::string_view tail = {}) {
        --m_in;
        line(node, (isLua() ? "end" : "}") + std::string(tail));
    }

    // In the copy that's watched: "flow.at(self, "Scripts/Coin.flow", 3)", and a value as "flow.value(self, "Scripts/Coin.flow", 3, "result", x)".
    std::string report(std::string_view what, int node) const {
        return std::format("{}({}, {}, {}", say("flow.", "Ayana.Flow.", "::ayana::module::flow::") + (isCs() ? apiPascal(what) : std::string(what)), selfCode().text, quote(m_watched), outer(node));
    }
    int outer(int node) const { // the one that's in the graph itself
        if (!m_own) return node;
        const auto o = m_own->outer.find(node);
        return o == m_own->outer.end() ? node : o->second;
    }
    void at(int node) {
        if (watched()) line(node, report("at", node) + (isLua() ? ")" : ");"));
    }
    Code seen(const Node& n, const NodeKind::Output& out, Code c) const {
        if (!watched()) return c;
        std::string name = out.name;
        if (outer(n.id) != n.id) { // inside one of one's own: only what that one gives
            const auto shown = m_own->gives.find({n.id, out.name});
            if (shown == m_own->gives.end()) return c;
            name = shown->second.second;
        }
        c.text = report("value", n.id) + ", " + quote(name) + ", " + c.text + ")";
        c.hold = Tight;
        c.name = false;
        return c;
    }

    // --- Before anything is written ------------------------------------------------------------------------------------------

    void reserve() {
        m_taken = std::set<std::string, std::less<>>(keywords(m_l).begin(), keywords(m_l).end());
        for (const std::string& g : m_catalog.groups()) m_taken.insert(isCs() ? apiPascal(g) : g);
        for (const NodeKind& k : m_catalog.kinds())
            if (!k.component.empty()) m_taken.insert(k.component);
        if (!isLua()) {
            if (m_taken.contains(m_class)) m_class += "Script";
            m_taken.insert(m_class);
        }
    }
    std::string fresh(std::string_view wanted, Case how) {
        const std::string base = cased(wanted, how);
        std::string name = base;
        if (m_taken.contains(name)) name = isLua() ? base + "_1" : base + "1";
        for (int i = 2; m_taken.contains(name); ++i) name = base + (isLua() ? "_" : "") + std::to_string(i);
        m_taken.insert(name);
        return name;
    }
    Case local() const { return isLua() ? Case::Snake : Case::Camel; }
    Case member() const { return isLua() ? Case::Snake : isCs() ? Case::Pascal : Case::Camel; }

    void check() {
        for (const Variable& v : m_graph.variables) {
            if (v.shown && (v.type == Type::Object || v.type == Type::Color)) problem(0, std::format("{} can't be in the Inspector: only a number, a text, yes or no, and a vector can", v.name));
            if (v.type != Type::Object && v.value.type != v.type) problem(0, std::format("{} doesn't start with a {}", v.name, typeId(v.type)));
        }
        std::set<std::string> known;
        for (const Node& n : m_graph.nodes) {
            const NodeKind* kind = m_catalog.find(n.kind);
            if (!kind) {
                problem(n.id, std::format("there's no node \"{}\"", n.kind));
                continue;
            }
            for (const auto& [name, value] : n.values)
                if (!kind->input(name)) problem(n.id, std::format("it has no input \"{}\"", name));
            for (const auto& [name, from] : n.from) {
                const Input* i = kind->input(name);
                const Node* other = m_graph.find(from.node);
                const NodeKind* otherKind = other ? m_catalog.find(other->kind) : nullptr;
                const NodeKind::Output* out = otherKind ? otherKind->output(from.output) : nullptr;
                if (!i || i->setting) problem(n.id, std::format("nothing can be connected to \"{}\"", name));
                else if (!other) problem(n.id, std::format("{} comes from a node that isn't there", i->title));
                else if (otherKind && !out) problem(n.id, std::format("{} comes from \"{}\", which {} doesn't have", i->title, from.output, otherKind->title));
                else if (out) {
                    const Type a = typeOf(m_graph, m_catalog, *other, *out), b = typeOf(m_graph, m_catalog, n, *i);
                    if (a == Type::Nothing) problem(n.id, std::format("{} comes from a message that carries nothing", i->title));
                    else if (a != Type::Any && b != Type::Any && !fits(a, b)) problem(n.id, std::format("{} takes a {}, not a {}", i->title.empty() ? name : i->title, typeId(b), typeId(a)));
                }
            }
            for (const auto& [way, to] : n.then) {
                const Node* other = m_graph.find(to);
                const NodeKind* otherKind = other ? m_catalog.find(other->kind) : nullptr;
                if (!kind->way(way)) problem(n.id, std::format("nothing can follow by \"{}\"", way));
                else if (!other) problem(n.id, "what follows isn't there");
                else if (otherKind && otherKind->role != Role::Step) problem(n.id, std::format("{} can't follow: it isn't a step", otherKind->title));
            }
            for (const Input& i : kind->inputs)
                if (i.needed && !n.from.contains(i.name)) problem(n.id, std::format("{} needs something connected", i.title));
            if (n.kind == "get" || n.kind == "set" || n.kind == "change") {
                const Variable* v = m_graph.variable(valueOf(n, *kind->input("variable")).text);
                if (!v) problem(n.id, valueOf(n, *kind->input("variable")).text.empty() ? "which variable?" : std::format("there's no variable {}", valueOf(n, *kind->input("variable")).text));
                else if (n.kind == "change" && v->type != Type::Number) problem(n.id, std::format("{} isn't a number", v->name));
            }
            if (n.kind == "function") {
                const std::string name = cased(valueOf(n, *kind->input("name")).text, Case::Snake);
                if (!known.insert(name).second) problem(n.id, std::format("there are two functions called {}", name));
            }
        }
    }

    static Value valueOf(const Node& n, const Input& i) {
        const auto it = n.values.find(i.name);
        return it == n.values.end() ? i.value : it->second;
    }
    const Node* functionNamed(std::string_view name) const {
        for (const Node& n : m_graph.nodes)
            if (n.kind == "function")
                if (const NodeKind* k = m_catalog.find(n.kind); k && cased(valueOf(n, *k->input("name")).text, Case::Snake) == cased(name, Case::Snake)) return &n;
        return nullptr;
    }

    // The steps in the order they're done, from each event.
    void order() {
        std::vector<const Node*> events;
        for (const Node& n : m_graph.nodes) {
            for (const auto& [way, to] : n.then) ++m_leads[to];
            if (const NodeKind* k = m_catalog.find(n.kind); k && k->role == Role::Event) events.push_back(&n);
        }
        std::vector<int> toDo; // steps with a function of their own
        std::set<int> done;
        const auto followAll = [&] {
            while (!toDo.empty()) {
                const int id = toDo.front();
                toDo.erase(toDo.begin());
                if (!done.insert(id).second) continue;
                Function f;
                f.node = m_graph.find(id);
                const Place at{{{++m_blocks, 0}}};
                follow(id, f.block, at, toDo, true);
                m_functions.push_back(std::move(f));
            }
        };
        for (const Node* n : events) {
            Function f;
            f.node = n, f.kind = m_catalog.find(n->kind);
            Place at{{{++m_blocks, 0}}};
            m_places[n->id] = m_insides[n->id] = at;
            at.path.back().second = 1;
            if (const auto next = n->then.find("then"); next != n->then.end()) follow(next->second, f.block, at, toDo, false);
            m_functions.push_back(std::move(f));
            followAll();
        }
        for (const Function& f : m_functions) circles(f);
        for (const Function& f : m_functions) {
            if (f.kind)
                for (const Input& i : f.kind->inputs) ask(*f.node, i.name, Place{}); // Every's seconds, before anything happens
            uses(f.block);
        }
    }
    void follow(int id, Block& into, Place at, std::vector<int>& toDo, bool first) {
        while (id) {
            const Node* n = m_graph.find(id);
            const NodeKind* kind = n ? m_catalog.find(n->kind) : nullptr;
            if (!kind || kind->role != Role::Step) return;
            Step next;
            next.node = n, next.kind = kind;
            if (!first && m_leads[id] > 1) {
                next.jump = id;
                into.steps.push_back(std::move(next));
                toDo.push_back(id);
                return;
            }
            first = false;
            m_places[id] = at;
            const auto way = [&](std::string_view name) {
                const auto it = n->then.find(name);
                return it == n->then.end() ? 0 : it->second;
            };
            const bool waits = n->kind == "wait" || n->kind == "wait_until" || n->kind == "wait_frames";
            const bool after = kind->way("after");
            for (const NodeKind::Way& w : kind->ways) {
                if (w.name == "after" || (w.name == "then" && !waits && !after)) continue;
                Place within = at;
                within.path.push_back({++m_blocks, 0});
                if (w.name == "each") m_insides[id] = within;
                within.path.back().second = 1;
                follow(way(w.name), next.inside[w.name], within, toDo, false);
            }
            into.steps.push_back(std::move(next));
            ++at.path.back().second;
            id = after ? way("after") : waits ? 0 : way("then");
        }
    }
    // Steps that lead back to themselves with no wait between would never let the game go on.
    void circles(const Function& f) {
        std::vector<int> path;
        std::set<int> seen;
        const auto go = [&](auto&& again, const Function& from) -> void {
            const int id = from.node->id;
            if (std::find(path.begin(), path.end(), id) != path.end()) {
                problem(id, "this goes round without end. Put a Wait in it, or use Repeat");
                return;
            }
            if (!seen.insert(id).second) return;
            path.push_back(id);
            const auto into = [&](auto&& deeper, const Block& b) -> void {
                for (const Step& s : b.steps) {
                    int to = s.jump;
                    if (!to && s.node->kind == "run")
                        if (const Node* fn = functionNamed(valueOf(*s.node, *s.kind->input("name")).text)) to = fn->id;
                    if (to)
                        for (const Function& other : m_functions)
                            if (other.node->id == to) again(again, other);
                    if (s.jump) continue;
                    for (const auto& [way, inside] : s.inside)
                        if (!s.node->kind.starts_with("wait") && way != "done") deeper(deeper, inside);
                }
            };
            into(into, from.block);
            path.pop_back();
        };
        go(go, f);
    }
    // What the steps of a block ask of others, and where.
    void uses(const Block& b) {
        for (const Step& s : b.steps) {
            if (s.jump) continue;
            for (const Input& i : s.kind->inputs) ask(*s.node, i.name, m_places[s.node->id]);
            for (const auto& [way, inside] : s.inside) uses(inside);
        }
    }
    void ask(const Node& n, std::string_view which, const Place& here, int deep = 0) {
        const auto from = n.from.find(which);
        const Node* other = from == n.from.end() ? nullptr : m_graph.find(from->second.node);
        const NodeKind* kind = other ? m_catalog.find(other->kind) : nullptr;
        if (!kind || !kind->output(from->second.output)) return;
        if (kind->role == Role::Value) {
            if (deep > 200) return; // round in a circle: said where it's written
            for (const Input& i : kind->inputs) ask(*other, i.name, here, deep + 1);
            return;
        }
        const std::string what = keyOf(*kind, from->second.output);
        m_used.insert({other->id, what});
        const auto& places = kind->role == Role::Event || other->kind == "repeat" || other->kind == "for_each" ? m_insides : m_places;
        const auto place = places.find(other->id);
        if (place == places.end() || !place->second.reaches(here)) m_kept.insert({other->id, what});
    }
    // What the API gives is kept whole; the others by what they are.
    static std::string keyOf(const NodeKind& kind, const std::string& which) { return kind.api ? std::string() : which; }

    void nameThings() {
        for (const Variable& v : m_graph.variables) m_variables[v.name] = fresh(v.name, isCs() && !v.shown ? Case::Camel : member());
        for (const Function& f : m_functions) {
            if (!f.kind) {
                m_functionNames[f.node->id] = fresh(f.node->note.empty() || f.node->note.size() > 40 ? std::format("step {}", f.node->id) : f.node->note, member());
            } else if (f.node->kind == "function") {
                const std::string wanted = cased(valueOf(*f.node, *f.kind->input("name")).text, member());
                const std::string name = fresh(wanted, member());
                if (name != wanted && !m_kept.contains({f.node->id, "?"})) problem(f.node->id, std::format("a function can't be called {}: the name is taken", wanted));
                m_functionNames[f.node->id] = name;
            }
        }
        for (const EventForm& e : kEvents)
            if (*e.lua) m_taken.insert(isLua() ? e.lua : e.name);
        m_taken.insert("sender");
        for (const auto& [id, what] : m_used) {
            const Node& n = *m_graph.find(id);
            const NodeKind& kind = *m_catalog.find(n.kind);
            std::string wanted = what;
            if (kind.api) {
                const std::string& fn = kind.api->name;
                wanted = fn == "spawn" || fn == "instantiate" ? "copy" : fn.find("cast") != std::string::npos ? "hit" : fn.starts_with("random") ? "chance" : fn + " result";
            } else if (what == "index") {
                wanted = "turn";
            } else if (kind.role == Role::Event && n.kind != "message") {
                if (!m_kept.contains({id, what})) { // the event's own parameter
                    for (const EventForm& e : kEvents)
                        if (n.kind == e.id) m_names[{id, what}] = isLua() ? e.lua : e.name;
                    if (n.kind == "function") m_names[{id, what}] = "sender";
                    continue;
                }
                wanted = "last " + what;
            } else if (n.kind == "message") {
                wanted = valueOf(n, *kind.input("name")).text + " value";
            }
            m_names[{id, what}] = fresh(wanted, local());
        }
    }

    // --- Values ----------------------------------------------------------------------------------------------------------------

    static Code code(std::string words, int hold = Tight) {
        Code c;
        c.text = std::move(words), c.hold = hold;
        return c;
    }
    static std::string in(const Code& c, int place) { return c.hold < place ? "(" + c.text + ")" : c.text; }
    static std::string digits(double v) { return std::fabs(v) < 1e15 && v == std::floor(v) ? std::format("{}", static_cast<i64>(v)) : std::format("{}", v); }
    static Code literal(double v) {
        Code c = code(digits(v), v < 0.0 ? Sign : Tight);
        c.number = Code::Number::Literal, c.value = v;
        return c;
    }
    std::string quote(std::string_view s) const {
        std::string out = "\"";
        for (const char c : s) {
            if (c == '\n') out += "\\n";
            else if (c == '\t') out += "\\t";
            else {
                if (c == '"' || c == '\\') out += '\\';
                out += c;
            }
        }
        return out + '"';
    }
    Code written(const Value& v) {
        const math::vec4& p = v.vector;
        const auto part = [&](float f) { return single(literal(round(f))); };
        switch (v.type) {
        case Type::Bool: return code(v.flag ? "true" : "false");
        case Type::Number: return literal(v.number);
        case Type::Text: {
            Code c = code(quote(v.text));
            c.quoted = true;
            return c;
        }
        case Type::Vector: return code(std::format("{}{}, {}, {}{}", say("vec(", "new Vector3(", "Vec3{"), part(p.x), part(p.y), part(p.z), say(")", ")", "}")));
        case Type::Color: return code(isLua() ? std::format("({{x = {}, y = {}, z = {}, w = {}}})", part(p.x), part(p.y), part(p.z), part(p.w))
                                              : std::format("{}{}, {}, {}, {}{}", say("", "new Vector4(", "Vec4{"), part(p.x), part(p.y), part(p.z), part(p.w), say("", ")", "}")));
        default: return code(say("nil", "Entity.None", "Entity{}"));
        }
    }
    static double round(float f) { return std::strtod(std::format("{}", f).c_str(), nullptr); } // 0.1f is 0.1

    // A number as a float, and as a whole one: what the engine takes.
    std::string single(const Code& c) const {
        using N = Code::Number;
        if (isLua() || c.number == N::Float) return c.text;
        if (c.number == N::Literal) return c.value == std::floor(c.value) && std::fabs(c.value) < 1e7 ? c.text : c.text + "f";
        if (isCs()) return c.number == N::Double ? "(float)" + in(c, Tight) : c.text;
        return "static_cast<float>(" + c.text + ")";
    }
    std::string whole(const Code& c, std::string_view cs, std::string_view inCpp) const {
        using N = Code::Number;
        if (isLua()) return c.text;
        if (c.number == N::Literal) return digits(std::trunc(c.value));
        if (c.number == N::Int && cs == "int") return c.text;
        return isCs() ? std::format("({}){}", cs, in(c, Tight)) : std::format("static_cast<{}>({})", inCpp, c.text);
    }
    // Two numbers that are worked with: not both whole ones, which C# and C++ would divide without a remainder.
    std::pair<Code, Code> numbers(Code a, Code b) const {
        using N = Code::Number;
        const auto counts = [](const Code& c) { return c.number == N::Double || c.number == N::Float || (c.number == N::Literal && c.value != std::floor(c.value)); };
        if (!isLua() && !counts(a) && !counts(b)) {
            Code& one = a.number == N::Literal || b.number != N::Literal ? a : b;
            if (one.number == N::Literal) one.text += ".0";
            else one.text = isCs() ? "(double)" + in(one, Tight) : "static_cast<double>(" + one.text + ")", one.hold = isCs() ? Sign : Tight;
            one.number = N::Double;
        }
        return {std::move(a), std::move(b)};
    }
    static Code::Number both(const Code& a, const Code& b) {
        const auto isFloat = [](const Code& c) { return c.number == Code::Number::Float; };
        const auto plain = [](const Code& c) { return c.number == Code::Number::Literal && c.value == std::floor(c.value); };
        return (isFloat(a) || isFloat(b)) && (isFloat(a) || plain(a)) && (isFloat(b) || plain(b)) ? Code::Number::Float : Code::Number::Double;
    }
    Code work(const char* sign, int hold, const Code& x, const Code& y) const {
        const auto [a, b] = numbers(x, y);
        Code c = code(std::format("{} {} {}", in(a, hold), sign, in(b, hold + 1)), hold);
        c.number = both(a, b);
        return c;
    }
    Code call(std::string_view function, const std::vector<std::string>& arguments) const {
        std::string words(function);
        words += "(";
        for (usize i = 0; i < arguments.size(); ++i) words += (i ? ", " : "") + arguments[i];
        return code(words + ")");
    }
    // A vector of three: some of the API gives two.
    Code three(Code c) const {
        if (!c.two || isLua()) return c;
        return code(isCs() ? "new Vector3(" + c.text + ", 0)" : "to_vec3(" + c.text + ")");
    }
    std::string text(const Code& c) const { return isCpp() && c.quoted ? "std::string(" + c.text + ")" : c.text; }

    Code asText(const Code& c, Type from) {
        switch (from) {
        case Type::Number: return call(say("text.number", "Text.Number", "text::number"), {c.text});
        case Type::Vector: return call(say("text.vector", "Text.Vector", "text::vector"), {three(c).text});
        case Type::Bool: return isLua() ? call("tostring", {c.text}) : code(std::format("{} ? \"true\" : \"false\"", in(c, Either)), Loose);
        case Type::Object: return property(c, "name");
        default: return c;
        }
    }
    Code property(const Code& object, std::string_view name) const {
        return code(in(object, Tight) + say(".", ".", ".") + (isCs() ? apiPascal(name) : std::string(name)) + (isCpp() ? "()" : ""));
    }
    Code selfCode() const {
        Code c = code(say("self", "Entity", "entity"));
        c.name = true;
        return c;
    }

    // An input's value, as its type has it.
    Code input(const Node& n, std::string_view name) {
        const NodeKind& kind = *m_catalog.find(n.kind);
        const Input& i = *kind.input(name);
        Type want = typeOf(m_graph, m_catalog, n, i);
        if (const auto from = n.from.find(name); from != n.from.end() && !i.setting) {
            const Node* other = m_graph.find(from->second.node);
            const NodeKind* otherKind = other ? m_catalog.find(other->kind) : nullptr;
            const NodeKind::Output* out = otherKind ? otherKind->output(from->second.output) : nullptr;
            if (out) {
                Code c = output(*other, *otherKind, *out);
                const Type have = typeOf(m_graph, m_catalog, *other, *out);
                return want == Type::Text && have != Type::Text ? asText(c, have) : c;
            }
        }
        if (i.self) return selfCode();
        Value v = valueOf(n, i);
        if (want == Type::Any) want = Type::Number;
        if (v.type != want && want != Type::Object && want != Type::Objects) {
            if (v.type != Type::Nothing) problem(n.id, std::format("{} is a {}, not a {}", i.title, typeId(want), typeId(v.type)));
            v = want == Type::Bool ? Value::of(false) : want == Type::Number ? Value::of(0.0) : want == Type::Text ? Value::of(std::string()) : want == Type::Vector ? Value::of(math::vec3{})
                                                                                                                                              : Value::color({1.0f, 1.0f, 1.0f, 1.0f});
        }
        if (want == Type::Objects) return code(say("{}", "System.Array.Empty<Entity>()", "std::vector<Entity>{}"));
        return written(v);
    }

    Code output(const Node& n, const NodeKind& kind, const NodeKind::Output& out) {
        if (kind.role != Role::Value) return seen(n, out, given(n, kind, out));
        if (std::find(m_asking.begin(), m_asking.end(), n.id) != m_asking.end()) {
            problem(n.id, "its value depends on itself");
            return literal(0.0);
        }
        m_asking.push_back(n.id);
        Code c = kind.api ? fromApi(asked(n, kind), kind.api->returns) : kind.field ? fieldOf(n, kind) : own(n, out.name);
        m_asking.pop_back();
        return seen(n, out, std::move(c));
    }
    // What a step or an event gave.
    Code given(const Node& n, const NodeKind& kind, const NodeKind::Output& out) {
        const auto it = m_names.find({n.id, keyOf(kind, out.name)});
        Code c = code(it == m_names.end() ? std::string("unnamed") : it->second);
        c.name = true;
        if (!kind.api) {
            if (n.kind == "repeat") c.number = Code::Number::Int;
            else if (kind.role == Role::Event && n.kind != "message" && !m_kept.contains({n.id, out.name})) c.number = Code::Number::Float;
            return c;
        }
        const ApiType& r = kind.api->returns;
        const bool holds = r.optional && r.kind != ApiType::Kind::Entity;
        if (holds && out.name == "found" && isCs() && r.kind == ApiType::Kind::Text) return code(c.text + " != null", Compare);
        if (holds && out.name == "found") return code(say(c.text + " ~= nil", c.text + ".HasValue", c.text + ".has_value()"), isLua() ? Compare : Tight);
        if (holds && !isLua()) c = code(c.text + (isCs() ? (r.kind == ApiType::Kind::Text ? "!" : "!.Value") : ".value()"));
        if (r.kind == ApiType::Kind::Struct) {
            for (const ApiField& f : *m_catalog.structFields(r.ref))
                if (f.name == out.name) return fromApi(code(c.text + "." + (isCs() ? apiPascal(f.name) : f.name)), f.type, true);
        }
        if (holds) c = fromApi(c, r);
        else c.two = r.kind == ApiType::Kind::Vec2; // a number is kept as a double, whatever the engine has it as
        return c;
    }
    static Code::Number numberOf(const ApiType& t) {
        using K = ApiType::Kind;
        return t.kind == K::Float ? Code::Number::Float : t.kind == K::Int ? Code::Number::Int : t.kind == K::Long || t.kind == K::UInt || t.kind == K::ULong ? Code::Number::Long : Code::Number::Double;
    }
    // What the engine gave, as Flow has it: an object or none, a text.
    Code fromApi(Code c, const ApiType& t, bool raw = false) const {
        using K = ApiType::Kind;
        c.number = numberOf(t);
        c.two = t.kind == K::Vec2;
        if (t.kind == K::Entity && t.optional && !isLua()) return isCs() ? code(c.text + " ?? Entity.None", Loose) : code(c.text + ".value_or(Entity{})");
        if (t.kind == K::Entity && raw && isCpp()) return code("Entity{" + c.text + "}");
        if (t.kind == K::Enum && !isLua()) {
            if (isCs()) return code(c.text + ".ToString()");
            std::string names;
            if (const auto* values = m_catalog.enumValues(t.ref))
                for (const std::string& v : *values) names += (names.empty() ? "" : ", ") + quote(v);
            return code(std::format("std::string(std::array{{{}}}.at(static_cast<std::size_t>({})))", names, c.text));
        }
        return c;
    }

    std::string argument(const Node& n, std::string_view name, const ApiType& t) {
        using K = ApiType::Kind;
        const Code c = input(n, name);
        switch (t.kind) {
        case K::Float: return single(c);
        case K::Int: return whole(c, "int", "std::int32_t");
        case K::Long: return whole(c, "long", "std::int64_t");
        case K::UInt: return whole(c, "uint", "std::uint32_t");
        case K::ULong: return whole(c, "ulong", "std::uint64_t");
        case K::Vec2:
            if (isLua() || c.two) return c.text;
            if (!n.from.contains(name)) { // as it was typed in
                const math::vec4 v = valueOf(n, *m_catalog.find(n.kind)->input(name)).vector;
                return std::format("{}{}, {}{}", say("", "new Vector2(", "Vec2{"), single(literal(round(v.x))), single(literal(round(v.y))), say("", ")", "}"));
            }
            if (isCpp()) return "to_vec2(" + c.text + ")";
            return std::format("new Vector2({0}.X, {0}.Y)", in(c, Tight));
        case K::Vec3: return three(c).text;
        case K::Enum: {
            const std::string chosen = valueOf(n, *m_catalog.find(n.kind)->input(name)).text;
            if (isLua()) return quote(chosen);
            if (isCs()) return t.ref + "." + chosen;
            const auto* values = m_catalog.enumValues(t.ref);
            const auto at = values ? std::find(values->begin(), values->end(), chosen) : std::vector<std::string>::const_iterator{};
            return std::format("{} /* {} */", values && at != values->end() ? at - values->begin() : 0, chosen);
        }
        default: return c.text;
        }
    }
    // A call of the script API.
    Code asked(const Node& n, const NodeKind& kind) {
        const ApiFunction& f = *kind.api;
        const bool object = f.group == "Entity";
        const Code target = object ? input(n, "object") : Code{};
        if (f.property) return property(target, f.name);
        std::vector<std::string> arguments;
        const usize first = object ? 1 : 0;
        const auto isSet = [&](const ApiFunction::Param& p) { return n.from.contains(p.name) || n.values.contains(p.name) || !kind.input(p.name)->open; };
        usize last = f.params.size();
        while (last > first && !isSet(f.params[last - 1]) && f.params[last - 1].optional) --last;
        bool skipped = false;
        for (usize i = first; i < last; ++i) {
            const ApiFunction::Param& p = f.params[i];
            if (isSet(p)) arguments.push_back((skipped && isCs() ? p.name + ": " : "") + argument(n, p.name, p.type));
            else if (isCs() && p.optional) skipped = true;
            else arguments.push_back(p.optional && isCpp() ? p.start : say("nil", "null", "std::nullopt"));
        }
        std::string name = isCs() ? apiPascal(f.name) : f.name;
        if (object) return call(in(target, Tight) + (isLua() ? ":" : ".") + name, arguments);
        if (isCs() && f.group == "ui" && f.name == "text") name = "GetText";
        const std::string library = f.group == "global" ? say("", "Engine.", "engine::") : isCs() ? (f.group == "ui" ? "UI" : apiPascal(f.group)) + "." : f.group + say(".", ".", "::");
        return call(library + name, arguments);
    }
    Code fieldOf(const Node& n, const NodeKind& kind) {
        const Code object = input(n, "object");
        const std::string& f = kind.field->name;
        return fromApi(code(isLua() ? std::format("{}.{}.{}", in(object, Tight), kind.component, f) : isCs() ? std::format("new {}({}).{}", kind.component, object.text, apiPascal(f))
                                                                                                             : std::format("{}{{{}}}.{}()", kind.component, object.text, f)), kind.field->type);
    }

    std::string helper(const char* name) {
        m_helpers.insert(name);
        return cased(name, isCs() ? Case::Pascal : Case::Snake);
    }
    Code compared(const Node& n, const char* sign) {
        Code a = input(n, "a"), b = input(n, "b");
        const Input& first = *m_catalog.find(n.kind)->input("a");
        const Type type = typeOf(m_graph, m_catalog, n, first);
        if (type == Type::Color || type == Type::Objects) problem(n.id, "these can't be compared");
        if (type == Type::Text && a.quoted) a.text = text(a);
        if (type == Type::Vector) a = three(a), b = three(b);
        return code(std::format("{} {} {}", in(a, Join), sign, in(b, Join)), Compare);
    }
    std::string degrees(const Code& c) const {
        if (isLua()) return "math.rad(" + c.text + ")";
        return isCs() ? "double.DegreesToRadians(" + c.text + ")" : in(c, Product) + " * std::numbers::pi / 180.0";
    }
    // Flow's own values.
    Code own(const Node& n, const std::string& which) {
        const std::string& k = n.kind;
        const auto a = [&] { return input(n, "a"); };
        const auto b = [&] { return input(n, "b"); };
        if (k == "self") return selfCode();
        if (k == "get") return variable(valueOf(n, *m_catalog.find(k)->input("variable")).text);
        if (k == "is_there") {
            const Code o = input(n, "object");
            return isLua() ? code(in(o, Join) + " ~= nil", Compare) : code("!" + in(o, Tight) + (isCs() ? ".IsNone" : ".isNone()"), Sign);
        }
        if (k == "count") {
            const Code list = input(n, "list");
            Code c = code(isLua() ? "#" + in(list, Tight) : isCs() ? in(list, Tight) + ".Length" : "static_cast<double>(" + list.text + ".size())", isLua() ? Sign : Tight);
            if (isCs()) c.number = Code::Number::Int;
            return c;
        }
        if (k == "saved") {
            const Input& i = *m_catalog.find(k)->input("fallback");
            const Type type = typeOf(m_graph, m_catalog, n, i);
            const Code fallback = input(n, "fallback");
            if (type == Type::Object || type == Type::Objects || type == Type::Color) problem(n.id, std::format("a {} can't be saved", typeId(type)));
            const std::string all = std::format("{}({}, {})", say("save.get", "Save.Get", "save::get"), input(n, "key").text, type == Type::Vector ? three(fallback).text : fallback.text);
            return isLua() ? code(all) : code(all + "." + partOf(type));
        }
        if (k == "and" || k == "or") {
            const int hold = k == "and" ? Both : Either;
            const Code x = a(), y = b();
            const int inner = hold == Either && !isLua() ? Compare : hold; // compilers ask for the parentheses
            return code(std::format("{} {} {}", in(x, x.hold == hold ? hold : inner), isLua() ? k : k == "and" ? "&&" : "||", in(y, hold + 1 > inner ? hold + 1 : inner)), hold);
        }
        if (k == "not") return code((isLua() ? "not " : "!") + in(a(), isLua() ? Sign : Tight), Sign);
        if (k == "equals") return compared(n, "==");
        if (k == "differs") return compared(n, isLua() ? "~=" : "!=");
        if (k == "less") return compared(n, "<");
        if (k == "at_most") return compared(n, "<=");
        if (k == "greater") return compared(n, ">");
        if (k == "at_least") return compared(n, ">=");
        if (k == "choose") {
            const Code c = input(n, "condition");
            Code x = a(), y = b();
            const Type type = typeOf(m_graph, m_catalog, n, *m_catalog.find(k)->input("a"));
            if (type == Type::Vector) x = three(x), y = three(y);
            Code r = code(isLua() ? std::format("if {} then {} else {}", c.text, x.text, y.text) : std::format("{} ? {} : {}", in(c, Either), in(code(text(x), x.hold), Either), in(code(text(y), y.hold), Either)), Loose);
            r.number = type == Type::Number ? both(x, y) : Code::Number::Double;
            if (type == Type::Number && !isLua() && x.number != Code::Number::Double && r.number == Code::Number::Double) {
                const auto [p, q] = numbers(x, y);
                r.text = std::format("{} ? {} : {}", in(c, Either), in(p, Either), in(q, Either));
            }
            return r;
        }
        if (k == "add" || k == "subtract") {
            const Type type = typeOf(m_graph, m_catalog, n, *m_catalog.find(k)->input("a"));
            if (type != Type::Number && type != Type::Vector && type != Type::Any) problem(n.id, std::format("only numbers and vectors can be {}", k == "add" ? "added. For text there's Join Text" : "subtracted"));
            const char* sign = k == "add" ? "+" : "-";
            if (type != Type::Vector) return work(sign, Sum, a(), b());
            return code(std::format("{} {} {}", in(three(a()), Sum), sign, in(three(b()), Sum + 1)), Sum);
        }
        if (k == "multiply") return work("*", Product, a(), b());
        if (k == "divide") return work("/", Product, a(), b());
        if (k == "remainder") {
            const auto [x, y] = numbers(a(), b());
            if (isLua()) return code(std::format("{} % {}", in(x, Product), in(y, Product + 1)), Product);
            helper("remainder");
            return call(isCs() ? "Remainder" : "rest_of", {x.text, y.text}); // C has a remainder() of its own, with another answer
        }
        if (k == "power" || k == "min" || k == "max") {
            const auto [x, y] = numbers(a(), b());
            if (k == "power") return call(say("math.pow", "Math.Pow", "std::pow"), {x.text, y.text});
            Code c = least(k == "min", x.text, y.text);
            c.number = isCpp() ? Code::Number::Double : both(x, y);
            return c;
        }
        if (k == "clamp") {
            const auto [value, low] = numbers(input(n, "value"), input(n, "low"));
            return least(true, least(false, value.text, low.text).text, input(n, "high").text);
        }
        if (k == "mix") return work("+", Sum, a(), work("*", Product, work("-", Sum, b(), a()), input(n, "amount")));
        if (k == "negative") {
            Code x = a();
            Code c = code("-" + in(x, Tight), Sign);
            c.number = x.number, c.value = -x.value;
            return c;
        }
        if (k == "absolute" || k == "round" || k == "floor" || k == "ceil" || k == "root") {
            const auto [x, none] = numbers(a(), literal(1.0));
            if (k == "round") return isCs() ? call("Math.Round", {x.text, "System.MidpointRounding.AwayFromZero"}) : call(say("math.round", "", "std::round"), {x.text});
            const char* inLua = k == "absolute" ? "abs" : k == "root" ? "sqrt" : k == "floor" ? "floor" : "ceil";
            const char* cs = k == "absolute" ? "Abs" : k == "root" ? "Sqrt" : k == "floor" ? "Floor" : "Ceiling";
            Code c = call(say("math.", "Math.", "std::") + (isCs() ? cs : inLua), {x.text});
            if (x.number == Code::Number::Float && (isCpp() || k == "absolute")) c.number = Code::Number::Float;
            return c;
        }
        if (k == "sine" || k == "cosine") return call(say("math.", "Math.", "std::") + (k == "sine" ? say("sin", "Sin", "sin") : say("cos", "Cos", "cos")), {degrees(a())});
        if (k == "toward") return call(helper("toward"), {a().text, b().text, input(n, "step").text});
        if (k == "vector") {
            const std::string x = single(input(n, "x")), y = single(input(n, "y")), z = single(input(n, "z"));
            return code(std::format("{}{}, {}, {}{}", say("vec(", "new Vector3(", "Vec3{"), x, y, z, say(")", ")", "}")));
        }
        if (k == "color") {
            const std::string r = single(input(n, "r")), g = single(input(n, "g")), bl = single(input(n, "b")), al = single(input(n, "a"));
            return code(isLua() ? std::format("({{x = {}, y = {}, z = {}, w = {}}})", r, g, bl, al) : std::format("{}{}, {}, {}, {}{}", say("", "new Vector4(", "Vec4{"), r, g, bl, al, say("", ")", "}")));
        }
        if (k == "split" || k == "split_color") {
            const Code v = input(n, k == "split" ? "vector" : "color");
            const std::string part = k == "split" ? which : which == "r" ? "x" : which == "g" ? "y" : which == "b" ? "z" : "w";
            if (v.two && part == "z" && !isLua()) return literal(0.0);
            Code c = code(in(v, Tight) + "." + (isCs() ? apiPascal(part) : part));
            c.number = Code::Number::Float;
            return c;
        }
        if (k == "scale") return code(std::format("{} * {}", in(three(input(n, "vector")), Product), in(code(single(input(n, "by")), isCs() ? Sign : input(n, "by").hold), Product + 1)), Product);
        if (k == "distance" || k == "dot") {
            const Code x = three(a()), y = three(b());
            if (isLua()) return k == "dot" ? call("vector.dot", {x.text, y.text}) : call("vector.magnitude", {std::format("{} - {}", in(x, Sum), in(y, Sum + 1))});
            Code c = call(isCs() ? (k == "dot" ? "Vector3.Dot" : "Vector3.Distance") : k, {x.text, y.text});
            c.number = Code::Number::Float;
            return c;
        }
        if (k == "length") {
            const Code v = three(input(n, "vector"));
            Code c = isLua() ? call("vector.magnitude", {v.text}) : isCs() ? code(in(v, Tight) + ".Length()") : call("length", {v.text});
            c.number = Code::Number::Float;
            return c;
        }
        if (k == "direction") return call(isCpp() ? "unit" : helper("unit"), {three(input(n, "vector")).text});
        if (k == "toward_vector") return call(isCpp() ? "toward" : helper("toward_vector"), {three(a()).text, three(b()).text, single(input(n, "step"))});
        if (k == "join") {
            std::string all;
            for (const char* name : {"a", "b", "c", "d"}) {
                if ((name[0] == 'c' || name[0] == 'd') && !n.from.contains(name) && !n.values.contains(name)) continue;
                const Code part = input(n, name);
                all += all.empty() ? in(code(text(part), part.hold), Join) : (isLua() ? " .. " : " + ") + in(part, Join + 1);
            }
            return code(std::move(all), Join);
        }
        problem(n.id, std::format("\"{}\" can't be written", k));
        return literal(0.0);
    }
    Code least(bool min, const std::string& a, const std::string& b) const { return call(min ? say("math.min", "Math.Min", "std::min<double>") : say("math.max", "Math.Max", "std::max<double>"), {a, b}); }
    std::string partOf(Type type) const { // of a Value, in C# and C++
        switch (type) {
        case Type::Bool: return isCs() ? "AsBool" : "as_bool()";
        case Type::Text: return isCs() ? "AsString" : "as_string()";
        case Type::Vector: return isCs() ? "AsVector" : "as_vector()";
        case Type::Object: return isCs() ? "AsEntity ?? Entity.None" : "as_entity().value_or(Entity{})";
        default: return isCs() ? "AsNumber" : "as_number()";
        }
    }
    Code variable(std::string_view name) const {
        const Variable* v = m_graph.variable(name);
        const auto it = m_variables.find(name);
        Code c = code(it == m_variables.end() ? std::string("unnamed") : v && v->shown && isLua() ? "properties." + it->second : it->second);
        c.name = true;
        return c;
    }

    // --- Steps -----------------------------------------------------------------------------------------------------------------

    std::string typeName(Type t) const {
        switch (t) {
        case Type::Bool: return "bool";
        case Type::Text: return say("", "string", "std::string");
        case Type::Vector: return say("", "Vector3", "Vec3");
        case Type::Color: return say("", "Vector4", "Vec4");
        case Type::Object: return "Entity";
        case Type::Objects: return say("", "Entity[]", "std::vector<Entity>");
        default: return "double";
        }
    }
    // The type of what a call gives, as a variable has it.
    std::string typeName(const ApiType& t) const {
        using K = ApiType::Kind;
        std::string name = t.kind == K::Struct ? t.ref : t.kind == K::Bool ? "bool" : t.kind == K::Text || t.kind == K::Enum ? typeName(Type::Text) : t.kind == K::Vec2 ? say("", "Vector2", "Vec2")
                         : t.kind == K::Vec3 ? typeName(Type::Vector) : t.kind == K::Vec4 ? typeName(Type::Color) : t.kind == K::Entity ? "Entity" : t.kind == K::Entities ? typeName(Type::Objects)
                         : t.optional && t.kind == K::Float ? "float" : t.optional && t.kind == K::Int ? say("", "int", "std::int32_t") : "double";
        if (!t.optional || t.kind == K::Entity) return name;
        return isCs() ? name + "?" : "std::optional<" + name + ">";
    }
    void keep(const Node& n, const std::string& what, const std::string& type, const std::string& value) {
        const std::string& name = m_names[{n.id, what}];
        if (m_kept.contains({n.id, what})) line(n.id, name + " = " + value + (isLua() ? "" : ";"));
        else line(n.id, isLua() ? "local " + name + " = " + value : (isCpp() ? "const " : "") + type + " " + name + " = " + value + ";");
    }
    void noted(const Node& n) {
        std::string_view note = n.note;
        while (!note.empty()) {
            const usize stop = note.find('\n');
            line(n.id, say("-- ", "// ", "// ") + std::string(note.substr(0, stop)));
            note = stop == std::string_view::npos ? std::string_view() : note.substr(stop + 1);
        }
    }
    void block(const Block& b) {
        for (const Step& s : b.steps) step(s);
    }
    std::string lambda() const { return say("function()", "() =>", "[=, this]"); }
    // Something that's done later: "timer.after(1, function()".
    void later(int node, const std::string& before, const Block& b, std::string_view after = ")", bool event = false) {
        begin(node, before + lambda());
        if (event) at(node);
        block(b);
        end(node, std::string(after) + (isLua() ? "" : ";"));
    }

    void step(const Step& s) {
        const Node& n = *s.node;
        const NodeKind& kind = *s.kind;
        const std::string end1 = isLua() ? "" : ";";
        const auto inside = [&](std::string_view way) -> const Block& { return s.inside.find(way)->second; };
        if (s.jump) {
            line(n.id, m_functionNames[s.jump] + say("(self)", "()", "()") + end1);
            return;
        }
        noted(n);
        at(n.id);
        if (kind.api) return apiStep(n, kind);
        if (kind.field) return fieldStep(n, kind);
        const std::string& k = n.kind;
        if (k == "if") {
            Code c = input(n, "condition");
            const bool yes = !inside("then").steps.empty(), no = !inside("else").steps.empty();
            if (!yes && !no) return;
            if (!yes) c = code((isLua() ? "not " : "!") + in(c, isLua() ? Sign : Tight), Sign);
            begin(n.id, isLua() ? "if " + c.text + " then" : "if (" + c.text + ")");
            block(inside(yes ? "then" : "else"));
            if (yes && no) {
                --m_in;
                if (isCs()) line(n.id, "}"), line(n.id, "else"), line(n.id, "{");
                else line(n.id, isLua() ? "else" : "} else {");
                ++m_in;
                block(inside("else"));
            }
            end(n.id);
        } else if (k == "repeat") {
            const Code times = input(n, "times");
            const bool used = m_used.contains({n.id, "index"}), kept = m_kept.contains({n.id, "index"});
            const std::string turn = used && !kept && !isCs() ? m_names[{n.id, "index"}] : fresh("i", Case::Camel);
            if (isLua()) {
                begin(n.id, std::format("for {} = 1, {} do", used && !kept ? turn : "_", times.text));
            } else {
                const bool fixed = times.number == Code::Number::Literal;
                const std::string most = fixed ? digits(std::trunc(times.value)) : fresh("times", Case::Camel);
                begin(n.id, std::format("for (int {0} = 1{1}; {0} <= {2}; ++{0})", turn, fixed ? "" : std::format(", {} = {}", most, whole(times, "int", "int")), most));
                if (used && isCs() && !kept) line(n.id, std::format("int {} = {};", m_names[{n.id, "index"}], turn));
            }
            if (kept) line(n.id, std::format("{} = {}{}", m_names[{n.id, "index"}], isLua() ? "_" : turn, end1));
            block(inside("each"));
            end(n.id);
        } else if (k == "for_each") {
            const std::string list = input(n, "list").text;
            const bool used = m_used.contains({n.id, "item"}), kept = m_kept.contains({n.id, "item"});
            const std::string item = used ? m_names[{n.id, "item"}] : isLua() ? "_" : fresh("item", local());
            const std::string turn = kept || isCs() ? fresh("each", local()) : item;
            begin(n.id, isLua() ? std::format("for _, {} in {} do", turn, list) : isCs() ? std::format("foreach (Entity {} in {})", turn, list) : std::format("for ({}const Entity& {} : {})", used ? "" : "[[maybe_unused]] ", turn, list));
            if (kept) line(n.id, std::format("{} = {}{}", item, turn, end1));
            else if (isCs() && used) line(n.id, std::format("Entity {} = {};", item, turn));
            block(inside("each"));
            end(n.id);
        } else if (k == "wait") {
            later(n.id, std::format("{}({}, ", say("timer.after", "Timers.After", "timer::after"), input(n, "seconds").text), inside("then"));
        } else if (k == "wait_frames") {
            later(n.id, std::format("{}({}, ", say("timer.frames", "Timers.Frames", "timer::frames"), whole(input(n, "frames"), "int", "std::int64_t")), inside("then"));
        } else if (k == "wait_until") {
            const std::string c = input(n, "condition").text;
            if (isLua()) {
                begin(n.id, "run(function()");
                line(n.id, "wait_until(function() return " + c + " end)");
                block(inside("then"));
                end(n.id, ")");
            } else {
                later(n.id, isCs() ? std::format("{}(() => {}, ", helper("wait_until"), c) : std::format("timer::until([=, this] {{ return {}; }}, ", c), inside("then"));
            }
        } else if (k == "run") {
            const std::string wanted = valueOf(n, *kind.input("name")).text;
            const Node* f = functionNamed(wanted);
            if (!f) return problem(n.id, wanted.empty() ? "which function?" : std::format("this graph has no function {}", wanted));
            const bool sender = m_used.contains({f->id, "sender"});
            line(n.id, m_functionNames[f->id] + (sender ? say("(self, self)", "(Entity)", "(entity)") : say("(self)", "()", "()")) + end1);
        } else if (k == "send") {
            std::string value;
            if (n.from.contains("value") || n.values.contains("value")) {
                const Type type = typeOf(m_graph, m_catalog, n, *kind.input("value"));
                if (type == Type::Color || type == Type::Objects) problem(n.id, std::format("a message can't carry {}", type == Type::Color ? "a color" : "a list"));
                const Code c = input(n, "value");
                value = ", " + (type == Type::Vector ? three(c).text : isCpp() && c.number == Code::Number::Long && type == Type::Number ? "static_cast<double>(" + c.text + ")" : c.text);
            }
            line(n.id, std::format("{}({}{}){}", say("events.emit", "Events.Emit", "events::emit"), input(n, "name").text, value, end1));
        } else if (k == "save") {
            const Type type = typeOf(m_graph, m_catalog, n, *kind.input("value"));
            if (type == Type::Object || type == Type::Objects || type == Type::Color) problem(n.id, std::format("a {} can't be saved", typeId(type)));
            const Code c = input(n, "value");
            line(n.id, std::format("{}({}, {}){}", say("save.set", "Save.Set", "save::set"), input(n, "key").text,
                                   type == Type::Vector ? three(c).text : isCpp() && c.number == Code::Number::Long && type == Type::Number ? "static_cast<double>(" + c.text + ")" : c.text, end1));
        } else if (k == "set" || k == "change") {
            const std::string name = variable(valueOf(n, *kind.input("variable")).text).text;
            if (k == "change") line(n.id, std::format("{} += {}{}", name, input(n, "by").text, end1));
            else line(n.id, std::format("{} = {}{}", name, three(input(n, "value")).text, end1));
        } else if (k == "animate" || k == "animate_vector") {
            const std::string to = k == "animate" ? single(input(n, "to")) : three(input(n, "to")).text, ease = quote(valueOf(n, *kind.input("ease")).text);
            const bool number = isCpp() && k == "animate" && input(n, "to").number == Code::Number::Literal; // an int would fit the vector as badly
            const std::string before = std::format("{}({}, {}, {}, {}, ", say("tween.to", "Tween.To", "tween::to"), input(n, "object").text, input(n, "field").text,
                                                   number && to.back() != 'f' ? to + ".0f" : to, input(n, "seconds").text);
            const Block& done = inside("done");
            const std::string options = say("{ease = " + ease, ease, "{.ease = " + ease);
            if (done.steps.empty()) line(n.id, before + options + say("})", ");", "});"));
            else later(n.id, before + options + say(", on_done = ", ", onDone: ", ", .on_done = "), done, say("})", ")", "})"));
        } else {
            problem(n.id, std::format("\"{}\" can't be written", k));
        }
    }
    // C# can't set a property of what a call gave: it needs a name first.
    std::string named(const Node& n, const Code& object) {
        if (!isCs() || object.name) return in(object, Tight);
        const std::string name = fresh("target", Case::Camel);
        line(n.id, std::format("Entity {} = {};", name, object.text));
        return name;
    }
    void apiStep(const Node& n, const NodeKind& kind) {
        const ApiFunction& f = *kind.api;
        const std::string end1 = isLua() ? "" : ";";
        if (f.property) { // it's a setter
            const std::string object = named(n, input(n, "object")), value = argument(n, f.params.back().name, f.params.back().type);
            line(n.id, isCpp() ? std::format("{}.set_{}({});", object, f.name, value) : std::format("{}.{} = {}{}", object, isCs() ? apiPascal(f.name) : f.name, value, end1));
            return;
        }
        const Code c = asked(n, kind);
        if (!m_used.contains({n.id, ""})) {
            line(n.id, c.text + end1);
            return;
        }
        const ApiType& r = f.returns;
        keep(n, "", typeName(r), r.kind == ApiType::Kind::Entity ? fromApi(c, r).text : c.text);
    }
    void fieldStep(const Node& n, const NodeKind& kind) {
        const Code object = input(n, "object");
        const std::string value = argument(n, "value", kind.field->type);
        const std::string& f = kind.field->name;
        if (isCs()) {
            const std::string name = fresh(kind.component, Case::Camel);
            line(n.id, std::format("{} {} = new({});", kind.component, name, object.text));
            line(n.id, std::format("{}.{} = {};", name, apiPascal(f), value));
        } else {
            line(n.id, isLua() ? std::format("{}.{}.{} = {}", in(object, Tight), kind.component, f, value) : std::format("{}{{{}}}.set_{}({});", kind.component, object.text, f, value));
        }
    }

    // --- The whole script --------------------------------------------------------------------------------------------------------

    std::vector<const Function*> of(auto&& which) const {
        std::vector<const Function*> all;
        for (const Function& f : m_functions)
            if (f.kind && which(f.node->kind) && (!f.block.steps.empty() || std::any_of(m_kept.begin(), m_kept.end(), [&](const auto& k) { return k.first == f.node->id; }))) all.push_back(&f);
        return all;
    }
    void keptParameter(const Function& f, const std::string& which, const std::string& parameter) {
        if (m_kept.contains({f.node->id, which})) line(f.node->id, std::format("{} = {}{}", m_names[{f.node->id, which}], parameter, isLua() ? "" : ";"));
    }
    void message(const Function& f) {
        const Node& n = *f.node;
        const std::string name = input(n, "name").text;
        const Type type = typeOf(m_graph, m_catalog, n, f.kind->outputs.front());
        const bool used = m_used.contains({n.id, "value"}) && type != Type::Nothing;
        const std::string all = used ? fresh("message", local()) : std::string();
        noted(n);
        begin(n.id, std::format("{}({}, ", say("events.on", "Events.On", "events::on"), name) + (isLua() ? "function(" + all + ")" : isCs() ? (used ? all : "()") + " =>" : "[=, this](const Value&" + (used ? " " + all : "") + ")"));
        if (used) {
            const char* luaType = type == Type::Bool ? "boolean" : type == Type::Text ? "string" : type == Type::Vector ? "vector" : "number";
            const Value none = type == Type::Bool ? Value::of(false) : type == Type::Text ? Value::of(std::string()) : type == Type::Vector ? Value::of(math::vec3{}) : Value::of(0.0);
            keep(n, "value", typeName(type), !isLua() ? all + "." + partOf(type) : type == Type::Object ? all : std::format("if type({0}) == \"{1}\" then {0} else {2}", all, luaType, written(none).text));
        }
        at(n.id);
        block(f.block);
        end(n.id, isLua() ? ")" : ");");
    }
    void every(const Function& f) {
        noted(*f.node);
        later(f.node->id, std::format("{}({}, ", say("timer.every", "Timers.Every", "timer::every"), input(*f.node, "seconds").text), f.block, ")", true);
    }
    void pressed(const Function& f) {
        const bool key = f.node->kind == "key_pressed";
        noted(*f.node);
        const std::string c = std::format("{}({})", key ? say("input.pressed", "Input.Pressed", "input::pressed") : say("input.action_pressed", "Input.ActionPressed", "input::action_pressed"),
                                          input(*f.node, key ? "key" : "action").text);
        begin(f.node->id, isLua() ? "if " + c + " then" : "if (" + c + ")");
        at(f.node->id);
        block(f.block);
        end(f.node->id);
    }
    // One function for each event that something follows, the graph's own functions, and those for the steps that several lead to.
    void functions() {
        bool first = true;
        const auto gap = [&] {
            if (!first || isLua()) line(0, "");
            first = false;
        };
        for (const EventForm& e : kEvents) {
            const auto events = of([&](const std::string& k) { return k == e.id; });
            const auto extra = of([&](const std::string& k) { return (std::string_view(e.id) == "start" && atStart(k)) || (std::string_view(e.id) == "update" && eachFrame(k)); });
            if (events.empty() && extra.empty()) continue;
            gap();
            const int node = !events.empty() ? events.front()->node->id : extra.front()->node->id;
            const bool used = std::any_of(events.begin(), events.end(), [&](const Function* f) { return m_used.contains({f->node->id, e.output}); });
            const bool view = isCpp() && std::string_view(e.cpp) == "std::string_view";
            for (const Function* f : events) noted(*f->node);
            if (isLua()) begin(node, std::format("function {}(self{})", e.snake, used ? std::string(", ") + e.lua : ""));
            else if (isCs()) begin(node, std::format("public override void {}({})", e.pascal, e.cs));
            else begin(node, std::format("void {}({}{}) override", cased(e.snake, Case::Camel), e.cpp, used ? std::string(" ") + e.name + (view ? "Text" : "") : ""));
            if (used && view) line(node, std::format("const std::string {0}({0}Text);", e.name));
            for (const Function* f : extra) atStart(f->node->kind) ? f->node->kind == "message" ? message(*f) : every(*f) : pressed(*f);
            for (const Function* f : events) {
                at(f->node->id);
                keptParameter(*f, e.output, isLua() ? e.lua : e.name);
                block(f->block);
            }
            end(node);
        }
        for (const Function& f : m_functions) {
            const bool byName = f.kind && f.node->kind == "function";
            if (f.kind && !byName) continue;
            gap();
            const int node = f.node->id;
            const bool sender = byName && m_used.contains({node, "sender"});
            if (byName) noted(*f.node);
            const std::string& name = m_functionNames[node];
            if (isLua()) begin(node, std::format("function {}(self{})", name, sender ? ", sender" : ""));
            else begin(node, std::format("{}void {}({})", isCs() && byName ? "public " : "", name, sender ? "Entity sender" : ""));
            if (byName) at(node);
            if (sender) keptParameter(f, "sender", "sender");
            block(f.block);
            end(node);
        }
    }

    std::string hintOf(const Variable& v) const {
        std::string hint = v.hint;
        std::replace(hint.begin(), hint.end(), '\n', ' ');
        return hint.empty() ? hint : say("  -- ", "  // ", "  // ") + hint;
    }
    struct Kept {
        std::string type, name, start;
    };
    std::vector<Kept> kept() {
        std::vector<Kept> all;
        for (const auto& [id, what] : m_kept) {
            const Node& n = *m_graph.find(id);
            const NodeKind& kind = *m_catalog.find(n.kind);
            if (kind.api) {
                const ApiType& r = kind.api->returns;
                const bool holds = r.optional && r.kind != ApiType::Kind::Entity;
                const std::string type = typeName(r);
                all.push_back({type, m_names[{id, what}], holds ? say("nil", "null", "") : r.kind == ApiType::Kind::Struct ? say("nil", "default", "") : start(kind.outputs.back().type)});
            } else {
                const Type type = typeOf(m_graph, m_catalog, n, *kind.output(what));
                all.push_back({typeName(type), m_names[{id, what}], start(type)});
            }
        }
        return all;
    }
    std::string start(Type t) {
        switch (t) {
        case Type::Bool: return "false";
        case Type::Text: return "\"\"";
        case Type::Vector: return written(Value::of(math::vec3{})).text;
        case Type::Color: return written(Value::color({1.0f, 1.0f, 1.0f, 1.0f})).text;
        case Type::Object: return say("nil", "Entity.None", "");
        case Type::Objects: return say("{}", "System.Array.Empty<Entity>()", "");
        default: return "0";
        }
    }

    // Lines that can only be written once the rest is: what they need shows there.
    template <typename F>
    std::vector<std::pair<std::string, int>> apart(F&& f) {
        std::vector<std::pair<std::string, int>> before = std::exchange(m_lines, {});
        f();
        return std::exchange(m_lines, std::move(before));
    }
    static bool has(const std::vector<std::pair<std::string, int>>& lines, std::string_view what) {
        return std::any_of(lines.begin(), lines.end(), [&](const auto& l) { return l.first.find(what) != std::string::npos; });
    }
    void append(const std::vector<std::pair<std::string, int>>& lines) { m_lines.insert(m_lines.end(), lines.begin(), lines.end()); }

    void lua() {
        const auto shown = [](const Variable& v) { return v.shown; };
        const auto body = apart([&] { functions(); });
        if (std::any_of(m_graph.variables.begin(), m_graph.variables.end(), shown)) {
            line(0, "");
            line(0, "properties = {");
            for (const Variable& v : m_graph.variables) {
                if (!v.shown) continue;
                const std::string value = written(v.value).text;
                line(0, std::format("    {} = {},{}", m_variables[v.name],
                                    v.type == Type::Number && v.min < v.max ? std::format("range({}, {}, {}{})", value, digits(v.min), digits(v.max), v.step > 0.0 ? ", " + digits(v.step) : "") : value, hintOf(v)));
            }
            line(0, "}");
        }
        const std::vector<Kept> more = kept();
        if (!std::all_of(m_graph.variables.begin(), m_graph.variables.end(), shown) || !more.empty()) line(0, "");
        // Not local, and only when they're new: they keep their values when the script is changed while the game runs.
        for (const Variable& v : m_graph.variables) {
            if (v.shown) continue;
            const std::string& name = m_variables[v.name];
            if (v.type == Type::Object) line(0, std::format("{0} = {0} or nil{1}", name, hintOf(v)));
            else if (v.type == Type::Bool && v.value.flag) line(0, std::format("if {0} == nil then {0} = true end{1}", name, hintOf(v)));
            else line(0, std::format("{0} = {0} or {1}{2}", name, written(v.value).text, hintOf(v)));
        }
        for (const Kept& k : more) line(0, std::format("{0} = {0} or {1}", k.name, k.start));
        if (m_helpers.contains("unit")) {
            line(0, ""), line(0, "-- The same way, one unit long."), line(0, "local function unit(v: vector): vector");
            line(0, "    local length = vector.magnitude(v)"), line(0, "    return if length > 0 then v / length else v"), line(0, "end");
        }
        if (m_helpers.contains("toward")) {
            line(0, ""), line(0, "-- A step from a to b, and no further."), line(0, "local function toward(a: number, b: number, step: number): number");
            line(0, "    return if math.abs(b - a) <= step then b else a + math.sign(b - a) * step"), line(0, "end");
        }
        if (m_helpers.contains("toward_vector")) {
            line(0, ""), line(0, "-- A step from a to b, and no further."), line(0, "local function toward_vector(a: vector, b: vector, step: number): vector");
            line(0, "    local far = vector.magnitude(b - a)"), line(0, "    return if far <= step then b else a + (b - a) * (step / far)"), line(0, "end");
        }
        append(body);
    }

    void csharp() {
        m_in = 1;
        const auto body = apart([&] { functions(); });
        m_in = 0;
        line(0, "using Ayana;");
        if (has(body, "Math.")) line(0, "using System;");
        line(0, "using System.Numerics;");
        line(0, "");
        line(0, std::format("public class {} : Behaviour", m_class));
        line(0, "{");
        const std::vector<Kept> more = kept();
        for (const Variable& v : m_graph.variables) {
            const std::string range = v.type == Type::Number && v.min < v.max && v.shown ? std::format("[Range({}, {}{})] ", digits(v.min), digits(v.max), v.step > 0.0 ? ", " + digits(v.step) : "") : "";
            line(0, std::format("    {}{}{} {} = {};{}", range, v.shown ? "public " : "", typeName(v.type), m_variables[v.name], written(v.value).text, hintOf(v)));
        }
        for (const Kept& k : more) line(0, std::format("    {} {} = {};", k.type, k.name, k.start));
        if ((!m_graph.variables.empty() || !more.empty()) && !body.empty()) line(0, "");
        append(body);
        const auto help = [&](const char* about, std::vector<const char*> lines) {
            line(0, ""), line(0, std::format("    // {}", about));
            for (const char* l : lines) line(0, std::string("    ") + l);
        };
        if (m_helpers.contains("remainder")) help("What's left of a after taking b away as often as it goes.", {"static double Remainder(double a, double b) => a - System.Math.Floor(a / b) * b;"});
        if (m_helpers.contains("unit")) help("The same way, one unit long.", {"static Vector3 Unit(Vector3 v) => v.Length() > 0 ? v / v.Length() : v;"});
        if (m_helpers.contains("toward")) help("A step from a to b, and no further.", {"static double Toward(double a, double b, double step) => System.Math.Abs(b - a) <= step ? b : a + System.Math.Sign(b - a) * step;"});
        if (m_helpers.contains("toward_vector"))
            help("A step from a to b, and no further.", {"static Vector3 TowardVector(Vector3 a, Vector3 b, float step)", "{", "    float far = Vector3.Distance(a, b);",
                                                          "    return far <= step ? b : a + (b - a) * (step / far);", "}"});
        if (m_helpers.contains("wait_until"))
            help("Goes on once something is true.", {"static async void WaitUntil(System.Func<bool> ready, System.Action then)", "{", "    await Wait.Until(ready);", "    then();", "}"});
        line(0, "}");
    }

    // A block that uses nothing of its script doesn't capture it: compilers warn of a "this" that isn't used.
    void dropCaptures(std::vector<std::pair<std::string, int>>& lines) const {
        std::set<std::string, std::less<>> own{"entity", "this", "scriptHandle"};
        for (const auto& [_, name] : m_variables) own.insert(name);
        for (const auto& [_, name] : m_functionNames) own.insert(name);
        for (const auto& kept : m_kept)
            if (const auto n = m_names.find(kept); n != m_names.end()) own.insert(n->second);
        constexpr std::string_view kCapture = "[=, this]";
        const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
        const auto uses = [&](usize l, usize from) { // from the capture to the brace that ends its block
            int depth = 0;
            for (; l < lines.size(); ++l, from = 0) {
                const std::string& s = lines[l].first;
                for (usize i = from; i < s.size();) {
                    const char c = s[i];
                    if (c == '"' || c == '\'') {
                        for (++i; i < s.size() && s[i] != c; ++i)
                            if (s[i] == '\\') ++i;
                        ++i;
                    } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') break;
                    else if (s.compare(i, kCapture.size(), kCapture) == 0) i += kCapture.size();
                    else if (letter(c)) {
                        const usize start = i;
                        while (i < s.size() && letter(s[i])) ++i;
                        const bool ofAnother = start && (s[start - 1] == '.' || s[start - 1] == ':');
                        if (!ofAnother && own.contains(std::string_view(s).substr(start, i - start))) return true;
                    } else {
                        if (c == '{') ++depth;
                        if (c == '}' && --depth == 0) return false;
                        ++i;
                    }
                }
            }
            return true;
        };
        for (usize l = 0; l < lines.size(); ++l)
            for (usize at = lines[l].first.find(kCapture); at != std::string::npos; at = lines[l].first.find(kCapture, at + 1))
                if (!uses(l, at + kCapture.size())) lines[l].first.replace(at, kCapture.size(), "[=]");
    }

    void cpp() {
        m_in = 1;
        auto body = apart([&] { functions(); });
        dropCaptures(body);
        m_in = 0;
        line(0, "#include <ayana/module/Module.h>");
        line(0, "#include <ayana/module/Vectors.h>");
        line(0, "");
        std::set<std::string> headers{"string"};
        for (const auto& [use, header] : {std::pair{"std::min", "algorithm"}, {"std::max", "algorithm"}, {"std::array", "array"}, {"std::sin", "cmath"}, {"std::cos", "cmath"}, {"std::pow", "cmath"},
                                          {"std::abs", "cmath"}, {"std::round", "cmath"}, {"std::floor", "cmath"}, {"std::ceil", "cmath"}, {"std::sqrt", "cmath"}, {"std::numbers", "numbers"}})
            if (has(body, use)) headers.insert(header);
        if (!m_helpers.empty()) headers.insert("cmath");
        for (const std::string& header : headers) line(0, std::format("#include <{}>", header));
        line(0, "");
        line(0, "using namespace ayana::module;");
        line(0, "");
        const bool remainder = m_helpers.contains("remainder"), toward = m_helpers.contains("toward");
        if (remainder || toward) {
            line(0, "namespace {");
            if (remainder) line(0, "// What's left of a after taking b away as often as it goes."), line(0, "double rest_of(double a, double b) { return a - std::floor(a / b) * b; }");
            if (toward)
                line(0, "// A step from a to b, and no further."),
                    line(0, "double toward(double a, double b, double step) { return std::abs(b - a) <= step ? b : a + (b > a ? step : -step); }");
            line(0, "} // namespace");
            line(0, "");
        }
        line(0, std::format("struct {} : Behaviour {{", m_class));
        const std::vector<Kept> more = kept();
        for (const Variable& v : m_graph.variables) line(0, std::format("    {} {}{};{}", typeName(v.type), m_variables[v.name], v.type == Type::Object ? "" : " = " + written(v.value).text, hintOf(v)));
        for (const Kept& k : more) line(0, std::format("    {} {}{};", k.type, k.name, k.start.empty() ? "" : " = " + k.start));
        if ((!m_graph.variables.empty() || !more.empty()) && !body.empty()) line(0, "");
        append(body);
        line(0, "};");
        std::string members;
        for (const Variable& v : m_graph.variables) {
            const std::string& name = m_variables[v.name];
            if (v.type == Type::Object || v.type == Type::Color) continue; // these start over when the module is rebuilt while the game runs
            if (v.shown && v.type == Type::Number && v.min < v.max)
                members += std::format(",\n                ::ayana::module::rangedPropertyOf(AYANA_PROPERTY({}, {}), {}, {}, {})", m_class, name, digits(v.min), digits(v.max), digits(v.step));
            else members += std::format(",\n                {}({}, {})", v.shown ? "AYANA_PROPERTY" : "AYANA_STATE", m_class, name);
        }
        for (const Function& f : m_functions)
            if (f.kind && f.node->kind == "function") members += std::format(",\n                AYANA_METHOD({}, {})", m_class, m_functionNames[f.node->id]);
        std::string all = std::format("AYANA_BEHAVIOUR({}{});", m_class, members);
        while (!all.empty()) {
            const usize stop = all.find('\n');
            line(0, all.substr(0, stop));
            all = stop == std::string::npos ? std::string() : all.substr(stop + 1);
        }
    }
};

} // namespace

namespace {
Script written(const Graph& given, const Catalog& catalog, std::string_view name, Language language, std::string_view watched) {
    const bool part = isNode(given); // what it does, to be looked at: it isn't a script of its own
    const Graph& graph = part ? alone(given, catalog, name) : given;
    if (part) watched = {};
    const bool any = std::any_of(graph.nodes.begin(), graph.nodes.end(), [&](const Node& n) {
        const NodeKind* k = catalog.find(n.kind);
        return k && k->inside;
    });
    if (!any) return Writer(graph, catalog, name, language, watched).write();
    const Expanded own = expand(graph, catalog);
    Script s = Writer(own.graph, catalog, name, language, watched, &own).write();
    const auto outer = [&](int& node) {
        const auto o = own.outer.find(node);
        const bool inside = o != own.outer.end();
        if (inside) node = o->second;
        return inside;
    };
    for (int& node : s.nodes) outer(node);
    for (Problem& p : s.problems)
        if (outer(p.node)) p.text = "inside it, " + p.text;
    s.problems.insert(s.problems.begin(), own.problems.begin(), own.problems.end());
    return s;
}
} // namespace

std::string className(std::string_view name) { return cased(name, Case::Pascal); }

Script writeScript(const Graph& graph, const Catalog& catalog, std::string_view name) { return writeScript(graph, catalog, name, graph.language); }
Script writeScript(const Graph& graph, const Catalog& catalog, std::string_view name, Language language) { return written(graph, catalog, name, language, {}); }
Script writeWatched(const Graph& graph, const Catalog& catalog, std::string_view name, std::string_view path) { return written(graph, catalog, name, graph.language, path); }

bool writtenByFlow(std::string_view script) {
    const std::string_view first = script.substr(0, script.find('\n'));
    return (first.starts_with("--") || first.starts_with("//")) && first.substr(2).starts_with(kMark);
}
bool changedByHand(std::string_view script) {
    if (!writtenByFlow(script)) return false;
    const usize end = script.find('\n');
    std::string_view first = script.substr(0, end);
    if (first.ends_with('\r')) first.remove_suffix(1);
    return !first.ends_with(std::format("{:016x}", hashOf(end == std::string_view::npos ? std::string_view() : script.substr(end + 1))));
}

} // namespace ayana::flow
