#include "Extensions.h"

#include "../panels/InspectorFields.h"
#include "../panels/SceneGeometry.h"
#include "EditorCommands.h"
#include "EditorContext.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/scripting/LuaHost.h>
#include <ayana/scripting/ScriptProperties.h>
#include <ayana/scripting/ScriptSystem.h>

#include <imgui_internal.h>

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <system_error>

namespace ayana::editor {

namespace fs = std::filesystem;
namespace lua = scripting::lua;

Extensions::Extension::Extension() = default;
Extensions::Extension::~Extension() = default;

namespace {

using Extension = Extensions::Extension;

constexpr usize kMemory = usize{128} << 20;
constexpr usize kMaxPanels = 32;

Extension& self(lua_State* L) { return *static_cast<Extension*>(lua_tolightuserdata(L, lua_upvalueindex(1))); }

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string textOf(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}

fs::path pathOf(std::string_view s) { return fs::path(std::u8string(s.begin(), s.end())); }

// --- Reading what a file hands to editor.panel{...} and its like --------------------------------------------------------

std::string text(lua_State* L, const char* what, const char* key, bool needed = false) {
    std::string out;
    lua_getfield(L, 1, key);
    if (lua_type(L, -1) == LUA_TSTRING) out = lua_tostring(L, -1);
    else if (!lua_isnil(L, -1)) luaL_error(L, "%s: %s has to be text", what, key);
    if (needed && out.empty()) luaL_error(L, "%s needs %s", what, key);
    lua_pop(L, 1);
    return out;
}

Extensions::Function function(lua_State* L, const char* what, const char* key, bool needed = false) {
    Extensions::Function f;
    lua_getfield(L, 1, key);
    if (lua_isfunction(L, -1)) f.ref = lua_ref(L, -1);
    else if (needed || !lua_isnil(L, -1)) luaL_error(L, "%s: %s has to be a function", what, key);
    lua_pop(L, 1);
    return f;
}

const char* icon(lua_State* L, const char* what, const char* usual) {
    const std::string name = text(L, what, "icon");
    if (name.empty()) return usual;
    const char* glyph = inspector::iconByName(name);
    if (!glyph) luaL_error(L, "%s: there's no icon '%s'", what, name.c_str());
    return glyph;
}

// `keys`: those it takes, so that a typing mistake is an error.
Extension& starting(lua_State* L, const char* what, std::initializer_list<std::string_view> keys) {
    Extension& x = self(L);
    if (!x.loading) luaL_error(L, "%s: only while the file is read, not in a function that's called later", what);
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushnil(L);
    while (lua_next(L, 1)) {
        const std::string key = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "a value without a name";
        if (std::ranges::find(keys, key) == keys.end()) luaL_error(L, "%s doesn't take %s", what, key.c_str());
        lua_pop(L, 1);
    }
    return x;
}

// A name for a panel or tool that layouts can keep: letters and digits.
std::string idFor(const Extension& x, std::string_view title) {
    std::string out = "Ext." + (x.id.empty() ? std::string("project") : x.id) + ".";
    for (const char c : title)
        if (std::isalnum(static_cast<unsigned char>(c))) out += c;
        else if (static_cast<unsigned char>(c) >= 0x80) out += std::format("{:02x}", static_cast<unsigned char>(c));
    return out;
}

int editorPanel(lua_State* L) {
    constexpr const char* what = "editor.panel";
    Extension& x = starting(L, what, {"title", "icon", "draw"});
    Extensions::PanelInfo p;
    p.title = text(L, what, "title", true);
    p.icon = icon(L, what, icons::kPackage);
    p.id = idFor(x, p.title);
    if (x.panels.size() >= kMaxPanels || std::ranges::find(x.panels, p.id, &Extensions::PanelInfo::id) != x.panels.end())
        luaL_error(L, "%s: there's a panel '%s' already", what, p.title.c_str());
    p.draw = function(L, what, "draw", true);
    x.panels.push_back(std::move(p));
    return 0;
}

int editorMenu(lua_State* L) {
    constexpr const char* what = "editor.menu";
    Extension& x = starting(L, what, {"path", "keys", "run", "enabled"});
    Extensions::MenuEntry e;
    e.path = text(L, what, "path", true);
    if (e.path.find('/') == std::string::npos) e.path = "Tools/" + e.path;
    if (e.path.front() == '/' || e.path.back() == '/' || e.path.find("//") != std::string::npos) luaL_error(L, "%s: '%s' has an empty part", what, e.path.c_str());
    e.keys = text(L, what, "keys");
    e.run = function(L, what, "run", true);
    e.enabled = function(L, what, "enabled");
    x.menus.push_back(std::move(e));
    return 0;
}

int editorInspector(lua_State* L) {
    constexpr const char* what = "editor.inspector";
    Extension& x = starting(L, what, {"title", "icon", "component", "script", "draw"});
    Extensions::Section s;
    s.title = text(L, what, "title", true);
    s.icon = icon(L, what, icons::kPackage);
    s.component = text(L, what, "component");
    s.script = text(L, what, "script");
    if (s.component.empty() == s.script.empty()) luaL_error(L, "%s needs component or script: which objects it's for", what);
    if (!s.component.empty() && !reflect::registry().find(s.component)) luaL_error(L, "%s: there's no component '%s'", what, s.component.c_str());
    s.draw = function(L, what, "draw", true);
    x.sections.push_back(std::move(s));
    return 0;
}

int editorImporter(lua_State* L) {
    constexpr const char* what = "editor.importer";
    Extension& x = starting(L, what, {"files", "run"});
    Extensions::Importer i;
    lua_getfield(L, 1, "files");
    if (!lua_istable(L, -1)) luaL_error(L, "%s: files has to be a list, such as {\"csv\"}", what);
    for (int k = 1, n = lua_objlen(L, -1); k <= n; ++k) {
        lua_rawgeti(L, -1, k);
        std::string ending = lower(luaL_checkstring(L, -1));
        if (ending.starts_with('.')) ending.erase(0, 1);
        if (!ending.empty()) i.files.push_back(std::move(ending));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    if (i.files.empty()) luaL_error(L, "%s needs files: the extensions it reads", what);
    i.run = function(L, what, "run", true);
    x.importers.push_back(std::move(i));
    return 0;
}

int editorTool(lua_State* L) {
    constexpr const char* what = "editor.tool";
    Extension& x = starting(L, what, {"name", "help", "icon", "press", "drag", "release", "draw"});
    Extensions::Tool t;
    t.name = text(L, what, "name", true);
    t.help = text(L, what, "help");
    t.icon = icon(L, what, icons::kPackage);
    t.id = idFor(x, t.name);
    if (std::ranges::find(x.tools, t.id, &Extensions::Tool::id) != x.tools.end()) luaL_error(L, "%s: there's a tool '%s' already", what, t.name.c_str());
    t.press = function(L, what, "press", true);
    t.drag = function(L, what, "drag");
    t.release = function(L, what, "release");
    t.draw = function(L, what, "draw");
    x.tools.push_back(std::move(t));
    return 0;
}

// --- What they do in the editor -------------------------------------------------------------------------------------------

int editorSelection(lua_State* L) {
    const std::vector<scene::EntityId> list = self(L).ctx->selectedEntities();
    lua_createtable(L, static_cast<int>(list.size()), 0);
    for (usize i = 0; i < list.size(); ++i) {
        lua::pushEntity(L, list[i]);
        lua_rawseti(L, -2, static_cast<int>(i) + 1);
    }
    return 1;
}

int editorSelect(lua_State* L) {
    std::vector<scene::EntityId> list;
    if (lua_istable(L, 1)) {
        for (int k = 1, n = lua_objlen(L, 1); k <= n; ++k) {
            lua_rawgeti(L, 1, k);
            list.push_back(lua::checkEntity(L, -1));
            lua_pop(L, 1);
        }
    } else if (!lua_isnoneornil(L, 1)) {
        list.push_back(lua::checkEntity(L, 1));
    }
    EditorContext& ctx = *self(L).ctx;
    ctx.selectOnly(list.empty() ? scene::kNoEntity : list.back());
    if (list.size() > 1) ctx.selection = std::move(list);
    ctx.selectedAsset.clear();
    return 0;
}

// It changes the project: only when something calls it, never because its file was read.
void mayChange(lua_State* L, const char* what) {
    if (self(L).loading) luaL_error(L, "%s: only in a function that's called later, not while the file is read", what);
    if (self(L).ctx->playing) luaL_error(L, "%s: not while the game runs", what);
}

int editorCreate(lua_State* L) {
    using Create = EditorCommands::Create;
    static constexpr std::pair<std::string_view, Create> kKinds[] = {
        {"Empty", Create::Empty},     {"Cube", Create::Cube},     {"Sphere", Create::Sphere},         {"Plane", Create::Plane},         {"Capsule", Create::Capsule},
        {"Cylinder", Create::Cylinder}, {"Cone", Create::Cone},   {"Sprite", Create::Sprite},         {"Camera", Create::Camera},       {"PointLight", Create::PointLight},
        {"SpotLight", Create::SpotLight}, {"DirectionalLight", Create::DirectionalLight}, {"AudioSource", Create::AudioSource}};
    mayChange(L, "editor.create");
    const std::string what = luaL_checkstring(L, 1);
    std::optional<math::vec3> at;
    if (!lua_isnoneornil(L, 2)) at = lua::checkVec(L, 2);
    EditorContext& ctx = *self(L).ctx;
    self(L).acted = true;
    scene::EntityId made = scene::kNoEntity;
    if (const auto it = std::ranges::find(kKinds, what, &std::pair<std::string_view, Create>::first); it != std::end(kKinds)) {
        made = ctx.commands->create(it->second, scene::kNoEntity, at);
    } else if (const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(what) : nullptr) {
        switch (a->type) {
        case assets::AssetType::Prefab: made = ctx.commands->instantiatePrefab(what, scene::kNoEntity, at); break;
        case assets::AssetType::Model: made = ctx.commands->createModel(what, scene::kNoEntity, at); break;
        case assets::AssetType::Texture: made = ctx.commands->createSprite(what, scene::kNoEntity, at); break;
        case assets::AssetType::Audio: made = ctx.commands->createAudioSource(what, scene::kNoEntity, at); break;
        default: luaL_error(L, "editor.create: %s isn't a prefab, a model, a picture or a sound", what.c_str());
        }
    } else {
        luaL_error(L, "editor.create: '%s' is neither a kind of object nor one of the project's assets", what.c_str());
    }
    lua::pushEntity(L, made);
    return 1;
}

// Everything the function does is one undo step with this name.
int editorStep(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    struct Step { // ended also when the function raises an error
        EditorCommands& c;
        ~Step() { c.endStep(); }
    };
    Extension& x = self(L);
    x.ctx->commands->beginStep(name);
    const Step step{*x.ctx->commands};
    lua_pushvalue(L, 2);
    lua_call(L, 0, 0);
    return 0;
}

int editorPlaying(lua_State* L) {
    lua_pushboolean(L, self(L).ctx->playing);
    return 1;
}

int editorAssets(lua_State* L) {
    const assets::AssetDatabase* db = self(L).ctx->assets;
    const std::string kind = luaL_optstring(L, 1, "");
    const assets::AssetType type = inspector::assetTypeByName(kind);
    if (!kind.empty() && type == assets::AssetType::Unknown) luaL_error(L, "editor.assets: there's no kind of asset '%s'", kind.c_str());
    lua_newtable(L);
    int n = 0;
    if (db)
        for (const assets::AssetInfo* a : db->all()) {
            if (a->type == assets::AssetType::Folder || (!kind.empty() && a->type != type)) continue;
            lua_pushlstring(L, a->path.data(), a->path.size());
            lua_rawseti(L, -2, ++n);
        }
    return 1;
}

// Inside Assets, and nowhere else: a path from Lua is checked, not trusted.
bool plainPath(std::string_view path) {
    if (path.empty() || path.size() > 400 || path.find_first_of("\\:*?\"<>|") != std::string_view::npos || path.starts_with('/')) return false;
    for (usize from = 0; from <= path.size();) {
        const usize to = std::min(path.find('/', from), path.size());
        const std::string_view part = path.substr(from, to - from);
        if (part.empty() || part.starts_with('.') || part.ends_with('.') || part.ends_with(' ')) return false;
        if (std::ranges::any_of(part, [](char c) { return static_cast<unsigned char>(c) < 0x20; })) return false;
        from = to + 1;
    }
    return true;
}

// A link in the project could lead out of it.
bool within(const fs::path& folder, const fs::path& file) {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(folder, ec), real = fs::weakly_canonical(file, ec);
    if (ec) return false;
    const auto [end, _] = std::mismatch(root.begin(), root.end(), real.begin(), real.end());
    return end == root.end();
}

std::string writeFile(const fs::path& file, const std::string& content) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    return out ? std::string() : textOf(file.filename()) + " couldn't be written";
}

int editorWrite(lua_State* L) {
    mayChange(L, "editor.write");
    const std::string path = luaL_checkstring(L, 1);
    usize size = 0;
    const char* data = luaL_checklstring(L, 2, &size);
    EditorContext& ctx = *self(L).ctx;
    if (!ctx.assets || !ctx.assets->isOpen()) luaL_error(L, "editor.write: no project is open");
    if (!plainPath(path) || path.starts_with("Packages/")) luaL_error(L, "editor.write: '%s' isn't a path in the project's Assets", path.c_str());
    const fs::path file = ctx.assets->root() / pathOf(path);
    if (!within(ctx.assets->root(), file)) luaL_error(L, "editor.write: '%s' leads out of the project", path.c_str());
    const std::optional<std::string> before = readTextFile(file);
    std::string content(data, size);
    if (before == content) return 0;
    ctx.commands->beginStep("Write " + textOf(file.filename()));
    const std::string error = writeFile(file, content);
    if (error.empty()) ctx.commands->recordWrite(file, before, std::move(content));
    ctx.commands->endStep();
    if (!error.empty()) luaL_error(L, "editor.write: %s", error.c_str());
    return 0; // the asset database finds it by itself
}

// --- The properties of an object's scripts, which only run in the game -----------------------------------------------------

scene::ScriptEntry* scriptOn(lua_State* L, scene::EntityId e, const std::string& script) {
    scene::Scripts* list = self(L).ctx->scene->get<scene::Scripts>(e);
    if (list)
        for (scene::ScriptEntry& s : list->entries)
            if (s.path == script || s.className == script) return &s;
    luaL_error(L, "the object doesn't have the script '%s'", script.c_str());
}

std::vector<scripting::PropertyDecl> declared(lua_State* L, const scene::ScriptEntry& s) {
    const EditorContext& ctx = *self(L).ctx;
    if (s.path.empty() || !ctx.assets || !ctx.assets->isOpen()) return {};
    return scripting::parseScriptProperties(readTextFile(ctx.assets->absolutePath(s.path)).value_or(std::string()));
}

void pushProperty(lua_State* L, const scene::ScriptProperty& p) {
    switch (p.type) {
    case scene::ScriptValueType::Number: lua_pushnumber(L, p.number); break;
    case scene::ScriptValueType::Bool: lua_pushboolean(L, p.flag); break;
    case scene::ScriptValueType::String: lua_pushlstring(L, p.text.data(), p.text.size()); break;
    case scene::ScriptValueType::Vector: lua::pushVec(L, p.vector); break;
    default: lua_pushnil(L); break;
    }
}

// The declaration, or an error that says what there is.
scene::ScriptProperty declaration(lua_State* L, const scene::ScriptEntry& s, const std::string& name) {
    for (const scripting::PropertyDecl& d : declared(L, s))
        if (d.name == name) return d;
    if (const scene::ScriptProperty* own = s.findProperty(name)) return *own; // C#: known once it has been set
    luaL_error(L, "%s has no property '%s'", (s.path.empty() ? s.className : s.path).c_str(), name.c_str());
}

int editorProperty(lua_State* L) {
    const scene::EntityId e = lua::checkEntity(L, 1);
    const scene::ScriptEntry& s = *scriptOn(L, e, luaL_checkstring(L, 2));
    const std::string name = luaL_checkstring(L, 3);
    const scene::ScriptProperty* own = s.findProperty(name);
    pushProperty(L, own ? *own : declaration(L, s, name));
    return 1;
}

int editorSetProperty(lua_State* L) {
    mayChange(L, "editor.set_property");
    const scene::EntityId e = lua::checkEntity(L, 1);
    scene::ScriptEntry& s = *scriptOn(L, e, luaL_checkstring(L, 2));
    const std::string name = luaL_checkstring(L, 3);
    const scene::ScriptProperty usual = declaration(L, s, name);
    scene::ScriptProperty p = usual;
    switch (p.type) {
    case scene::ScriptValueType::Number: p.number = luaL_checknumber(L, 4); break;
    case scene::ScriptValueType::Bool: p.flag = luaL_checkboolean(L, 4) != 0; break;
    case scene::ScriptValueType::String: p.text = luaL_checkstring(L, 4); break;
    case scene::ScriptValueType::Vector: p.vector = lua::checkVec(L, 4); break;
    default: luaL_error(L, "'%s' can't be set from here", name.c_str());
    }
    self(L).acted = true;
    std::erase_if(s.properties, [&](const scene::ScriptProperty& o) { return o.name == name; });
    if (s.path.empty() || !(p == usual)) s.properties.push_back(std::move(p)); // as the Inspector: only what differs is kept
    return 0;
}

// --- ui: the controls of a panel or a section -------------------------------------------------------------------------------

Extension& drawing(lua_State* L) {
    Extension& x = self(L);
    if (!x.drawing) luaL_error(L, "ui: only inside a draw function");
    return x;
}

// An ImGui id of its own for each control, also when two have the same label.
struct Id {
    Id(Extension& x, std::string_view label) { ImGui::PushID(std::format("{}#{}", label, x.labels[std::string(label)]++).c_str()); }
    ~Id() { ImGui::PopID(); }
    Id(const Id&) = delete;
    Id& operator=(const Id&) = delete;
};

// For the editor's checks, which press things by name.
void named(const Extension& x, std::string_view label) { ui::debugRect(std::format("ext.{}.{}", x.id.empty() ? "project" : x.id, label)); }

double option(lua_State* L, int table, const char* key, double usual) {
    if (!lua_istable(L, table)) return usual;
    lua_getfield(L, table, key);
    const double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : usual;
    lua_pop(L, 1);
    return v;
}
std::string optionText(lua_State* L, int table, const char* key) {
    if (!lua_istable(L, table)) return {};
    lua_getfield(L, table, key);
    std::string v = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
    lua_pop(L, 1);
    return v;
}
bool optionFlag(lua_State* L, int table, const char* key) {
    if (!lua_istable(L, table)) return false;
    lua_getfield(L, table, key);
    const bool v = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return v;
}

void wrapped(const std::string& s, ImFont* font, ImU32 color) {
    ImGui::PushFont(font, metrics().fontUi);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(s.data(), s.data() + s.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

int uiText(lua_State* L) {
    drawing(L);
    usize n = 0;
    const char* s = luaL_tolstring(L, 1, &n);
    wrapped({s, n}, fonts().regular, colors().textPrimary.u32());
    return 0;
}
int uiNote(lua_State* L) {
    drawing(L);
    usize n = 0;
    const char* s = luaL_tolstring(L, 1, &n);
    wrapped({s, n}, fonts().regular, colors().textMuted.u32());
    return 0;
}
int uiHeading(lua_State* L) {
    drawing(L);
    const std::string s = luaL_checkstring(L, 1);
    ImGui::Dummy({0.0f, 4.0f});
    wrapped(s, fonts().semibold, colors().textPrimary.u32());
    return 0;
}
int uiSpace(lua_State* L) {
    drawing(L);
    ImGui::Dummy({0.0f, 6.0f});
    return 0;
}
int uiSeparator(lua_State* L) {
    drawing(L);
    ImGui::Dummy({0.0f, 2.0f});
    inspector::sectionDivider();
    ImGui::Dummy({0.0f, 2.0f});
    return 0;
}

// The next `n` buttons share a line.
int uiRow(lua_State* L) {
    Extension& x = drawing(L);
    const int n = std::clamp(luaL_checkinteger(L, 1), 1, 8);
    x.rowLeft = n;
    x.rowWidth = (ImGui::GetContentRegionAvail().x - 6.0f * static_cast<float>(n - 1)) / static_cast<float>(n);
    return 0;
}

int uiButton(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1), tip = optionText(L, 2, "tip"), name = optionText(L, 2, "icon");
    const char* glyph = name.empty() ? nullptr : inspector::iconByName(name);
    if (!name.empty() && !glyph) luaL_error(L, "ui.button: there's no icon '%s'", name.c_str());
    const bool off = optionFlag(L, 2, "disabled");
    const float width = x.rowLeft > 0 ? x.rowWidth : ImGui::GetContentRegionAvail().x;
    bool pressed = false;
    {
        const Id id(x, label);
        pressed = ui::secondaryButton("##button", glyph, label, {width, metrics().inputHeight}, off) && !off;
        named(x, label);
        if (!tip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !ui::anyPopupOpen()) ui::helpTooltip(tip);
    }
    if (x.rowLeft > 1) ImGui::SameLine(0.0f, 6.0f);
    if (x.rowLeft > 0) --x.rowLeft;
    x.acted |= pressed;
    lua_pushboolean(L, pressed);
    return 1;
}

// Those with a value give it back, and whether it was changed.
int uiToggle(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1);
    bool v = lua_toboolean(L, 2) != 0;
    const std::string tip = optionText(L, 3, "tip");
    const Id id(x, label);
    inspector::propertyLabel(label.c_str(), tip);
    const bool changed = ui::checkboxField("##toggle", v);
    named(x, label);
    x.acted |= changed;
    lua_pushboolean(L, v);
    lua_pushboolean(L, changed);
    return 2;
}

int uiNumber(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1), tip = optionText(L, 3, "tip");
    auto v = static_cast<float>(luaL_checknumber(L, 2));
    const double lo = option(L, 3, "min", -1.0e6), hi = option(L, 3, "max", 1.0e6), step = option(L, 3, "step", 0.0);
    if (!(lo < hi)) luaL_error(L, "ui.number: min has to be less than max");
    const bool whole = step >= 1.0 && step == std::floor(step);
    const Id id(x, label);
    inspector::propertyLabel(label.c_str(), tip);
    const float speed = step > 0.0 ? static_cast<float>(step) : 0.05f;
    const bool changed = inspector::numberField(v, speed, lo, hi, step, whole ? "%.0f" : "%.2f", ImGui::GetContentRegionAvail().x);
    named(x, label);
    x.acted |= changed;
    lua_pushnumber(L, changed ? std::clamp(static_cast<double>(v), lo, hi) : luaL_checknumber(L, 2)); // unchanged: every digit of it
    lua_pushboolean(L, changed);
    return 2;
}

int uiField(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1), tip = optionText(L, 3, "tip");
    std::string v = luaL_optstring(L, 2, "");
    const Id id(x, label);
    const bool changed = inspector::textRow(label.c_str(), v, tip);
    named(x, label);
    x.acted |= changed;
    lua_pushlstring(L, v.data(), v.size());
    lua_pushboolean(L, changed);
    return 2;
}

