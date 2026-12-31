#include "FlowNodes.h"

#include "FlowOwn.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <format>
#include <optional>
#include <utility>

namespace ayana::flow {
namespace {

using Json = nlohmann::json;
using Role = NodeKind::Role;
using Input = NodeKind::Input;
using Output = NodeKind::Output;

Input in(std::string name, std::string title, Type type, Value value = {}) {
    Input i;
    i.name = std::move(name), i.title = std::move(title), i.type = type, i.value = std::move(value);
    return i;
}
Input number(std::string name, std::string title, double value = 0.0) { return in(std::move(name), std::move(title), Type::Number, Value::of(value)); }
Input text(std::string name, std::string title, std::string value = {}) { return in(std::move(name), std::move(title), Type::Text, Value::of(std::move(value))); }
Input setting(Input i, std::vector<std::string> choices = {}) {
    i.setting = true, i.choices = std::move(choices);
    return i;
}
Input needed(Input i) {
    i.needed = true;
    return i;
}
Input open(Input i) {
    i.open = true;
    return i;
}
Input self(std::string name, std::string title) {
    Input i = in(std::move(name), std::move(title), Type::Object);
    i.self = true;
    return i;
}

std::optional<ApiType> apiType(const Json& t) {
    using K = ApiType::Kind;
    const std::string kind = t.value("kind", ""), spelling = t.value("spelling", "");
    ApiType out;
    if (kind == "optional") {
        auto inner = apiType(t.at("element"));
        if (inner) inner->optional = true;
        return inner;
    }
    const bool wide = spelling.find("64") != std::string::npos;
    if (kind == "void") out.kind = K::Void;
    else if (kind == "bool") out.kind = K::Bool;
    else if (kind == "int") out.kind = wide ? K::Long : K::Int;
    else if (kind == "uint") out.kind = wide ? K::ULong : K::UInt;
    else if (kind == "float") out.kind = K::Float;
    else if (kind == "double") out.kind = K::Double;
    else if (kind == "string") out.kind = K::Text;
    else if (kind == "vec2") out.kind = K::Vec2;
    else if (kind == "vec3") out.kind = K::Vec3;
    else if (kind == "vec4") out.kind = K::Vec4;
    else if (kind == "entity") out.kind = K::Entity;
    else if (kind == "list" && t.at("element").value("kind", "") == "entity") out.kind = K::Entities;
    else if (kind == "enum" || kind == "struct") out.kind = kind == "enum" ? K::Enum : K::Struct, out.ref = t.value("ref", "");
    else return std::nullopt;
    return out;
}

Type flowType(const ApiType& t) {
    using K = ApiType::Kind;
    switch (t.kind) {
    case K::Bool: return Type::Bool;
    case K::Int: case K::Long: case K::UInt: case K::ULong: case K::Float: case K::Double: return Type::Number;
    case K::Text: case K::Enum: return Type::Text;
    case K::Vec2: case K::Vec3: return Type::Vector;
    case K::Vec4: return Type::Color;
    case K::Entity: return Type::Object;
    case K::Entities: return Type::Objects;
    default: return Type::Nothing;
    }
}
Value startOf(Type type, const std::string& cpp) {
    switch (type) {
    case Type::Bool: return Value::of(cpp == "true");
    case Type::Number: return Value::of(std::strtod(cpp.c_str(), nullptr));
    case Type::Text: return Value::of(cpp.size() >= 2 && cpp.front() == '"' ? cpp.substr(1, cpp.size() - 2) : std::string());
    case Type::Vector: return Value::of(math::vec3{});
    case Type::Color: return Value::color({1.0f, 1.0f, 1.0f, 1.0f});
    default: return {};
    }
}

const std::map<std::string, std::string, std::less<>> kGroupTitles{{"ai", "Behavior"}, {"Entity", "Object"}, {"global", "Console"}, {"net", "Multiplayer"},
    {"ui", "Game UI"}, {"draw", "Debug Drawing"}, {"levels", "Level Plans"}, {"tween", "Animate"}, {"save", "Saving"}, {"text", "Text"}};

} // namespace

std::string titleOf(std::string_view name) {
    if (name == "templ") return "Template"; // a word C++ keeps for itself
    std::string out;
    bool first = true;
    for (usize i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (c == '_') {
            out += ' ';
            first = true;
            continue;
        }
        if (c >= 'A' && c <= 'Z' && i > 0 && name[i - 1] >= 'a' && name[i - 1] <= 'z') out += ' ';
        out += first && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        first = false;
    }
    return out;
}

const Input* NodeKind::input(std::string_view name) const {
    const auto it = std::find_if(inputs.begin(), inputs.end(), [&](const Input& i) { return i.name == name; });
    return it == inputs.end() ? nullptr : &*it;
}
const Output* NodeKind::output(std::string_view name) const {
    const auto it = std::find_if(outputs.begin(), outputs.end(), [&](const Output& o) { return o.name == name; });
    return it == outputs.end() ? nullptr : &*it;
}
bool NodeKind::way(std::string_view name) const {
    return std::any_of(ways.begin(), ways.end(), [&](const Way& w) { return w.name == name; });
}

Catalog::Catalog() { addOwn(); }

void Catalog::add(NodeKind kind) {
    if (m_byId.contains(kind.id)) return;
    if (kind.role != Role::Value && kind.ways.empty()) kind.ways = {{"then", ""}};
    m_kinds.push_back(std::move(kind));
    m_byId.emplace(m_kinds.back().id, &m_kinds.back());
}

const NodeKind* Catalog::find(std::string_view id) const {
    const auto it = m_byId.find(id);
    return it == m_byId.end() ? nullptr : it->second;
}
const std::vector<std::string>* Catalog::enumValues(std::string_view name) const {
    const auto it = m_enums.find(name);
    return it == m_enums.end() ? nullptr : &it->second;
}
const std::vector<ApiField>* Catalog::structFields(std::string_view name) const {
    const auto it = m_structs.find(name);
    return it == m_structs.end() ? nullptr : &it->second;
}

void Catalog::addOwn() {
    using T = Type;
    const auto put = [&](Role role, const char* group, const char* id, const char* title, const char* hint, std::vector<Input> inputs,
                         std::vector<Output> outputs = {}, std::vector<NodeKind::Way> ways = {}) {
        NodeKind k;
        k.id = id, k.title = title, k.group = group, k.hint = hint, k.role = role;
        k.inputs = std::move(inputs), k.outputs = std::move(outputs), k.ways = std::move(ways);
        add(std::move(k));
    };
    const std::vector<std::string> values{"nothing", "number", "text", "bool", "vector", "object"};

    const Role E = Role::Event;
    put(E, "Events", "start", "On Start", "Once, when the object first appears in the game.", {});
    put(E, "Events", "update", "On Update", "Every frame.", {}, {{"seconds", "Seconds", T::Number}});
    put(E, "Events", "fixed_update", "On Physics Step", "Before each step of the physics, 60 times a second.", {}, {{"seconds", "Seconds", T::Number}});
    put(E, "Events", "late_update", "On Late Update", "Every frame, after everything has moved.", {}, {{"seconds", "Seconds", T::Number}});
    put(E, "Events", "enable", "On Enable", "Each time the object is switched on.", {});
    put(E, "Events", "disable", "On Disable", "Each time the object is switched off.", {});
    put(E, "Events", "destroy", "On Destroy", "When the object is removed.", {});
    put(E, "Events", "trigger_enter", "On Trigger Enter", "Another object came into this one's trigger.", {}, {{"other", "Other", T::Object}});
    put(E, "Events", "trigger_exit", "On Trigger Exit", "Another object left this one's trigger.", {}, {{"other", "Other", T::Object}});
    put(E, "Events", "collision_enter", "On Collision Enter", "Another object began to touch this one.", {}, {{"other", "Other", T::Object}});
    put(E, "Events", "collision_exit", "On Collision Exit", "Another object stopped touching this one.", {}, {{"other", "Other", T::Object}});
    put(E, "Events", "scene_loaded", "On Scene Loaded", "After another scene was loaded.", {}, {{"path", "Path", T::Text}});
    put(E, "Events", "animation_event", "On Animation Event", "The object's animation reached one of its events.", {}, {{"name", "Name", T::Text}});
    put(E, "Events", "key_pressed", "On Key", "A key went down.", {setting(text("key", "Key", "space"))});
    put(E, "Events", "action_pressed", "On Action", "One of the project's input actions was pressed.", {setting(text("action", "Action", "jump"))});
    put(E, "Events", "every", "Every", "Again and again, this many seconds apart.", {number("seconds", "Seconds", 1.0)});
    put(E, "Events", "message", "On Message", "Another script sent a message by this name, in any language.",
        {setting(text("name", "Name", "message")), setting(text("type", "Carries", "nothing"), values)}, {{"value", "Value", T::Any}});
    put(E, "Events", "function", "Function", "A button, a behavior tree or another script calls it by name.", {setting(text("name", "Name", "my_function"))},
        {{"sender", "Sender", T::Object}});

    // What makes a graph a node of one's own (FlowOwn.h).
    const std::vector<std::string> carried{"number", "text", "bool", "vector", "color", "object", "objects"};
    put(E, "Own Node", "node_start", "When It Runs", "This graph is a node that does something, and it begins here.", {});
    put(Role::Value, "Own Node", "node_input", "Input", "Something that's given to this node.",
        {setting(text("name", "Name", "value")), setting(text("type", "Is", "number"), carried), setting(in("value", "Starts as", T::Any))}, {{"result", "", T::Any}});
    put(Role::Value, "Own Node", "node_output", "Output", "Something that this node gives.", {setting(text("name", "Name", "result")), needed(in("value", "Value", T::Any))});

    const Role S = Role::Step;
    put(S, "Flow", "if", "If", "Goes one way or the other, then on.", {in("condition", "Condition", T::Bool, Value::of(true))}, {},
        {{"then", "Yes"}, {"else", "No"}, {"after", "After"}});
    put(S, "Flow", "repeat", "Repeat", "Does something this many times.", {number("times", "Times", 3.0)}, {{"index", "Turn", T::Number}}, {{"each", "Each"}, {"after", "After"}});
    put(S, "Flow", "for_each", "For Each", "Does something with each object of a list.", {needed(in("list", "Objects", T::Objects))}, {{"item", "Object", T::Object}},
        {{"each", "Each"}, {"after", "After"}});
    put(S, "Flow", "wait", "Wait", "Goes on after this many seconds of game time.", {number("seconds", "Seconds", 1.0)});
    put(S, "Flow", "wait_until", "Wait Until", "Goes on once this is true.", {needed(in("condition", "Condition", T::Bool))});
    put(S, "Flow", "wait_frames", "Wait Frames", "Goes on after this many frames.", {number("frames", "Frames", 1.0)});
    put(S, "Flow", "run", "Run Function", "Runs one of this graph's functions, then goes on.", {setting(text("name", "Function"))});
    put(S, "Flow", "send", "Send Message", "Tells every script that listens, in any language.", {text("name", "Name", "message"), open(in("value", "Value", T::Any))});
    put(S, "Variables", "set", "Set Variable", "Gives a variable another value.", {setting(text("variable", "Variable")), in("value", "Value", T::Any)});
    put(S, "Variables", "change", "Add to Variable", "Adds to a number.", {setting(text("variable", "Variable")), number("by", "By", 1.0)});
    const std::vector<std::string> eases{"linear", "in", "out", "in_out", "back", "bounce", "elastic"};
    put(S, "Animate", "animate", "Animate Number", "Moves a number of an object to a value over time: \"rotation\", \"position.y\", \"SpriteRenderer.color.a\".",
        {self("object", "Object"), text("field", "What", "rotation"), number("to", "To"), number("seconds", "Seconds", 1.0), setting(text("ease", "Ease", "in_out"), eases)}, {},
        {{"then", ""}, {"done", "Done"}});
    put(S, "Animate", "animate_vector", "Animate Vector", "Moves a vector of an object to a value over time: \"position\", \"scale\".",
        {self("object", "Object"), text("field", "What", "position"), in("to", "To", T::Vector, Value::of(math::vec3{})), number("seconds", "Seconds", 1.0),
         setting(text("ease", "Ease", "in_out"), eases)}, {}, {{"then", ""}, {"done", "Done"}});
    put(S, "Saving", "save", "Save Value", "Keeps a value for the next time the game runs.", {text("key", "Key", "score"), in("value", "Value", T::Any)});

    const Role V = Role::Value;
    put(V, "Variables", "get", "Variable", "A variable's value.", {setting(text("variable", "Variable"))}, {{"result", "", T::Any}});
    put(V, "Saving", "saved", "Saved Value", "What was saved by this name, or something else if nothing was.", {text("key", "Key", "score"), in("fallback", "Otherwise", T::Any)}, {{"result", "", T::Any}});
    put(V, "Object", "self", "This Object", "The object that this graph is on.", {}, {{"result", "", T::Object}});
    put(V, "Object", "is_there", "Is There", "Whether there's an object at all.", {needed(in("object", "Object", T::Object))}, {{"result", "", T::Bool}});
    put(V, "Object", "count", "Count", "How many objects a list has.", {needed(in("list", "Objects", T::Objects))}, {{"result", "", T::Number}});
    const std::vector<Output> yes{{"result", "", T::Bool}}, n{{"result", "", T::Number}}, v{{"result", "", T::Vector}}, any{{"result", "", T::Any}};
    const auto flag = [](const char* name, const char* title) { return in(name, title, T::Bool, Value::of(false)); };
    put(V, "Logic", "and", "And", "Both are true.", {flag("a", "A"), flag("b", "B")}, yes);
    put(V, "Logic", "or", "Or", "One of them is true.", {flag("a", "A"), flag("b", "B")}, yes);
    put(V, "Logic", "not", "Not", "The opposite.", {flag("a", "A")}, yes);
    put(V, "Logic", "equals", "Equals", "They're the same.", {in("a", "A", T::Any), in("b", "B", T::Any)}, yes);
    put(V, "Logic", "differs", "Differs", "They aren't the same.", {in("a", "A", T::Any), in("b", "B", T::Any)}, yes);
    put(V, "Logic", "choose", "Choose", "One value or another.", {flag("condition", "Condition"), in("a", "Yes", T::Any), in("b", "No", T::Any)}, any);
    const auto two = [&](const char* id, const char* title, const char* hint, double b, const std::vector<Output>& out) {
        put(V, out.front().type == T::Bool ? "Logic" : "Math", id, title, hint, {number("a", "A"), number("b", "B", b)}, out);
    };
    two("less", "Less Than", "A is less than B.", 0.0, yes);
    two("at_most", "At Most", "A is B or less.", 0.0, yes);
    two("greater", "Greater Than", "A is more than B.", 0.0, yes);
    two("at_least", "At Least", "A is B or more.", 0.0, yes);
    put(V, "Math", "add", "Add", "Numbers or vectors.", {in("a", "A", T::Any), in("b", "B", T::Any)}, any);
    put(V, "Math", "subtract", "Subtract", "Numbers or vectors.", {in("a", "A", T::Any), in("b", "B", T::Any)}, any);
    two("multiply", "Multiply", "A times B.", 1.0, n);
    two("divide", "Divide", "A divided by B.", 1.0, n);
    two("remainder", "Remainder", "What's left of A after taking B away as often as it goes. Never less than 0 when B is over 0.", 2.0, n);
    two("power", "Power", "A to the power of B.", 2.0, n);
    two("min", "Smaller", "The smaller of the two.", 0.0, n);
    two("max", "Larger", "The larger of the two.", 0.0, n);
    put(V, "Math", "clamp", "Keep Between", "The value, but no less and no more than these.", {number("value", "Value"), number("low", "Lowest"), number("high", "Highest", 1.0)}, n);
    put(V, "Math", "mix", "Mix", "From A to B: A at 0, B at 1.", {number("a", "A"), number("b", "B", 1.0), number("amount", "Amount", 0.5)}, n);
    const auto one = [&](const char* id, const char* title, const char* hint) { put(V, "Math", id, title, hint, {number("a", "A")}, n); };
    one("absolute", "Absolute", "Without its minus sign.");
    one("negative", "Negative", "With the other sign.");
    one("round", "Round", "The nearest whole number.");
    one("floor", "Round Down", "The whole number below.");
    one("ceil", "Round Up", "The whole number above.");
    one("root", "Square Root", "The square root.");
    one("sine", "Sine", "From -1 to 1 and back, for an angle in degrees.");
    one("cosine", "Cosine", "From 1 to -1 and back, for an angle in degrees.");
    put(V, "Math", "toward", "Toward", "A step from A to B, and no further.", {number("a", "A"), number("b", "B"), number("step", "Step", 1.0)}, n);
    const auto place = [](const char* name, const char* title) { return in(name, title, T::Vector, Value::of(math::vec3{})); };
    put(V, "Vectors", "vector", "Make Vector", "A vector of three numbers.", {number("x", "X"), number("y", "Y"), number("z", "Z")}, v);
    put(V, "Vectors", "split", "Split Vector", "A vector's three numbers.", {place("vector", "Vector")}, {{"x", "X", T::Number}, {"y", "Y", T::Number}, {"z", "Z", T::Number}});
    put(V, "Vectors", "scale", "Scale Vector", "A vector times a number.", {place("vector", "Vector"), number("by", "By", 1.0)}, v);
    put(V, "Vectors", "distance", "Distance", "How far apart two places are.", {place("a", "A"), place("b", "B")}, n);
    put(V, "Vectors", "length", "Length", "How long a vector is.", {place("vector", "Vector")}, n);
    put(V, "Vectors", "direction", "Direction", "The same way, one unit long. Nothing stays nothing.", {place("vector", "Vector")}, v);
    put(V, "Vectors", "dot", "Dot Product", "How much two vectors go the same way.", {place("a", "A"), place("b", "B")}, n);
    put(V, "Vectors", "toward_vector", "Toward Vector", "A step from A to B, and no further.", {place("a", "A"), place("b", "B"), number("step", "Step", 1.0)}, v);
    put(V, "Vectors", "color", "Make Color", "Red, green, blue and how solid it is, 0 to 1.", {number("r", "Red", 1.0), number("g", "Green", 1.0), number("b", "Blue", 1.0), number("a", "Alpha", 1.0)},
        {{"result", "", T::Color}});
    put(V, "Vectors", "split_color", "Split Color", "A color's four numbers.", {in("color", "Color", T::Color, Value::color({1.0f, 1.0f, 1.0f, 1.0f}))},
        {{"r", "Red", T::Number}, {"g", "Green", T::Number}, {"b", "Blue", T::Number}, {"a", "Alpha", T::Number}});
    put(V, "Text", "join", "Join Text", "One after the other.", {text("a", "A"), text("b", "B"), open(text("c", "C")), open(text("d", "D"))}, {{"result", "", T::Text}});
}

bool Catalog::addManifest(std::string_view text) {
    Json m = Json::parse(text, nullptr, false);
    if (m.is_object() && m.contains("engine")) m = Json(m["engine"]); // a project's
    if (!m.is_object() || !m.contains("functions") || !m.contains("types")) return false;
    try {
        for (const Json& e : m.at("enums")) {
            std::vector<std::string>& values = m_enums[e.at("name").get<std::string>()];
            values.clear();
            for (const Json& v : e.at("values")) values.push_back(v.at("name").get<std::string>());
        }
        for (const Json& t : m.at("types")) {
            if (t.value("kind", "") != "struct") continue;
            std::vector<ApiField>& fields = m_structs[t.at("name").get<std::string>()];
            fields.clear();
            for (const Json& f : t.at("fields"))
                if (const auto type = apiType(f.at("type"))) fields.push_back({f.at("name"), f.value("displayName", ""), f.value("doc", ""), *type});
        }
        for (const Json& f : m.at("functions")) {
            const Json& a = f.at("attributes");
            const std::string group = a.value("Group", "");
            if (!group.empty() && std::find(m_groups.begin(), m_groups.end(), group) == m_groups.end()) m_groups.push_back(group);
            if (a.contains("Internal") || a.contains("NoLua") || a.contains("Hidden") || group.empty()) continue;
            ApiFunction fn;
            fn.group = group;
            fn.property = a.contains("Property"), fn.setter = a.contains("Setter"), fn.method = a.contains("Method");
            fn.step = a.contains("Step");
            fn.name = fn.property ? a.at("Property") : fn.method ? a.at("Method") : a.contains("Name") ? a.at("Name") : f.at("name");
            fn.doc = f.value("doc", "");
            const auto returns = apiType(f.at("returns"));
            bool known = returns.has_value();
            if (known) fn.returns = *returns;
            if (a.contains("CustomLua")) fn.returns = {}; // Lua gives something else
            for (const Json& p : f.at("params")) {
                const auto type = apiType(p.at("type"));
                if (!type) {
                    known = false;
                    break;
                }
                const bool has = p.contains("default") && !p.at("default").is_null();
                fn.params.push_back({p.at("name"), *type, has, has ? p.at("default").get<std::string>() : std::string()});
            }
            if (!known) continue;
            m_functions.push_back(std::move(fn));
            const ApiFunction& api = m_functions.back();

            NodeKind k;
            k.api = &api;
            const bool object = api.group == "Entity";
            k.id = (object ? "object." : api.group == "global" ? "" : api.group + ".") + api.name + (api.setter ? ".set" : "");
            k.title = (api.setter ? "Set " : "") + titleOf(api.name);
            const auto named = kGroupTitles.find(api.group);
            k.group = named != kGroupTitles.end() ? named->second : titleOf(api.group);
            k.hint = api.doc;
            const bool several = api.returns.kind == ApiType::Kind::Struct || (api.returns.optional && api.returns.kind != ApiType::Kind::Entity);
            k.role = api.step || several || api.returns.kind == ApiType::Kind::Void ? Role::Step : Role::Value;
            for (usize i = 0; i < api.params.size(); ++i) {
                const ApiFunction::Param& p = api.params[i];
                if (object && i == 0) {
                    k.inputs.push_back(self("object", "Object"));
                    continue;
                }
                Input input = in(p.name, titleOf(p.name), flowType(p.type));
                input.value = startOf(input.type, p.start);
                input.open = p.optional || p.type.optional;
                input.needed = !input.open && (input.type == Type::Object || input.type == Type::Objects);
                k.inputs.push_back(std::move(input));
            }
            if (api.returns.optional && api.returns.kind != ApiType::Kind::Entity) k.outputs.push_back({"found", "Found", Type::Bool});
            if (api.returns.kind == ApiType::Kind::Struct) {
                if (const auto* fields = structFields(api.returns.ref))
                    for (const ApiField& field : *fields)
                        if (flowType(field.type) != Type::Nothing) k.outputs.push_back({field.name, field.title, flowType(field.type)});
            } else if (api.returns.kind != ApiType::Kind::Void) {
                k.outputs.push_back({"result", "", flowType(api.returns)});
            }
            add(std::move(k));
        }
        for (const Json& t : m.at("types")) {
            const Json& a = t.at("attributes");
            if (t.value("kind", "") != "component" || a.contains("Transient") || a.contains("NoScript")) continue;
            const std::string component = t.at("name"), title = t.value("displayName", component);
            for (const Json& f : t.at("fields")) {
                const auto type = apiType(f.at("type"));
                if (!type || type->optional || f.at("attributes").contains("Transient") || flowType(*type) == Type::Nothing || flowType(*type) == Type::Objects) continue;
                m_fields.push_back({f.at("name"), f.value("displayName", ""), f.value("doc", ""), *type});
                const ApiField& field = m_fields.back();
                for (const bool sets : {false, true}) {
                    if (sets && f.at("attributes").contains("ReadOnly")) continue;
                    NodeKind k;
                    k.field = &field, k.component = component, k.sets = sets;
                    k.id = component + "." + field.name + (sets ? ".set" : "");
                    k.title = (sets ? "Set " : "") + field.title;
                    k.group = title;
                    k.hint = field.doc;
                    k.role = sets ? Role::Step : Role::Value;
                    k.inputs.push_back(self("object", "Object"));
                    if (sets) {
                        Input value = in("value", field.title, flowType(*type));
                        const auto* choices = type->kind == ApiType::Kind::Enum ? enumValues(type->ref) : nullptr;
                        value.value = choices && !choices->empty() ? Value::of(choices->front()) : startOf(value.type, "");
                        if (choices) value.setting = true, value.choices = *choices;
                        k.inputs.push_back(std::move(value));
                    } else {
                        k.outputs.push_back({"result", "", flowType(*type)});
                    }
                    add(std::move(k));
                }
            }
        }
    } catch (const Json::exception&) {
        return false;
    }
    return true;
}

void Catalog::setOwn(const std::vector<std::pair<std::string, Graph>>& nodes) {
    for (; m_own; --m_own) {
        m_byId.erase(m_kinds.back().id);
        m_kinds.pop_back();
    }
    for (const auto& [file, graph] : nodes) {
        if (!isNode(graph) || m_byId.contains(ownId(file))) continue;
        add(ownKind(file, graph, *this));
        ++m_own;
    }
    // What one gives can come from another, so once more for each that may be in between.
    for (usize i = 0; i < m_own; ++i)
        for (usize k = m_kinds.size() - m_own; k < m_kinds.size(); ++k) {
            NodeKind& kind = m_kinds[k];
            kind.outputs = ownKind(std::string_view(kind.id).substr(4), *kind.inside, *this).outputs;
        }
}

bool fits(Type from, Type to) {
    return from == to || (to == Type::Text && (from == Type::Number || from == Type::Bool || from == Type::Vector || from == Type::Object));
}

namespace {
Type variableType(const Graph& g, const Node& n) {
    const auto it = n.values.find("variable");
    const Variable* v = it == n.values.end() ? nullptr : g.variable(it->second.text);
    return v ? v->type : Type::Any;
}
// What Any is on this node.
Type anyOf(const Graph& g, const Catalog& c, const Node& n, int deep) {
    if (n.kind == "get" || n.kind == "set") return variableType(g, n);
    if (n.kind == "message") {
        const auto it = n.values.find("type");
        return it == n.values.end() ? Type::Nothing : typeFrom(it->second.text).value_or(Type::Nothing);
    }
    if (n.kind == "node_input") {
        const auto it = n.values.find("type");
        return it == n.values.end() ? Type::Number : typeFrom(it->second.text).value_or(Type::Number);
    }
    const NodeKind* kind = c.find(n.kind);
    if (!kind || deep > 64) return Type::Any;
    for (const Input& i : kind->inputs) {
        if (i.type != Type::Any) continue;
        const auto from = n.from.find(i.name);
        const Node* other = from == n.from.end() ? nullptr : g.find(from->second.node);
        const NodeKind* otherKind = other ? c.find(other->kind) : nullptr;
        const Output* out = otherKind ? otherKind->output(from->second.output) : nullptr;
        if (!out) continue;
        const Type t = out->type == Type::Any ? anyOf(g, c, *other, deep + 1) : out->type;
        if (t != Type::Any) return t;
    }
    for (const Input& i : kind->inputs)
        if (i.type == Type::Any)
            if (const auto v = n.values.find(i.name); v != n.values.end() && v->second.type != Type::Nothing) return v->second.type;
    return Type::Any;
}
} // namespace

Graph everyNode(const Catalog& catalog) {
    Graph g;
    for (const auto& [name, value] : {std::pair{"number", Value::of(1.5)}, {"text", Value::of(std::string("a"))}, {"yes", Value::of(true)}, {"place", Value::of(math::vec3{1, 2, 3})},
                                      {"tint", Value::color({1, 1, 1, 1})}}) {
        Variable v;
        v.name = name, v.type = value.type, v.value = value;
        g.variables.push_back(std::move(v));
    }
    Variable friendly;
    friendly.name = "friend", friendly.type = Type::Object;
    g.variables.push_back(std::move(friendly));
    const int objects = g.add("scene.find_all", {});
    std::map<Type, int> sources;
    for (const Variable& v : g.variables) {
        sources[v.type] = g.add("get", {});
        g.nodes.back().values["variable"] = Value::of(v.name);
    }
    const int start = g.add("start", {}), hello = g.add("print", {});
    g.find(start)->then["then"] = hello;
    g.find(hello)->values["message"] = Value::of(std::string("parity: every node compiles")); // what tests/gameplay/run_parity.py waits for
    int last = 0, steps = 0;
    const auto follow = [&](int id) { // a new function for every so many, so that none gets too long for a compiler
        if (steps++ % 40 == 0) {
            last = g.add("function", {});
            g.nodes.back().values["name"] = Value::of(std::format("part {}", steps / 40 + 1));
        }
        Node& before = *g.find(last);
        before.then[catalog.find(before.kind)->way("after") ? "after" : "then"] = id;
        last = id;
    };
    const std::vector<Type> anything{Type::Number, Type::Vector};
    for (const NodeKind& k : catalog.kinds()) {
        if (k.role == NodeKind::Role::Event || k.id == "run" || k.inside || k.id.starts_with("node_")) continue; // these are in the graphs that are played
        const bool any = std::any_of(k.inputs.begin(), k.inputs.end(), [](const Input& i) { return i.type == Type::Any; });
        for (const bool wired : {false, true}) { // with values, and with wires
            if (wired && k.id == "set") continue; // a variable to itself
            for (const Type t : any ? anything : std::vector<Type>{Type::Any}) {
                const int id = g.add(k.id, {});
                Node& n = g.nodes.back();
                for (const Input& i : k.inputs) {
                    if (i.name == "variable") {
                        n.values[i.name] = Value::of(std::string(t == Type::Vector ? "place" : "number"));
                        continue;
                    }
                    if (i.setting) continue;
                    const Type type = i.type == Type::Any ? t : i.type;
                    if (wired || i.needed) n.from[i.name] = {type == Type::Objects ? objects : sources[type], "result"};
                    else if (i.type == Type::Any) n.values[i.name] = t == Type::Number ? Value::of(2.0) : Value::of(math::vec3{1, 2, 3});
                    else if (i.open && i.type != Type::Object) n.values[i.name] = i.value;
                }
                if (k.role == NodeKind::Role::Step) follow(id);
                for (const Output& o : k.outputs) { // somebody has to ask for it
                    const int say = g.add(o.type == Type::Objects ? "for_each" : o.type == Type::Color ? "SpriteRenderer.color.set" : "print", {});
                    g.nodes.back().from[o.type == Type::Objects ? "list" : o.type == Type::Color ? "value" : "message"] = {id, o.name};
                    follow(say);
                }
            }
        }
    }
    return g;
}

Type typeOf(const Graph& g, const Catalog& c, const Node& n, const Input& i) { return i.type == Type::Any ? anyOf(g, c, n, 0) : i.type; }
Type typeOf(const Graph& g, const Catalog& c, const Node& n, const Output& o) { return o.type == Type::Any ? anyOf(g, c, n, 0) : o.type; }

} // namespace ayana::flow
