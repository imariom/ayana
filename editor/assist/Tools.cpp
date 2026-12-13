#include "Tools.h"

#include "Proposal.h"

#include <ayana/reflect/Registry.h>
#include <ayana/scene/Components.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <set>

namespace ayana::editor::assist {

namespace {

using scene::EntityId;

constexpr usize kMaxObjects = 2000; // get_scene's default limit, to keep answers a model can read
constexpr usize kMaxAssets = 1000;

Json object(std::initializer_list<std::pair<const std::string, Json>> props, std::vector<std::string> required = {}) {
    Json properties = Json::object();
    for (const auto& [key, schema] : props) properties[key] = schema;
    Json o = {{"type", "object"}, {"properties", properties}, {"additionalProperties", false}};
    if (!required.empty()) o["required"] = required;
    return o;
}

Json noArguments() { return {{"type", "object"}, {"properties", Json::object()}, {"additionalProperties", false}}; }

std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Components an agent may see: every registered one except the editor-managed hidden ones (EntityInfo stays).
bool visible(const reflect::TypeInfo& t) { return !t.attributes.flag("Hidden") || t.name == "EntityInfo"; }

std::vector<std::string> componentNames(const scene::Scene& s, EntityId e) {
    std::vector<std::string> out;
    for (const reflect::TypeInfo* t : reflect::registry().components())
        if (visible(*t) && t->name != "EntityInfo" && t->name != "Transform" && t->component->has(s.world(), e))
            out.emplace_back(t->name);
    return out;
}

// Checks the arguments against the keys a tool takes, so a typo is an error the agent sees.
std::string checkKeys(const Json& args, std::initializer_list<const char*> keys) {
    if (!args.is_object()) return "arguments must be an object";
    for (const auto& [key, _] : args.items())
        if (std::ranges::none_of(keys, [&](const char* k) { return key == k; })) {
            std::string list;
            for (const char* k : keys) list += (list.empty() ? "" : ", ") + std::string(k);
            return "unknown argument '" + key + "'" + (list.empty() ? " (this tool takes none)" : " (arguments: " + list + ")");
        }
    return "";
}

EntityId entityArg(const ToolContext& ctx, const Json& v, std::string& error) {
    const std::optional<Guid> g = v.is_string() ? Guid::parse(v.get<std::string>()) : std::nullopt;
    const EntityId e = g ? ctx.scene->find(*g) : scene::kNoEntity;
    if (!ctx.scene->exists(e)) {
        error = "no object with Guid " + v.dump() + " (get_scene lists them)";
        return scene::kNoEntity;
    }
    return e;
}

Json sceneTree(const scene::Scene& s, EntityId e, int depth, usize& budget, bool& truncated) {
    Json o = {{"guid", s.guid(e).toString()}, {"name", s.name(e)}, {"components", componentNames(s, e)}};
    if (!s.info(e).active) o["active"] = false;
    if (const auto* link = s.get<scene::PrefabLink>(e); link && !link->prefab.empty()) o["prefab"] = link->prefab;
    const auto& children = s.children(e);
    if (children.empty()) return o;
    if (depth == 0) {
        o["childCount"] = children.size();
        return o;
    }
    Json list = Json::array();
    for (const EntityId c : children) {
        if (budget == 0) {
            truncated = true;
            break;
        }
        --budget;
        list.push_back(sceneTree(s, c, depth - 1, budget, truncated));
    }
    o["children"] = std::move(list);
    return o;
}

ToolResult getProject(const Json& args, const ToolContext& ctx) {
    if (std::string e = checkKeys(args, {}); !e.empty()) return {{}, e};
    if (!ctx.project) return {{}, "no project is open"};
    const assets::Project& p = *ctx.project;
    Json counts = Json::object();
    std::set<std::string> languages;
    if (ctx.assets)
        for (const assets::AssetInfo* a : ctx.assets->all()) {
            if (a->type == assets::AssetType::Folder) continue;
            counts[lower(assets::toString(a->type))] = counts.value(lower(assets::toString(a->type)), 0) + 1;
            if (a->extension == "lua" || a->extension == "luau") languages.insert("lua");
            if (a->extension == "cs") languages.insert("csharp");
            if (a->extension == "cpp" || a->extension == "h" || a->extension == "hpp") languages.insert("cpp");
        }
    Json layers = Json::object();
    for (usize i = 0; i < p.layerNames.size(); ++i)
        if (!p.layerNames[i].empty()) layers[std::to_string(i)] = p.layerNames[i];
    return {{{"name", p.name},
             {"root", p.root.generic_string()},
             {"startScene", p.startScene},
             {"openScene", {{"path", ctx.scenePath}, {"name", ctx.scene ? ctx.scene->name() : ""}, {"unsaved", ctx.sceneDirty}}},
             {"assets", counts},
             {"scriptLanguages", std::vector<std::string>(languages.begin(), languages.end())},
             {"gravity2D", Json::array({p.gravity.x, p.gravity.y})},
             {"layers", layers},
             {"targets", p.targets}},
            ""};
}

ToolResult getScene(const Json& args, const ToolContext& ctx) {
    if (std::string e = checkKeys(args, {"root", "depth", "limit"}); !e.empty()) return {{}, e};
    if (!ctx.scene) return {{}, "no scene is open"};
    const scene::Scene& s = *ctx.scene;
    int depth = -1;
    if (args.contains("depth")) {
        if (!args["depth"].is_number_integer() || args["depth"].get<int>() < 0) return {{}, "depth must be a whole number >= 0"};
        depth = args["depth"].get<int>();
    }
    usize budget = kMaxObjects;
    if (args.contains("limit")) {
        if (!args["limit"].is_number_integer() || args["limit"].get<int>() < 1) return {{}, "limit must be a whole number >= 1"};
        budget = args["limit"].get<usize>();
    }
    std::vector<EntityId> roots = s.roots();
    if (args.contains("root")) {
        std::string error;
        const EntityId r = entityArg(ctx, args["root"], error);
        if (r == scene::kNoEntity) return {{}, error};
        roots = {r};
    }
    bool truncated = false;
    Json list = Json::array();
    for (const EntityId r : roots) {
        if (budget == 0) {
            truncated = true;
            break;
        }
        --budget;
        list.push_back(sceneTree(s, r, depth, budget, truncated));
    }
    Json out = {{"scene", s.name()}, {"path", ctx.scenePath}, {"objectCount", s.size()}, {"objects", list}};
    if (truncated) out["truncated"] = "more objects than the limit: ask for a subtree with \"root\" or raise \"limit\"";
    return {out, ""};
}

ToolResult getEntity(const Json& args, const ToolContext& ctx) {
    if (std::string e = checkKeys(args, {"target"}); !e.empty()) return {{}, e};
    if (!ctx.scene) return {{}, "no scene is open"};
    if (!args.contains("target")) return {{}, "needs \"target\": an object's Guid"};
    std::string error;
    const scene::Scene& s = *ctx.scene;
    const EntityId e = entityArg(ctx, args["target"], error);
    if (e == scene::kNoEntity) return {{}, error};
    Json components = Json::object();
    for (const reflect::TypeInfo* t : reflect::registry().components())
        if (visible(*t) && t->component->has(s.world(), e))
            components[std::string(t->name)] =
                componentToJson(*t, t->component->get(const_cast<ecs::World&>(s.world()), e), s);
    Json children = Json::array();
    for (const EntityId c : s.children(e)) children.push_back({{"guid", s.guid(c).toString()}, {"name", s.name(c)}});
    const EntityId parent = s.parent(e);
    Json out = {{"guid", s.guid(e).toString()},
                {"name", s.name(e)},
                {"parent", parent != scene::kNoEntity ? Json(s.guid(parent).toString()) : Json(nullptr)},
                {"children", children},
                {"components", components}};
    if (const auto* link = s.get<scene::PrefabLink>(e); link && !link->prefab.empty()) out["prefab"] = link->prefab;
    return {out, ""};
}

ToolResult getSelection(const Json& args, const ToolContext& ctx) {
    if (std::string e = checkKeys(args, {}); !e.empty()) return {{}, e};
    Json list = Json::array();
    if (ctx.scene)
        for (const EntityId e : ctx.selection)
            if (ctx.scene->exists(e)) list.push_back({{"guid", ctx.scene->guid(e).toString()}, {"name", ctx.scene->name(e)}});
    return {{{"selection", list}}, ""};
}

ToolResult listAssets(const Json& args, const ToolContext& ctx) {
    if (std::string e = checkKeys(args, {"folder", "type", "limit"}); !e.empty()) return {{}, e};
    if (!ctx.assets) return {{}, "no project is open"};
    std::string folder = args.value("folder", std::string());
    while (!folder.empty() && folder.back() == '/') folder.pop_back();
    const std::string type = lower(args.value("type", std::string()));
    usize limit = kMaxAssets;
    if (args.contains("limit")) {
        if (!args["limit"].is_number_integer() || args["limit"].get<int>() < 1) return {{}, "limit must be a whole number >= 1"};
        limit = args["limit"].get<usize>();
    }
    Json list = Json::array();
    bool truncated = false;
    for (const assets::AssetInfo* a : ctx.assets->all()) {
        if (a->type == assets::AssetType::Folder) continue;
        if (!folder.empty() && !a->path.starts_with(folder + "/")) continue;
        if (!type.empty() && lower(assets::toString(a->type)) != type) continue;
        if (list.size() == limit) {
            truncated = true;
            break;
        }
        list.push_back({{"path", a->path}, {"type", lower(assets::toString(a->type))}, {"guid", a->guid.toString()}});
    }
    Json out = {{"assets", list}};
    if (truncated) out["truncated"] = "more assets than the limit: narrow it with \"folder\" or \"type\"";
    return {out, ""};
}

// "audio.play(path: string, volume: float = 1.0f, pitch: float = 1.0f) -> void"
std::string signature(const Json& f) {
    const Json& attrs = f.value("attributes", Json::object());
    std::string name = attrs.value("Group", std::string());
    name += (name.empty() ? "" : ".") + attrs.value("Name", f.value("name", std::string()));
    std::string params;
    for (const Json& p : f.value("params", Json::array())) {
        params += (params.empty() ? "" : ", ") + p.value("name", std::string()) + ": " +
                  p["type"].value("kind", std::string("?"));
        if (p.contains("default") && p["default"].is_string()) params += " = " + p["default"].get<std::string>();
    }
    return std::format("{}({}) -> {}", name, params, f["returns"].value("kind", std::string("void")));
}

ToolResult getApi(const Json& args, const ToolContext& ctx) {
    if (std::string e = checkKeys(args, {"section", "query"}); !e.empty()) return {{}, e};
    const std::string section = args.value("section", std::string("components"));
    const std::string query = lower(args.value("query", std::string()));
    auto matches = [&](std::string_view text) { return query.empty() || lower(std::string(text)).find(query) != std::string::npos; };
    if (section == "components") {
        Json list = Json::array();
        for (const reflect::TypeInfo* t : reflect::registry().components()) {
            if (!visible(*t) || !matches(t->name)) continue;
            Json c = {{"name", t->name}, {"displayName", t->displayName}, {"fields", schemaOf(*t)["properties"]}};
            if (const std::string_view cat = t->attributes.text("Category"); !cat.empty()) c["category"] = std::string(cat);
            list.push_back(std::move(c));
        }
        return {{{"components", list}}, ""};
    }
    if (section == "kinds") return {{{"kinds", createKinds()}}, ""};
    if (section == "functions") {
        std::ifstream in(ctx.manifest, std::ios::binary);
        if (!in) return {{}, "the project manifest isn't written yet (Library/ayana-manifest.json): open the project in the editor"};
        const Json manifest = Json::parse(in, nullptr, false);
        if (manifest.is_discarded()) return {{}, "the project manifest can't be read"};
        Json list = Json::array();
        for (const Json& f : manifest.value("functions", Json::array())) {
            const std::string sig = signature(f);
            if (!matches(sig) && !matches(f.value("doc", std::string()))) continue;
            list.push_back({{"signature", sig}, {"doc", f.value("doc", std::string())}});
        }
        return {{{"functions", list}, {"note", "the script API (Lua, C#, C++ share it); see get_project's scriptLanguages"}}, ""};
    }
    return {{}, "section must be components, kinds or functions"};
}

std::vector<Tool> makeTools() {
    const Json guid = {{"type", "string"}, {"description", "an object's Guid (32 hex digits), from get_scene"}};
    const Json ref = {{"type", "string"}, {"description", "an object's Guid, or \"$name\" for one an earlier operation created with \"as\""}};
    std::vector<std::string> ops = {"create", "instantiate", "delete", "rename", "reparent", "set", "remove_component"};
    Json operation = {
        {"type", "object"},
        {"required", {"op"}},
        {"properties",
         {{"op", {{"type", "string"}, {"enum", ops}}},
          {"kind", {{"type", "string"}, {"enum", createKinds()}, {"description", "create: what to make (the Create menu's kinds)"}}},
          {"prefab", {{"type", "string"}, {"description", "instantiate: the prefab's asset path (\"Prefabs/Coin.prefab\")"}}},
          {"name", {{"type", "string"}, {"description", "create / instantiate: the object's name; rename: the new name"}}},
          {"as", {{"type", "string"}, {"description", "create / instantiate: a name later operations use as \"$name\""}}},
          {"target", ref},
          {"parent", {{"type", {"string", "null"}}, {"description", "an object reference; null = the scene root"}}},
          {"position", {{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", 3}, {"maxItems", 3},
                        {"description", "create / instantiate: world position [x, y, z]; default: in front of the editor camera"}}},
          {"component", {{"type", "string"}, {"description", "set / remove_component: a component name from get_api"}}},
          {"fields", {{"type", "object"}, {"description", "set: field values by name (get_api lists them); a missing component is added"}}}}},
        {"additionalProperties", false}};

    std::vector<Tool> list;
    list.push_back({"get_project", "Project",
                    "The open project: name, folders, start and open scene (and whether it has unsaved changes), asset "
                    "counts by type, script languages in use, 2D gravity and collision layers.",
                    noArguments(), Tool::Kind::Read});
    list.push_back({"get_scene", "Scene hierarchy",
                    "The open scene's objects as a tree: Guid, name, components (besides Transform), prefab, children. Use "
                    "the Guids in get_entity and propose.",
                    object({{"root", guid},
                            {"depth", {{"type", "integer"}, {"minimum", 0}, {"description", "levels below the roots; default: all"}}},
                            {"limit", {{"type", "integer"}, {"minimum", 1}, {"description", "most objects returned (default 2000)"}}}}),
                    Tool::Kind::Read});
    list.push_back({"get_entity", "Object",
                    "One object: name, parent, children, prefab, and every component with its field values (Transform and "
                    "EntityInfo included).",
                    object({{"target", guid}}, {"target"}), Tool::Kind::Read});
    list.push_back({"get_selection", "Selection", "The objects selected in the editor (the primary one last).", noArguments(),
                    Tool::Kind::Read});
    list.push_back({"list_assets", "Assets",
                    "Files in the project's Assets folder: path, type, Guid.",
                    object({{"folder", {{"type", "string"}, {"description", "only under this folder (\"Prefabs\")"}}},
                            {"type", {{"type", "string"},
                                      {"enum", {"texture", "model", "script", "audio", "scene", "prefab", "shader", "font", "ui", "file"}}}},
                            {"limit", {{"type", "integer"}, {"minimum", 1}, {"description", "most assets returned (default 1000)"}}}}),
                    Tool::Kind::Read});
    list.push_back({"get_api", "Engine API",
                    "What can be built: \"components\" (each component's fields, with types, limits and descriptions), "
                    "\"kinds\" (what propose's create makes), or \"functions\" (the script API shared by Lua, C# and C++).",
                    object({{"section", {{"type", "string"}, {"enum", {"components", "kinds", "functions"}}, {"description", "default: components"}}},
                            {"query", {{"type", "string"}, {"description", "only entries containing this text"}}}}),
                    Tool::Kind::Read});
    list.push_back({"propose", "Propose a change",
                    "Proposes changes to the open scene as one batch. The user sees a card in Ayana's Assist panel and "
                    "accepts or rejects it; nothing changes before that. Accepted changes are one undo step. The whole batch "
                    "is checked first: a wrong object, component, field or value is returned as an error to fix. Waits for "
                    "the user's answer: accepted (with the Guids of objects created with \"as\"), rejected, or still pending.",
                    object({{"title", {{"type", "string"}, {"description", "a short name for the change (\"Add a coin row\")"}}},
                            {"operations", {{"type", "array"}, {"minItems", 1}, {"items", operation}}}},
                           {"operations"}),
                    Tool::Kind::Propose});
    return list;
}

} // namespace

const std::vector<Tool>& tools() {
    static const std::vector<Tool> list = makeTools();
    return list;
}

const Tool* findTool(std::string_view name) {
    for (const Tool& t : tools())
        if (t.name == name) return &t;
    return nullptr;
}

ToolResult runReadTool(const Tool& tool, const Json& arguments, const ToolContext& ctx) {
    const Json args = arguments.is_null() ? Json::object() : arguments;
    if (tool.name == "get_project") return getProject(args, ctx);
    if (tool.name == "get_scene") return getScene(args, ctx);
    if (tool.name == "get_entity") return getEntity(args, ctx);
    if (tool.name == "get_selection") return getSelection(args, ctx);
    if (tool.name == "list_assets") return listAssets(args, ctx);
    if (tool.name == "get_api") return getApi(args, ctx);
    return {{}, tool.name + " isn't a read tool"};
}

} // namespace ayana::editor::assist