int uiChoice(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1);
    std::string v = luaL_optstring(L, 2, "");
    luaL_checktype(L, 3, LUA_TTABLE);
    std::vector<std::string> names;
    for (int k = 1, n = lua_objlen(L, 3); k <= n; ++k) {
        lua_rawgeti(L, 3, k);
        names.emplace_back(luaL_checkstring(L, -1));
        lua_pop(L, 1);
    }
    const Id id(x, label);
    inspector::propertyLabel(label.c_str());
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    bool changed = false;
    {
        const inspector::ComboStyle style;
        const bool open = ui::beginCombo("##choice", v.c_str());
        if (!open) named(x, label);
        if (open) {
            for (const std::string& name : names)
                if (ui::comboItem(name.c_str(), name == v) && name != v) {
                    v = name;
                    changed = true;
                }
            ui::endCombo();
        }
    }
    x.acted |= changed;
    lua_pushlstring(L, v.data(), v.size());
    lua_pushboolean(L, changed);
    return 2;
}

int uiVector(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1);
    math::vec3 v = lua::checkVec(L, 2);
    const Id id(x, label);
    const bool changed = inspector::vec3Row(label.c_str(), v, 0.05f, "%.2f");
    x.acted |= changed;
    lua::pushVec(L, v);
    lua_pushboolean(L, changed);
    return 2;
}

