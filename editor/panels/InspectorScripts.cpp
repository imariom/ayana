// The Inspector's script cards (D-096): one per entry of the object's Scripts list, in the order they run, with
// their properties (D-035), and the scripts under Add Component.

#include "InspectorPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"
#include "InspectorFields.h"

#include <cmath>
#include <ayana/reflect/Registry.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/ScriptProperties.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>

namespace ayana::editor {

using namespace inspector;
using scene::ScriptEntry;
using scene::ScriptLanguage;

namespace {

constexpr const char* kPayloadScript = "AYANA_SCRIPT"; // a card being dragged to another place in its list

struct ScriptDrag {
    u64 entity;
    Guid script;
};

// What a card asks for; done after the cards are drawn.
struct ScriptAction {
    enum class Kind : u8 { None, Remove, Move } kind = Kind::None;
    Guid script;
    int by = 0; // Move: places down the list (negative: up)
};

const char* languageBadge(ScriptLanguage l) {
    return l == ScriptLanguage::Lua ? "Lua" : l == ScriptLanguage::CSharp ? "C#" : "C++";
}

ImU32 languageColor(ScriptLanguage l) {
    const ThemeColors& c = colors();
    return (l == ScriptLanguage::Lua ? c.iconLua : l == ScriptLanguage::CSharp ? c.iconCSharp : c.iconCpp).u32();
}

// "player.lua", "Health"; a script that names nothing yet says what it will be.
std::string scriptTitle(const ScriptEntry& e) {
    const std::string& source = scene::scriptSource(e);
    if (!source.empty()) return source.substr(source.find_last_of('/') + 1);
    return std::string(languageBadge(e.language)) + " Script";
}

// The file behind a script, for "Open Script": "" when there is none to find.
std::string scriptFile(const EditorContext& ctx, const ScriptEntry& e) {
    const std::string& source = scene::scriptSource(e);
    if (source.empty()) return {};
    if (e.language != ScriptLanguage::Cpp) {
        if (!ctx.assets) return {};
        if (e.language == ScriptLanguage::Lua)
            return ctx.assets->find(source) ? ctx.assets->absolutePath(source).string() : std::string();
        for (const assets::AssetInfo* a : ctx.assets->all()) // a .cs file is named after its class (D-057)
            if (a->extension == "cs" && std::filesystem::path(a->path).stem() == source)
                return ctx.assets->absolutePath(a->path).string();
        return {};
    }
    if (!ctx.project) return {};
    // C++: the .cpp file that registers the class.
    const std::string registration = "AYANA_BEHAVIOUR(" + source;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(ctx.project->root / "Source", ec), end; !ec && it != end;
         it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".cpp") continue;
        std::ifstream f(it->path(), std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(f), {});
        for (usize at = text.find(registration); at != std::string::npos; at = text.find(registration, at + 1)) {
            const char next = at + registration.size() < text.size() ? text[at + registration.size()] : ' ';
            if (next == ')' || next == ',' || next == ' ') return it->path().string();
        }
    }
    return {};
}

bool sameValue(const scene::ScriptProperty& a, const scene::ScriptProperty& b) {
    if (a.type != b.type) return false;
    switch (a.type) {
    case scene::ScriptValueType::Number: return a.number == b.number;
    case scene::ScriptValueType::Bool: return a.flag == b.flag;
    case scene::ScriptValueType::String: return a.text == b.text;
    case scene::ScriptValueType::Vector:
        return a.vector.x == b.vector.x && a.vector.y == b.vector.y && a.vector.z == b.vector.z;
    }
    return false;
}

// "jump_height" -> "Jump Height"
std::string propertyLabelText(const std::string& name) {
    std::string out;
    bool upper = true;
    for (const char ch : name) {
        if (ch == '_') {
            out += ' ';
            upper = true;
            continue;
        }
        out += upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch;
        upper = false;
    }
    return out;
}

} // namespace

