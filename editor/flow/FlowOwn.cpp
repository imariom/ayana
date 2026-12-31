#include "FlowOwn.h"

#include "FlowEdit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <memory>
#include <optional>

namespace ayana::flow {

namespace {

using Role = NodeKind::Role;

constexpr std::string_view kStart = "node_start", kInput = "node_input", kOutput = "node_output";

std::string textOf(const Node& n, std::string_view name, std::string_view otherwise) {
    const auto v = n.values.find(name);
    return v == n.values.end() || v->second.text.empty() ? std::string(otherwise) : v->second.text;
}
std::string pinName(const Node& n) { return textOf(n, "name", n.kind == kInput ? "value" : "result"); }
Type inputType(const Node& n) { return typeFrom(textOf(n, "type", "number")).value_or(Type::Number); }
Value inputStart(const Node& n) {
    const Type type = inputType(n);
    const auto v = n.values.find("value");
    return v != n.values.end() && v->second.type == type ? v->second : blank(type);
}
std::string_view mainWay(const NodeKind& kind) { return kind.way("after") ? "after" : "then"; }

// By where they are, from the top, so that pins are in the order in which one sees them.
std::vector<const Node*> pinNodes(const Graph& g, std::string_view kind) {
    std::vector<const Node*> all;
    for (const Node& n : g.nodes)
        if (n.kind == kind) all.push_back(&n);
    std::ranges::stable_sort(all, [](const Node* a, const Node* b) { return a->at.y < b->at.y; });
    return all;
}

// What an input is given: a wire's end, a value, or with neither nothing.
struct Given {
    std::optional<Node::From> from;
    std::optional<Value> value;
};

} // namespace

bool isNode(const Graph& g) {
    return std::ranges::any_of(g.nodes, [](const Node& n) { return n.kind == kStart || n.kind == kInput || n.kind == kOutput; });
}

std::string ownId(std::string_view file) {
    std::string id = "own.";
    for (const char c : file) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x80) id += c; // letters of other alphabets stay as they are
        else if (std::isalnum(u)) {
            if (std::isupper(u) && id.back() != '.' && id.back() != '_' && !std::isupper(static_cast<unsigned char>(id[id.size() - 1]))) id += '_';
            id += static_cast<char>(std::tolower(u));
        } else if (id.back() != '.' && id.back() != '_') id += '_';
    }
    while (id.ends_with('_')) id.pop_back();
    return id;
}

NodeKind ownKind(std::string_view file, const Graph& g, const Catalog& catalog) {
    NodeKind k;
    k.id = ownId(file);
    k.title = titleOf(std::string_view(k.id).substr(4));
    k.group = "Own Nodes";
    k.inside = std::make_shared<const Graph>(g);
    k.role = Role::Value;
    for (const Node& n : g.nodes)
        if (n.kind == kStart) {
            k.role = Role::Step;
            k.ways = {{"then", ""}};
            k.hint = n.note;
        }
    for (const Node* n : pinNodes(g, kInput)) {
        const std::string name = pinName(*n);
        if (k.input(name)) continue; // the same one, asked for in another place
        NodeKind::Input i;
        i.name = name, i.title = titleOf(name), i.type = inputType(*n), i.value = inputStart(*n);
        i.self = i.type == Type::Object;
        i.needed = i.type == Type::Objects;
        k.inputs.push_back(std::move(i));
    }
    for (const Node* n : pinNodes(g, kOutput)) {
        const std::string name = pinName(*n);
        if (k.output(name)) continue;
        const NodeKind* own = catalog.find(kOutput);
        const Type type = own ? typeOf(g, catalog, *n, *own->input("value")) : Type::Any;
        k.outputs.push_back({name, titleOf(name), type});
    }
    return k;
}