int uiColor(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1);
    math::vec3 v = lua::checkVec(L, 2);
    const Id id(x, label);
    const bool changed = inspector::colorRow(label.c_str(), v);
    x.acted |= changed;
    lua::pushVec(L, v);
    lua_pushboolean(L, changed);
    return 2;
}

int uiAsset(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1), kind = luaL_checkstring(L, 3);
    std::string v = luaL_optstring(L, 2, "");
    const assets::AssetType type = inspector::assetTypeByName(kind);
    if (type == assets::AssetType::Unknown) luaL_error(L, "ui.asset: there's no kind of asset '%s'", kind.c_str());
    const Id id(x, label);
    const bool changed = inspector::assetField(*x.ctx, label.c_str(), v, type);
    x.acted |= changed;
    lua_pushlstring(L, v.data(), v.size());
    lua_pushboolean(L, changed);
    return 2;
}

int uiProgress(lua_State* L) {
    Extension& x = drawing(L);
    const std::string label = luaL_checkstring(L, 1);
    const auto part = static_cast<float>(std::clamp(luaL_checknumber(L, 2), 0.0, 1.0));
    const ThemeMetrics& m = metrics();
    const Id id(x, label);
    inspector::propertyLabel(label.c_str());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, y = p.y + m.inputHeight * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({p.x, y - 3.0f}, {p.x + w, y + 3.0f}, colors().bgInput.u32(), 3.0f);
    if (part > 0.0f) dl->AddRectFilled({p.x, y - 3.0f}, {p.x + std::max(w * part, 6.0f), y + 3.0f}, colors().accentText.u32(), 3.0f);
    ImGui::Dummy({w, m.inputHeight});
    return 0;
}

