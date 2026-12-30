#include "HierarchyPanel.h"

#include "ayana/assets/MapFile.h"
#include <ayana/scene/Ui.h>
#include <ayana/scene/ScriptList.h>
#include <imgui_internal.h>

#include "../app/EditorCommands.h"
#include "../app/BuiltinAssets.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/MenuModel.h"
#include "../app/ObjectKinds.h"
#include "../app/UiKinds.h"
#include "../app/References.h"
#include "../app/Widgets.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>

namespace ayana::editor {

const char* entityIcon(const scene::Scene& s, scene::EntityId id) {
    const scene::EntityKind kind = s.kind(id);
    if (kind == scene::EntityKind::Empty) {
        if (s.has<scene::AudioSource>(id) || s.has<scene::AudioZone>(id)) return icons::kVolume;
        if (s.has<scene::ParticleEmitter3D>(id)) return icons::kSparkles;
        if (s.has<scene::Environment3D>(id) || s.has<scene::Weather>(id)) return icons::kSun;
        if (s.has<scene::ReflectionProbe>(id)) return icons::kBox;
        if (s.has<scene::Decal>(id)) return icons::kImage;
        if (s.has<scene::Terrain3D>(id)) return icons::kMountain;
        if (s.has<scene::Water2D>(id) || s.has<scene::Haze2D>(id) || s.has<scene::Water3D>(id) || s.has<scene::Fluid>(id)) return icons::kWaves;
    }
    switch (kind) {
    case scene::EntityKind::Camera: return icons::kVideo;
    case scene::EntityKind::Light: return s.has<scene::Light2D>(id) || s.get<scene::Light>(id)->kind != scene::Light::Kind::Directional ? icons::kLightbulb : icons::kSun;
    case scene::EntityKind::Particles: return icons::kSparkles;
    case scene::EntityKind::Mesh: return icons::kBox;
    case scene::EntityKind::Folder: return icons::kFolder;
    case scene::EntityKind::Sprite: return icons::kImage;
    case scene::EntityKind::Tilemap: return icons::kGrid2x2;
    case scene::EntityKind::Empty: return icons::kHexagon;
    case scene::EntityKind::Ui:
        if (s.has<scene::UiCanvas>(id)) return icons::kAppWindow;
        if (s.has<scene::UiText>(id)) return icons::kType;
        if (s.has<scene::UiImage>(id)) return icons::kImage;
        return icons::kFrame;
    }
    return icons::kBox;
}

ImU32 entityIconColor(const scene::Scene& s, scene::EntityId id) { return kindColor(objectKind(s, id)).u32(); }

HierarchyPanel::HierarchyPanel(bool uiElements)
    : Panel(uiElements ? "UiElements" : "Hierarchy", uiElements ? "UI Elements" : "Hierarchy",
            uiElements ? icons::kLayers : icons::kNetwork),
      m_ui(uiElements) {}

std::vector<HeaderAction> HierarchyPanel::headerActions() const {
    return {{icons::kPlus, m_ui ? "Add an element" : "Create object"}, {icons::kEllipsisVertical, "More"}};
}

// The UI kinds, added under `parent` (none: the selection's canvas or the scene's first).
void HierarchyPanel::uiCreateItems(EditorContext& ctx, scene::EntityId parent) {
    if (ui::menuItem("Canvas")) m_pending = [&ctx] { createUiElement(ctx, EditorCommands::Create::UiCanvas, scene::kNoEntity); };
    ui::menuSeparator();
    for (const UiKind& k : uiKinds())
        if (ui::menuItem(k.label)) {
            const EditorCommands::Create what = k.create;
            m_pending = [&ctx, what, parent] { createUiElement(ctx, what, parent); };
        }
}

void HierarchyPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) m_showCreateMenu = true;
    if (index == 1) m_showMoreMenu = true;
}

