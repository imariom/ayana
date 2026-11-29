#include "InspectorPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"
#include "HierarchyPanel.h"
#include "InspectorFields.h"

#include <ayana/core/Log.h>
#include <ayana/math/Math.h>
#include <ayana/reflect/Registry.h>
#include <ayana/scripting/ScriptProperties.h>

#include <imgui_internal.h>

#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <string>

namespace ayana::editor {

using namespace inspector;

namespace {

// Collider2D: the radius is for circles, the size for boxes and capsules.
bool colliderFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& c = *static_cast<const scene::Collider2D*>(object);
    if (f.name == "radius") return c.shape == scene::ColliderShape2D::Circle;
    if (f.name == "size") return c.shape != scene::ColliderShape2D::Circle;
    return true;
}

ImU32 componentIconColor(const reflect::TypeInfo& t) {
    const ThemeColors& c = colors();
    if (t.id == reflect::typeId<scene::Light>()) return c.iconLight.u32();
    if (t.id == reflect::typeId<scene::CameraComponent>()) return c.iconCamera.u32();
    if (t.id == reflect::typeId<scene::Tilemap>()) return c.iconTerrain.u32();
    if (t.id == reflect::typeId<scene::LuaScript>()) return c.iconLua.u32();
    if (t.id == reflect::typeId<scene::CSharpScript>()) return c.iconCSharp.u32();
    if (t.id == reflect::typeId<scene::NativeScript>()) return c.iconCpp.u32();
    return c.iconDefault.u32();
}

} // namespace

InspectorPanel::InspectorPanel() : Panel("Inspector", "Inspector", icons::kBox) {}

std::vector<HeaderAction> InspectorPanel::headerActions() const {
    return {{icons::kLockOpen, m_locked ? "Unlock" : "Lock to current selection", m_locked},
            {icons::kEllipsisVertical, "More"}};
}

void InspectorPanel::onHeaderAction(EditorContext& ctx, int index) {
    if (index == 0) {
        m_locked = !m_locked;
        m_lockedEntity = ctx.selected;
    }
}

// The Inspector draws with compact, VS Code-like metrics (D-076): smaller inputs, rows and text. ImGui's own
// widgets (text inputs, combos) follow through the frame padding, spacing and font pushed here.
void InspectorPanel::draw(EditorContext& ctx) {
    const ScopedMetrics compact(compactMetrics());
    const ThemeMetrics& m = metrics();
    ImGui::PushFont(fonts().regular, m.fontUi);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {7.0f, (m.inputHeight - m.fontUi) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.0f, 4.0f});
    drawContent(ctx);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
}

