#include "HistoryPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <string>

namespace ayana::editor {

HistoryPanel::HistoryPanel() : Panel("History", "History", icons::kRotateCw) {}

void HistoryPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    EditorCommands& cmd = *ctx.commands;
    if (ctx.playing) {
        ImGui::Dummy({0, 8.0f});
        ui::text("Play mode changes aren't recorded.", fonts().regular, m.fontUi, c.textMuted.u32());
        return;
    }
    const usize applied = cmd.undoCount();
    const usize total = applied + cmd.redoCount();
    usize jump = total + 1; // none
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (usize i = 0; i <= total; ++i) {
        // Row 0 is the scene as opened; row i (> 0) is step i.
        const std::string& label = i == 0 ? std::string("Scene opened")
                                          : (i <= applied ? cmd.undoName(i - 1) : cmd.redoName(i - 1 - applied));
        const bool current = i == applied;
        const bool undone = i > applied;
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float h = m.rowHeight;
        if (ImGui::InvisibleButton("##step", {w, h}) && !current) jump = i;
        if (current) {
            dl->AddRectFilled(p, {p.x + w, p.y + h}, c.bgSelected.u32(), m.radiusInput);
        } else if (ImGui::IsItemHovered()) {
            dl->AddRectFilled(p, {p.x + w, p.y + h}, c.bgHover.u32(), m.radiusInput);
        }
        const float cy = p.y + h * 0.5f;
        const ImU32 color = current ? c.textOnSelected.u32() : undone ? c.textFaint.u32() : c.textPrimary.u32();
        ui::drawIcon(dl, i == 0 ? icons::kFile : icons::kCircle, {p.x + 12.0f, cy}, i == 0 ? m.iconSize - 1.0f : 6.0f,
                     undone ? c.textFaint.u32() : c.iconDefault.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, label);
        ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {p.x + 26.0f, IM_ROUND(cy - ts.y * 0.5f)}, color, label);
        if (current && total > m_lastCount) ImGui::SetScrollHereY(1.0f);
        ImGui::PopID();
    }
    m_lastCount = total;
    if (jump <= total) cmd.jumpTo(jump); // after drawing: it changes the list
}

} // namespace ayana::editor