namespace {

std::string lower(std::string v) {
    std::transform(v.begin(), v.end(), v.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return v;
}

bool hasComponent(const scene::Scene& s, scene::EntityId e, const std::string& type) {
    if (type == "camera") return s.has<scene::CameraComponent>(e);
    if (type == "light") return s.has<scene::Light>(e);
    if (type == "mesh") return s.has<scene::MeshRenderer>(e);
    if (type == "model") {
        const scene::MeshRenderer* mr = s.get<scene::MeshRenderer>(e);
        return mr && !mr->model.empty();
    }
    if (type == "sprite") return s.has<scene::SpriteRenderer>(e);
    if (type == "tilemap") return s.has<scene::Tilemap>(e);
    if (type == "rigidbody" || type == "body") return s.has<scene::RigidBody2D>(e);
    if (type == "collider") return s.has<scene::Collider2D>(e);
    if (type == "trigger") {
        const scene::Collider2D* c = s.get<scene::Collider2D>(e);
        return c && c->sensor;
    }
    if (type == "script" || type == "lua" || type == "csharp" || type == "cpp") {
        const scene::Scripts* list = s.get<scene::Scripts>(e);
        return list && std::any_of(list->entries.begin(), list->entries.end(), [type](const scene::ScriptEntry& entry) {
                   return type == "script" ||
                          entry.language == (type == "lua"      ? scene::ScriptLanguage::Lua
                                             : type == "csharp" ? scene::ScriptLanguage::CSharp
                                                                : scene::ScriptLanguage::Cpp);
               });
    }
    if (type == "audio") return s.has<scene::AudioSource>(e);
    if (type == "ui") return s.has<scene::UiCanvas>(e) || s.has<scene::UiRect>(e);
    if (type == "text") return s.has<scene::UiText>(e);
    if (type == "rotator") return s.has<scene::Rotator>(e);
    return false;
}

// Filter syntax: words match the name; "t:sprite" a component type; "tag:enemy" a tag.
// All terms must match (case-insensitive).
bool entityMatches(const scene::Scene& s, scene::EntityId e, const std::string& filter) {
    const scene::EntityInfo& info = s.info(e);
    std::istringstream terms(lower(filter));
    for (std::string term; terms >> term;) {
        if (term.rfind("t:", 0) == 0) {
            if (!hasComponent(s, e, term.substr(2))) return false;
        } else if (term.rfind("tag:", 0) == 0) {
            if (lower(info.tag) != term.substr(4)) return false;
        } else if (lower(info.name).find(term) == std::string::npos) {
            return false;
        }
    }
    return true;
}

} // namespace

bool HierarchyPanel::matchesFilter(const scene::Scene& s, scene::EntityId id) const {
    if (m_filter[0] == 0) return true;
    if (s.exists(id) && entityMatches(s, id, m_filter)) return true;
    for (scene::EntityId child : s.children(id))
        if (matchesFilter(s, child)) return true; // keep parents of matches
    return false;
}

bool HierarchyPanel::row(EditorContext&, const char* id, int depth, const char* glyph, ImU32 iconColor,
                         const char* label, bool selected, bool hasChildren, bool& expanded, bool bold,
                         const char* trailing, float trailingInset, bool faint, bool prefab) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, {w, m.rowHeight});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + w, pos.y + m.rowHeight};
    ui::rowBackground(dl, pos, max, selected, hovered);
    const float cy = pos.y + m.rowHeight * 0.5f;
    float x = pos.x + 8.0f + static_cast<float>(depth) * m.treeIndent;
    bool toggled = false;
    if (hasChildren) {
        const ImRect chev({x - 2.0f, pos.y}, {x + 14.0f, max.y});
        ui::rowChevron(dl, {x + 6.0f, cy}, expanded);
        if (clicked && chev.Contains(ImGui::GetIO().MousePos)) {
            expanded = !expanded;
            toggled = true;
        }
    }
    x += 20.0f;
    ui::drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize, iconColor);
    if (prefab) { // a dot at the icon's corner: part of a prefab instance (D-037)
        const ImVec2 at{x + m.iconSize - 1.0f, cy + m.iconSize * 0.5f - 1.0f};
        dl->AddCircleFilled(at, 4.0f, (selected ? c.bgSelected : hovered ? c.bgHover : c.bgPanel).u32());
        dl->AddCircleFilled(at, 2.5f, c.textPrimary.u32());
    }
    x += m.iconSize + 8.0f;
    ImFont* font = bold ? fonts().semibold : fonts().regular;
    const float fs = m.fontUi;
    const ImVec2 ts = ui::textSize(font, fs, label);
    // The name stops before the trailing label (or the row's end) with "…", and the pointer shows all of it (D-394).
    const ImVec2 rs = trailing ? ui::textSize(fonts().regular, m.fontCaption, trailing) : ImVec2{};
    const float trailingX = max.x - 10.0f - trailingInset - rs.x;
    const float room = (trailing ? trailingX - 8.0f : max.x - 4.0f - trailingInset) - x;
    const std::string shown = ui::shortened(font, fs, label, room);
    if (hovered && shown != label && !ui::anyPopupOpen() && ImGui::GetIO().MousePos.x < x + room) ImGui::SetTooltip("%s", label);
    ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)},
                 faint ? c.textMuted.u32() : selected ? c.textOnSelected.u32() : c.textPrimary.u32(), shown);
    if (trailing)
        ui::drawText(dl, fonts().regular, m.fontCaption, {trailingX, IM_ROUND(cy - rs.y * 0.5f)}, c.textFaint.u32(), trailing);
    return clicked && !toggled;
}