void InspectorPanel::drawContent(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const scene::EntityId id = m_locked ? m_lockedEntity : ctx.selected;
    scene::Scene& scn = *ctx.scene;
    if (!scn.exists(id)) {
        const char* msg = "Select an object in the Hierarchy to inspect it.";
        ImGui::Dummy({0, 12.0f});
        ui::text(msg, fonts().regular, m.fontUi, c.textMuted.u32());
        return;
    }
    if (id != m_lastEntity) m_modelPicked = false; // "Model" chosen but no file picked yet: per selection
    m_lastEntity = id;
    ImGui::PushID(static_cast<int>(id.index));

    // --- Header: active checkbox, name, copy ---
    {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float h = m.fieldHeight;
        ImGui::SetCursorScreenPos({start.x, start.y + (h - m.checkboxSize) * 0.5f});
        if (ui::checkbox("##active", scn.info(id).active))
            for (const scene::EntityId o : ctx.selectedEntities()) scn.info(o).active = scn.info(id).active;
        ImGui::SetCursorScreenPos({start.x + m.checkboxSize + 10.0f, start.y});
        char name[128];
        std::snprintf(name, sizeof(name), "%s", scn.info(id).name.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 40.0f);
        ImGui::PushFont(fonts().semibold, m.fontUi + 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, (h - m.fontUi - 1.0f) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusButton);
        ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
        if (ImGui::InputText("##name", name, sizeof(name))) scn.info(id).name = name;
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, start.y + 2.0f});
        if (ui::iconButton("##copy", icons::kCopy, m.iconButton + 2.0f, "Copy name")) ImGui::SetClipboardText(scn.info(id).name.c_str());
        ImGui::SetCursorScreenPos({start.x, start.y + h + 8.0f});
    }

    // --- Tag / Layer ---
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, "Tag");
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi + 0.5f,
                     {p.x, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)}, c.textSecondary.u32(), "Tag");
        ImGui::SetCursorScreenPos({p.x + 40.0f, p.y});
        const float fieldW = (avail - 40.0f - 52.0f - 8.0f) * 0.5f;
        // Tag: free text, with the common tags one click away.
        {
            char tag[64];
            std::snprintf(tag, sizeof(tag), "%s", scn.info(id).tag.c_str());
            ImGui::SetNextItemWidth(fieldW - 24.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, (m.inputHeight - m.fontUi) * 0.5f});
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput + 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
            if (ImGui::InputTextWithHint("##tag", "Untagged", tag, sizeof(tag)))
                for (const scene::EntityId o : ctx.selectedEntities()) scn.info(o).tag = tag;
            ImGui::SameLine(0.0f, 2.0f);
            if (ImGui::ArrowButton("##tags", ImGuiDir_Down)) ImGui::OpenPopup("##tagMenu");
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            if (ui::beginPopup("##tagMenu")) {
                for (const char* t : {"", "Player", "Enemy", "Collectible", "Ground", "Hazard", "Goal", "MainCamera"})
                    if (ui::menuItem(*t ? t : "Untagged", nullptr, scn.info(id).tag == t) && scn.info(id).tag != t) {
                        for (const scene::EntityId o : ctx.selectedEntities()) scn.info(o).tag = t;
                        ctx.commands->markEdit();
                    }
                ui::endPopup();
            }
        }
        ImGui::SameLine(0.0f, 10.0f);
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi + 0.5f,
                     {lp.x, IM_ROUND(lp.y + (m.inputHeight - ts.y) * 0.5f)}, c.textSecondary.u32(), "Layer");
        ImGui::SetCursorScreenPos({lp.x + 44.0f, lp.y});
        // Layer: the project's collision layers (D-041); unnamed slots stay hidden.
        auto layerName = [&](i32 l) -> std::string {
            const std::string& n = ctx.project && l >= 0 && l < 16 ? ctx.project->layerNames[static_cast<usize>(l)] : std::string();
            return !n.empty() ? n : l == 0 ? std::string("Default") : std::format("Layer {}", l);
        };
        const i32 current = scn.info(id).layer;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::BeginCombo("##layer", layerName(current).c_str())) {
            for (i32 l = 0; l < 16; ++l) {
                const bool named = l == 0 || (ctx.project && !ctx.project->layerNames[static_cast<usize>(l)].empty());
                if (!named && l != current) continue;
                if (ImGui::Selectable(std::format("{}  {}", l, layerName(l)).c_str(), l == current) && l != current) {
                    for (const scene::EntityId o : ctx.selectedEntities()) scn.info(o).layer = l;
                    ctx.commands->markEdit();
                }
            }
            ImGui::Separator();
            if (ImGui::Selectable("Edit Layers...") && ctx.openProjectSettings) ctx.openProjectSettings();
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Collision layer: which objects collide is set in Project Settings");
    }
    ImGui::Dummy({0, 6.0f});
    sectionDivider();

    // Prefab instance (D-037): the prefab, and Open / Select / Apply / Revert.
    const scene::EntityId prefabRoot = scene::instanceRoot(scn, id);
    const scene::Scene* prefab = nullptr;
    if (prefabRoot != scene::kNoEntity && ctx.prefabs) {
        const std::string path = scn.get<scene::PrefabLink>(id)->prefab;
        prefab = ctx.prefabs->get(path);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float bw = m.inputHeight + 4.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, {p.x + w - 4.0f * bw - 4.0f, p.y + m.inputHeight}, c.bgSelected.u32(), m.radiusInput + 1.0f);
        ui::drawIcon(dl, icons::kBox, {p.x + 14.0f, p.y + m.inputHeight * 0.5f}, m.iconSize, c.accent.u32());
        const std::string label = path.substr(path.find_last_of('/') + 1) + (prefab ? "" : "  (missing)") +
                                  (prefabRoot != id ? "  · part" : "");
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontUi + 0.5f, label);
        ui::drawText(dl, fonts().medium, m.fontUi + 0.5f, {p.x + 28.0f, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)},
                     c.textOnSelected.u32(), label);
        ImGui::SetCursorScreenPos({p.x + w - 4.0f * bw, p.y});
        if (ui::iconButton("##openprefab", icons::kFolderOpen, m.inputHeight, "Open Prefab") && ctx.openSceneAsset)
            ctx.openSceneAsset(path);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##selectprefab", icons::kSearch, m.inputHeight, "Select the prefab asset")) ctx.selectedAsset = path;
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::BeginDisabled(ctx.playing || !prefab);
        if (ui::iconButton("##applyprefab", icons::kUpload, m.inputHeight, "Apply: write this instance to the prefab"))
            if (const std::string error = ctx.commands->applyPrefab(id); !error.empty()) log::error("Apply Prefab: {}", error);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##revertprefab", icons::kRotateCw, m.inputHeight, "Revert to the prefab's values"))
            ctx.commands->revertPrefab(id);
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos({p.x, p.y + m.inputHeight + 8.0f});
        if (!scn.exists(id)) { // Revert can remove objects (not this one, but be safe)
            ImGui::PopID();
            return;
        }
        prefab = ctx.prefabs->get(scn.get<scene::PrefabLink>(id)->prefab); // Apply may have reloaded it
    }

    // Several objects selected: edits apply to each one that has the component.
    const std::vector<scene::EntityId> selectedNow = ctx.selectedEntities();
    if (selectedNow.size() > 1) {
        const std::string note = std::format("{} objects selected · edits apply to all of them", selectedNow.size());
        ui::text(note.c_str(), fonts().regular, m.fontCaption, c.textMuted.u32());
        ImGui::Dummy({0, 4.0f});
    }

    // --- Components: generated from reflection (D-035) ---
    const ThemeColors& tc = colors();
    ecs::World& world = scn.world();
    const reflect::TypeInfo* removeType = nullptr;
    for (const reflect::TypeInfo* t : reflect::registry().components()) {
        if (t->attributes.flag("Hidden")) continue; // EntityInfo, Hierarchy
        void* comp = t->component->get(world, id);
        if (!comp) continue;
        const bool isTransform = t->id == reflect::typeId<scene::Transform>();
        // Header: enable flag, icon, title, badge.
        bool* enabled = nullptr;
        if (const reflect::FieldInfo* f = t->field("enabled"); f && f->type->kind == reflect::Kind::Bool)
            enabled = static_cast<bool*>(f->get(comp));
        const bool enabledBefore = enabled && *enabled;
        std::string title(t->displayName);
        const char* badge = nullptr;
        ImU32 badgeColor = 0;
        if (t->id == reflect::typeId<scene::Collider2D>() && static_cast<scene::Collider2D*>(comp)->sensor) title = "Trigger 2D";
        if (t->id == reflect::typeId<scene::LuaScript>()) {
            const std::string& path = static_cast<scene::LuaScript*>(comp)->path;
            if (!path.empty()) title = path.substr(path.find_last_of('/') + 1);
            badge = "Lua";
            badgeColor = tc.iconLua.u32();
        }
        if (t->id == reflect::typeId<scene::CSharpScript>()) {
            const std::string& cls = static_cast<scene::CSharpScript*>(comp)->className;
            if (!cls.empty()) title = cls;
            badge = "C#";
            badgeColor = tc.iconCSharp.u32();
        }
        if (t->id == reflect::typeId<scene::NativeScript>()) {
            const std::string& cls = static_cast<scene::NativeScript*>(comp)->className;
            if (!cls.empty()) title = cls;
            badge = "C++";
            badgeColor = tc.iconCpp.u32();
        }
        if (t->id == reflect::typeId<scene::Rotator>()) {
            badge = "C++";
            badgeColor = tc.iconCpp.u32();
        }
        bool& expanded = m_expanded.try_emplace(t->id, true).first->second;
        bool remove = false;
        const std::string headerId(t->name);
        // Play mode: "Keep Values After Play" copies this component back to the scene on Stop.
        const bool kept = ctx.playing && ctx.keepsOnStop(id, t->id);
        if (kept) {
            badge = "KEEP";
            badgeColor = tc.accent.u32();
        }
        const std::function<void()> keepItem = [&] {
            if (!ctx.playing) return;
            if (ui::menuItem("Keep Values After Play", nullptr, kept)) {
                for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow) {
                    if (!t->component->has(world, o)) continue;
                    const std::pair key{scn.guid(o), static_cast<const void*>(t->id)};
                    if (kept) std::erase(ctx.keepOnStop, key);
                    else if (std::find(ctx.keepOnStop.begin(), ctx.keepOnStop.end(), key) == ctx.keepOnStop.end())
                        ctx.keepOnStop.push_back(key);
                }
            }
            ui::menuSeparator();
        };
        if (componentHeader(headerId.c_str(), expanded, enabled, iconByName(t->attributes.text("Icon")), componentIconColor(*t),
                            title.c_str(), badge, badgeColor, icons::kEllipsisVertical, isTransform ? nullptr : &remove,
                            keepItem)) {
            ImGui::PushID(headerId.c_str());
            if (t->id == reflect::typeId<scene::MeshRenderer>()) {
                drawMeshRenderer(ctx, *static_cast<scene::MeshRenderer*>(comp));
            } else if (t->id == reflect::typeId<scene::Tilemap>()) {
                drawTilemap(ctx, *static_cast<scene::Tilemap*>(comp));
            } else {
                // Copy each changed field to the other selected objects with this component.
                const FieldChanged propagate = [&](const reflect::FieldInfo& f) {
                    for (const scene::EntityId o : selectedNow)
                        if (o != id)
                            if (void* other = t->component->get(world, o)) reflect::copyValue(*f.type, f.get(other), f.get(comp));
                };
                // Prefab instances: mark the fields that differ from the prefab.
                const FieldMarked overridden = [&](const reflect::FieldInfo& f) {
                    return scene::isOverridden(scn, id, *prefab, *t, &f);
                };
                // Play mode: remember what the user changed (amber outline, note below).
                const FieldChanged changed = [&](const reflect::FieldInfo& f) {
                    if (selectedNow.size() > 1) propagate(f);
                    if (!ctx.playing) return;
                    for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow) {
                        const EditorContext::LiveEdit edit{scn.guid(o), t->id, std::string(f.name)};
                        if (std::find(ctx.liveEdits.begin(), ctx.liveEdits.end(), edit) == ctx.liveEdits.end())
                            ctx.liveEdits.push_back(edit);
                    }
                };
                const FieldMarked live = [&](const reflect::FieldInfo& f) { return ctx.playing && ctx.editedLive(id, t->id, f.name); };
                drawFields(ctx, *t, comp, t->id == reflect::typeId<scene::Collider2D>() ? colliderFieldVisible : nullptr,
                           changed, prefab ? overridden : FieldMarked{}, live);
                if (ctx.playing) {
                    std::string names;
                    int count = 0;
                    for (const reflect::FieldInfo& f : t->fields)
                        if (ctx.editedLive(id, t->id, f.name)) {
                            names += (names.empty() ? "" : ", ") + std::string(f.displayName);
                            ++count;
                        }
                    if (count) {
                        ImGui::Dummy({0.0f, 2.0f});
                        ui::text(std::format("{} changed in play mode{}", names, kept ? " (kept on Stop)" : ""), fonts().regular,
                                 m.fontUi + 0.5f, tc.playTint.u32());
                    }
                }
                if (t->id == reflect::typeId<scene::AudioSource>())
                    drawAudioSourceExtras(ctx, *static_cast<scene::AudioSource*>(comp));
                if (t->id == reflect::typeId<scene::LuaScript>())
                    drawLuaScriptExtras(ctx, id, *static_cast<scene::LuaScript*>(comp));
                if (t->id == reflect::typeId<scene::CSharpScript>()) {
                    auto& cs = *static_cast<scene::CSharpScript*>(comp);
                    drawCSharpScriptExtras(ctx, cs);
                    newScriptButton(ctx, id, "##newcs", cs.className, [&ctx](const std::string& n) {
                        return ctx.createCSharpScript ? ctx.createCSharpScript(n, {}) : std::string();
                    });
                }
                if (t->id == reflect::typeId<scene::NativeScript>()) {
                    auto& ns = *static_cast<scene::NativeScript*>(comp);
                    drawScriptClass(ctx, ns.className, ns.properties, ctx.nativeClasses, ctx.nativeStatus,
                                    "A class registered with AYANA_BEHAVIOUR in the project's Source/ module");
                    newScriptButton(ctx, id, "##newcpp", ns.className, ctx.createCppBehaviour);
                }
            }
            ImGui::PopID();
            ImGui::Dummy({0, 4.0f});
        }
        if (enabled && *enabled != enabledBefore) // the header's enable checkbox: to every selected object
            for (const scene::EntityId o : selectedNow)
                if (o != id)
                    if (void* other = t->component->get(world, o)) *static_cast<bool*>(t->field("enabled")->get(other)) = *enabled;
        sectionDivider();
        if (remove) removeType = t;
    }
    if (removeType) { // after the loop: removing invalidates the pool being drawn
        for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow)
            removeType->component->remove(world, o);
        ctx.commands->markEdit();
    }

    ImGui::Dummy({0, 6.0f});
    addComponentMenu(ctx, id);
    ImGui::PopID();
}