void InspectorPanel::drawScripts(EditorContext& ctx, scene::EntityId id, const scene::Scene* prefab) {
    const ThemeMetrics& m = metrics();
    scene::Scene& scn = *ctx.scene;
    const scene::Scripts* list = scn.get<scene::Scripts>(id);
    if (!list) return;
    const std::vector<scene::EntityId> selected = ctx.selectedEntities();
    const std::vector<scene::EntityId> targets = selected.empty() ? std::vector<scene::EntityId>{id} : selected;
    // The prefab's list, to mark what this instance changed.
    const scene::Scripts* prefabList = nullptr;
    if (prefab)
        if (const scene::PrefabLink* link = scn.get<scene::PrefabLink>(id))
            if (const scene::EntityId source = prefab->find(link->source); source != scene::kNoEntity)
                prefabList = prefab->get<scene::Scripts>(source);
    const void* scriptsType = reflect::typeId<scene::Scripts>();

    std::vector<Guid> ids;
    for (const ScriptEntry& e : list->entries) ids.push_back(e.id);
    ScriptAction action;
    bool paste = false; // once the cards are drawn
    for (usize index = 0; index < ids.size(); ++index) {
        const Guid script = ids[index];
        scene::Scripts* current = scn.get<scene::Scripts>(id);
        if (!current || !scene::findScript(*current, script)) continue;
        const scene::Scripts before = *current;
        const ScriptEntry original = *scene::findScript(before, script);
        ScriptEntry edited = original;

        const std::string headerId = "script" + script.toString();
        ImGui::PushID(headerId.c_str());
        bool& expanded = m_expandedScripts.try_emplace(script, true).first->second;
        const std::string title = scriptTitle(edited);
        const char* badge = languageBadge(edited.language);
        ImU32 badgeColor = languageColor(edited.language);
        // "Keep Values After Play" works on the object's whole list, like on any component.
        const bool kept = ctx.playing && ctx.keepsOnStop(id, scriptsType);
        if (kept) {
            badge = "KEEP";
            badgeColor = colors().accentText.u32();
        }
        m_set.clear();
        m_live = ctx.playing && ctx.liveScriptProperties ? ctx.liveScriptProperties(id, script) : std::vector<scene::ScriptProperty>{};
        bool remove = false;
        const std::function<void()> menu = [&] {
            if (ui::menuItem("Reset", nullptr, false, !edited.properties.empty())) {
                edited.properties.clear(); // the script's defaults
                ctx.commands->markEdit("Reset " + title);
            }
            ui::menuSeparator();
            if (ui::menuItem("Remove Script")) remove = true;
            if (ui::menuItem("Move Up", nullptr, false, index > 0)) action = {ScriptAction::Kind::Move, script, -1};
            if (ui::menuItem("Move Down", nullptr, false, index + 1 < ids.size()))
                action = {ScriptAction::Kind::Move, script, 1};
            ui::debugRect("menu.Move Down");
            ui::menuSeparator();
            if (ui::menuItem("Copy Component")) {
                ctx.scriptClip = edited;
                ctx.componentClip = {};
            }
            if (pasteAsNewItem(ctx, id)) paste = true;
            if (ui::menuItem("Paste Component Values", nullptr, false,
                             ctx.scriptClip && ctx.scriptClip->language == edited.language && scene::scriptSource(*ctx.scriptClip) == scene::scriptSource(edited))) {
                edited.properties = ctx.scriptClip->properties;
                ctx.commands->markEdit("Paste " + title);
            }
            ui::menuSeparator();
            const std::string file = scriptFile(ctx, edited);
            if (ui::menuItem("Open Script", nullptr, false, !file.empty() && static_cast<bool>(ctx.openFile)))
                ctx.openFile(file);
            if (ctx.playing) {
                ui::menuSeparator();
                if (ui::menuItem("Keep Scripts' Values After Play", nullptr, kept)) {
                    for (const scene::EntityId o : targets) {
                        const std::pair key{scn.guid(o), scriptsType};
                        if (kept) std::erase(ctx.keepOnStop, key);
                        else if (std::find(ctx.keepOnStop.begin(), ctx.keepOnStop.end(), key) == ctx.keepOnStop.end())
                            ctx.keepOnStop.push_back(key);
                    }
                }
            }
        };
        const std::function<void()> dragAndDrop = [&] {
            ui::debugRect(std::format("card.{}", index));
            if (ImGui::BeginDragDropSource()) {
                const ScriptDrag drag{id.bits(), script};
                ImGui::SetDragDropPayload(kPayloadScript, &drag, sizeof(drag));
                ImGui::TextUnformatted(title.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadScript)) {
                    const ScriptDrag drag = *static_cast<const ScriptDrag*>(p->Data);
                    const auto from = std::find(ids.begin(), ids.end(), drag.script);
                    if (drag.entity == id.bits() && from != ids.end())
                        action = {ScriptAction::Kind::Move, drag.script,
                                  static_cast<int>(index) - static_cast<int>(from - ids.begin())};
                }
                ImGui::EndDragDropTarget();
            }
        };
        if (componentHeader("header", expanded, &edited.enabled, icons::kFileCode, languageColor(edited.language),
                            title.c_str(), badge, badgeColor, icons::kEllipsisVertical, menu, dragAndDrop)) {
            const ScriptEntry* inPrefab = prefabList ? scene::findScript(*prefabList, script) : nullptr;
            switch (edited.language) {
            case ScriptLanguage::Lua: {
                if (inPrefab && inPrefab->path != edited.path) { // changed on this instance (D-037)
                    const ImVec2 row = ImGui::GetCursorScreenPos();
                    ImGui::GetWindowDrawList()->AddRectFilled({row.x - 6.0f, row.y + 4.0f},
                                                              {row.x - 4.0f, row.y + m.inputHeight - 4.0f},
                                                              colors().accent.u32(), 1.0f);
                }
                if (assetField(ctx, "Script", edited.path, assets::AssetType::Script))
                    edited.properties.clear(); // another script: its own defaults
                drawLuaProperties(ctx, edited);
                newScriptButton(ctx, id, "##newlua", edited.path, ctx.createScriptAsset);
                break;
            }
            case ScriptLanguage::CSharp:
                drawScriptClass(ctx, edited.className, edited.properties, ctx.csharpClasses, ctx.csharpStatus,
                                "A class deriving from Ayana.Behaviour in the project's .cs files");
                newScriptButton(ctx, id, "##newcs", edited.className, [&ctx](const std::string& name) {
                    return ctx.createCSharpScript ? ctx.createCSharpScript(name, {}) : std::string();
                });
                break;
            case ScriptLanguage::Cpp:
                drawScriptClass(ctx, edited.className, edited.properties, ctx.nativeClasses, ctx.nativeStatus,
                                "A class registered with AYANA_BEHAVIOUR in the project's Source/ module");
                newScriptButton(ctx, id, "##newcpp", edited.className, ctx.createCppBehaviour);
                break;
            }
            if (ctx.playing && ctx.editedLive(id, scriptsType, script.toString()))
                ui::text(std::format("Changed in play mode{}", kept ? " (kept on Stop)" : ""), fonts().regular,
                         m.fontUi, colors().playTint.u32());
            ImGui::Dummy({0, 2.0f});
        }
        ImGui::PopID();
        endSection();
        if (remove) action = {ScriptAction::Kind::Remove, script, 0};

        // Write the card's changes back, and make the same changes to the matching script of the other selected
        // objects.
        // The running scripts get what changed at once (D-317).
        if (ctx.playing && ctx.setLiveScriptProperties) {
            if (m_set.empty() && edited.properties != original.properties) // Reset, or Paste Component Values
                if (const std::vector<scripting::PropertyDecl>* declared = declaredProperties(ctx, edited))
                    for (const scripting::PropertyDecl& def : *declared) {
                        const scene::ScriptProperty* p = edited.findProperty(def.name);
                        m_set.push_back(p && p->type == def.type ? *p : static_cast<const scene::ScriptProperty&>(def));
                    }
            if (!m_set.empty())
                for (const scene::EntityId o : targets)
                    if (scene::Scripts* theirs = scn.get<scene::Scripts>(o))
                        if (const ScriptEntry* match = scene::matchingScript(*theirs, before, script); match && scene::scriptSource(*match) == scene::scriptSource(edited))
                            ctx.setLiveScriptProperties(o, match->id, m_set);
        }
        scene::ScriptListDiff diff = scene::diffScripts(scene::Scripts{{original}}, scene::Scripts{{edited}});
        if (diff.changed.empty()) continue;
        if (edited.enabled != original.enabled) // the header's checkbox
            ctx.commands->markEdit((edited.enabled ? "Enable Script " : "Disable Script ") + title);
        if (scene::Scripts* mine = scn.get<scene::Scripts>(id))
            if (ScriptEntry* entry = scene::findScript(*mine, script)) *entry = edited;
        const bool anotherScript = scene::scriptSource(original) != scene::scriptSource(edited);
        for (const scene::EntityId o : targets) {
            if (o == id) continue;
            scene::Scripts* other = scn.get<scene::Scripts>(o);
            ScriptEntry* match = other ? scene::matchingScript(*other, before, script) : nullptr;
            if (!match) continue;
            scene::ScriptListDiff same;
            same.changed = diff.changed;
            same.changed.front().id = match->id;
            *other = scene::applyScripts(*other, same);
            if (anotherScript)
                if (ScriptEntry* changed = scene::findScript(*other, same.changed.front().id))
                    changed->properties = edited.properties;
        }
        if (ctx.playing)
            for (const scene::EntityId o : targets) {
                const EditorContext::LiveEdit edit{scn.guid(o), scriptsType, script.toString()};
                if (std::find(ctx.liveEdits.begin(), ctx.liveEdits.end(), edit) == ctx.liveEdits.end())
                    ctx.liveEdits.push_back(edit);
            }
    }

    if (paste) pasteAsNew(ctx, id);
    const scene::Scripts* after = scn.get<scene::Scripts>(id);
    if (action.kind == ScriptAction::Kind::None || !after || !scene::findScript(*after, action.script)) return;
    const scene::Scripts before = *after;
    const std::string title = scriptTitle(*scene::findScript(before, action.script));
    bool changed = false;
    // This object last: the others are matched against its list as it was.
    std::vector<scene::EntityId> order = targets;
    std::stable_partition(order.begin(), order.end(), [id](scene::EntityId o) { return o != id; });
    for (const scene::EntityId o : order) {
        scene::Scripts* other = scn.get<scene::Scripts>(o);
        const ScriptEntry* match = other ? scene::matchingScript(*other, before, action.script) : nullptr;
        if (!match) continue;
        const Guid target = match->id;
        if (action.kind == ScriptAction::Kind::Remove) {
            changed |= scene::removeScript(scn, o, target);
        } else {
            int at = 0;
            while (other->entries[static_cast<usize>(at)].id != target) ++at;
            changed |= scene::moveScript(*other, target, static_cast<usize>(std::max(0, at + action.by)));
        }
    }
    if (changed)
        ctx.commands->markEdit((action.kind == ScriptAction::Kind::Remove ? "Remove Script " : "Move Script ") + title);
}

