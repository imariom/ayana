#include "DockChrome.h"

#include "../panels/Panel.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <cstring>
#include <vector>

namespace ayana::editor {

namespace {

Panel* findPanel(std::span<Panel* const> panels, const ImGuiWindow* window) {
    if (!window) return nullptr;
    const char* hash = std::strstr(window->Name, "###");
    const char* id = hash ? hash + 3 : window->Name;
    for (Panel* p : panels)
        if (std::strcmp(p->id(), id) == 0) return p;
    return nullptr;
}

void collectLeaves(ImGuiDockNode* node, std::vector<ImGuiDockNode*>& out) {
    if (!node) return;
    if (node->IsLeafNode()) {
        if (node->IsVisible && !node->Windows.empty()) out.push_back(node);
        return;
    }
    collectLeaves(node->ChildNodes[0], out);
    collectLeaves(node->ChildNodes[1], out);
}

void drawNode(ImDrawList* dl, ImGuiDockNode* node, std::span<Panel* const> panels, EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImRect r = node->Rect();

    // Card
    dl->AddRectFilled(r.Min, r.Max, c.bgPanel.u32(), m.radiusPanel);

    ImGuiTabBar* bar = node->TabBar;
    const bool hasHeader = bar && !node->IsHiddenTabBar() && !node->IsNoTabBar();
    if (hasHeader) {
        const float headerBottom = bar->BarRect.Max.y;
        dl->AddRectFilled(r.Min, {r.Max.x, headerBottom}, c.bgTabstrip.u32(), m.radiusPanel,
                          (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundTopRight));
        dl->AddLine({r.Min.x, headerBottom - 0.5f}, {r.Max.x, headerBottom - 0.5f}, c.borderPanel.u32());

        const ImVec2 mouse = ImGui::GetIO().MousePos;
        ImGuiWindow* hovered = GImGui->HoveredWindow;
        const bool headerHoverable = hovered == node->HostWindow || (hovered && hovered->DockNode == node);

        // Tabs
        for (const ImGuiTabItem& tab : bar->Tabs) {
            Panel* panel = findPanel(panels, tab.Window);
            if (!panel || tab.Width <= 0.0f) continue;
            const float x0 = IM_ROUND(bar->BarRect.Min.x + tab.Offset - bar->ScrollingAnim);
            const float x1 = x0 + tab.Width;
            if (x0 > r.Max.x) continue;
            const ImVec2 tMin{x0, headerBottom - m.tabHeight};
            const ImVec2 tMax{x1, headerBottom};
            const bool selected = tab.ID == bar->SelectedTabId;
            const bool hover = headerHoverable && ImRect(tMin, tMax).Contains(mouse);
            if (selected) {
                dl->AddRectFilled(tMin, tMax, c.bgTabActive.u32(), m.radiusTab, (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundTopRight));
                // subtle 1px top/side highlight
                dl->PathLineTo({tMin.x + 0.5f, tMax.y});
                dl->PathArcToFast({tMin.x + m.radiusTab + 0.5f, tMin.y + m.radiusTab + 0.5f}, m.radiusTab, 6, 9);
                dl->PathArcToFast({tMax.x - m.radiusTab - 0.5f, tMin.y + m.radiusTab + 0.5f}, m.radiusTab, 9, 12);
                dl->PathLineTo({tMax.x - 0.5f, tMax.y});
                dl->PathStroke(c.borderPanel.u32(), 1.0f);
            } else if (hover) {
                dl->AddRectFilled(tMin, tMax, c.bgHover.u32(), m.radiusTab, (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundTopRight));
            }
            const float cy = (tMin.y + tMax.y) * 0.5f;
            float x = x0 + 10.0f;
            if (selected || hover) {
                ui::drawIcon(dl, icons::kGripVertical, {x + m.gripWidth * 0.5f, cy}, m.gripWidth + 1.0f,
                             c.iconGrip.u32());
            }
            x += m.gripWidth + 8.0f;
            ui::drawIcon(dl, panel->icon(), {x + m.iconSize * 0.5f, cy}, m.iconSize,
                         selected ? panel->iconColor() : c.textMuted.u32());
            x += m.iconSize + 8.0f;
            ImFont* font = selected ? fonts().semibold : fonts().regular;
            const float fs = m.fontUi + 0.5f;
            const ImVec2 ts = ui::textSize(font, fs, panel->title());
            ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)},
                         selected ? c.textPrimary.u32() : c.textMuted.u32(), panel->title());
        }

        // Header actions (right aligned) for the selected panel.
        Panel* active = findPanel(panels, node->VisibleWindow);
        if (active) {
            const std::vector<HeaderAction> actions = active->headerActions();
            const float size = m.iconButton;
            float x = r.Max.x - 8.0f - size * static_cast<float>(actions.size());
            const float y = r.Min.y + (headerBottom - r.Min.y - size) * 0.5f;
            for (int i = 0; i < static_cast<int>(actions.size()); ++i, x += size) {
                const ImRect br({x, y}, {x + size, y + size});
                const bool hover = headerHoverable && br.Contains(mouse);
                if (actions[static_cast<std::size_t>(i)].active)
                    dl->AddRectFilled(br.Min, br.Max, c.bgSelected.u32(), m.radiusInput);
                else if (hover)
                    dl->AddRectFilled(br.Min, br.Max, c.bgHover.u32(), m.radiusInput);
                ui::drawIcon(dl, actions[static_cast<std::size_t>(i)].icon, br.GetCenter(), m.iconSize,
                             hover ? c.textPrimary.u32() : c.iconDefault.u32());
                if (hover) {
                    ImGui::SetTooltip("%s", actions[static_cast<std::size_t>(i)].tooltip);
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) active->onHeaderAction(ctx, i);
                }
            }
        }
    }

    // Card outline last so it sits on top of the header fill.
    dl->AddRect(r.Min, r.Max, c.borderPanel.u32(), m.radiusPanel, 1.0f);
}

} // namespace

void drawDockChrome(ImGuiID dockspaceId, std::span<Panel* const> panels, EditorContext& ctx) {
    ImGuiDockNode* root = ImGui::DockBuilderGetNode(dockspaceId);
    if (!root) return;
    std::vector<ImGuiDockNode*> leaves;
    collectLeaves(root, leaves);
    // Behind every window: docked panel windows have a transparent background.
    ImDrawList* dl = ImGui::GetBackgroundDrawList(ImGui::GetMainViewport());
    for (ImGuiDockNode* node : leaves) drawNode(dl, node, panels, ctx);
}

} // namespace ayana::editor