// Rows to pick one from: the index of the one that's selected now, and whether a row was clicked.
int uiList(lua_State* L) {
    Extension& x = drawing(L);
    luaL_checktype(L, 1, LUA_TTABLE);
    int selected = luaL_optinteger(L, 2, 0);
    const ThemeMetrics& m = metrics();
    const Id id(x, "list");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    const int n = lua_objlen(L, 1);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGuiListClipper clip;
    clip.Begin(n, m.rowHeight);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            lua_rawgeti(L, 1, i + 1);
            std::string label = lua_isstring(L, -1) ? lua_tostring(L, -1) : "?"; // no error in here: the list has to end
            lua_pop(L, 1);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##row", {w, m.rowHeight})) {
                selected = i + 1;
                changed = true;
            }
            named(x, label);
            ImGui::PopID();
            ui::rowBackground(dl, p, {p.x + w, p.y + m.rowHeight}, selected == i + 1, ImGui::IsItemHovered());
            const float y = IM_ROUND(p.y + (m.rowHeight - m.fontUi) * 0.5f) - 1.0f;
            ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 8.0f, y}, colors().textPrimary.u32(), ui::shortened(fonts().regular, m.fontUi, label, w - 16.0f));
        }
    clip.End();
    ImGui::PopStyleVar();
    x.acted |= changed;
    lua_pushinteger(L, selected);
    lua_pushboolean(L, changed);
    return 2;
}