// The Scripts section of Add Component: every script of the project by name, and new ones from a template.
void InspectorPanel::addScriptMenu(EditorContext& ctx, scene::EntityId id) {
    ui::menuSeparator();
    ui::menuHeading("Scripts");
    std::string source; // chosen
    ScriptLanguage language = ScriptLanguage::Lua;
    const auto choose = [&](ScriptLanguage l, std::string s) {
        language = l;
        source = std::move(s);
    };
    const std::string& objectName = ctx.scene->name(id);
    const std::string newName = objectName.empty() ? std::string("NewScript") : objectName;

    // While something is searched for: the scripts that fit, without their menus.
    const std::string_view search = m_addSearch;
    if (!search.empty()) {
        const auto lower = [](char c) { return std::tolower(static_cast<unsigned char>(c)); };
        const auto fits = [&](std::string_view name) { return std::ranges::search(name, search, {}, lower, lower).begin() != name.end(); };
        const auto offer = [&](ScriptLanguage l, const std::string& name) {
            if (!fits(name)) return;
            if (ui::menuItem(name.c_str())) choose(l, name);
            ui::debugRect("add." + name);
        };
        if (ctx.assets)
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->type == assets::AssetType::Script && (a->extension == "lua" || a->extension == "luau")) offer(ScriptLanguage::Lua, a->path);
        for (const EditorContext::ScriptClassInfo& c : ctx.csharpClasses) offer(ScriptLanguage::CSharp, c.name);
        for (const EditorContext::ScriptClassInfo& c : ctx.nativeClasses) offer(ScriptLanguage::Cpp, c.name);
    }
    const bool luaMenu = search.empty() && ui::beginMenu("Lua Script");
    if (!luaMenu) ui::debugRect("add.Lua Script");
    if (luaMenu) {
        if (ui::menuItem("New Lua Script", nullptr, false, static_cast<bool>(ctx.createScriptAsset)))
            if (std::string path = ctx.createScriptAsset(newName); !path.empty()) choose(ScriptLanguage::Lua, path);
        if (ctx.assets) {
            ui::menuSeparator();
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->type == assets::AssetType::Script && (a->extension == "lua" || a->extension == "luau")) {
                    if (ui::menuItem(a->path.c_str())) choose(ScriptLanguage::Lua, a->path);
                    ui::debugRect("add." + a->path);
                }
        }
        ui::endMenu();
    }
    const auto classes = [&](const char* menu, const char* newItem, ScriptLanguage l,
                             const std::vector<EditorContext::ScriptClassInfo>& list, const std::string& status,
                             const std::function<std::string()>& create) {
        if (!search.empty() || !ui::beginMenu(menu)) return;
        if (ui::menuItem(newItem, nullptr, false, !ctx.playing && static_cast<bool>(create)))
            if (std::string cls = create(); !cls.empty()) choose(l, cls);
        ui::menuSeparator();
        for (const EditorContext::ScriptClassInfo& c : list)
            if (ui::menuItem(c.name.c_str())) choose(l, c.name);
        if (list.empty()) ImGui::TextDisabled("%s", status.empty() ? "No classes yet" : status.c_str());
        ui::endMenu();
    };
    classes("C# Script", "New C# Script", ScriptLanguage::CSharp, ctx.csharpClasses, ctx.csharpStatus, [&] {
        return ctx.createCSharpScript ? ctx.createCSharpScript(newName, {}) : std::string();
    });
    classes("C++ Script", "New C++ Script", ScriptLanguage::Cpp, ctx.nativeClasses, ctx.nativeStatus, [&] {
        return ctx.createCppBehaviour ? ctx.createCppBehaviour(newName) : std::string();
    });
    if (source.empty()) return;

    scene::ScriptEntry entry = scene::makeScript(language, source); // one id for the whole selection
    std::vector<scene::EntityId> targets = ctx.selectedEntities();
    if (targets.empty()) targets.push_back(id);
    for (const scene::EntityId o : targets) scene::addScript(*ctx.scene, o, entry);
    ctx.commands->markEdit("Add Script " + scriptTitle(entry));
    ImGui::CloseCurrentPopup();
}