void InspectorPanel::addComponentMenu(EditorContext& ctx, scene::EntityId id) {
    const ThemeMetrics& m = metrics();
    if (ui::dashedButton("##addcomp", icons::kPlus, "Add Component", m.fieldHeight + 10.0f))
        ImGui::OpenPopup("##addComponent");
    ImGui::SetNextWindowSizeConstraints({ImGui::GetItemRectSize().x, 0.0f}, {FLT_MAX, FLT_MAX});
    if (!ImGui::BeginPopup("##addComponent")) return;
    // Every reflected component, grouped by its Category (in registration order).
    std::vector<std::string_view> categories;
    const auto all = reflect::registry().components();
    for (const reflect::TypeInfo* t : all) {
        if (t->attributes.flag("Hidden") || t->id == reflect::typeId<scene::Transform>()) continue;
        const std::string_view cat = t->attributes.text("Category");
        if (std::find(categories.begin(), categories.end(), cat) == categories.end()) categories.push_back(cat);
    }
    ecs::World& world = ctx.scene->world();
    const reflect::TypeInfo* added = nullptr;
    for (usize i = 0; i < categories.size(); ++i) {
        if (i) ImGui::Separator();
        const std::string cat(categories[i].empty() ? "Other" : categories[i]);
        ImGui::TextDisabled("%s", cat.c_str());
        for (const reflect::TypeInfo* t : all) {
            if (t->attributes.flag("Hidden") || t->id == reflect::typeId<scene::Transform>() ||
                t->attributes.text("Category") != categories[i])
                continue;
            const std::string label(t->displayName);
            if (ui::menuItem(label.c_str(), nullptr, false, !t->component->has(world, id))) added = t;
        }
    }
    if (added) {
        std::vector<scene::EntityId> targets = ctx.selectedEntities();
        if (targets.empty()) targets.push_back(id);
        for (const scene::EntityId o : targets) {
            if (added->component->has(world, o)) continue;
            void* c = added->component->add(world, o);
            if (added->id == reflect::typeId<scene::Tilemap>()) { // start with one layer to paint into
                auto& tm = *static_cast<scene::Tilemap*>(c);
                tm.layers.push_back({});
                tm.layers.back().name = "Ground";
                tm.layers.back().collision = true;
            }
        }
        m_expanded[added->id] = true;
        ctx.commands->markEdit();
    }
    ImGui::EndPopup();
}