// --- view: what a tool draws over the Scene view -----------------------------------------------------------------------------

const ViewInfo& viewOf(lua_State* L) {
    const Extension& x = self(L);
    if (!x.view) luaL_error(L, "view: only inside a tool's draw function");
    return *x.view;
}

ImU32 inkAt(lua_State* L, int idx) {
    const std::string name = luaL_optstring(L, idx, "accent");
    const ThemeColors& c = colors();
    if (name == "accent") return c.accentText.u32();
    if (name == "good") return c.statusOk.u32();
    if (name == "warning") return c.statusWarning.u32();
    if (name == "error") return c.statusError.u32();
    if (name == "text") return c.textPrimary.u32();
    luaL_error(L, "view: a color is accent, good, warning, error or text");
}

int viewLine(lua_State* L) {
    const ViewInfo& v = viewOf(L);
    const math::vec3 from = lua::checkVec(L, 1), to = lua::checkVec(L, 2);
    const ImU32 ink = inkAt(L, 3);
    if (ImVec2 a, b; v.toScreen(from, a) && v.toScreen(to, b)) ImGui::GetWindowDrawList()->AddLine(a, b, ink, 2.0f);
    return 0;
}

int viewCircle(lua_State* L) {
    const ViewInfo& v = viewOf(L);
    const math::vec3 center = lua::checkVec(L, 1);
    const auto radius = static_cast<float>(luaL_checknumber(L, 2));
    const ImU32 ink = inkAt(L, 3);
    std::vector<ImVec2> ring;
    for (int k = 0; k < 48; ++k) { // on the ground in 3D, facing us in 2D
        const float a = static_cast<float>(k) / 48.0f * math::kTwoPi;
        const math::vec3 off = v.flat ? math::vec3{std::cos(a), std::sin(a), 0.0f} : math::vec3{std::cos(a), 0.0f, std::sin(a)};
        if (ImVec2 s; v.toScreen(center + off * radius, s)) ring.push_back(s);
    }
    if (ring.size() > 2) ImGui::GetWindowDrawList()->AddPolyline(ring.data(), static_cast<int>(ring.size()), ink, 2.0f, ImDrawFlags_Closed);
    return 0;
}

