// The Add Element panel (polish 3.13). See AddElementPanel.h.

#include "AddElementPanel.h"

#include <imgui_internal.h>

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/UiKinds.h"
#include "../app/Widgets.h"

#include <algorithm>
#include <cmath>

namespace ayana::editor {

AddElementPanel::AddElementPanel() : Panel("AddElement", "Add Element", icons::kPlus) {}

void AddElementPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const scene::Scene& s = *ctx.scene;
    // New elements go inside the selected element, else the usual place (the scene's first canvas, or a new one).
    const scene::EntityId parent = isUiElement(s, ctx.selected) ? ctx.selected : scene::kNoEntity;

    const float gap = 6.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    const int columns = std::clamp(static_cast<int>((avail + gap) / (62.0f + gap)), 2, 4);
    const float w = std::floor((avail - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    const float h = 46.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    int i = 0;
    for (const UiKind& k : uiKinds()) {
        const ImVec2 p{origin.x + static_cast<float>(i % columns) * (w + gap), origin.y + static_cast<float>(i / columns) * (h + gap)};
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##tile", {w, h});
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        dl->AddRectFilled(p, {p.x + w, p.y + h}, held ? c.bgSelected.u32() : hovered ? c.bgHover.u32() : c.bgRaised.u32(),
                          m.radiusButton);
        dl->AddRect(p, {p.x + w, p.y + h}, c.borderControl.u32(), m.radiusButton);
        ui::drawIcon(dl, k.icon, {p.x + w * 0.5f, p.y + 15.0f}, m.iconSize, hovered ? c.textPrimary.u32() : c.textSecondary.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, k.label);
        ui::drawText(dl, fonts().regular, m.fontUi, {IM_ROUND(p.x + (w - ts.x) * 0.5f), p.y + h - ts.y - 7.0f},
                     c.textPrimary.u32(), k.label);
        if (hovered && !ui::anyPopupOpen() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            ImGui::SetTooltip("Add a %s (click), or drag it onto the canvas or the tree", k.label);
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
            const EditorCommands::Create what = k.create;
            ImGui::SetDragDropPayload(kPayloadUiKind, &what, sizeof(what));
            ImGui::TextUnformatted(k.label);
            ImGui::EndDragDropSource();
        }
        if (clicked) createUiElement(ctx, k.create, parent);
        ImGui::PopID();
        ++i;
    }
    const int rows = (i + columns - 1) / columns;
    ImGui::SetCursorScreenPos({origin.x, origin.y + static_cast<float>(rows) * (h + gap) + 4.0f});
    ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
    ImGui::TextWrapped("Drag onto the canvas or the tree.");
    ImGui::PopStyleColor();
}

} // namespace ayana::editor
