#include "DockChrome.h"

#include "../panels/Panel.h"
#include "Fonts.h"
#include "Icons.h"
#include "TabLayout.h"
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

bool clickedIn(const ImRect& r, bool hoverable) {
    return hoverable && r.Contains(ImGui::GetIO().MousePos) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

void drawNode(ImDrawList* dl, ImGuiDockNode* node, bool inMainDockspace, std::span<Panel* const> panels,
              EditorContext& ctx, DockChromeResult& result) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImRect r = node->Rect();

    // Card. Floating hosts begin while a panel's transparent background is
    // pushed, so they get the card fill from here too (below docked windows).
    (void)inMainDockspace;
    dl->AddRectFilled(r.Min, r.Max, c.bgPanel.u32(), m.radiusPanel);

    ImGuiTabBar* bar = node->TabBar;
    const bool hasHeader = bar && !node->IsHiddenTabBar() && !node->IsNoTabBar();
    if (hasHeader) {
        const float headerBottom = bar->BarRect.Max.y;
        dl->AddRectFilled(r.Min, {r.Max.x, headerBottom}, c.bgTabstrip.u32(), m.radiusPanel, ImDrawFlags_RoundTop);
        dl->AddLine({r.Min.x, headerBottom - 0.5f}, {r.Max.x, headerBottom - 0.5f}, c.borderPanel.u32());

        const ImVec2 mouse = ImGui::GetIO().MousePos;
        ImGuiWindow* hovered = GImGui->HoveredWindow;
        const bool headerHoverable = hovered == node->HostWindow || (hovered && hovered->DockNode == node);
        const bool dragging = ImGui::IsMouseDragging(ImGuiMouseButton_Left);

        float tabsEnd = bar->BarRect.Min.x;
        bool wantsAddButton = false;
        // Dividers between stacked tabs (D-069): a hairline in the gap between two neighbours, left out next to
        // the selected tab, which has its own outline.
        float prevRight = -1.0f;
        bool prevSelected = false;
        for (const ImGuiTabItem& tab : bar->Tabs) {
            Panel* panel = findPanel(panels, tab.Window);
            if (!panel || tab.Width <= 0.0f) continue;
            const bool selected = tab.ID == bar->SelectedTabId;
            panel->setTabSelected(selected);
            wantsAddButton |= panel->showsAddTabButton();

            const float x0 = IM_ROUND(bar->BarRect.Min.x + tab.Offset - bar->ScrollingAnim);
            const float x1 = x0 + tab.Width;
            tabsEnd = ImMax(tabsEnd, x1);
            if (x0 > r.Max.x) continue;
            const ImVec2 tMin{x0, headerBottom - m.tabHeight};
            const ImVec2 tMax{x1, headerBottom};
            if (prevRight >= 0.0f && !selected && !prevSelected) {
                const float dx = IM_ROUND((prevRight + x0) * 0.5f) + 0.5f;
                dl->AddLine({dx, tMin.y + 8.0f}, {dx, tMax.y - 7.0f}, c.borderControl.u32(), 1.0f);
            }
            prevRight = x1;
            prevSelected = selected;
            const bool hover = headerHoverable && !dragging && ImRect(tMin, tMax).Contains(mouse);
            const ImU32 tabBg = selected ? c.bgTabActive.u32() : c.bgHover.u32();
            if (selected) {
                dl->AddRectFilled(tMin, tMax, tabBg, m.radiusTab, ImDrawFlags_RoundTop);
                // Subtle 1px top/side highlight.
                dl->PathLineTo({tMin.x + 0.5f, tMax.y});
                dl->PathArcToFast({tMin.x + m.radiusTab + 0.5f, tMin.y + m.radiusTab + 0.5f}, m.radiusTab, 6, 9);
                dl->PathArcToFast({tMax.x - m.radiusTab - 0.5f, tMin.y + m.radiusTab + 0.5f}, m.radiusTab, 9, 12);
                dl->PathLineTo({tMax.x - 0.5f, tMax.y});
                dl->PathStroke(c.borderPanel.u32(), 1.0f);
            } else if (hover) {
                dl->AddRectFilled(tMin, tMax, tabBg, m.radiusTab, ImDrawFlags_RoundTop);
            }

            const float cy = (tMin.y + tMax.y) * 0.5f;
            float x = x0 + tabs::kLeftPad;
            ui::drawIcon(dl, panel->icon(), {x + m.iconSize * 0.5f, cy}, m.iconSize,
                         selected ? panel->iconColor() : c.textMuted.u32());
            x += m.iconSize + tabs::kIconGap;
            ImFont* font = selected ? fonts().bold : fonts().semibold; // D-069
            const float fs = m.fontUi + 0.5f;
            const ImVec2 ts = ui::textSize(font, fs, panel->title());
            const ImU32 textCol = selected ? c.textPrimary.u32() : (hover ? c.textSecondary.u32() : c.textMuted.u32());
            ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, textCol, panel->title());

            // Close button on every tab (D-069); ImGui handles the click, its own glyph is invisible.
            {
                const ImVec2 xc{x1 - tabs::closeCenterFromRight(), cy};
                const ImRect hit({xc.x - 9.0f, xc.y - 9.0f}, {xc.x + 9.0f, xc.y + 9.0f});
                const bool hot = headerHoverable && !dragging && hit.Contains(mouse);
                if (hot) dl->AddRectFilled(hit.Min, hit.Max, c.bgHover.u32(), m.radiusSmall);
                ui::drawIcon(dl, icons::kX, xc, m.iconSize - 1.0f,
                             hot ? c.textPrimary.u32() : selected ? c.textMuted.u32() : c.textFaint.u32());
            }
        }

        // "+" (add tab) after the tabs.
        if (wantsAddButton) {
            const float size = m.iconButton - 2.0f;
            const ImRect br({tabsEnd + 8.0f, headerBottom - m.tabHeight + (m.tabHeight - size) * 0.5f},
                            {tabsEnd + 8.0f + size, headerBottom - (m.tabHeight - size) * 0.5f});
            const bool hot = headerHoverable && br.Contains(mouse);
            if (hot) dl->AddRectFilled(br.Min, br.Max, c.bgHover.u32(), m.radiusInput);
            ui::drawIcon(dl, icons::kPlus, br.GetCenter(), m.iconSize, hot ? c.textPrimary.u32() : c.iconDefault.u32());
            if (hot && !ui::anyPopupOpen()) ImGui::SetTooltip("Open a panel in this group");
            if (clickedIn(br, headerHoverable)) result.addTabClicked = true;
        }

        // Header actions (right aligned) for the selected panel.
        if (Panel* active = findPanel(panels, node->VisibleWindow)) {
            const std::vector<HeaderAction> actions = active->headerActions();
            const float size = m.iconButton;
            float x = r.Max.x - 8.0f - size * static_cast<float>(actions.size());
            const float y = r.Min.y + (headerBottom - r.Min.y - size) * 0.5f;
            if (const char* badge = active->headerBadge(ctx)) { // mockup 06: "LIVE" in play.tint
                const ImVec2 bs = ui::textSize(fonts().semibold, m.fontCaption, badge);
                ui::drawText(dl, fonts().semibold, m.fontCaption, {x - bs.x - 10.0f, IM_ROUND(y + (size - bs.y) * 0.5f)},
                             c.playTint.u32(), badge);
            }
            for (int i = 0; i < static_cast<int>(actions.size()); ++i, x += size) {
                const HeaderAction& a = actions[static_cast<std::size_t>(i)];
                const ImRect br({x, y}, {x + size, y + size});
                const bool over = headerHoverable && br.Contains(mouse);
                const bool hover = over && !a.disabled;
                if (a.active) dl->AddRectFilled(br.Min, br.Max, c.bgSelected.u32(), m.radiusInput);
                else if (hover) dl->AddRectFilled(br.Min, br.Max, c.bgHover.u32(), m.radiusInput);
                ui::drawIcon(dl, a.icon, br.GetCenter(), m.iconSize,
                             a.disabled ? c.textFaint.u32() : hover ? c.textPrimary.u32() : c.iconDefault.u32());
                if (over && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", a.tooltip);
                if (!a.disabled && clickedIn(br, headerHoverable)) active->onHeaderAction(ctx, i);
            }
        }
    }

    // Card outline last so it sits on top of the header fill.
    dl->AddRect(r.Min, r.Max, c.borderPanel.u32(), m.radiusPanel, 1.0f);
}

} // namespace

DockChromeResult drawDockChrome(ImGuiID dockspaceId, std::span<Panel* const> panels, EditorContext& ctx) {
    DockChromeResult result;
    ImGuiContext& g = *GImGui;
    ImDrawList* background = ImGui::GetBackgroundDrawList(ImGui::GetMainViewport());
    for (int n = 0; n < g.DockContext.Nodes.Data.Size; ++n) {
        auto* node = static_cast<ImGuiDockNode*>(g.DockContext.Nodes.Data[n].val_p);
        if (!node || !node->IsLeafNode() || !node->IsVisible || node->Windows.empty() || !node->HostWindow)
            continue;
        const bool inMain = ImGui::DockNodeGetRootNode(node)->ID == dockspaceId;
        // Main dockspace: behind every window (docked windows are transparent).
        // Floating node: on top of its host window's background and ImGui's invisible tabs.
        ImDrawList* dl = inMain ? background : node->HostWindow->DrawList;
        drawNode(dl, node, inMain, panels, ctx, result);
    }
    return result;
}

} // namespace ayana::editor
