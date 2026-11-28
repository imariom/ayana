#include "InspectorPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"
#include "HierarchyPanel.h"

#include <ayana/core/Log.h>
#include <ayana/math/Math.h>

#include <imgui_internal.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace ayana::editor {

namespace {

constexpr float kLabelWidth = 96.0f;

void sectionDivider() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImGui::GetWindowDrawList()->AddLine({w->Pos.x, p.y}, {w->Pos.x + w->Size.x, p.y}, colors().borderPanel.u32());
    ImGui::Dummy({0, 6.0f});
}

// Collapsible component header: chevron, optional enable checkbox, icon, title, badge, trailing icon.
bool componentHeader(const char* id, bool& open, bool* enabled, const char* glyph, ImU32 iconColor, const char* title,
                     const char* badge, ImU32 badgeColor, const char* trailingIcon) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = m.componentRow + 4.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = pos.y + h * 0.5f;
    float x = pos.x;

    ImGui::SetCursorScreenPos({x, pos.y});
    if (ImGui::InvisibleButton("##chev", {16.0f, h})) open = !open;
    ui::drawIcon(dl, open ? icons::kChevronDown : icons::kChevronRight, {x + 7.0f, cy}, 13.0f, c.textSecondary.u32());
    x += 20.0f;
    if (enabled) {
        ImGui::SetCursorScreenPos({x, cy - m.checkboxSize * 0.5f});
        ui::checkbox("##enabled", *enabled);
        x += m.checkboxSize + 10.0f;
    }
    if (glyph) {
        ui::drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize, iconColor);
        x += m.iconSize + 10.0f;
    }
    if (badge) {
        ImFont* mono = fonts().monoMedium;
        const ImVec2 bs = ui::textSize(mono, m.fontMono, badge);
        ui::drawText(dl, mono, m.fontMono, {x, IM_ROUND(cy - bs.y * 0.5f)}, badgeColor, badge);
        x += bs.x + 8.0f;
    }
    ImFont* font = fonts().semibold;
    const float fs = m.fontUi + 0.5f;
    const ImVec2 ts = ui::textSize(font, fs, title);
    ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), title);
    // Rest of the row toggles too.
    const float restX = x;
    ImGui::SetCursorScreenPos({restX, pos.y});
    if (ImGui::InvisibleButton("##title", {ImMax(1.0f, w - (restX - pos.x) - 32.0f), h})) open = !open;
    if (trailingIcon) {
        ImGui::SetCursorScreenPos({pos.x + w - m.iconButton, cy - m.iconButton * 0.5f});
        ui::iconButton("##more", trailingIcon, m.iconButton, "More");
    }
    ImGui::SetCursorScreenPos({pos.x, pos.y + h});
    ImGui::Dummy({0, 0});
    ImGui::PopID();
    return open;
}

void propertyLabel(const char* label) {
    const ThemeMetrics& m = metrics();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, label);
    ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi + 0.5f,
                 {pos.x, IM_ROUND(pos.y + (m.inputHeight - ts.y) * 0.5f)}, colors().textSecondary.u32(), label);
    ImGui::SetCursorScreenPos({pos.x + kLabelWidth, pos.y});
}

// Pushes the field style (mono font, input height, radius) for number fields.
struct FieldStyle {
    FieldStyle() {
        const ThemeMetrics& m = metrics();
        ImGui::PushFont(fonts().mono, m.fontMono + 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - (m.fontMono + 0.5f)) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput + 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Border, colors().borderControl.u32());
    }
    ~FieldStyle() {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
    }
    FieldStyle(const FieldStyle&) = delete;
    FieldStyle& operator=(const FieldStyle&) = delete;
};

bool vec3Row(const char* label, math::vec3& v, float speed, const char* fmt) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(label);
    propertyLabel(label);
    const float avail = ImGui::GetContentRegionAvail().x;
    const float letterW = 16.0f;
    const float gap = 6.0f;
    const float fieldW = (avail - 3.0f * letterW - 2.0f * gap) / 3.0f;
    const char* letters[3] = {"X", "Y", "Z"};
    const ImU32 cols[3] = {c.fieldX.u32(), c.fieldY.u32(), c.fieldZ.u32()};
    bool changed = false;
    for (int i = 0; i < 3; ++i) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ui::textSize(fonts().monoMedium, m.fontMono, letters[i]);
        ui::drawText(ImGui::GetWindowDrawList(), fonts().monoMedium, m.fontMono,
                     {p.x + 2.0f, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)}, cols[i], letters[i]);
        ImGui::SetCursorScreenPos({p.x + letterW, p.y});
        ImGui::SetNextItemWidth(fieldW);
        FieldStyle fs;
        ImGui::PushID(i);
        changed |= ui::dragFloat("##v", &v[i], speed, 0.0f, 0.0f, fmt);
        ImGui::PopID();
        if (i < 2) ImGui::SameLine(0.0f, gap);
    }
    ImGui::PopID();
    return changed;
}