void InspectorPanel::drawMeshRenderer(EditorContext& ctx, scene::MeshRenderer& mr) {
    const bool isModel = !mr.model.empty() || m_modelPicked;
    int mesh = isModel ? 2 : (mr.mesh == render::MeshId::Sphere ? 1 : 0);
    if (choiceRow("Mesh", mesh, {"Cube", "Sphere", "Model"})) {
        ctx.commands->markEdit();
        m_modelPicked = mesh == 2;
        if (mesh < 2) {
            mr.model.clear();
            mr.mesh = mesh == 1 ? render::MeshId::Sphere : render::MeshId::Cube;
        } else {
            mr.material.baseColor = {1.0f, 1.0f, 1.0f}; // models: base color is a tint
        }
    }
    if (isModel) {
        assetField(ctx, "Model", mr.model, assets::AssetType::Model);
        if (const render::CachedModel* cm = ctx.models && !mr.model.empty() ? ctx.models->get(mr.model) : nullptr) {
            const std::string info = cm->failed ? std::string("Failed to load (see Console)")
                                                : std::to_string(cm->parts.size()) + " materials · " +
                                                      std::to_string(cm->triangles) + " triangles";
            readonlyRow("Imported", icons::kBox, info.c_str());
        }
        colorRow("Tint", mr.material.baseColor);
    } else {
        const reflect::TypeInfo* mat = reflect::registry().get<render::Material>();
        if (mat) drawFields(ctx, *mat, &mr.material);
    }
}