bool uses(const Graph& g, std::string_view id) {
    return std::ranges::any_of(g.nodes, [&](const Node& n) { return n.kind == id; });
}
void renameKind(Graph& g, std::string_view from, std::string_view to) {
    for (Node& n : g.nodes)
        if (n.kind == from) n.kind = std::string(to);
}

Expanded expand(const Graph& given, const Catalog& catalog) {
    Expanded out;
    out.graph = given;
    Graph& g = out.graph;
    std::map<int, std::set<std::string>> within; // the kinds a node came from: one that has itself in it would never end
    const auto outerOf = [&](int id) {
        const auto o = out.outer.find(id);
        return o == out.outer.end() ? id : o->second;
    };
    const auto give = [&](Node& to, const std::string& input, const Given& what) {
        to.from.erase(input);
        if (what.from) {
            to.values.erase(input);
            to.from[input] = *what.from;
        } else if (what.value && what.value->type != Type::Nothing) {
            const NodeKind* kind = catalog.find(to.kind);
            const NodeKind::Input* i = kind ? kind->input(input) : nullptr;
            const bool asText = i && i->type == Type::Text && what.value->type != Type::Text; // as a wire would be
            to.values[input] = asText ? Value::of(write(*what.value)) : *what.value;
        }
    };
    for (;;) {
        const auto found = std::ranges::find_if(g.nodes, [&](const Node& n) {
            const NodeKind* k = catalog.find(n.kind);
            return k && k->inside;
        });
        if (found == g.nodes.end()) break;
        const Node own = *found;
        const NodeKind& kind = *catalog.find(own.kind);
        const Graph& inside = *kind.inside;
        const int outer = outerOf(own.id);
        const std::set<std::string> around = within[own.id];
        const auto problem = [&](std::string what) { out.problems.push_back({outer, std::move(what), 0}); };
        if (around.contains(own.kind) || g.nodes.size() > 20000) {
            problem(std::format("{} has itself in it", kind.title));
            g.remove(own.id);
            continue;
        }
        for (const NodeKind::Input& i : kind.inputs)
            if (i.needed && !own.from.contains(i.name)) problem(std::format("{} needs something connected", i.title));
        for (const auto& [name, v] : own.values)
            if (!kind.input(name)) problem(std::format("it has no input \"{}\"", name));
        for (const auto& [name, f] : own.from)
            if (!kind.input(name)) problem(std::format("it has no input \"{}\"", name));

        // Its variables are its own, for each place it's used in.
        std::map<std::string, std::string> variables;
        for (const Variable& v : inside.variables) {
            Variable copy = v;
            copy.name = freeVariableName(g, kind.id.substr(4) + "_" + v.name);
            copy.shown = false;
            variables[v.name] = copy.name;
            g.variables.push_back(std::move(copy));
        }
        std::map<int, int> made;
        int start = 0; // the first step inside
        for (const Node& n : inside.nodes) {
            if (n.kind == kStart) {
                const auto next = n.then.find("then");
                if (next != n.then.end()) start = next->second;
                continue;
            }
            if (n.kind == kInput || n.kind == kOutput) continue;
            const NodeKind* k = catalog.find(n.kind);
            if (k && k->role == Role::Event) {
                problem(std::format("{} can't be in a node: it begins with When It Runs", k->title));
                continue;
            }
            const int id = g.add(n.kind, {own.at.x + n.at.x, own.at.y + n.at.y});
            made[n.id] = id;
            out.outer[id] = outer;
            within[id] = around;
            within[id].insert(own.kind);
        }
        int self = 0; // This Object, when an input that nothing is connected to means it
        const auto source = [&](const Node::From& from) -> Given {
            const Node* n = inside.find(from.node);
            if (!n) return {};
            if (n->kind != kInput) {
                const auto m = made.find(from.node);
                return m == made.end() ? Given{} : Given{Node::From{m->second, from.output}, std::nullopt};
            }
            const std::string name = pinName(*n);
            if (const auto f = own.from.find(name); f != own.from.end()) return {f->second, std::nullopt};
            if (const auto v = own.values.find(name); v != own.values.end()) return {std::nullopt, v->second};
            if (inputType(*n) == Type::Object) {
                if (!self) {
                    self = g.add("self", own.at);
                    out.outer[self] = outer;
                }
                return {Node::From{self, "result"}, std::nullopt};
            }
            return {std::nullopt, kind.input(name) ? kind.input(name)->value : inputStart(*n)};
        };
        for (const auto& [was, id] : made) {
            const Node& from = *inside.find(was);
            Node copy = from;
            copy.id = id, copy.at = g.find(id)->at;
            copy.from.clear(), copy.then.clear();
            if (const auto v = copy.values.find("variable"); v != copy.values.end() && variables.contains(v->second.text)) v->second.text = variables[v->second.text];
            for (const auto& [input, f] : from.from) give(copy, input, source(f));
            for (const auto& [way, to] : from.then)
                if (made.contains(to)) copy.then[way] = made[to];
            *g.find(id) = std::move(copy);
        }
        // What comes after the node comes after the last of its steps.
        const auto next = own.then.find("then");
        const int after = next == own.then.end() ? 0 : next->second;
        int first = made.contains(start) ? made[start] : 0;
        if (first) {
            Node& entry = *g.find(first);
            if (!own.note.empty()) entry.note = own.note;
            else if (entry.note.empty()) entry.note = kind.title;
            std::set<int> seen;
            for (int at = first; at && seen.insert(at).second;) {
                Node& n = *g.find(at);
                const NodeKind* k = catalog.find(n.kind);
                if (!k) break;
                const auto t = n.then.find(mainWay(*k));
                if (t != n.then.end()) at = t->second;
                else {
                    if (after) n.then[std::string(mainWay(*k))] = after;
                    break;
                }
            }
        } else {
            first = after; // it does nothing
        }
        for (Node& n : g.nodes)
            for (auto t = n.then.begin(); t != n.then.end();) {
                if (t->second != own.id) ++t;
                else if (first && first != own.id) (t++)->second = first;
                else t = n.then.erase(t);
            }
        // And what it gives comes from inside.
        std::map<std::string, Given> gives;
        for (const Node* n : pinNodes(inside, kOutput)) {
            const std::string name = pinName(*n);
            if (gives.contains(name)) {
                problem(std::format("it has two outputs called {}", name));
                continue;
            }
            const auto f = n->from.find("value");
            gives[name] = f == n->from.end() ? Given{} : source(f->second);
            if (own.id == outer && gives[name].from && made.size() && out.outer.contains(gives[name].from->node)) out.gives[{gives[name].from->node, gives[name].from->output}] = {outer, name};
        }
        for (Node& n : g.nodes) {
            std::vector<std::pair<std::string, Given>> changes;
            for (const auto& [input, f] : n.from) {
                if (f.node != own.id) continue;
                const auto o = gives.find(f.output);
                if (o == gives.end()) out.problems.push_back({outerOf(n.id), std::format("{} doesn't give \"{}\"", kind.title, f.output), 0});
                else if (!o->second.from && !o->second.value) problem(std::format("nothing is connected to its output {}", f.output));
                changes.emplace_back(input, o == gives.end() ? Given{} : o->second);
            }
            for (const auto& [input, what] : changes) give(n, input, what);
        }
        for (auto& [inner, shown] : out.gives) // an output that comes from a node of one's own inside
            if (inner.first == own.id)
                if (const auto o = gives.find(inner.second); o != gives.end() && o->second.from) {
                    out.gives[{o->second.from->node, o->second.from->output}] = shown;
                    break;
                }
        g.remove(own.id);
    }
    return out;
}