void HierarchyPanel::rowInteractions(EditorContext& ctx, scene::EntityId id, int depth, ImRect rect) {
    scene::Scene& s = *ctx.scene;
    EditorCommands& cmd = *ctx.commands;
    const ThemeMetrics& m = metrics();
    // Double-click renames.
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        m_renaming = id;
        m_renameFocus = true;
    }
    // Right-click: select and open the context menu.
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !ctx.isSelected(id)) ctx.selectOnly(id);
    if (ui::beginPopupContextItem("##ctx")) {
        contextMenu(ctx, id);
        ui::endPopup();
    }
    // Drag source: the entity.
    if (!isLocked(s, id) && ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) { // a locked element stays (D-128)
        ImGui::SetDragDropPayload(kPayloadEntity, &id, sizeof(id));
        if (s.exists(id)) ImGui::TextUnformatted(s.name(id).c_str());
        ImGui::EndDragDropSource();
    }
    // Drop target: top quarter = before, bottom quarter = after, middle = child.
    if (ImGui::BeginDragDropTarget()) {
        const float y = ImGui::GetIO().MousePos.y;
        const float t = (y - rect.Min.y) / ImMax(1.0f, rect.GetHeight());
        const int zone = t < 0.25f ? 0 : (t > 0.75f ? 2 : 1);
        const bool targetExists = s.exists(id);
        const scene::EntityId targetParent = s.parent(id);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 accent = colors().accent.u32();
        const float indentX = rect.Min.x + 8.0f + static_cast<float>(depth) * m.treeIndent + 20.0f;
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(
                kPayloadEntity, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
            scene::EntityId dragged;
            std::memcpy(&dragged, p->Data, sizeof(dragged));
            const bool valid = targetExists && !s.isDescendantOf(id, dragged);
            if (valid) {
                if (zone == 1) dl->AddRect(rect.Min, rect.Max, accent, m.radiusInput, 2.0f);
                else {
                    const float ly = zone == 0 ? rect.Min.y : rect.Max.y;
                    dl->AddLine({indentX, ly}, {rect.Max.x, ly}, accent, 2.0f);
                }
            }
            if (valid && p->IsDelivery()) {
                scene::EntityId parent = zone == 1 ? id : targetParent;
                scene::EntityId before = scene::kNoEntity;
                if (zone == 0) before = id;
                if (zone == 2) { // before the next sibling
                    const std::vector<scene::EntityId> sib = s.children(targetParent);
                    for (usize i = 0; i < sib.size(); ++i)
                        if (sib[i] == id && i + 1 < sib.size()) before = sib[i + 1];
                    if (before == dragged) return; // already there
                }
                m_pending = [&cmd, &ctx, dragged, parent, before] {
                    if (cmd.reparent(dragged, parent, before)) ctx.selected = dragged;
                };
                if (zone == 1) m_collapsed.erase(id);
            }
        }
        // An element from the Add Element panel: added inside the row's element (polish 3.13).
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadUiKind)) {
            EditorCommands::Create what;
            std::memcpy(&what, p->Data, sizeof(what));
            if (isUiElement(s, id)) {
                m_pending = [&ctx, what, id] { createUiElement(ctx, what, id); };
                m_collapsed.erase(id);
            }
        }
        // Assets dropped on a row: a texture becomes a child sprite.
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
            std::string path(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize));
            const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
            if (a && a->type == assets::AssetType::Texture) {
                const math::vec3 at = math::transformPoint(s.worldMatrix(id), {0, 0, 0});
                m_pending = [&cmd, path, id, at] { cmd.createSprite(path, id, at); };
                m_collapsed.erase(id);
            } else if (a && a->type == assets::AssetType::Model) {
                const math::vec3 at = math::transformPoint(s.worldMatrix(id), {0, 0, 0});
                m_pending = [&cmd, path, id, at] { cmd.createModel(path, id, at); };
                m_collapsed.erase(id);
            } else if (a && assets::isPrefabLike(a->type)) {
                const math::vec3 at = math::transformPoint(s.worldMatrix(id), {0, 0, 0});
                m_pending = [&cmd, path, id, at] { cmd.instantiatePrefab(path, id, at); };
                m_collapsed.erase(id);
            } else if (a && a->type == assets::AssetType::Material) {
                m_pending = [&cmd, path, id] { cmd.setMaterial(id, path); };
            } else if (a && a->type == assets::AssetType::Audio) { // add / set its Audio Source
                m_pending = [&cmd, &ctx, path, id] {
                    if (ctx.scene->exists(id)) {
                        cmd.markEdit();
                        scene::AudioSource* a = ctx.scene->get<scene::AudioSource>(id);
                        if (!a) a = &ctx.scene->set<scene::AudioSource>(id);
                        a->clip = path;
                        ctx.selected = id;
                    }
                };
            } else if (a && a->type == assets::AssetType::Flow && ctx.flow.script) { // the script it writes
                m_pending = [&cmd, &ctx, path, id] {
                    const auto script = ctx.flow.script(path);
                    if (!script) return log::warn("{} hasn't written a script yet", path);
                    if (!ctx.scene->exists(id)) return;
                    cmd.markEdit();
                    scene::addScript(*ctx.scene, id, script->first, script->second);
                    ctx.selected = id;
                };
            } else if (a && a->type == assets::AssetType::Script) { // add the script to the end of its list
                const bool csharp = a->extension == "cs";
                const std::string className = a->name; // a .cs file's class has the file's name (D-057)
                m_pending = [&cmd, &ctx, path, id, csharp, className] {
                    if (ctx.scene->exists(id)) {
                        cmd.markEdit();
                        scene::addScript(*ctx.scene, id,
                                         csharp ? scene::ScriptLanguage::CSharp : scene::ScriptLanguage::Lua,
                                         csharp ? className : path);
                        ctx.selected = id;
                    }
                };
            }
        }
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadBuiltin)) { // the engine's: a child mesh, or the default material
            const std::string name(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize));
            const math::vec3 at = math::transformPoint(s.worldMatrix(id), {0, 0, 0});
            m_pending = [&cmd, name, id, at] {
                if (cmd.createBuiltin(name, id, at) == scene::kNoEntity) cmd.setMaterial(id, builtinMaterial(name));
            };
            m_collapsed.erase(id);
        }
        ImGui::EndDragDropTarget();
    }
}