bool floatRow(const char* label, float& v, float speed, float lo, float hi, const char* fmt) {
    ImGui::PushID(label);
    propertyLabel(label);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    FieldStyle fs;
    const bool changed = ui::dragFloat("##f", &v, speed, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopID();
    return changed;
}

bool colorRow(const char* label, math::vec3& col) {
    ImGui::PushID(label);
    propertyLabel(label);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    FieldStyle fs;
    const bool changed = ImGui::ColorEdit3("##c", &col.x, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoLabel);
    ImGui::PopID();
    return changed;
}

void readonlyRow(const char* label, const char* glyph, const char* value) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    propertyLabel(label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, {pos.x + w, pos.y + m.inputHeight}, c.bgInput.u32(), m.radiusInput + 1.0f);
    dl->AddRect(pos, {pos.x + w, pos.y + m.inputHeight}, c.borderControl.u32(), m.radiusInput + 1.0f);
    float x = pos.x + 10.0f;
    if (glyph) {
        ui::drawIcon(dl, glyph, {x + 7.0f, pos.y + m.inputHeight * 0.5f}, m.iconSize - 1.0f, c.iconDefault.u32());
        x += 22.0f;
    }
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, value);
    ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {x, IM_ROUND(pos.y + (m.inputHeight - ts.y) * 0.5f)},
                 c.textPrimary.u32(), value);
    ImGui::Dummy({w, m.inputHeight});
}