Graph alone(const Graph& node, const Catalog& catalog, std::string_view file) {
    Graph g = node;
    std::map<int, Node> inputs;
    for (Node& n : g.nodes) {
        if (n.kind == kInput) inputs[n.id] = n;
        if (n.kind != kStart) continue;
        n.kind = "function";
        const std::string_view name = ownId(file) == "own.when_it_runs" ? "it runs" : "when it runs"; // C#'s class has the file's
        n.values = {{"name", Value::of(std::string(name))}};
    }
    for (Node& n : g.nodes)
        for (auto f = n.from.begin(); f != n.from.end();) {
            const auto i = inputs.find(f->second.node);
            if (i == inputs.end()) {
                ++f;
                continue;
            }
            const Type type = inputType(i->second);
            if (type == Type::Object || type == Type::Objects) { // something of that kind
                i->second.id = 0;
                (f++)->second.output = "result";
                continue;
            }
            const NodeKind* k = catalog.find(n.kind);
            const NodeKind::Input* to = k ? k->input(f->first) : nullptr;
            const Value start = inputStart(i->second);
            n.values[f->first] = to && to->type == Type::Text && start.type != Type::Text ? Value::of(write(start)) : start;
            f = n.from.erase(f);
        }
    for (Node& n : g.nodes)
        if (n.kind == kInput && inputs[n.id].id == 0) {
            n.kind = inputType(n) == Type::Object ? "self" : "scene.find_all";
            n.values.clear();
        }
    std::vector<int> pins;
    for (const Node& n : g.nodes)
        if (n.kind == kInput || n.kind == kOutput) pins.push_back(n.id);
    for (const int id : pins) g.remove(id);
    return g;
}

