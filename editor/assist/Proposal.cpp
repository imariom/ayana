#include "Proposal.h"

#include "../code/CodeSearch.h"

#include <ayana/reflect/Registry.h>

#include <algorithm>
#include <format>
#include <set>

namespace ayana::editor::assist {

namespace {

using scene::EntityId;
using scene::kNoEntity;

struct KindInfo {
    const char* name;
    std::vector<const char*> components; // what the Create menu gives it (beyond Transform)
};

// The Create menu's kinds (EditorCommands::Create), and the components each starts with.
const std::vector<KindInfo>& kinds() {
    static const std::vector<KindInfo> list = {
        {"Empty", {}},
        {"Cube", {"MeshRenderer"}},
        {"Sphere", {"MeshRenderer"}},
        {"Sprite", {"SpriteRenderer"}},
        {"Tilemap", {"Tilemap"}},
        {"DirectionalLight", {"Light"}},
        {"Camera", {"CameraComponent"}},
        {"AudioSource", {"AudioSource"}},
        {"Light2D", {"Light2D"}},
        {"ParticleEmitter", {"ParticleEmitter2D"}},
        {"UiCanvas", {"UiCanvas"}},
        {"UiPanel", {"UiRect", "UiImage"}},
        {"UiImage", {"UiRect", "UiImage"}},
        {"UiText", {"UiRect", "UiText"}},
        {"UiRow", {"UiRect", "UiLayout"}},
        {"UiColumn", {"UiRect", "UiLayout"}},
        {"UiGrid", {"UiRect", "UiLayout"}},
        {"UiButton", {"UiRect", "UiButton"}},
        {"UiToggle", {"UiRect", "UiToggle"}},
        {"UiSlider", {"UiRect", "UiSlider"}},
        {"UiProgressBar", {"UiRect", "UiProgressBar"}},
        {"UiScrollView", {"UiRect", "UiScrollView"}},
        {"UiTextInput", {"UiRect", "UiTextInput"}},
        {"UiScrollbar", {"UiRect", "UiScrollbar"}},
        {"UiKeyboard", {"UiRect", "UiKeyboard"}},
    };
    return list;
}

const char* opName(Operation::Kind k) {
    switch (k) {
    case Operation::Kind::Create: return "create";
    case Operation::Kind::Instantiate: return "instantiate";
    case Operation::Kind::Delete: return "delete";
    case Operation::Kind::Rename: return "rename";
    case Operation::Kind::Reparent: return "reparent";
    case Operation::Kind::Set: return "set";
    case Operation::Kind::RemoveComponent: return "remove_component";
    case Operation::Kind::EditScript: return "edit_script";
    case Operation::Kind::Graph: return "graph";
    case Operation::Kind::AddScript: return "add_script";
    }
    return "?";
}

bool validName(const std::string& s) {
    return !s.empty() && std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

// The keys each op takes besides "op".
const std::set<std::string>& keysOf(Operation::Kind k) {
    static const std::map<Operation::Kind, std::set<std::string>> keys = {
        {Operation::Kind::Create, {"kind", "name", "parent", "position", "as"}},
        {Operation::Kind::Instantiate, {"prefab", "name", "parent", "position", "as"}},
        {Operation::Kind::Delete, {"target"}},
        {Operation::Kind::Rename, {"target", "name"}},
        {Operation::Kind::Reparent, {"target", "parent"}},
        {Operation::Kind::Set, {"target", "component", "fields"}},
        {Operation::Kind::RemoveComponent, {"target", "component"}},
        {Operation::Kind::EditScript, {"file", "old", "new"}},
        {Operation::Kind::Graph, {"file", "text"}},
        {Operation::Kind::AddScript, {"target", "file"}},
    };
    return keys.at(k);
}

std::string parseOperation(const Json& j, Operation& op, std::set<std::string>& names) {
    if (!j.is_object()) return "expected an object";
    if (!j.contains("op") || !j["op"].is_string()) return "needs \"op\"";
    const std::string kind = j["op"].get<std::string>();
    static const std::map<std::string, Operation::Kind> ops = {
        {"create", Operation::Kind::Create},   {"instantiate", Operation::Kind::Instantiate},
        {"delete", Operation::Kind::Delete},   {"rename", Operation::Kind::Rename},
        {"reparent", Operation::Kind::Reparent}, {"set", Operation::Kind::Set},
        {"remove_component", Operation::Kind::RemoveComponent}, {"edit_script", Operation::Kind::EditScript},
        {"graph", Operation::Kind::Graph}, {"add_script", Operation::Kind::AddScript},
    };
    const auto it = ops.find(kind);
    if (it == ops.end())
        return "unknown op '" + kind + "' (ops: create, instantiate, delete, rename, reparent, set, remove_component, edit_script, graph, add_script)";
    op.kind = it->second;
    const std::set<std::string>& allowed = keysOf(op.kind);
    for (const auto& [key, _] : j.items())
        if (key != "op" && !allowed.contains(key)) return std::format("{} doesn't take \"{}\"", kind, key);

    auto string = [&](const char* key, std::string& out, bool required) -> std::string {
        if (!j.contains(key)) return required ? std::format("{} needs \"{}\"", kind, key) : "";
        if (!j[key].is_string()) return std::format("\"{}\" must be a string", key);
        out = j[key].get<std::string>();
        return "";
    };
    std::string error;
    const bool needsTarget = allowed.contains("target");
    if (needsTarget && !(error = string("target", op.target, true)).empty()) return error;
    switch (op.kind) {
    case Operation::Kind::Create:
        if (!(error = string("kind", op.what, true)).empty()) return error;
        if (std::ranges::none_of(kinds(), [&](const KindInfo& k) { return op.what == k.name; })) {
            std::string list;
            for (const KindInfo& k : kinds()) list += (list.empty() ? "" : ", ") + std::string(k.name);
            return "unknown kind '" + op.what + "' (kinds: " + list + ")";
        }
        break;
    case Operation::Kind::Instantiate:
        if (!(error = string("prefab", op.what, true)).empty()) return error;
        break;
    case Operation::Kind::Rename:
        if (!(error = string("name", op.name, true)).empty()) return error;
        if (op.name.empty()) return "\"name\" can't be empty";
        break;
    case Operation::Kind::Set:
    case Operation::Kind::RemoveComponent:
        if (!(error = string("component", op.component, true)).empty()) return error;
        if (op.kind == Operation::Kind::Set) {
            op.fields = j.contains("fields") ? j["fields"] : Json::object();
            if (!op.fields.is_object()) return "\"fields\" must be an object";
        }
        break;
    case Operation::Kind::EditScript:
        for (const auto& [key, out] : {std::pair{"file", &op.file}, std::pair{"old", &op.from}, std::pair{"new", &op.to}})
            if (!(error = string(key, *out, true)).empty()) return error;
        if (!mayEditScript(op.file)) return "'" + op.file + "' isn't a script of this project: name one in Assets/ or Source/ (.lua, .cs, .cpp, .h, .slang)";
        if (op.from.empty()) return "\"old\" can't be empty: it says where the change goes";
        if (op.from == op.to) return "\"old\" and \"new\" are the same";
        break;
    case Operation::Kind::Graph:
        for (const auto& [key, out] : {std::pair{"file", &op.file}, std::pair{"text", &op.to}})
            if (!(error = string(key, *out, true)).empty()) return error;
        if (!mayMakeGraph(op.file)) return "'" + op.file + "' can't be a graph of this project: name a .flow file in Assets/";
        break;
    case Operation::Kind::AddScript:
        if (!(error = string("file", op.file, true)).empty()) return error;
        if (!mayAddScript(op.file)) return "'" + op.file + "' can't be given to an object: name a .flow, .lua, .cs or .cpp file in Assets/ or Source/";
        break;
    default: break;
    }
    if (op.kind == Operation::Kind::Create || op.kind == Operation::Kind::Instantiate) {
        if (!(error = string("name", op.name, false)).empty()) return error;
        if (!(error = string("as", op.as, false)).empty()) return error;
        if (!op.as.empty()) {
            if (!validName(op.as)) return "\"as\" must be letters, digits, _ or -";
            if (!names.insert(op.as).second) return "\"as\": '" + op.as + "' is used twice";
        }
        if (j.contains("position")) {
            const Json& p = j["position"];
            if (!p.is_array() || p.size() != 3 || !std::ranges::all_of(p, [](const Json& v) { return v.is_number(); }))
                return "\"position\" must be [x, y, z]";
            op.position = math::vec3{p[0].get<float>(), p[1].get<float>(), p[2].get<float>()};
        }
    }
    if (allowed.contains("parent")) {
        if (j.contains("parent")) {
            if (j["parent"].is_null()) op.parent = "";
            else if (j["parent"].is_string()) op.parent = j["parent"].get<std::string>();
            else return "\"parent\" must be an object reference or null (the scene root)";
        } else if (op.kind == Operation::Kind::Reparent) {
            return "reparent needs \"parent\" (null for the scene root)";
        }
    }
    return "";
}

// The component type an operation names, if agents may change it.
const reflect::TypeInfo* componentType(const std::string& name, bool removing, std::string& error) {
    const reflect::TypeInfo* t = reflect::registry().find(std::string_view(name));
    if (!t || !t->isComponent()) {
        std::string list;
        for (const reflect::TypeInfo* c : reflect::registry().components())
            if (!c->attributes.flag("Hidden")) list += (list.empty() ? "" : ", ") + std::string(c->name);
        error = "unknown component '" + name + "' (components: " + list + ")";
        return nullptr;
    }
    // EntityInfo (tag, active, layer) is hidden from Add Component but agents may set it; the rest of the hidden ones
    // (hierarchy, prefab links, script lists) are managed by the editor.
    if (t->attributes.flag("Hidden") && t->name != "EntityInfo") {
        error = "'" + name + "' is managed by the editor";
        return nullptr;
    }
    if (removing && (t->name == "Transform" || t->name == "EntityInfo")) {
        error = "every object keeps its " + name;
        return nullptr;
    }
    return t;
}

// As EditorCommands does: the position is in world space, the transform in the parent's.
void setWorldPosition(scene::Scene& s, EntityId e, EntityId parent, const math::vec3& world) {
    const math::mat4 parentWorld = parent != kNoEntity ? s.worldMatrix(parent) : math::mat4::identity();
    s.transform(e).position = math::transformPoint(math::inverse(parentWorld), world);
}

} // namespace

const std::vector<std::string>& createKinds() {
    static const std::vector<std::string> list = [] {
        std::vector<std::string> out;
        for (const KindInfo& k : kinds()) out.emplace_back(k.name);
        return out;
    }();
    return list;
}

std::string parseProposal(const Json& input, Proposal& out) {
    out = {};
    if (!input.is_object()) return "expected an object with \"operations\"";
    for (const auto& [key, _] : input.items())
        if (key != "title" && key != "operations") return "unknown key \"" + key + "\" (keys: title, operations)";
    if (input.contains("title")) {
        if (!input["title"].is_string()) return "\"title\" must be a string";
        out.title = input["title"].get<std::string>();
    }
    if (!input.contains("operations") || !input["operations"].is_array() || input["operations"].empty())
        return "\"operations\" must be a non-empty array";
    std::set<std::string> names;
    for (usize i = 0; i < input["operations"].size(); ++i) {
        Operation op;
        if (const std::string e = parseOperation(input["operations"][i], op, names); !e.empty())
            return std::format("operations[{}]: {}", i, e);
        out.operations.push_back(std::move(op));
    }
    return "";
}

EntityId SceneExecutor::create(const std::string& kind, EntityId parent, std::optional<math::vec3> position,
                               std::string& error) {
    const auto k = std::ranges::find_if(kinds(), [&](const KindInfo& i) { return kind == i.name; });
    if (k == kinds().end()) {
        error = "unknown kind '" + kind + "'";
        return kNoEntity;
    }
    const EntityId e = m_scene.create(m_scene.uniqueName(kind, parent), parent);
    if (position) setWorldPosition(m_scene, e, parent, *position);
    for (const char* name : k->components)
        if (const reflect::TypeInfo* t = reflect::registry().find(std::string_view(name)); t && t->component)
            if (!t->component->has(m_scene.world(), e)) t->component->add(m_scene.world(), e);
    return e;
}

EntityId SceneExecutor::instantiate(const std::string& prefab, EntityId parent, std::optional<math::vec3> position,
                                    std::string& error) {
    const scene::Scene* source = m_prefabs ? m_prefabs->get(prefab, &error) : nullptr;
    if (!source) {
        if (error.empty()) error = "no prefab library";
        return kNoEntity;
    }
    const EntityId e = scene::instantiatePrefab(m_scene, *source, prefab, parent);
    if (e == kNoEntity) {
        error = "can't instantiate " + prefab;
        return kNoEntity;
    }
    if (position) setWorldPosition(m_scene, e, parent, *position);
    return e;
}

// --- Scripts ---

namespace {

std::vector<std::string_view> linesOf(std::string_view text) {
    std::vector<std::string_view> lines;
    for (usize from = 0; from <= text.size();) {
        const usize end = std::min(text.find('\n', from), text.size());
        std::string_view line = text.substr(from, end - from);
        if (line.ends_with('\r')) line.remove_suffix(1);
        lines.push_back(line);
        from = end + 1;
    }
    return lines;
}

std::string withoutReturns(std::string s) {
    std::erase(s, '\r');
    return s;
}

} // namespace

namespace {
// A file of the project's own, that doesn't lead out of it.
bool ownFile(const std::string& file) {
    if ((!file.starts_with("Assets/") && !file.starts_with("Source/")) || file.find('\\') != std::string::npos || file.find('\0') != std::string::npos) return false;
    return ("/" + file + "/").find("/../") == std::string::npos;
}
} // namespace

bool mayEditScript(const std::string& file) { return ownFile(file) && isScript(file); }

bool mayMakeGraph(const std::string& file) {
    const std::string name = file.substr(file.find_last_of('/') + 1);
    return ownFile(file) && file.starts_with("Assets/") && file.ends_with(".flow") && name.size() > 5 && name.front() != '.' && file.find_first_of(":*?\"<>|\n\r\t") == std::string::npos;
}

bool mayAddScript(const std::string& file) {
    if (file.ends_with(".flow")) return mayMakeGraph(file);
    return ownFile(file) && (file.ends_with(".cpp") ? file.starts_with("Source/") : file.starts_with("Assets/") && (file.ends_with(".lua") || file.ends_with(".cs")));
}

std::string editText(std::string& text, std::string from, std::string to) {
    from = withoutReturns(std::move(from));
    to = withoutReturns(std::move(to));
    if (text.find("\r\n") != std::string::npos)
        for (std::string* s : {&from, &to})
            for (usize at = s->find('\n'); at != std::string::npos; at = s->find('\n', at + 2)) s->insert(at, 1, '\r');
    const usize at = text.find(from);
    if (from.empty() || at == std::string::npos) return "\"old\" isn't in the script as it is now";
    if (text.find(from, at + 1) != std::string::npos) return "\"old\" is in the script more than once: give more of the text around it";
    text.replace(at, from.size(), to);
    return {};
}

std::string Executor::editScript(const Operation&) { return "scripts can't be changed here"; }

std::string SceneExecutor::editScript(const Operation& op) {
    auto it = m_texts.find(op.file);
    if (it == m_texts.end()) {
        const std::optional<std::string> text = m_read ? m_read(op.file) : std::nullopt;
        if (!text) return "can't read '" + op.file + "'";
        it = m_texts.emplace(op.file, *text).first;
    }
    return editText(it->second, op.from, op.to);
}

std::string Executor::makeGraph(const Operation&) { return "graphs can't be made here"; }
std::string Executor::addScript(EntityId, const std::string&) { return "scripts can't be given to objects here"; }

std::string SceneExecutor::makeGraph(const Operation& op) {
    if (!m_look) return Executor::makeGraph(op);
    const GraphLook look = m_look(op.file, op.to);
    if (look.error.empty()) m_graphs[op.file] = !look.scriptFile.empty();
    return look.error;
}

std::string SceneExecutor::addScript(EntityId, const std::string& file) {
    constexpr const char* kPart = "it's a node that other graphs use, so it has no script";
    if (const auto made = m_graphs.find(file); made != m_graphs.end()) return made->second ? "" : kPart;
    const std::optional<std::string> text = m_read ? m_read(file) : std::nullopt;
    if (!text) return "there's no such file";
    if (!file.ends_with(".flow")) return {};
    const GraphLook look = m_look ? m_look(file, *text) : GraphLook{"graphs can't be read here", {}, {}, {}, 0, false};
    return !look.error.empty() ? look.error : look.scriptFile.empty() ? kPart : "";
}

std::vector<ScriptChange> scriptChanges(const Proposal& proposal, const ReadScript& read, int around) {
    std::vector<ScriptChange> all;
    std::map<std::string, std::string> texts;
    for (const Operation& op : proposal.operations) {
        if (op.kind != Operation::Kind::EditScript) continue;
        auto it = texts.find(op.file);
        if (it == texts.end()) {
            const std::optional<std::string> text = read ? read(op.file) : std::nullopt;
            it = texts.emplace(op.file, text.value_or(std::string())).first;
        }
        const std::string before = it->second;
        ScriptChange change{op.file, {}};
        if (!editText(it->second, op.from, op.to).empty()) { // it was changed since: what was asked for, without its place
            for (const std::string_view l : linesOf(op.from)) change.lines.push_back({'-', 0, std::string(l)});
            for (const std::string_view l : linesOf(op.to)) change.lines.push_back({'+', 0, std::string(l)});
            all.push_back(std::move(change));
            continue;
        }
        // Only one place is different, so what's the same from the start and from the end is what stays.
        const std::vector<std::string_view> a = linesOf(before), b = linesOf(it->second);
        usize head = 0, tail = 0;
        while (head < a.size() && head < b.size() && a[head] == b[head]) ++head;
        while (tail < a.size() - head && tail < b.size() - head && a[a.size() - 1 - tail] == b[b.size() - 1 - tail]) ++tail;
        const usize some = static_cast<usize>(std::max(around, 0));
        const auto put = [&](char sign, const std::vector<std::string_view>& of, usize i) { change.lines.push_back({sign, static_cast<int>(i) + 1, std::string(of[i])}); };
        for (usize i = head - std::min(head, some); i < head; ++i) put(' ', a, i);
        for (usize i = head; i < a.size() - tail; ++i) put('-', a, i);
        for (usize i = head; i < b.size() - tail; ++i) put('+', b, i);
        for (usize i = a.size() - tail; i < std::min(a.size(), a.size() - tail + some); ++i) put(' ', a, i);
        all.push_back(std::move(change));
    }
    return all;
}

ApplyResult apply(const Proposal& proposal, scene::Scene& scene, Executor& executor) {
    ApplyResult result;
    std::map<std::string, EntityId> made;
    const EntityResolver resolve = [&](const std::string& ref, std::string& error) -> EntityId {
        if (ref.starts_with('$')) {
            const auto it = made.find(ref.substr(1));
            if (it != made.end() && scene.exists(it->second)) return it->second;
            error = "'" + ref + "' isn't created by an earlier operation";
            return kNoEntity;
        }
        const std::optional<Guid> g = Guid::parse(ref);
        const EntityId e = g ? scene.find(*g) : kNoEntity;
        if (e == kNoEntity || !scene.exists(e)) error = "no object with Guid '" + ref + "'";
        return scene.exists(e) ? e : kNoEntity;
    };
    auto parentOf = [&](const std::optional<std::string>& ref, std::string& error, bool& ok) -> EntityId {
        ok = true;
        if (!ref || ref->empty()) return kNoEntity;
        const EntityId p = resolve(*ref, error);
        ok = p != kNoEntity;
        return p;
    };

    for (usize i = 0; i < proposal.operations.size(); ++i) {
        const Operation& op = proposal.operations[i];
        std::string error;
        auto fail = [&](const std::string& why) {
            result.error = std::format("operations[{}] ({}): {}", i, opName(op.kind), why);
            return result;
        };
        EntityId target = kNoEntity;
        if (!op.target.empty() && (target = resolve(op.target, error)) == kNoEntity) return fail(error);

        switch (op.kind) {
        case Operation::Kind::Create:
        case Operation::Kind::Instantiate: {
            bool ok = true;
            const EntityId parent = parentOf(op.parent, error, ok);
            if (!ok) return fail(error);
            const EntityId e = op.kind == Operation::Kind::Create ? executor.create(op.what, parent, op.position, error)
                                                                  : executor.instantiate(op.what, parent, op.position, error);
            if (e == kNoEntity) return fail(error);
            if (!op.name.empty()) executor.rename(e, op.name);
            if (!op.as.empty()) {
                made[op.as] = e;
                result.created[op.as] = scene.guid(e);
            }
            break;
        }
        case Operation::Kind::Delete: executor.destroy(target); break;
        case Operation::Kind::Rename: executor.rename(target, op.name); break;
        case Operation::Kind::Reparent: {
            bool ok = true;
            const EntityId parent = parentOf(op.parent, error, ok);
            if (!ok) return fail(error);
            if (parent == target || (parent != kNoEntity && scene.isDescendantOf(parent, target)))
                return fail("an object can't go under itself or its own children");
            if (!executor.reparent(target, parent)) return fail("can't move it there");
            break;
        }
        case Operation::Kind::Set: {
            const reflect::TypeInfo* t = componentType(op.component, false, error);
            if (!t) return fail(error);
            if (!t->component->has(scene.world(), target)) t->component->add(scene.world(), target);
            void* c = t->component->get(scene.world(), target);
            if (!fieldsFromJson(*t, c, op.fields, resolve, error)) return fail(error);
            break;
        }
        case Operation::Kind::RemoveComponent: {
            const reflect::TypeInfo* t = componentType(op.component, true, error);
            if (!t) return fail(error);
            if (!t->component->remove(scene.world(), target))
                return fail("'" + scene.name(target) + "' has no " + op.component);
            break;
        }
        case Operation::Kind::EditScript:
            if (!(error = executor.editScript(op)).empty()) return fail(op.file + ": " + error);
            break;
        case Operation::Kind::Graph:
            if (!(error = executor.makeGraph(op)).empty()) return fail(op.file + ": " + error);
            break;
        case Operation::Kind::AddScript:
            if (!(error = executor.addScript(target, op.file)).empty()) return fail(op.file + ": " + error);
            break;
        }
    }
    return result;
}

std::string check(const Proposal& proposal, const scene::Scene& scene, scene::PrefabLibrary* prefabs, const ReadScript& read, const LookAtGraph& look) {
    scene::Scene copy = scene;
    SceneExecutor executor(copy, prefabs, read, look);
    return apply(proposal, copy, executor).error;
}

std::vector<std::string> describe(const Proposal& proposal, const scene::Scene& scene, const LookAtGraph& look) {
    std::map<std::string, std::string> made; // "as" -> the new object's name
    auto nameOf = [&](const std::string& ref) -> std::string {
        if (ref.starts_with('$')) {
            const auto it = made.find(ref.substr(1));
            return "'" + (it != made.end() ? it->second : ref) + "'";
        }
        const std::optional<Guid> g = Guid::parse(ref);
        const EntityId e = g ? scene.find(*g) : kNoEntity;
        return scene.exists(e) ? "'" + scene.name(e) + "'" : ref;
    };
    auto where = [&](const Operation& op) {
        std::string s;
        if (op.position) s += std::format(" at ({:g}, {:g}, {:g})", op.position->x, op.position->y, op.position->z);
        if (op.parent && !op.parent->empty()) s += " under " + nameOf(*op.parent);
        return s;
    };
    std::vector<std::string> lines;
    for (const Operation& op : proposal.operations) {
        switch (op.kind) {
        case Operation::Kind::Create: {
            const std::string name = op.name.empty() ? op.what : op.name;
            if (!op.as.empty()) made[op.as] = name;
            lines.push_back(std::format("Create {} '{}'{}", op.what, name, where(op)));
            break;
        }
        case Operation::Kind::Instantiate: {
            const std::string file = op.what.substr(op.what.find_last_of('/') + 1);
            const std::string name = op.name.empty() ? file.substr(0, file.find_last_of('.')) : op.name;
            if (!op.as.empty()) made[op.as] = name;
            lines.push_back(std::format("Instantiate {} as '{}'{}", op.what, name, where(op)));
            break;
        }
        case Operation::Kind::Delete: lines.push_back("Delete " + nameOf(op.target)); break;
        case Operation::Kind::Rename: lines.push_back(std::format("Rename {} to '{}'", nameOf(op.target), op.name)); break;
        case Operation::Kind::Reparent:
            lines.push_back("Move " + nameOf(op.target) +
                            (op.parent && !op.parent->empty() ? " under " + nameOf(*op.parent) : " to the scene root"));
            break;
        case Operation::Kind::Set: {
            std::string values;
            for (const auto& [key, value] : op.fields.items())
                values += std::format("{}{} = {}", values.empty() ? "" : ", ", key, value.dump());
            lines.push_back(std::format("Set {} on {}{}", op.component, nameOf(op.target), values.empty() ? "" : ": " + values));
            break;
        }
        case Operation::Kind::RemoveComponent:
            lines.push_back(std::format("Remove {} from {}", op.component, nameOf(op.target)));
            break;
        case Operation::Kind::EditScript:
            lines.push_back("Change " + op.file);
            for (const auto& [sign, text] : {std::pair{'-', &op.from}, std::pair{'+', &op.to}})
                if (!text->empty())
                    for (const std::string_view l : linesOf(*text)) lines.push_back(std::format("\t{} {}", sign, l));
            break;
        case Operation::Kind::Graph: {
            const GraphLook g = look ? look(op.file, op.to) : GraphLook{};
            const std::string does = g.scriptFile.empty() ? "a node for other graphs" : "it writes " + g.scriptFile;
            lines.push_back(std::format("{} {}, {} node{}: {}", g.there ? "Change" : "Make", op.file, g.nodes, g.nodes == 1 ? "" : "s", does));
            // What's the same from the start and from the end stays; the first line only says that Flow wrote it.
            const std::string before = g.before.value_or(std::string());
            const std::vector<std::string_view> a = before.empty() ? std::vector<std::string_view>{} : linesOf(before), b = linesOf(g.script);
            usize head = a.empty() ? 0 : 1, tail = 0;
            if (a.empty() && !b.empty() && b[0].find("Written by Flow") != std::string_view::npos) head = 1;
            const usize first = head;
            while (!a.empty() && head < a.size() && head < b.size() && a[head] == b[head]) ++head;
            while (tail + head < a.size() && tail + head < b.size() && a[a.size() - 1 - tail] == b[b.size() - 1 - tail]) ++tail;
            for (usize i = std::max(first, head - std::min<usize>(head, 2)); i < head; ++i)
                if (!(b[i].empty() && i == first)) lines.push_back(std::format("\t  {}", b[i]));
            for (usize i = head; i + tail < a.size(); ++i) lines.push_back(std::format("\t- {}", a[i]));
            for (usize i = head; i + tail < b.size(); ++i)
                if (!(b[i].empty() && (i == first || i + 1 == b.size()))) lines.push_back(std::format("\t+ {}", b[i]));
            for (usize i = b.size() - tail; i < std::min(b.size(), b.size() - tail + 2); ++i)
                if (!b[i].empty()) lines.push_back(std::format("\t  {}", b[i]));
            break;
        }
        case Operation::Kind::AddScript: lines.push_back(std::format("Add {} to {}", op.file, nameOf(op.target))); break;
        }
    }
    return lines;
}

} // namespace ayana::editor::assist