int viewText(lua_State* L) {
    const ViewInfo& v = viewOf(L);
    const math::vec3 at = lua::checkVec(L, 1);
    const std::string s = luaL_checkstring(L, 2);
    const ImU32 ink = inkAt(L, 3);
    if (ImVec2 p; v.toScreen(at, p)) ui::drawText(ImGui::GetWindowDrawList(), fonts().medium, metrics().fontUi, {p.x + 10.0f, p.y - 8.0f}, ink, s);
    return 0;
}

// --- The library ---------------------------------------------------------------------------------------------------------------

constexpr const char* kUi = "ayana.extension.ui";
constexpr const char* kView = "ayana.extension.view";

void pushTable(lua_State* L, Extension& x, std::initializer_list<luaL_Reg> functions) {
    lua_createtable(L, 0, static_cast<int>(functions.size()));
    for (const luaL_Reg& r : functions) {
        lua_pushlightuserdata(L, &x);
        lua_pushcclosure(L, r.func, r.name, 1);
        lua_setfield(L, -2, r.name);
    }
    lua_setreadonly(L, -1, true);
}

void openLibrary(lua_State* L, Extension& x) {
    pushTable(L, x, {{"text", uiText}, {"note", uiNote}, {"heading", uiHeading}, {"space", uiSpace}, {"separator", uiSeparator}, {"row", uiRow},
                     {"button", uiButton}, {"toggle", uiToggle}, {"number", uiNumber}, {"field", uiField}, {"choice", uiChoice}, {"vector", uiVector},
                     {"color", uiColor}, {"asset", uiAsset}, {"progress", uiProgress}, {"list", uiList}});
    lua_setfield(L, LUA_REGISTRYINDEX, kUi);
    pushTable(L, x, {{"line", viewLine}, {"circle", viewCircle}, {"text", viewText}});
    lua_setfield(L, LUA_REGISTRYINDEX, kView);
    pushTable(L, x, {{"panel", editorPanel}, {"menu", editorMenu}, {"inspector", editorInspector}, {"importer", editorImporter}, {"tool", editorTool},
                     {"selection", editorSelection}, {"select", editorSelect}, {"create", editorCreate}, {"step", editorStep}, {"playing", editorPlaying},
                     {"assets", editorAssets}, {"write", editorWrite}, {"property", editorProperty}, {"set_property", editorSetProperty}});
}

void pushHit(lua_State* L, const std::optional<Extensions::Hit>& hit) {
    if (!hit) {
        lua_pushnil(L);
        return;
    }
    lua_createtable(L, 0, 5);
    lua::pushVec(L, hit->point);
    lua_setfield(L, -2, "point");
    lua::pushVec(L, hit->normal);
    lua_setfield(L, -2, "normal");
    lua::pushEntity(L, hit->object);
    lua_setfield(L, -2, "object");
    lua_pushboolean(L, ImGui::GetIO().KeyAlt);
    lua_setfield(L, -2, "alt");
    lua_pushboolean(L, ImGui::GetIO().KeyShift);
    lua_setfield(L, -2, "shift");
}

} // namespace

Extensions::Extensions(EditorContext& ctx) : m_ctx(ctx) {}
Extensions::~Extensions() = default;

// Its Lua files, in order, and what tells whether one of them changed.
std::string Extensions::filesOf(const fs::path& folder, std::vector<fs::path>& files) {
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string ending = lower(textOf(it->path().extension()));
        std::error_code no;
        if ((ending == ".lua" || ending == ".luau") && it->is_regular_file(no)) files.push_back(it->path());
    }
    std::ranges::sort(files);
    std::string seen;
    for (const fs::path& f : files) {
        const auto time = fs::last_write_time(f, ec).time_since_epoch().count();
        seen += std::format("{}|{}|{}\n", textOf(f.filename()), time, fs::file_size(f, ec));
    }
    return seen;
}