const std::vector<scripting::PropertyDecl>* InspectorPanel::declaredProperties(EditorContext& ctx, const ScriptEntry& entry) {
    if (entry.language != ScriptLanguage::Lua) {
        for (const EditorContext::ScriptClassInfo& c : entry.language == ScriptLanguage::CSharp ? ctx.csharpClasses : ctx.nativeClasses)
            if (c.name == entry.className) return &c.properties;
        return nullptr;
    }
    const assets::AssetInfo* asset = ctx.assets ? ctx.assets->find(entry.path) : nullptr;
    if (!asset) return nullptr;
    ScriptDecls& decls = m_scriptDecls[entry.path];
    if (decls.modified != asset->modified || decls.revision != asset->revision) { // (re)parse when the file changes
        decls = {};
        decls.modified = asset->modified;
        decls.revision = asset->revision;
        std::ifstream f(ctx.assets->absolutePath(entry.path), std::ios::binary);
        const std::string source(std::istreambuf_iterator<char>(f), {});
        decls.properties = scripting::parseScriptProperties(source, &decls.problems);
    }
    return &decls.properties;
}

void InspectorPanel::drawLuaProperties(EditorContext& ctx, scene::ScriptEntry& entry) {
    if (entry.path.empty() || !ctx.assets) return;
    const assets::AssetInfo* asset = ctx.assets->find(entry.path);
    if (!asset) return;
    (void)declaredProperties(ctx, entry);
    const ScriptDecls& decls = m_scriptDecls[entry.path];
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (decls.properties.empty() && decls.problems.empty()) return;
    drawPropertyOverrides(ctx, entry.properties, decls.properties);
    for (const std::string& problem : decls.problems)
        ui::text(problem.c_str(), fonts().regular, m.fontCaption, c.textMuted.u32());
}