bool comboField(const char* id, const char* value, float width) {
    const ThemeMetrics& m = metrics();
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, (m.inputHeight - m.fontUi) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput + 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, colors().borderControl.u32());
    ImGui::PushStyleColor(ImGuiCol_Button, colors().bgInput.u32());
    const bool open = ImGui::BeginCombo(id, value);
    if (open) {
        ImGui::Selectable(value, true);
        ImGui::EndCombo();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    return open;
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

void InspectorPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const scene::EntityId id = m_locked ? m_lockedEntity : ctx.selected;
    scene::Entity* e = ctx.scene->get(id);
    if (!e) {
        const char* msg = "Select an object in the Hierarchy to inspect it.";
        ImGui::Dummy({0, 12.0f});
        ui::text(msg, fonts().regular, m.fontUi, c.textMuted.u32());
        return;
    }
    ImGui::PushID(static_cast<int>(id));

    // --- Header: active checkbox, name, copy ---
    {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float h = m.fieldHeight;
        ImGui::SetCursorScreenPos({start.x, start.y + (h - m.checkboxSize) * 0.5f});
        ui::checkbox("##active", e->active);
        ImGui::SetCursorScreenPos({start.x + m.checkboxSize + 10.0f, start.y});
        char name[128];
        std::snprintf(name, sizeof(name), "%s", e->name.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 40.0f);
        ImGui::PushFont(fonts().semibold, m.fontUi + 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, (h - m.fontUi - 1.0f) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusButton);
        ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
        if (ImGui::InputText("##name", name, sizeof(name))) e->name = name;
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, start.y + 2.0f});
        if (ui::iconButton("##copy", icons::kCopy, m.iconButton + 2.0f, "Copy name")) ImGui::SetClipboardText(e->name.c_str());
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
        comboField("##tag", "Untagged", fieldW);
        ImGui::SameLine(0.0f, 10.0f);
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi + 0.5f,
                     {lp.x, IM_ROUND(lp.y + (m.inputHeight - ts.y) * 0.5f)}, c.textSecondary.u32(), "Layer");
        ImGui::SetCursorScreenPos({lp.x + 44.0f, lp.y});
        comboField("##layer", "Default", ImGui::GetContentRegionAvail().x);
    }
    ImGui::Dummy({0, 6.0f});
    sectionDivider();

    // --- Transform ---
    static bool transformOpen = true;
    if (componentHeader("transform", transformOpen, nullptr, nullptr, 0, "Transform", nullptr, 0, icons::kCircleHelp)) {
        scene::Transform& t = e->transform;
        vec3Row("Position", t.position, 0.05f, "%.2f");
        math::vec3 euler = math::toEuler(t.rotation);
        math::vec3 deg{math::degrees(euler.x), math::degrees(euler.y), math::degrees(euler.z)};
        if (vec3Row("Rotation", deg, 0.5f, "%.1f"))
            t.rotation = math::quat::fromEuler({math::radians(deg.x), math::radians(deg.y), math::radians(deg.z)});
        vec3Row("Scale", t.scale, 0.01f, "%.2f");
        ImGui::Dummy({0, 4.0f});
    }
    sectionDivider();

    if (e->meshRenderer) {
        static bool open = true;
        bool enabled = true;
        if (componentHeader("mesh", open, &enabled, icons::kBox, c.iconDefault.u32(), "Mesh Renderer", nullptr, 0,
                            icons::kEllipsisVertical)) {
            readonlyRow("Mesh", icons::kBox, "Cube");
            colorRow("Base Color", e->meshRenderer->material.baseColor);
            floatRow("Metallic", e->meshRenderer->material.metallic, 0.01f, 0.0f, 1.0f, "%.2f");
            floatRow("Roughness", e->meshRenderer->material.roughness, 0.01f, 0.04f, 1.0f, "%.2f");
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    if (e->sprite) {
        static bool open = true;
        bool enabled = true;
        scene::SpriteRenderer& sr = *e->sprite;
        if (componentHeader("sprite", open, &enabled, icons::kSquare, c.iconDefault.u32(), "Sprite Renderer", nullptr, 0,
                            icons::kEllipsisVertical)) {
            readonlyRow("Texture", icons::kSquare, sr.texture.c_str());
            auto intRow = [&](const char* label, i32& v, i32 lo, i32 hi) {
                float f = static_cast<float>(v);
                if (floatRow(label, f, 0.1f, static_cast<float>(lo), static_cast<float>(hi), "%.0f"))
                    v = static_cast<i32>(std::lround(f));
            };
            intRow("Columns", sr.columns, 1, 64);
            intRow("Rows", sr.rows, 1, 64);
            intRow("First Frame", sr.firstFrame, 0, sr.columns * sr.rows - 1);
            intRow("Frame Count", sr.frameCount, 1, sr.columns * sr.rows);
            floatRow("FPS", sr.fps, 0.1f, 0.0f, 60.0f, "%.1f");
            intRow("Order", sr.order, -1000, 1000);
            floatRow("Pixels/Unit", sr.pixelsPerUnit, 0.5f, 1.0f, 512.0f, "%.0f");
            ImGui::PushID("tint");
            propertyLabel("Tint");
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            {
                FieldStyle fs;
                ImGui::ColorEdit4("##c", &sr.color.x, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoLabel |
                                                         ImGuiColorEditFlags_AlphaBar);
            }
            ImGui::PopID();
            propertyLabel("Flip X");
            ui::checkbox("##flipx", sr.flipX);
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    if (e->tilemap) {
        static bool open = true;
        bool enabled = true;
        scene::Tilemap& tm = *e->tilemap;
        if (componentHeader("tilemap", open, &enabled, icons::kGrid2x2, c.iconTerrain.u32(), "Tilemap", nullptr, 0,
                            icons::kEllipsisVertical)) {
            readonlyRow("Tileset", icons::kSquare, tm.tileset.c_str());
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
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    // Enum picker drawn like the other fields; returns true on change.
    auto choice = [&](const char* label, int& value, std::initializer_list<const char*> names) {
        ImGui::PushID(label);
        propertyLabel(label);
        const ThemeMetrics& mm = metrics();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, (mm.inputHeight - mm.fontUi) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, mm.radiusInput);
        ImGui::PushStyleColor(ImGuiCol_Border, colors().borderControl.u32());
        const char* current = value >= 0 && value < static_cast<int>(names.size()) ? names.begin()[value] : "?";
        bool changed = false;
        if (ImGui::BeginCombo("##c", current)) {
            int i = 0;
            for (const char* n : names) {
                if (ImGui::Selectable(n, i == value)) {
                    value = i;
                    changed = true;
                }
                ++i;
            }
            ImGui::EndCombo();
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PopID();
        return changed;
    };
    if (e->rigidBody2D) {
        static bool open = true;
        bool enabled = true;
        scene::RigidBody2D& rb = *e->rigidBody2D;
        if (componentHeader("rigidbody2d", open, &enabled, icons::kActivity, c.iconDefault.u32(), "Rigidbody 2D", nullptr,
                            0, icons::kEllipsisVertical)) {
            int type = static_cast<int>(rb.type);
            if (choice("Body Type", type, {"Static", "Kinematic", "Dynamic"}))
                rb.type = static_cast<physics::BodyType>(type);
            floatRow("Gravity Scale", rb.gravityScale, 0.02f, -10.0f, 10.0f, "%.2f");
            floatRow("Linear Damping", rb.linearDamping, 0.02f, 0.0f, 50.0f, "%.2f");
            propertyLabel("Fixed Rotation");
            ui::checkbox("##fixedrot", rb.fixedRotation);
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    if (e->collider2D) {
        static bool open = true;
        bool enabled = true;
        scene::Collider2D& col = *e->collider2D;
        if (componentHeader("collider2d", open, &enabled, icons::kShield, c.iconDefault.u32(),
                            col.sensor ? "Trigger 2D" : "Collider 2D", nullptr, 0, icons::kEllipsisVertical)) {
            int shape = static_cast<int>(col.shape);
            if (choice("Shape", shape, {"Box", "Circle", "Capsule"})) col.shape = static_cast<scene::ColliderShape2D>(shape);
            if (col.shape == scene::ColliderShape2D::Circle) {
                floatRow("Radius", col.radius, 0.01f, 0.01f, 100.0f, "%.2f");
            } else {
                math::vec3 size{col.size.x, col.size.y, 0.0f};
                if (vec3Row("Size", size, 0.01f, "%.2f")) col.size = {std::max(0.01f, size.x), std::max(0.01f, size.y)};
            }
            math::vec3 offset{col.offset.x, col.offset.y, 0.0f};
            if (vec3Row("Offset", offset, 0.01f, "%.2f")) col.offset = {offset.x, offset.y};
            floatRow("Friction", col.friction, 0.01f, 0.0f, 2.0f, "%.2f");
            floatRow("Bounciness", col.restitution, 0.01f, 0.0f, 1.5f, "%.2f");
            floatRow("Density", col.density, 0.02f, 0.0f, 100.0f, "%.2f");
            propertyLabel("Is Trigger");
            ui::checkbox("##sensor", col.sensor);
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    if (e->light) {
        static bool open = true;
        bool enabled = true;
        if (componentHeader("light", open, &enabled, icons::kSun, c.iconLight.u32(), "Directional Light", nullptr, 0,
                            icons::kEllipsisVertical)) {
            colorRow("Color", e->light->color);
            floatRow("Intensity", e->light->intensity, 0.02f, 0.0f, 20.0f, "%.2f");
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    if (e->camera) {
        static bool open = true;
        bool enabled = true;
        if (componentHeader("camera", open, &enabled, icons::kVideo, c.iconCamera.u32(), "Camera", nullptr, 0,
                            icons::kEllipsisVertical)) {
            floatRow("Field of View", e->camera->fovYDegrees, 0.2f, 10.0f, 150.0f, "%.1f");
            floatRow("Near", e->camera->nearPlane, 0.01f, 0.01f, 10.0f, "%.2f");
            floatRow("Far", e->camera->farPlane, 1.0f, 1.0f, 10000.0f, "%.0f");
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }
    if (e->rotator) {
        static bool open = true;
        bool enabled = true;
        if (componentHeader("rotator", open, &enabled, nullptr, 0, "Rotator", "C++", c.iconCpp.u32(),
                            icons::kEllipsisVertical)) {
            vec3Row("Axis", e->rotator->axis, 0.01f, "%.2f");
            floatRow("Speed (°/s)", e->rotator->degreesPerSecond, 0.5f, -720.0f, 720.0f, "%.1f");
            ImGui::Dummy({0, 4.0f});
        }
        sectionDivider();
    }

    ImGui::Dummy({0, 6.0f});
    if (ui::dashedButton("##addcomp", icons::kPlus, "Add Component", m.fieldHeight + 10.0f))
        log::info("Adding components arrives with the ECS and reflection (M2)");
    ImGui::PopID();
}

} // namespace ayana::editor