void selectReferences(EditorContext& ctx, std::vector<scene::EntityId> found, const std::string& what) {
    if (found.empty()) {
        log::info("Nothing in this scene uses {}", what);
        return;
    }
    log::info("{} object{} in this scene use{} {}: selected in the Hierarchy", found.size(), found.size() == 1 ? "" : "s", found.size() == 1 ? "s" : "", what);
    const scene::EntityId last = found.back();
    ctx.setSelection(std::move(found), last);
}

void editItems(EditorContext& ctx, const std::function<void(std::function<void()>)>& later) {
    EditorCommands& cmd = *ctx.commands;
    const bool any = cmd.hasSelection();
    if (ui::menuItem("Cut", "Mod+X", false, any)) later([&cmd] { cmd.cutSelected(); });
    if (ui::menuItem("Copy", "Mod+C", false, any)) cmd.copySelected();
    if (ui::menuItem("Paste", "Mod+V", false, cmd.canPaste())) later([&cmd, &ctx] { cmd.paste(ctx.scene->parent(ctx.selected)); });
}

void placeItems(EditorContext& ctx) {
    EditorCommands& cmd = *ctx.commands;
    const bool can = cmd.canPlaceSelection();
    if (ui::menuItem("Frame Selected", "F", false, cmd.hasSelection()) && ctx.frameSelected) ctx.frameSelected();
    if (ui::menuItem("Move to View", "Mod+Alt+F", false, can)) cmd.moveToView();
    if (ui::menuItem("Align with View", nullptr, false, can && !ctx.is2D())) cmd.alignWithView();
}