// Script properties (Lua or C#): each default, or this object's override of it (accent marker, reset button).
// Only values that differ from the default are stored, so scene files stay small and follow later default changes.
void InspectorPanel::drawPropertyOverrides(EditorContext& ctx, std::vector<scene::ScriptProperty>& overrides,
                                           const std::vector<scripting::PropertyDecl>& defaults) {
    if (defaults.empty()) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::Dummy({0, 0});
    if (!partHeader("Properties", *ImGui::GetStateStorage()->GetBoolRef(ImGui::GetID("properties"), true))) return;
    for (const scripting::PropertyDecl& def : defaults) {
        const scene::ScriptProperty* over = nullptr;
        for (const scene::ScriptProperty& p : overrides)
            if (p.name == def.name) over = &p;
        if (over && over->type != def.type) over = nullptr; // the script changed the property's type
        scene::ScriptProperty value = over ? *over : def;
        for (const scene::ScriptProperty& now : m_live) // a running script may have changed it itself
            if (now.name == def.name && now.type == def.type) value = now;
        const std::string label = propertyLabelText(def.name);
        ImGui::PushID(def.name.c_str());
        // Overridden values: an accent marker before the label, and a reset button after the field.
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        if (over)
            ImGui::GetWindowDrawList()->AddRectFilled({rowStart.x - 6.0f, rowStart.y + 4.0f},
                                                      {rowStart.x - 4.0f, rowStart.y + m.inputHeight - 4.0f},
                                                      c.accent.u32(), 1.0f);
        ui::debugRect("prop." + def.name, rowStart, {rowStart.x + ImGui::GetContentRegionAvail().x, rowStart.y + m.inputHeight});
        const float resetW = over ? m.inputHeight + 4.0f : 0.0f;
        bool changed = false;
        if (def.type == scene::ScriptValueType::Vector) {
            changed = vectorRow(label.c_str(), &value.vector.x, 3, 0.05f, "%.2f");
        } else {
            propertyLabel(label.c_str(), over ? "Overridden on this object (reset: the script's default)" : "");
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - resetW);
            switch (def.type) {
            case scene::ScriptValueType::Number: {
                float v = static_cast<float>(value.number);
                const double step = def.step;
                const double grain = def.hasRange() ? (def.max - def.min) / 200.0 : 0.05;
                const float speed = static_cast<float>(step > 0.0 ? step : grain);
                const char* fmt = step >= 1.0 && step == std::floor(step) ? "%.0f" : def.hasRange() ? (def.max - def.min > 20.0 ? "%.1f" : "%.2f") : "%.3g";
                if (numberField(v, speed, def.min, def.max, step, fmt, ImGui::GetContentRegionAvail().x - resetW)) {
                    value.number = std::round(static_cast<double>(v) * 1e5) / 1e5; // 0.1, not the 0.10000000149 a float holds
                    changed = true;
                }
                break;
            }
            case scene::ScriptValueType::Bool: changed = ui::checkboxField("##b", value.flag); break;
            case scene::ScriptValueType::String: {
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%s", value.text.c_str());
                FieldStyle fs;
                if (ImGui::InputText("##s", buf, sizeof(buf))) {
                    value.text = buf;
                    changed = true;
                }
                break;
            }
            case scene::ScriptValueType::Vector: break;
            }
        }
        if (over) {
            ImGui::SameLine(0.0f, 4.0f);
            if (ui::iconButton("##reset", icons::kRotateCw, m.inputHeight, "Reset to the script's default", false, true)) {
                value = def;
                changed = true;
            }
        }
        propertyMenu(rowStart, [&] {
            if (ui::menuItem("Copy")) ctx.scriptValueClip = value;
            if (ui::menuItem("Paste", nullptr, false, ctx.scriptValueClip && ctx.scriptValueClip->type == def.type)) {
                value = *ctx.scriptValueClip;
                changed = true;
            }
            ui::menuSeparator();
            if (ui::menuItem("Reset", nullptr, false, over != nullptr)) {
                value = def;
                changed = true;
            }
            ui::menuSeparator();
            if (ui::menuItem("Copy Property Path")) ImGui::SetClipboardText(def.name.c_str());
        });
        if (changed) {
            // Store only values that differ from the script's default: scene files stay small and
            // follow later changes to the defaults.
            std::erase_if(overrides, [&](const scene::ScriptProperty& p) { return p.name == def.name; });
            if (!sameValue(value, def)) {
                value.name = def.name;
                overrides.push_back(value);
            }
            value.name = def.name;
            m_set.push_back(value);
            ctx.commands->markEdit();
        }
        ImGui::PopID();
    }
}