std::string makeNode(Graph& graph, const Catalog& catalog, const std::set<int>& ids, std::string_view file, Graph& node) {
    std::set<int> inside;
    for (const int id : ids) {
        const Node* n = graph.find(id);
        const NodeKind* k = n ? catalog.find(n->kind) : nullptr;
        if (!k) continue;
        if (k->role == Role::Event) return std::format("{} begins something, so it stays outside: leave it out", k->title);
        if (n->kind.starts_with("node_")) return "This graph is a node already";
        if (n->kind == "run") return "Run Function runs one of this graph's own functions: leave it out";
        if (n->kind == "set" || n->kind == "change") return std::format("{} changes one of this graph's variables: leave it out", k->title);
        if (n->kind != "get") inside.insert(id);
    }
    if (inside.empty()) return "Select what the node will do";
    if (catalog.find(ownId(file))) return "There's a node of that name";
    if (ownId(file) == "own.") return "It needs a name";

    // Where it's come to, and where it goes on.
    std::set<int> led, entries, exits;
    int last = 0;
    for (const Node& n : graph.nodes)
        for (const auto& [way, to] : n.then) {
            if (inside.contains(to)) led.insert(to);
            if (inside.contains(to) && !inside.contains(n.id)) entries.insert(to);
        }
    for (const int id : inside)
        if (catalog.find(graph.find(id)->kind)->role == Role::Step && !led.contains(id)) entries.insert(id);
    if (entries.size() > 1) return "These steps begin in more than one place";
    if (!entries.empty()) {
        std::set<int> seen;
        for (int at = *entries.begin(); at && inside.contains(at) && seen.insert(at).second;) {
            last = at;
            const Node& n = *graph.find(at);
            const auto t = n.then.find(mainWay(*catalog.find(n.kind)));
            at = t == n.then.end() ? 0 : t->second;
        }
    }
    int after = 0;
    for (const int id : inside)
        for (const auto& [way, to] : graph.find(id)->then) {
            if (inside.contains(to)) continue;
            if (id != last || way != mainWay(*catalog.find(graph.find(id)->kind))) return "These steps go on outside from more than one place: take what follows with them";
            after = to;
        }

    math::vec2 low{1e9f, 1e9f}, high{-1e9f, -1e9f};
    for (const int id : inside) {
        const math::vec2 at = graph.find(id)->at;
        low = {std::min(low.x, at.x), std::min(low.y, at.y)};
        high = {std::max(high.x, at.x), std::max(high.y, at.y)};
    }
    Graph own;
    std::map<int, int> made;
    for (const int id : inside) {
        const Node& n = *graph.find(id);
        const int copy = own.add(n.kind, {n.at.x - low.x, n.at.y - low.y});
        Node& c = own.nodes.back();
        const math::vec2 at = c.at;
        c = n;
        c.id = copy, c.at = at;
        c.from.clear(), c.then.clear();
        made[id] = copy;
    }
    for (const int id : inside)
        for (const auto& [way, to] : graph.find(id)->then)
            if (inside.contains(to)) own.find(made[id])->then[way] = made[to];
    if (!entries.empty()) {
        own.add(kStart, {-240.0f, 0.0f});
        own.nodes.back().then["then"] = made[*entries.begin()];
    }
    const auto free = [](std::set<std::string>& taken, const std::string& wanted) {
        std::string name = wanted;
        for (int i = 2; !taken.insert(name).second; ++i) name = std::format("{}_{}", wanted, i);
        return name;
    };
    std::set<std::string> inputs, outputs;
    std::map<std::pair<int, std::string>, std::pair<int, std::string>> in; // what's outside: the Input inside, and its name
    float y = entries.empty() ? 0.0f : 120.0f;
    for (const int id : inside)
        for (const auto& [name, from] : graph.find(id)->from) {
            if (inside.contains(from.node)) {
                own.find(made[id])->from[name] = {made[from.node], from.output};
                continue;
            }
            const auto key = std::pair(from.node, from.output);
            if (!in.contains(key)) {
                const Node* other = graph.find(from.node);
                const NodeKind* k = other ? catalog.find(other->kind) : nullptr;
                const NodeKind::Output* o = k ? k->output(from.output) : nullptr;
                const Type type = o ? typeOf(graph, catalog, *other, *o) : Type::Any;
                if (type == Type::Any || type == Type::Nothing) return "One of its values has no type yet: connect it first";
                const std::string pin = free(inputs, other->kind == "get" ? textOf(*other, "variable", "value") : from.output == "result" ? name : from.output);
                const int input = own.add(kInput, {-240.0f, y});
                y += 120.0f;
                own.nodes.back().values = {{"name", Value::of(pin)}, {"type", Value::of(std::string(typeId(type)))}};
                in[key] = {input, pin};
            }
            own.find(made[id])->from[name] = {in[key].first, "result"};
        }
    std::map<std::pair<int, std::string>, std::string> gives;
    y = 0.0f;
    for (const Node& n : graph.nodes) {
        if (inside.contains(n.id)) continue;
        for (const auto& [name, from] : n.from) {
            const auto key = std::pair(from.node, from.output);
            if (!inside.contains(from.node) || gives.contains(key)) continue;
            gives[key] = free(outputs, from.output);
            own.add(kOutput, {high.x - low.x + 240.0f, y});
            y += 120.0f;
            own.nodes.back().values = {{"name", Value::of(gives[key])}};
            own.nodes.back().from["value"] = {made[from.node], from.output};
        }
    }

    const int id = graph.add(ownId(file), {std::round((low.x + high.x) * 0.5f), low.y});
    Node& one = graph.nodes.back();
    for (const auto& [from, pin] : in) one.from[pin.second] = {from.first, from.second};
    if (after) one.then["then"] = after;
    for (Node& n : graph.nodes) {
        if (inside.contains(n.id)) continue;
        for (auto& [way, to] : n.then)
            if (inside.contains(to)) to = id;
        for (auto& [name, from] : n.from)
            if (const auto g = gives.find({from.node, from.output}); g != gives.end()) from = {id, g->second};
    }
    for (const int gone : inside) graph.remove(gone);
    node = std::move(own);
    return {};
}

} // namespace ayana::flow