void HierarchyPanel::contextMenu(EditorContext& ctx, scene::EntityId id) {
    EditorCommands& cmd = *ctx.commands;
    const bool onEntity = ctx.scene->exists(id);
    const auto later = [this](std::function<void()> run) { m_pending = std::move(run); }; // once the tree is drawn
    editItems(ctx, later);
    if (ui::menuItem("Paste as Child", nullptr, false, onEntity && cmd.canPaste())) m_pending = [&cmd, id] { cmd.paste(id); };
    if (ui::menuItem("Rename", "F2", false, onEntity)) {
        m_renaming = id;
        m_renameFocus = true;
    }
    if (ui::menuItem("Duplicate", "Mod+D", false, onEntity)) m_pending = [&cmd] { cmd.duplicateSelected(); };
    if (ui::menuItem("Delete", "Del", false, onEntity)) m_pending = [&cmd] { cmd.deleteSelected(); };
    ui::menuSeparator();
    if (ui::menuItem("Select All", "Mod+A")) cmd.selectAll();
    if (ui::menuItem("Deselect All", "Mod+Shift+A", false, cmd.hasSelection())) cmd.deselectAll();
    if (ui::menuItem("Invert Selection")) cmd.invertSelection();
    if (ui::menuItem("Select Children", nullptr, false, onEntity && !ctx.scene->children(id).empty())) cmd.selectChildren();
    if (onEntity) {
        ui::menuSeparator();
        if (!m_ui) { // the row's eye and lock, for the selection (D-390)
            const bool hidden = hiddenInSceneSelf(*ctx.scene, id), locked = lockedSelf(*ctx.scene, id);
            if (ui::menuItem(hidden ? "Show in Scene" : "Hide in Scene", nullptr, false, !ctx.playing && !isUiElement(*ctx.scene, id)))
                m_pending = [&ctx, hidden] { setHiddenInScene(ctx, ctx.selectedEntities(), !hidden); };
            if (ui::menuItem(locked ? "Unlock" : "Lock", nullptr, false, !ctx.playing)) m_pending = [&ctx, locked] { setLocked(ctx, ctx.selectedEntities(), !locked); };
            ui::menuSeparator();
        }
        if (ui::menuItem("Find References In Scene")) selectReferences(ctx, objectsPointingTo(*ctx.scene, id), ctx.scene->name(id));
        ui::menuSeparator();
        // Prefabs (D-037).
        const bool instance = scene::instanceRoot(*ctx.scene, id) != scene::kNoEntity;
        const bool canvas = ctx.scene->has<scene::UiCanvas>(id) && scene::canvasOf(*ctx.scene, id) == id;
        const bool uiPart = !canvas && isUiElement(*ctx.scene, id) && !instance;
        if (ui::beginMenu("Prefab")) {
            if (ui::menuItem(canvas ? "Save as UI Document" : uiPart ? "Save as UI Component" : "Create Prefab", nullptr, false, !ctx.playing))
                m_pending = [&cmd, &ctx, id, uiPart] {
                    const std::string error = uiPart ? saveUiComponent(ctx, id) : cmd.createPrefab(id);
                    if (!error.empty()) log::error("{}: {}", uiPart ? "Save as UI Component" : "Create Prefab", error);
                };
            if (instance) {
                const std::string path = ctx.scene->get<scene::PrefabLink>(id)->prefab;
                ui::menuSeparator();
                const bool map = assets::madeElsewhere(path), spine = path.ends_with(".json"); // only its own program writes it (D-376, D-378)
                if (ui::menuItem(spine ? "Open Its File" : map ? "Open Map" : "Open Prefab") && ctx.openSceneAsset) ctx.openSceneAsset(path);
                if (ui::menuItem(spine ? "Select Its Asset" : map ? "Select Map Asset" : "Select Prefab Asset")) ctx.selectedAsset = path;
                ui::menuSeparator();
                if (ui::menuItem("Apply to Prefab", nullptr, false, !ctx.playing && !map))
                    m_pending = [&cmd, id] {
                        if (const std::string error = cmd.applyPrefab(id); !error.empty()) log::error("Apply Prefab: {}", error);
                    };
                if (ui::menuItem("Revert to Prefab", nullptr, false, !ctx.playing)) m_pending = [&cmd, id] { cmd.revertPrefab(id); };
                if (ui::menuItem("Unpack", nullptr, false, !ctx.playing)) m_pending = [&cmd, id] { cmd.unpackPrefab(id); };
            }
            ui::endMenu();
        }
    }
    ui::menuSeparator();
    if (m_ui) {
        if (ui::beginMenu(onEntity ? "Add Child" : "Add")) {
            uiCreateItems(ctx, onEntity ? id : scene::kNoEntity);
            ui::endMenu();
        }
    } else {
        if (onEntity && ui::menuItem("Empty Parent")) m_pending = [&cmd] { cmd.createEmptyParent(); };
        drawMenuItems(ctx.createMenu(onEntity));
    }
    ui::menuSeparator();
    placeItems(ctx);
}

