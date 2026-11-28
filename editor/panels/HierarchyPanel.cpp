#include "HierarchyPanel.h"

#include <imgui_internal.h>

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <cctype>
#include <string>

namespace ayana::editor {

const char* entityIcon(const scene::Entity& e) {
    switch (e.kind()) {
    case scene::EntityKind::Camera: return icons::kVideo;
    case scene::EntityKind::Light: return icons::kSun;
    case scene::EntityKind::Mesh: return icons::kBox;
    case scene::EntityKind::Folder: return icons::kFolder;
    case scene::EntityKind::Sprite: return icons::kSquare;
    case scene::EntityKind::Tilemap: return icons::kGrid2x2;
    case scene::EntityKind::Empty: return icons::kHexagon;
    }
    return icons::kBox;
}

ImU32 entityIconColor(const scene::Entity& e) {
    const ThemeColors& c = colors();
    switch (e.kind()) {
    case scene::EntityKind::Camera: return c.iconCamera.u32();
    case scene::EntityKind::Light: return c.iconLight.u32();
    case scene::EntityKind::Folder: return c.iconFolderScene.u32();
    case scene::EntityKind::Tilemap: return c.iconTerrain.u32();
    default: return c.iconDefault.u32();
    }
}

HierarchyPanel::HierarchyPanel() : Panel("Hierarchy", "Hierarchy", icons::kNetwork) {}

std::vector<HeaderAction> HierarchyPanel::headerActions() const {
    return {{icons::kPlus, "Create object"}, {icons::kEllipsisVertical, "More"}};
}

void HierarchyPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) log::info("Creating objects arrives with the editor v1 (M2)");
}

bool HierarchyPanel::matchesFilter(const scene::Scene& s, scene::EntityId id) const {
    if (m_filter[0] == 0) return true;
    auto lower = [](std::string v) {
        std::transform(v.begin(), v.end(), v.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return v;
    };
    const scene::Entity* e = s.get(id);
    if (e && lower(e->name).find(lower(m_filter)) != std::string::npos) return true;
    for (scene::EntityId child : s.children(id))
        if (matchesFilter(s, child)) return true;
    return false;
}

bool HierarchyPanel::row(EditorContext&, const char* id, int depth, const char* glyph, ImU32 iconColor,
                         const char* label, bool selected, bool hasChildren, bool& expanded, bool bold,
                         const char* trailing) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, {w, m.rowHeight});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + w, pos.y + m.rowHeight};
    if (selected) {
        dl->AddRectFilled(pos, max, c.bgSelected.u32(), m.radiusInput);
        dl->AddRect({pos.x + 0.5f, pos.y + 0.5f}, {max.x - 0.5f, max.y - 0.5f}, c.accent.u32(), m.radiusInput);
    } else if (hovered) {
        dl->AddRectFilled(pos, max, c.bgHover.u32(), m.radiusInput);
    }
    const float cy = pos.y + m.rowHeight * 0.5f;
    float x = pos.x + 8.0f + static_cast<float>(depth) * m.treeIndent;
    bool toggled = false;
    if (hasChildren) {
        const ImRect chev({x - 2.0f, pos.y}, {x + 14.0f, max.y});
        ui::drawIcon(dl, expanded ? icons::kChevronDown : icons::kChevronRight, {x + 6.0f, cy}, 13.0f,
                     c.textSecondary.u32());
        if (clicked && chev.Contains(ImGui::GetIO().MousePos)) {
            expanded = !expanded;
            toggled = true;
        }
    }
    x += 20.0f;
    ui::drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize, iconColor);
    x += m.iconSize + 8.0f;
    ImFont* font = bold ? fonts().semibold : fonts().regular;
    const float fs = m.fontUi + 0.5f;
    const ImVec2 ts = ui::textSize(font, fs, label);
    ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, selected ? c.textOnSelected.u32() : c.textPrimary.u32(),
                 label);
    if (trailing) {
        const ImVec2 rs = ui::textSize(fonts().regular, m.fontCaption, trailing);
        ui::drawText(dl, fonts().regular, m.fontCaption, {max.x - rs.x - 10.0f, IM_ROUND(cy - rs.y * 0.5f)},
                     c.textFaint.u32(), trailing);
    }
    return clicked && !toggled;
}

void HierarchyPanel::drawEntity(EditorContext& ctx, scene::EntityId id, int depth) {
    scene::Scene& s = *ctx.scene;
    const scene::Entity* e = s.get(id);
    if (!e || !matchesFilter(s, id)) return;
    const std::vector<scene::EntityId> kids = s.children(id);
    const bool hasLayers = e->tilemap && !e->tilemap->layers.empty();
    bool expanded = !m_collapsed.contains(id) || m_filter[0] != 0;
    const std::string rowId = "##e" + std::to_string(id);
    if (row(ctx, rowId.c_str(), depth, entityIcon(*e), entityIconColor(*e), e->name.c_str(), ctx.selected == id,
            !kids.empty() || hasLayers, expanded))
        ctx.selected = id;
    if (expanded) m_collapsed.erase(id);
    else m_collapsed.insert(id);
    if (!expanded) return;
    if (hasLayers) {
        // Tilemap layers (mockup 05): click to make a layer the one the tools paint into.
        scene::Tilemap& tm = *s.get(id)->tilemap;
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

void HierarchyPanel::draw(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    ui::searchField("##filter", m_filter, sizeof(m_filter), "Filter (t:Light, l:Default)",
                    ImGui::GetContentRegionAvail().x, m.fieldHeight);
    ImGui::Dummy({0, 2.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    if (ImGui::BeginChild("##tree", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
        bool rootExpanded = m_rootExpanded;
        const std::string sceneName = ctx.scene->name();
        if (row(ctx, "##scene", 0, icons::kCuboid, colors().iconDefault.u32(), sceneName.c_str(), false, true,
                rootExpanded, true))
            ctx.selected = scene::kNoEntity;
        m_rootExpanded = rootExpanded;
        if (m_rootExpanded)
            for (scene::EntityId id : ctx.scene->children(scene::kNoEntity)) drawEntity(ctx, id, 1);
        // Click on empty space clears the selection.
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
            ctx.selected = scene::kNoEntity;
        ImGui::Dummy({0, m.unit});
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

} // namespace ayana::editor