void Extensions::update(double now, const fs::path& root, const std::vector<assets::Package>& packages) {
    if (m_ctx.playing) return; // the game's strings and settings are shared: a VM that ends would reset them
    if (root == m_root && m_looked >= 0.0 && now - m_looked < 0.5) return;
    m_looked = now;
    if (root != m_root) {
        m_version += !m_all.empty();
        m_all.clear();
        m_root = root;
    }
    if (root.empty()) return;
    struct Found {
        std::string id, name;
        fs::path folder;
    };
    std::vector<Found> found;
    for (const assets::Package& p : packages) found.push_back({p.id, p.name, p.root / "Editor"});
    found.push_back({"", "This project", root / "Editor"});
    std::vector<std::unique_ptr<Extension>> now_;
    bool changed = false;
    for (const Found& f : found) {
        std::vector<fs::path> files;
        const std::string seen = filesOf(f.folder, files);
        if (files.empty()) continue;
        const auto old = std::ranges::find_if(m_all, [&](const auto& x) { return x && x->id == f.id; });
        if (old != m_all.end() && (*old)->seen == seen && (*old)->folder == f.folder) {
            now_.push_back(std::move(*old));
            continue;
        }
        auto x = std::make_unique<Extension>();
        x->id = f.id;
        x->name = f.name;
        x->folder = f.folder;
        x->seen = seen;
        x->ctx = &m_ctx;
        if (old != m_all.end()) old->reset(); // before the new one: its save data is written as it ends
        load(*x);
        now_.push_back(std::move(x));
        changed = true;
    }
    changed |= now_.size() != m_all.size();
    m_all = std::move(now_);
    if (changed) ++m_version;
}

void Extensions::sceneChanged() {
    for (auto& x : m_all) x->seen.clear();
    m_looked = -1.0;
    for (auto& x : m_all) { // until they're read again, nothing of them runs on the new scene
        x->panels.clear();
        x->menus.clear();
        x->sections.clear();
        x->importers.clear();
        x->tools.clear();
    }
}

void Extensions::load(Extension& x) {
    x.vm = std::make_unique<scripting::ScriptSystem>();
    x.vm->setLuaMemoryLimit(kMemory);
    x.vm->setHostLibrary("editor", [&x](lua_State* L) { openLibrary(L, x); });
    const EditorContext& ctx = m_ctx;
    x.vm->init(*m_ctx.scene, nullptr, nullptr, [&ctx](const std::string& path) -> std::optional<std::string> {
        return ctx.assets && ctx.assets->isOpen() ? readTextFile(ctx.assets->absolutePath(path)) : std::nullopt;
    });
    x.vm->setAssets(m_ctx.assets);
    x.vm->setSaveFolder(m_root / "Library" / "Extensions" / (x.id.empty() ? "project" : x.id)); // save.*: each its own
    std::vector<fs::path> files;
    filesOf(x.folder, files);
    x.loading = true;
    for (const fs::path& f : files) {
        const std::string shown = (x.id.empty() ? "Editor/" : "Packages/" + x.id + "/Editor/") + textOf(f.filename());
        const std::optional<std::string> source = readTextFile(f);
        if (const auto error = source ? x.vm->runFile(shown, *source) : std::optional(shown + " can't be read")) {
            log::scriptError(*error);
            x.problem = *error;
            break;
        }
    }
    x.loading = false;
    if (x.vm->sceneWrites() && !m_ctx.playing) m_ctx.commands->markIfChanged("Read " + x.name); // the scene's own functions work all the same: undoable then
}

std::string Extensions::problem(std::string_view package) const {
    for (const auto& x : m_all)
        if (x->id == package) return x->problem;
    return {};
}

std::string Extensions::adds(std::string_view package) const {
    std::string out;
    const auto count = [&](usize n, const char* one, const char* many) {
        if (n) out += (out.empty() ? "" : ", ") + (n == 1 ? std::string(one) : std::format("{} {}", n, many));
    };
    for (const auto& x : m_all)
        if (x->id == package) {
            count(x->panels.size(), "a panel", "panels");
            count(x->menus.size(), "a menu item", "menu items");
            count(x->sections.size(), "an Inspector section", "Inspector sections");
            count(x->importers.size(), "an importer", "importers");
            count(x->tools.size(), "a Scene view tool", "Scene view tools");
        }
    return out;
}

// `acts`: calling it is itself something the user did, as with a menu item. Otherwise only pressing something in it is, or setting
// something in the scene. `step`: what the undo step is called; null: from what changed.
bool Extensions::call(Extension& x, Function& f, const std::function<int(lua_State*)>& arguments, const char* step, bool acts,
                      const std::function<void(lua_State*)>& result) {
    if (!f.ref || !f.error.empty()) return false;
    lua_State* L = x.vm->hostState();
    const int top = lua_gettop(L);
    const u64 before = x.vm->sceneWrites();
    x.acted = acts;
    x.labels.clear();
    x.rowLeft = 0;
    lua_getref(L, f.ref);
    const int n = arguments ? arguments(L) : 0;
    const std::optional<std::string> error = x.vm->call(L, n, result ? 1 : 0);
    if (error) {
        f.error = *error;
        log::scriptError(*error);
        if (x.problem.empty()) x.problem = *error;
    } else if (result) {
        result(L);
    }
    lua_settop(L, top);
    if ((x.acted || x.vm->sceneWrites() != before) && !m_ctx.playing) m_ctx.commands->markIfChanged(step ? step : "");
    x.acted = false;
    return !error;
}

namespace {

// While it lives, the ui table works.
struct Drawing {
    explicit Drawing(Extension& e) : x(e) { x.drawing = true; }
    ~Drawing() { x.drawing = false; }
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;
    Extension& x;
};

void stopped(const std::string& error) {
    wrapped("It stopped after an error, and starts again when its file changes:", fonts().regular, colors().textMuted.u32());
    wrapped(error, fonts().mono, colors().statusError.u32());
}

} // namespace

void Extensions::drawPanel(const std::string& id) {
    for (auto& x : m_all)
        for (PanelInfo& p : x->panels) {
            if (p.id != id) continue;
            {
                const Drawing now(*x);
                call(*x, p.draw, [](lua_State* L) { return lua_getfield(L, LUA_REGISTRYINDEX, kUi), 1; }, nullptr, false);
            }
            if (!p.draw.error.empty()) stopped(p.draw.error);
            return;
        }
}

void Extensions::runMenu(Extension& x, usize index) {
    if (index >= x.menus.size()) return;
    MenuEntry& e = x.menus[index];
    const std::string name = e.path.substr(e.path.rfind('/') + 1);
    e.run.error.clear(); // chosen again: tried again
    call(x, e.run, {}, name.c_str(), true);
}