void HierarchyPanel::drawEntity(EditorContext& ctx, scene::EntityId id, int depth) {
    scene::Scene& s = *ctx.scene;
    if (!s.exists(id) || !matchesFilter(s, id)) return;
    std::vector<scene::EntityId> kids = s.children(id);
    if (m_ui) std::erase_if(kids, [&](scene::EntityId k) { return !isUiElement(s, k); });
    const scene::Tilemap* tilemap = m_ui ? nullptr : s.get<scene::Tilemap>(id);
    const bool hasLayers = tilemap && !tilemap->layers.empty();
    const std::string& entityName = s.name(id);
    bool expanded = !m_collapsed.contains(id) || m_filter[0] != 0;
    const std::string rowId = "##e" + std::to_string(id.bits());
    const bool renaming = m_renaming == id;
    ImGui::PushID(static_cast<int>(id.index));
    const ImVec2 rowPos = ImGui::GetCursorScreenPos();
    // UI Elements: the element's kind on the right, or "hidden" (mockup 09).
    const char* trailing = m_ui ? (s.info(id).active ? uiTypeName(s, id) : "hidden") : nullptr;
    // Room on the right for the lock and the eye, and faint when the designer or the Scene view doesn't show it (D-128,
    // D-390). (Only on a row that shows them: pointed at, or locked / hidden / shown by the eye. Others keep the width.)
    const bool iconsShown = [&] {
        const ImVec2 p = ImGui::GetCursorScreenPos(), mouse = ImGui::GetIO().MousePos;
        const bool pointed = ImGui::IsWindowHovered() && mouse.x >= p.x && mouse.x < p.x + ImGui::GetContentRegionAvail().x &&
                             mouse.y >= p.y && mouse.y < p.y + metrics().rowHeight;
        return pointed || isLocked(s, id) || hiddenInSceneSelf(s, id) ||
               (m_ui && s.has<scene::UiEditorFlags>(id) && uiShownInDesignerSelf(s, id) != s.info(id).active);
    }();
    const float inset = iconsShown ? 44.0f : 0.0f;
    const bool faint = !ctx.playing && (m_ui ? !uiShownInDesigner(s, id) : hiddenInScene(s, id));
    const bool clicked = row(ctx, rowId.c_str(), depth, m_ui ? uiTypeIcon(s, id) : entityIcon(s, id),
                             m_ui ? colors().iconDefault.u32() : entityIconColor(s, id), renaming ? "" : entityName.c_str(),
                             ctx.isSelected(id), !kids.empty() || hasLayers, expanded, false, trailing, inset, faint, s.has<scene::PrefabLink>(id));
    const ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    if (m_scrollTo == id) { // selected elsewhere: into view
        if (!ImGui::GetCurrentWindow()->ClipRect.Contains(rect)) ImGui::SetScrollHereY(0.5f);
        m_scrollTo = scene::kNoEntity;
    }
    const bool toggled = rowToggles(ctx, id, rect, clicked);
    if (clicked && !toggled) clickRow(ctx, id);
    m_rowOrderNext.push_back(id);
    rowInteractions(ctx, id, depth, rect);
    if (renaming) {
        const ThemeMetrics& m = metrics();
        const float x = rowPos.x + 8.0f + static_cast<float>(depth) * m.treeIndent + 20.0f + m.iconSize + 4.0f;
        ImGui::SetCursorScreenPos({x, rowPos.y + 1.0f});
        if (m_renameFocus) {
            std::snprintf(m_renameBuf, sizeof(m_renameBuf), "%s", entityName.c_str());
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(rect.Max.x - x - 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4.0f, (m.rowHeight - 2.0f - m.fontUi) * 0.5f});
        const bool enter = ImGui::InputText("##rename", m_renameBuf, sizeof(m_renameBuf),
                                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        ImGui::PopStyleVar();
        const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape);
        const bool lostFocus = !m_renameFocus && !ImGui::IsItemActive();
        m_renameFocus = false;
        if (enter || lostFocus || cancel) {
            if (!cancel) {
                const std::string name = m_renameBuf;
                EditorCommands& cmd = *ctx.commands;
                m_pending = [&cmd, id, name] { cmd.rename(id, name); };
            }
            m_renaming = scene::kNoEntity;
        }
        ImGui::SetCursorScreenPos({rowPos.x, rect.Max.y});
    }
    ImGui::PopID();
    if (expanded) m_collapsed.erase(id);
    else m_collapsed.insert(id);
    if (!expanded) return;
    if (hasLayers) {
        // Tilemap layers (mockup 05): click to make a layer the one the tools paint into.
        scene::Tilemap& tm = *s.get<scene::Tilemap>(id);
        for (i32 i = static_cast<i32>(tm.layers.size()) - 1; i >= 0; --i) { // top layer first
            const scene::TileLayer& layer = tm.layers[static_cast<usize>(i)];
            const std::string lid = rowId + "/layer" + std::to_string(i);
            const std::string z = "z " + std::to_string(layer.order);
            bool unused = false;
            if (row(ctx, lid.c_str(), depth + 1, layer.visible ? icons::kLayers2 : icons::kEyeOff,
                    colors().iconDefault.u32(), layer.name.c_str(), ctx.selected == id && tm.activeLayer == i, false,
                    unused, false, z.c_str())) {
                ctx.selected = id;
                tm.activeLayer = i;
            }
        }
    }
    for (scene::EntityId k : kids) drawEntity(ctx, k, depth + 1);
}