void InspectorPanel::drawTilemap(EditorContext& ctx, scene::Tilemap& tm) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (assetField(ctx, "Tileset", tm.tileset, assets::AssetType::Texture) && ctx.textures) {
        // 16 px tiles (the sample art); per-tileset tile size arrives with tileset assets.
        if (const render::CachedTexture* t = ctx.textures->get(tm.tileset); t && !t->failed) {
            tm.columns = std::max<i32>(1, static_cast<i32>(t->width / 16));
            tm.rows = std::max<i32>(1, static_cast<i32>(t->height / 16));
        }
    }
    const std::string grid = std::to_string(tm.columns) + " × " + std::to_string(tm.rows) + " tiles";
    readonlyRow("Grid", icons::kGrid2x2, grid.c_str());

    // Layers (top first), like the Hierarchy: click to paint into it, eye to hide.
    ImGui::Dummy({0, 4.0f});
    propertyLabel("Layers");
    ImGui::NewLine();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 2.0f});
    for (i32 i = static_cast<i32>(tm.layers.size()) - 1; i >= 0; --i) {
        scene::TileLayer& layer = tm.layers[static_cast<usize>(i)];
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float rh = m.rowHeight;
        if (ImGui::InvisibleButton("##layer", {w - 30.0f, rh})) tm.activeLayer = i;
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool active = tm.activeLayer == i;
        if (active) {
            dl->AddRectFilled(p, {p.x + w, p.y + rh}, c.bgSelected.u32(), m.radiusInput);
            dl->AddRect(p, {p.x + w, p.y + rh}, c.accent.u32(), m.radiusInput);
        } else if (hovered) {
            dl->AddRectFilled(p, {p.x + w, p.y + rh}, c.bgHover.u32(), m.radiusInput);
        }
        const float cy = p.y + rh * 0.5f;
        ui::drawIcon(dl, icons::kLayers2, {p.x + 14.0f, cy}, m.iconSize - 1.0f, c.iconDefault.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, layer.name);
        ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {p.x + 30.0f, IM_ROUND(cy - ts.y * 0.5f)},
                     active ? c.textOnSelected.u32() : c.textPrimary.u32(), layer.name);
        const std::string info = "z " + std::to_string(layer.order) + "  ·  " + std::to_string(layer.size()) + " tiles";
        const ImVec2 is = ui::textSize(fonts().regular, m.fontCaption, info);
        ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + w - is.x - 38.0f, IM_ROUND(cy - is.y * 0.5f)},
                     c.textFaint.u32(), info);
        ImGui::SetCursorScreenPos({p.x + w - 28.0f, p.y + (rh - 26.0f) * 0.5f});
        if (ui::iconButton("##vis", layer.visible ? icons::kEye : icons::kEyeOff, 26.0f,
                           layer.visible ? "Hide layer" : "Show layer"))
            layer.visible = !layer.visible;
        ImGui::SetCursorScreenPos({p.x, p.y + rh + 2.0f});
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy({0, 4.0f});
    if (ui::secondaryButton("##addlayer", icons::kPlus, "Layer", {0.0f, m.inputHeight})) {
        scene::TileLayer layer;
        layer.name = "Layer " + std::to_string(tm.layers.size() + 1);
        layer.order = tm.layers.empty() ? 0 : tm.layers.back().order + 5;
        tm.layers.push_back(std::move(layer));
        tm.activeLayer = static_cast<i32>(tm.layers.size()) - 1;
    }
    ImGui::SameLine(0.0f, 8.0f);
    const bool canRemove = tm.layers.size() > 1 && tm.active();
    if (ui::secondaryButton("##removelayer", icons::kTrash, "Remove", {0.0f, m.inputHeight}, !canRemove) &&
        canRemove) {
        tm.layers.erase(tm.layers.begin() + tm.activeLayer);
        tm.activeLayer = std::min(tm.activeLayer, static_cast<i32>(tm.layers.size()) - 1);
    }
    // Active layer settings.
    if (scene::TileLayer* layer = tm.active()) {
        ImGui::Dummy({0, 6.0f});
        ImGui::PushID("activeLayer");
        propertyLabel("Layer Name");
        char name[64];
        std::snprintf(name, sizeof(name), "%s", layer->name.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        {
            FieldStyle fs;
            if (ImGui::InputText("##name", name, sizeof(name))) layer->name = name;
        }
        float order = static_cast<float>(layer->order);
        if (floatRow("Order", order, 0.1f, -1000.0f, 1000.0f, "%.0f"))
            layer->order = static_cast<i32>(std::lround(order));
        propertyLabel("Collision");
        ui::checkbox("##collision", layer->collision);
        ImGui::PopID();
    }
}