bool Extensions::menuEnabled(Extension& x, usize index) {
    if (index >= x.menus.size()) return false;
    MenuEntry& e = x.menus[index];
    if (!e.enabled.ref) return true;
    bool yes = false;
    call(x, e.enabled, {}, nullptr, false, [&](lua_State* L) { yes = lua_toboolean(L, -1) != 0; });
    return yes;
}

void Extensions::drawSections(scene::EntityId id) {
    for (auto& x : m_all)
        for (Section& s : x->sections) {
            scene::Scene& scn = *m_ctx.scene;
            if (!scn.exists(id)) return; // the one before removed it
            if (!s.component.empty()) {
                const reflect::TypeInfo* t = reflect::registry().find(s.component);
                if (!t || !t->component || !t->component->has(scn.world(), id)) continue;
            } else {
                const scene::Scripts* list = scn.get<scene::Scripts>(id);
                if (!list || std::ranges::none_of(list->entries, [&](const scene::ScriptEntry& e) { return e.path == s.script || e.className == s.script; })) continue;
            }
            const std::string key = "ext." + x->id + "." + s.title;
            ImGui::PushID(key.c_str());
            if (inspector::componentHeader("header", s.open, nullptr, s.icon, colors().iconDefault.u32(), s.title.c_str(), nullptr, 0, nullptr)) {}
            if (s.open) {
                {
                    const Drawing now(*x);
                    call(*x, s.draw, [&](lua_State* L) {
                        lua_getfield(L, LUA_REGISTRYINDEX, kUi);
                        lua::pushEntity(L, id);
                        return 2;
                    }, nullptr, false);
                }
                if (!s.draw.error.empty()) stopped(s.draw.error);
                ImGui::Dummy({0.0f, 2.0f});
            }
            inspector::endSection();
            ImGui::PopID();
        }
}

bool Extensions::imports(const fs::path& file) const {
    std::string ending = lower(textOf(file.extension()));
    if (!ending.empty()) ending.erase(0, 1);
    return std::ranges::any_of(m_all, [&](const auto& x) {
        return std::ranges::any_of(x->importers, [&](const Importer& i) { return std::ranges::find(i.files, ending) != i.files.end(); });
    });
}

bool Extensions::import(const fs::path& file, const fs::path& folder, std::vector<fs::path>& made) {
    std::string ending = lower(textOf(file.extension()));
    if (!ending.empty()) ending.erase(0, 1);
    for (auto& x : m_all)
        for (Importer& i : x->importers) {
            if (std::ranges::find(i.files, ending) == i.files.end()) continue;
            const std::string name = textOf(file.filename());
            const auto fail = [&](const std::string& why) {
                log::error("Import {}: {}", name, why);
                return false;
            };
            const std::optional<std::string> content = readTextFile(file);
            if (!content) return fail("it can't be read");
            std::vector<std::pair<std::string, std::string>> out;
            std::string wrong;
            i.run.error.clear();
            const bool ran = call(*x, i.run, [&](lua_State* L) {
                lua_createtable(L, 0, 3);
                lua_pushlstring(L, name.data(), name.size());
                lua_setfield(L, -2, "name");
                const std::string stem = textOf(file.stem());
                lua_pushlstring(L, stem.data(), stem.size());
                lua_setfield(L, -2, "stem");
                lua_pushlstring(L, content->data(), content->size());
                lua_setfield(L, -2, "text");
                return 1;
            }, nullptr, false, [&](lua_State* L) {
                if (!lua_istable(L, -1)) {
                    wrong = "its importer has to give back a table: file names and what's in them";
                    return;
                }
                lua_pushnil(L);
                while (lua_next(L, -2)) {
                    if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) {
                        usize n = 0;
                        const char* data = lua_tolstring(L, -1, &n);
                        out.emplace_back(lua_tostring(L, -2), std::string(data, n));
                    } else {
                        wrong = "its importer gave back something that isn't a file name and text";
                    }
                    lua_pop(L, 1);
                }
            });
            if (!ran) return fail(i.run.error);
            if (!wrong.empty()) return fail(wrong);
            std::ranges::sort(out);
            for (const auto& [to, text] : out) // all of them first: nothing is written when one is wrong
                if (!plainPath(to) || !within(folder, folder / pathOf(to))) return fail(std::format("'{}' isn't a file name in this folder", to));
            for (const auto& [to, text] : out) {
                const fs::path target = folder / pathOf(to); // importing again brings it up to date
                const std::optional<std::string> before = readTextFile(target);
                if (const std::string error = writeFile(target, text); !error.empty()) return fail(error);
                m_ctx.commands->recordWrite(target, before, text);
                made.push_back(target);
            }
            return true;
        }
    return false;
}

std::vector<const Extensions::Tool*> Extensions::tools() const {
    std::vector<const Tool*> out;
    for (const auto& x : m_all)
        for (const Tool& t : x->tools) out.push_back(&t);
    return out;
}

void Extensions::useTool(const std::string& id, const ViewInfo& view, const std::optional<Hit>& hit, Mouse mouse) {
    for (auto& x : m_all)
        for (Tool& t : x->tools) {
            if (t.id != id) continue;
            Function& f = mouse == Mouse::Press ? t.press : mouse == Mouse::Drag ? t.drag : t.release;
            if (mouse != Mouse::Over && (hit || mouse == Mouse::Release)) call(*x, f, [&](lua_State* L) { return pushHit(L, hit), 1; }, t.name.c_str(), true);
            x->view = &view;
            call(*x, t.draw, [&](lua_State* L) {
                lua_getfield(L, LUA_REGISTRYINDEX, kView);
                pushHit(L, hit);
                return 2;
            }, nullptr, false);
            x->view = nullptr;
            return;
        }
}

} // namespace ayana::editor