bool HierarchyPanel::rowToggles(EditorContext& ctx, scene::EntityId id, ImRect rect, bool clicked) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const scene::Scene& s = *ctx.scene;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool rowHovered = ImGui::IsWindowHovered() && rect.Contains(mouse);
    const float cy = (rect.Min.y + rect.Max.y) * 0.5f;
    const bool ownLock = lockedSelf(s, id), inheritedLock = !ownLock && isLocked(s, id);
    const bool shown = m_ui ? uiShownInDesignerSelf(s, id) : !hiddenInSceneSelf(s, id);
    const bool eyeChanged = m_ui ? s.has<scene::UiEditorFlags>(id) && shown != s.info(id).active : !shown; // the eye differs from the game
    const bool uiHere = !m_ui && isUiElement(s, id); // its eye is in UI Elements, for the designer
    // Figma-like: both on hover; otherwise only what differs from the game (locked, or the eye changed). A row the
    // game hides already says "hidden".
    struct Toggle {
        const char* icon;
        bool show;
        bool strong; // set on this element (not only from a parent)
        const char* tip;
    };
    const Toggle toggles[2] = {
        {ownLock || inheritedLock ? icons::kLock : icons::kLockOpen, rowHovered || ownLock || inheritedLock, !inheritedLock,
         ownLock ? "Unlock" : inheritedLock ? "Locked by a parent" : "Lock: not picked, moved or edited"},
        {shown ? icons::kEye : icons::kEyeOff, (rowHovered || eyeChanged) && !uiHere, true,
         !m_ui ? (shown ? "Hide in the Scene view (the game still shows it)" : "Show in the Scene view")
         : shown ? (s.info(id).active ? "Hide in the designer (the game still shows it)" : "Hide again in the designer")
               : (s.info(id).active ? "Show in the designer" : "Show in the designer (the game still starts with it hidden)")},
    };
    bool hit = false;
    for (int i = 0; i < 2; ++i) {
        const Toggle& t = toggles[i];
        const ImVec2 center{rect.Max.x - 18.0f - static_cast<float>(1 - i) * 22.0f, cy};
        const ImRect area({center.x - 10.0f, rect.Min.y}, {center.x + 10.0f, rect.Max.y});
        const bool over = t.show && rowHovered && area.Contains(mouse);
        ui::debugRect(std::format("{}.{}", i == 0 ? "lock" : "eye", s.name(id)), area.Min, area.Max);
        if (t.show)
            ui::drawIcon(dl, t.icon, center, m.iconSize,
                         over ? c.textPrimary.u32() : t.strong ? c.textSecondary.u32() : c.textFaint.u32());
        if (over) ImGui::SetTooltip("%s", t.tip);
        if (clicked && over) {
            hit = true;
            if (ctx.playing) continue; // edit mode only, like other edits to the designer's view
            // On one of several selected objects, it's for all of them.
            const std::vector<scene::EntityId> targets = !m_ui && ctx.isSelected(id) ? ctx.selectedEntities() : std::vector<scene::EntityId>{id};
            if (i == 0 && !inheritedLock) m_pending = [&ctx, targets, ownLock] { setLocked(ctx, targets, !ownLock); };
            if (i == 1 && m_ui) m_pending = [&ctx, id] { toggleUiShownInDesigner(ctx, id); };
            if (i == 1 && !m_ui) m_pending = [&ctx, targets, shown] { setHiddenInScene(ctx, targets, shown); };
        }
    }
    return hit;
}

void HierarchyPanel::clickRow(EditorContext& ctx, scene::EntityId id) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyShift && ctx.scene->exists(ctx.selected)) { // a range of visible rows, from the primary
        const auto a = std::find(m_rowOrder.begin(), m_rowOrder.end(), ctx.selected);
        const auto b = std::find(m_rowOrder.begin(), m_rowOrder.end(), id);
        if (a != m_rowOrder.end() && b != m_rowOrder.end()) {
            std::vector<scene::EntityId> range(std::min(a, b), std::max(a, b) + 1);
            const scene::EntityId anchor = ctx.selected;
            ctx.setSelection(std::move(range), anchor);
            return;
        }
    }
    if (io.KeyCtrl || io.KeySuper) ctx.toggleSelected(id); // Cmd on macOS
    else ctx.selectOnly(id);
}