void InspectorPanel::drawAudioSourceExtras(EditorContext& ctx, scene::AudioSource& src) {
    // Preview in the editor (Play mode drives the real voice).
    if (!ctx.audio || ctx.playing) return;
    const ThemeMetrics& m = metrics();
    propertyLabel("");
    const bool previewing = ctx.audio->isPlaying(m_preview);
    if (ui::secondaryButton("##preview", previewing ? icons::kSquare : icons::kPlay, previewing ? "Stop" : "Preview",
                            {0.0f, m.inputHeight}, src.clip.empty())) {
        ctx.audio->stop(m_preview);
        m_preview = previewing ? audio::Voice{} : ctx.audio->play(src.clip, {.volume = src.volume, .pitch = src.pitch});
    }
}

void InspectorPanel::drawLuaScriptExtras(EditorContext& ctx, scene::EntityId id, scene::LuaScript& sc) {
    const ThemeMetrics& m = metrics();
    drawScriptProperties(ctx, sc);
    if (sc.path.empty()) {
        propertyLabel("");
        if (ui::secondaryButton("##newscript", icons::kPlus, "New Script", {0.0f, m.inputHeight}) && ctx.createScriptAsset) {
            const std::string& name = ctx.scene->name(id);
            const std::string path = ctx.createScriptAsset(name.empty() ? "NewScript" : name);
            if (!path.empty()) {
                sc.path = path;
                ctx.commands->markEdit();
            }
        }
    }
}