// A C# or C++ script's class: a picker over the built classes, then that class's properties.
void InspectorPanel::drawScriptClass(EditorContext& ctx, std::string& className, std::vector<scene::ScriptProperty>& overrides,
                                     const std::vector<EditorContext::ScriptClassInfo>& classes, const std::string& status,
                                     const char* tooltip) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const EditorContext::ScriptClassInfo* cls = nullptr;
    for (const auto& info : classes)
        if (info.name == className) cls = &info;
    propertyLabel("Class", tooltip);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const std::string preview = className.empty() ? std::string("None")
                                : cls || (classes.empty() && !status.empty()) ? className // the line below says why
                                                                              : className + " (not found)";
    {
        FieldStyle fs;
        if (ui::beginCombo("##class", preview.c_str())) {
            for (const auto& info : classes)
                if (ui::comboItem(info.name.c_str(), info.name == className) && info.name != className) {
                    className = info.name;
                    overrides.clear(); // another class: its own defaults
                    ctx.commands->markEdit("Set script class to " + info.name);
                }
            if (classes.empty()) ImGui::TextDisabled("%s", status.empty() ? "No classes" : status.c_str());
            ui::endCombo();
        }
    }
    if (classes.empty() && !status.empty()) ui::text(status.c_str(), fonts().regular, m.fontCaption, c.textMuted.u32());
    if (cls) drawPropertyOverrides(ctx, overrides, cls->properties);
}

// A script that names nothing yet: a button that creates one named after the object and picks it (D-062).
void InspectorPanel::newScriptButton(EditorContext& ctx, scene::EntityId id, const char* idText, std::string& source,
                                     const std::function<std::string(const std::string&)>& create) {
    if (!source.empty() || !create) return;
    propertyLabel("");
    if (!ui::secondaryButton(idText, icons::kPlus, "New Script", {0.0f, metrics().inputHeight})) return;
    const std::string& name = ctx.scene->name(id);
    const std::string made = create(name.empty() ? std::string("NewScript") : name);
    if (made.empty()) return;
    source = made;
    ctx.commands->markEdit();
}

} // namespace ayana::editor