void HierarchyPanel::draw(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    m_rowOrder.swap(m_rowOrderNext);
    m_rowOrderNext.clear();
    EditorCommands& cmd = *ctx.commands;
    if (!m_ui && ctx.findRequest) {
        ctx.findRequest = false;
        ImGui::SetWindowFocus();
        m_focusFilter = true;
    }
    if (!m_ui && ctx.renameRequest) {
        ctx.renameRequest = false;
        if (ctx.scene->exists(ctx.selected)) {
            m_renaming = ctx.selected;
            m_renameFocus = true;
            // Make sure the row is visible.
            for (scene::EntityId p = ctx.scene->parent(ctx.selected); ctx.scene->exists(p); p = ctx.scene->parent(p))
                m_collapsed.erase(p);
        }
    }
    // Selected elsewhere (the canvas, the Scene view): expand its parents and scroll its row into view, once per
    // new selection (collapsing a parent afterwards stays collapsed).
    if (ctx.selected != m_revealed) {
        m_revealed = ctx.selected;
        if (ctx.scene->exists(ctx.selected)) {
            for (scene::EntityId p = ctx.scene->parent(ctx.selected); ctx.scene->exists(p); p = ctx.scene->parent(p))
                m_collapsed.erase(p);
            if (!m_ui) m_rootExpanded = true;
            m_scrollTo = ctx.selected;
        }
    }
    if (m_focusFilter) {
        ImGui::SetKeyboardFocusHere();
        m_focusFilter = false;
    }
    // First line: the filter and the panel's actions (+ Create, ⋮ More; D-080).
    ui::searchField("##filter", m_filter, sizeof(m_filter), m_ui ? "Filter elements" : "Filter objects",
                    ImGui::GetContentRegionAvail().x - actionsWidth() - 6.0f, m.fieldHeight);
    if (!m_ui && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ui::anyPopupOpen())
        ImGui::SetTooltip("A name, or t:Sprite for a component, tag:Enemy for a tag");
    ImGui::SameLine(0.0f, 6.0f);
    drawActions(ctx);
    ImGui::Dummy({0, 2.0f});

    // Header "+" and "More" popups (opened from onHeaderAction in this window's ID stack).
    if (ui::beginPopup("##createRoot")) {
        if (m_ui) uiCreateItems(ctx, isUiElement(*ctx.scene, ctx.selected) ? ctx.selected : scene::kNoEntity);
        else drawMenuItems(ctx.createMenu(false));
        ui::endPopup();
    }
    if (m_showCreateMenu) {
        openActionMenu("##createRoot");
        m_showCreateMenu = false;
    }
    if (m_showMoreMenu) {
        openActionMenu("##more");
        m_showMoreMenu = false;
    }
    if (ui::beginPopup("##more")) {
        if (ui::menuItem("Expand All")) m_collapsed.clear();
        if (ui::menuItem("Collapse All")) collapseAll(*ctx.scene);
        if (!m_ui) {
            ui::menuSeparator();
            if (ui::menuItem("Show All in Scene", nullptr, false, !ctx.playing && !hiddenObjects(*ctx.scene).empty())) setHiddenInScene(ctx, hiddenObjects(*ctx.scene), false);
            if (ui::menuItem("Unlock All", nullptr, false, !ctx.playing && !lockedObjects(*ctx.scene).empty())) setLocked(ctx, lockedObjects(*ctx.scene), false);
        }
        ui::endPopup();
    }

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    if (m_ui && ImGui::BeginChild("##tree", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
        // The UI canvases as roots: no scene row (mockup 09).
        bool any = false;
        for (const scene::EntityId id : ctx.scene->all())
            if (ctx.scene->has<scene::UiCanvas>(id) && scene::canvasOf(*ctx.scene, id) == id) {
                any = true;
                drawEntity(ctx, id, 0);
            }
        if (!any) {
            if (ui::emptyState(icons::kLayoutTemplate, "No UI in this scene", "Add a canvas, or open a UI document.",
                               {{"##newCanvas", icons::kPlus, "Create Canvas"}}) == 0)
                m_pending = [&ctx] { createUiElement(ctx, EditorCommands::Create::UiCanvas, scene::kNoEntity); };
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
            ctx.selected = scene::kNoEntity;
        if (ui::beginPopupContextWindow("##ctxEmpty", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            contextMenu(ctx, scene::kNoEntity);
            ui::endPopup();
        }
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
            m_renaming == scene::kNoEntity && ImGui::IsKeyPressed(ImGuiKey_Delete))
            m_pending = [&cmd] { cmd.deleteSelected(); };
        ImGui::Dummy({0, m.unit});
    } else if (!m_ui && ImGui::BeginChild("##tree", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
        bool rootExpanded = m_rootExpanded;
        const std::string sceneName = ctx.scene->name();
        if (row(ctx, "##scene", 0, icons::kCuboid, colors().iconDefault.u32(), sceneName.c_str(), false, true,
                rootExpanded, true))
            ctx.selected = scene::kNoEntity;
        m_rootExpanded = rootExpanded;
        // Dropping on the scene row moves the entity to the root (last).
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadEntity)) {
                scene::EntityId dragged;
                std::memcpy(&dragged, p->Data, sizeof(dragged));
                m_pending = [&cmd, dragged] { cmd.reparent(dragged, scene::kNoEntity, scene::kNoEntity); };
            }
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
                std::string path(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize));
                const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
                if (a && a->type == assets::AssetType::Texture)
                    m_pending = [&cmd, path] { cmd.createSprite(path); };
                else if (a && a->type == assets::AssetType::Audio)
                    m_pending = [&cmd, path] { cmd.createAudioSource(path); };
                else if (a && a->type == assets::AssetType::Model)
                    m_pending = [&cmd, path] { cmd.createModel(path); };
                else if (a && assets::isPrefabLike(a->type))
                    m_pending = [&cmd, path] { cmd.instantiatePrefab(path); };
            }
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadBuiltin))
                m_pending = [&cmd, name = std::string(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize))] { cmd.createBuiltin(name); };
            ImGui::EndDragDropTarget();
        }
        if (m_rootExpanded)
            for (scene::EntityId id : ctx.scene->children(scene::kNoEntity)) drawEntity(ctx, id, 1);
        // Click on empty space clears the selection; right-click there opens Create / Paste.
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
            ctx.selected = scene::kNoEntity;
        if (ui::beginPopupContextWindow("##ctxEmpty", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            contextMenu(ctx, scene::kNoEntity);
            ui::endPopup();
        }
        // Delete / Backspace while the tree has focus (also in the Edit menu).
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
            m_renaming == scene::kNoEntity && ImGui::IsKeyPressed(ImGuiKey_Delete))
            m_pending = [&cmd] { cmd.deleteSelected(); };
        ImGui::Dummy({0, m.unit});
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (m_pending) {
        auto run = std::move(m_pending);
        m_pending = nullptr;
        run();
    }
}

} // namespace ayana::editor