namespace {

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

void InspectorPanel::drawScriptProperties(EditorContext& ctx, scene::LuaScript& sc) {
    if (sc.path.empty() || !ctx.assets) return;
    const assets::AssetInfo* asset = ctx.assets->find(sc.path);
    if (!asset) return;
    ScriptDecls& decls = m_scriptDecls[sc.path];
    if (decls.modified != asset->modified) { // (re)parse when the file changes
        decls = {};
        decls.modified = asset->modified;
        std::ifstream f(ctx.assets->absolutePath(sc.path), std::ios::binary);
        const std::string source(std::istreambuf_iterator<char>(f), {});
        decls.properties = scripting::parseScriptProperties(source, &decls.problems);
    }
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (decls.properties.empty() && decls.problems.empty()) return;
    drawPropertyOverrides(ctx, sc.properties, decls.properties);
    for (const std::string& problem : decls.problems)
        ui::text(problem.c_str(), fonts().regular, m.fontCaption, c.textMuted.u32());
}

// Script properties (Lua or C#): each default, or this object's override of it (accent marker, reset button).
// Only values that differ from the default are stored, so scene files stay small and follow later default changes.
void InspectorPanel::drawPropertyOverrides(EditorContext& ctx, std::vector<scene::ScriptProperty>& overrides,
                                           const std::vector<scene::ScriptProperty>& defaults) {
    if (defaults.empty()) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::Dummy({0, 4.0f});
    ui::text("Properties", fonts().semibold, m.fontUi, c.textSecondary.u32());
    ImGui::Dummy({0, 2.0f});
    for (const scene::ScriptProperty& def : defaults) {
        const scene::ScriptProperty* over = nullptr;
        for (const scene::ScriptProperty& p : overrides)
            if (p.name == def.name) over = &p;
        if (over && over->type != def.type) over = nullptr; // the script changed the property's type
        scene::ScriptProperty value = over ? *over : def;
        const std::string label = propertyLabelText(def.name);
        ImGui::PushID(def.name.c_str());
        // Overridden values: an accent marker before the label, and a reset button after the field.
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        if (over)
            ImGui::GetWindowDrawList()->AddRectFilled({rowStart.x - 6.0f, rowStart.y + 4.0f},
                                                      {rowStart.x - 4.0f, rowStart.y + m.inputHeight - 4.0f},
                                                      c.accent.u32(), 1.0f);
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
                FieldStyle fs;
                if (ui::dragFloat("##n", &v, 0.05f, 0.0f, 0.0f, "%.3g")) {
                    value.number = v;
                    changed = true;
                }
                break;
            }
            case scene::ScriptValueType::Bool: changed = ui::checkbox("##b", value.flag); break;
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
            if (ui::iconButton("##reset", icons::kRotateCw, m.inputHeight, "Reset to the script's default")) {
                std::erase_if(overrides, [&](const scene::ScriptProperty& p) { return p.name == def.name; });
                ctx.commands->markEdit();
            }
        }
        if (changed) {
            // Store only values that differ from the script's default: scene files stay small and
            // follow later changes to the defaults.
            std::erase_if(overrides, [&](const scene::ScriptProperty& p) { return p.name == def.name; });
            if (!sameValue(value, def)) {
                value.name = def.name;
                overrides.push_back(value);
            }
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
                                : cls             ? className
                                                  : className + " (not found)";
    {
        FieldStyle fs;
        if (ImGui::BeginCombo("##class", preview.c_str())) {
            for (const auto& info : classes)
                if (ImGui::Selectable(info.name.c_str(), info.name == className) && info.name != className) {
                    className = info.name;
                    overrides.clear(); // another class: its own defaults
                    ctx.commands->markEdit("Set script class to " + info.name);
                }
            if (classes.empty()) ImGui::TextDisabled("%s", status.empty() ? "No classes" : status.c_str());
            ImGui::EndCombo();
        }
    }
    if (classes.empty() && !status.empty()) ui::text(status.c_str(), fonts().regular, m.fontCaption, c.textMuted.u32());
    if (cls) drawPropertyOverrides(ctx, overrides, cls->properties);
}

void InspectorPanel::drawCSharpScriptExtras(EditorContext& ctx, scene::CSharpScript& sc) {
    drawScriptClass(ctx, sc.className, sc.properties, ctx.csharpClasses, ctx.csharpStatus,
                    "A class deriving from Ayana.Behaviour in the project's .cs files");
}

// An empty C# / C++ Script: a button that creates a script named after the object and picks it (D-062).
bool InspectorPanel::newScriptButton(EditorContext& ctx, scene::EntityId id, const char* idText, std::string& className,
                                     const std::function<std::string(const std::string&)>& create) {
    if (!className.empty() || !create) return false;
    propertyLabel("");
    if (!ui::secondaryButton(idText, icons::kPlus, "New Script", {0.0f, metrics().inputHeight})) return false;
    const std::string& name = ctx.scene->name(id);
    const std::string cls = create(name.empty() ? std::string("NewScript") : name);
    if (cls.empty()) return false;
    className = cls;
    ctx.commands->markEdit();
    return true;
}

} // namespace ayana::editor
