#include "DockChrome.h"

#include "../panels/Panel.h"
#include "Fonts.h"
#include "Icons.h"
#include "TabLayout.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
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

// "+" at the end of a group's tabs. It's ImGui's own kind of trailing tab, so that the tabs scroll beside it and never
// under it (D-345). ImGui only takes the click; what's seen is drawn with the tabs.
constexpr char kAddTab[] = "##addTab";

bool addTabButton(ImGuiDockNode* node) {
    if (!node->HostWindow || node->HostWindow->SkipItems) return false; // it isn't shown at all, and ImGui would stop here
    if (!ImGui::DockNodeBeginAmendTabBar(node)) return false;
    ImGui::SetNextItemWidth(metrics().headerButton + 6.0f);
    const bool clicked = ImGui::TabItemButton(kAddTab, ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip);
    ImGui::DockNodeEndAmendTabBar();
    return clicked;
}

// The wheel over tabs that don't all fit moves them, whichever way it turns (D-345).
void scrollTabs(ImGuiTabBar* bar, float most) {
    const ImGuiIO& io = ImGui::GetIO();
    const float wheel = std::abs(io.MouseWheelH) > std::abs(io.MouseWheel) ? io.MouseWheelH : io.MouseWheel;
    if (wheel == 0.0f) return;
    constexpr float kStep = 48.0f; // for a notch; a trackpad sends small parts of one
    bar->ScrollingTargetDistToVisibility = 0.0f;
    bar->ScrollingTarget = std::clamp(bar->ScrollingTarget - wheel * kStep, 0.0f, most);
}

void drawNode(ImDrawList* dl, ImGuiDockNode* node, bool inMainDockspace, std::span<Panel* const> panels,
              EditorContext& ctx, DockChromeResult& result) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImRect r = node->Rect();

    // Card. Floating hosts begin while a panel's transparent background is
    // pushed, so they get the card fill from here too (below docked windows).
    (void)inMainDockspace;
    // In a window of its own the card is the whole window, whose corners are square.
    const float radius = node->HostWindow->ViewportOwned ? 0.0f : m.radiusPanel;
    dl->AddRectFilled(r.Min, r.Max, c.bgPanel.u32(), radius);

    ImGuiTabBar* bar = node->TabBar;
    const bool hasHeader = bar && !node->IsHiddenTabBar() && !node->IsNoTabBar();
    if (hasHeader) {
        const float headerBottom = bar->BarRect.Max.y;
        dl->AddRectFilled(r.Min, {r.Max.x, headerBottom}, c.bgTabstrip.u32(), radius, ImDrawFlags_RoundTop);
        dl->AddLine({r.Min.x, headerBottom - 0.5f}, {r.Max.x, headerBottom - 0.5f}, c.borderPanel.u32());

        const ImVec2 mouse = ImGui::GetIO().MousePos;
        ImGuiWindow* hovered = GImGui->HoveredWindow;
        const bool headerHoverable = hovered == node->HostWindow || (hovered && hovered->DockNode == node);
        const bool dragging = ImGui::IsMouseDragging(ImGuiMouseButton_Left);

        float tabsEnd = bar->BarRect.Min.x;
        bool wantsAddButton = false;
        // The tabs are seen between these; the rest is reached by scrolling.
        const float seenMin = r.Min.x, seenMax = ImMin(bar->ScrollingRectMaxX + tabs::kInnerSpacingX, r.Max.x - 1.0f);
        const float hidden = bar->WidthAllTabs - bar->BarRect.GetWidth(); // more than 0: they don't all fit
        if (hidden > 0.0f && headerHoverable && !dragging && ImRect(r.Min, {r.Max.x, headerBottom}).Contains(mouse)) scrollTabs(bar, hidden);
        for (const ImGuiTabItem& tab : bar->Tabs) {
            Panel* panel = findPanel(panels, tab.Window);
            if (!panel || tab.Width <= 0.0f) continue;
            const bool selected = tab.ID == bar->SelectedTabId;
            panel->setTabSelected(selected);
            wantsAddButton |= panel->showsAddTabButton();

            const float x0 = IM_ROUND(bar->BarRect.Min.x + tab.Offset - bar->ScrollingAnim);
            const float x1 = x0 + tab.Width;
            tabsEnd = ImMax(tabsEnd, ImMin(x1, seenMax));
            if (x0 >= seenMax || x1 <= seenMin) continue;
            // The tab spans the whole strip, from the card's top edge to the content (D-071), and from ImGui's
            // tab to the next one: ImGui leaves kInnerSpacingX between tabs, the drawn tabs touch (VS Code). With
            // no frame padding the first tab starts at the card's edge; its top-left corner follows the card's.
            const ImVec2 tMin{ImMax(x0, seenMin), ImMin(r.Min.y, headerBottom - m.tabHeight)};
            const ImVec2 tMax{ImMin(x1 + tabs::kInnerSpacingX, seenMax), headerBottom};
            const bool flush = x0 <= r.Min.x + 1.5f;
            const float rl = flush && radius > 0.0f ? radius - 1.0f : m.radiusTab, rr = m.radiusTab;
            const auto shape = [&](ImVec2 a, ImVec2 b, bool leftSide) { // bottom-left → top → bottom-right
                if (leftSide) dl->PathLineTo({a.x, b.y});
                dl->PathArcToFast({a.x + rl, a.y + rl}, rl, 6, 9);
                dl->PathArcToFast({b.x - rr, a.y + rr}, rr, 9, 12);
                dl->PathLineTo(b);
            };
            const bool hover = headerHoverable && !dragging && ImRect(tMin, tMax).Contains(mouse);
            if (headerHoverable && ImRect(tMin, tMax).Contains(mouse) && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) result.menu = panel;
            ui::debugRect(std::string("tab.") + panel->id(), tMin, tMax);
            const ImU32 tabBg = selected ? c.bgPanel.u32() : c.bgHover.u32();
            // The active tab: the selected one of the focused panel group (the viewport's when nothing is focused).
            const ImGuiWindow* nav = GImGui->NavWindow;
            const ImGuiDockNode* focused = nav ? nav->RootWindow->DockNode : nullptr;
            const bool active = selected && (node == focused || (!focused && node->IsCentralNode()));
            if (selected) {
                // Like VS Code: the active tab is the content's own background and runs into it (it covers the
                // strip's bottom line), with a 1px outline on its top and sides.
                shape(tMin, {tMax.x, tMax.y + 1.0f}, true);
                dl->PathFillConvex(tabBg);
                shape({tMin.x + 0.5f, tMin.y + 0.5f}, {tMax.x - 0.5f, tMax.y + 1.0f}, !flush);
                dl->PathStroke(c.borderPanel.u32(), 1.0f);
                // Like VS Code, the active tab has a violet line along its bottom (D-090) and a violet title.
                if (active) dl->AddRectFilled({tMin.x, tMax.y - 2.0f}, {tMax.x, tMax.y}, c.brand.u32());
            } else if (hover) {
                shape(tMin, tMax, true);
                dl->PathFillConvex(tabBg);
            }

            dl->PushClipRect({tMin.x, tMin.y}, {tMax.x, tMax.y + 1.0f}, true); // a tab that's partly scrolled away
            const float cy = (tMin.y + tMax.y) * 0.5f;
            float x = x0 + tabs::kLeftPad;
            ui::drawIcon(dl, panel->icon(), {x + tabs::tabIconSize() * 0.5f, cy}, tabs::tabIconSize(),
                         selected ? panel->iconColor() : c.textMuted.u32());
            x += tabs::tabIconSize() + tabs::kIconGap;
            ImFont* font = fonts().semibold; // every tab title (D-070)
            const float fs = m.fontTab;
            const ImVec2 ts = ui::textSize(font, fs, panel->title());
            const ImU32 textCol = active     ? c.brand.u32()
                                  : selected ? c.textPrimary.u32()
                                             : (hover ? c.textSecondary.u32() : c.textMuted.u32());
            ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, textCol, panel->title());

            // Close button on every tab (D-069); ImGui handles the click, its own glyph is invisible.
            {
                const ImVec2 xc{x1 - tabs::closeCenterFromRight(), cy};
                const ImRect hit({xc.x - 8.0f, xc.y - 8.0f}, {xc.x + 8.0f, xc.y + 8.0f});
                const bool hot = hover && hit.Contains(mouse);
                if (hot) dl->AddRectFilled(hit.Min, hit.Max, c.bgHover.u32(), m.radiusSmall);
                ui::drawIcon(dl, icons::kX, xc, m.iconSize - 2.0f,
                             hot ? c.textPrimary.u32() : selected ? c.textMuted.u32() : c.textFaint.u32());
            }
            dl->PopClipRect();
        }

        // Tabs fade out at the side where there are more.
        if (hidden > 0.0f) {
            constexpr float kFade = 18.0f;
            const Color edge = c.bgTabstrip;
            const ImU32 solid = edge.u32(), none = solid & ~IM_COL32_A_MASK;
            const float y0 = r.Min.y + 1.0f, y1 = headerBottom - 1.0f;
            if (bar->ScrollingAnim > 1.0f) dl->AddRectFilledMultiColor({seenMin + 1.0f, y0}, {seenMin + 1.0f + kFade, y1}, solid, none, none, solid);
            if (bar->ScrollingAnim < hidden - 1.0f) dl->AddRectFilledMultiColor({seenMax - kFade, y0}, {seenMax, y1}, none, solid, solid, none);
        }

        // "+" (add tab) after the tabs.
        if (wantsAddButton) {
            const float size = m.headerButton;
            const ImRect br({tabsEnd + 6.0f, headerBottom - m.tabHeight + (m.tabHeight - size) * 0.5f},
                            {tabsEnd + 6.0f + size, headerBottom - (m.tabHeight - size) * 0.5f});
            const bool hot = headerHoverable && br.Contains(mouse);
            ui::debugRect("tab.add", br.Min, br.Max);
            if (hot) dl->AddRectFilled(br.Min, br.Max, c.bgHover.u32(), m.radiusInput);
            ui::drawIcon(dl, icons::kPlus, br.GetCenter(), m.iconSize - 1.0f, hot ? c.textPrimary.u32() : c.iconDefault.u32());
            if (hot && !ui::anyPopupOpen()) ImGui::SetTooltip("Open a panel in this group");
            if (addTabButton(node)) result.addTabClicked = true;
        }

        // The selected panel's badge ("LIVE" in Play mode, mockup 06), right-aligned. Its actions moved into
        // the panel's first line (D-080). It never covers a tab: with too little room after them it shortens to
        // its first word, then to a dot.
        if (Panel* active = findPanel(panels, node->VisibleWindow)) {
            if (const char* badge = active->headerBadge(ctx)) {
                const float used = tabsEnd + (wantsAddButton ? 6.0f + m.headerButton : 0.0f);
                const float room = r.Max.x - 10.0f - (used + 8.0f);
                std::string_view text(badge);
                const auto width = [&](std::string_view t) { return ui::textSize(fonts().semibold, m.fontCaption, t).x; };
                if (width(text) > room) text = text.substr(0, text.find(' '));
                const ImVec2 size = ui::textSize(fonts().semibold, m.fontCaption, text);
                if (size.x <= room)
                    ui::drawText(dl, fonts().semibold, m.fontCaption,
                                 {r.Max.x - 10.0f - size.x, IM_ROUND((r.Min.y + headerBottom - size.y) * 0.5f)},
                                 c.playTint.u32(), text);
                else if (r.Max.x - 6.0f - used >= 8.0f)
                    dl->AddCircleFilled({r.Max.x - 9.0f, (r.Min.y + headerBottom) * 0.5f}, 3.0f, c.playTint.u32());
            }
        }
    }

    // Card outline last so it sits on top of the header fill.
    dl->AddRect(r.Min, r.Max, c.borderPanel.u32(), radius, 1.0f);
}

} // namespace

// The splitter between two dock nodes, like VS Code's sash (D-073): ImGui still does the hit-testing and
// resizing (its own fill is transparent), and a thin rounded bar in the theme's neutral gray is drawn in the
// middle of the gap while it's hovered or dragged. The splitter's ID is recomputed the way ImGui makes it
// (PushID(node->ID) in the host window, then "##Splitter").
void drawSplitter(ImGuiDockNode* node) {
    ImGuiContext& g = *GImGui;
    ImGuiDockNode* a = node->ChildNodes[0];
    ImGuiDockNode* b = node->ChildNodes[1];
    if (!a || !b || !a->IsVisible || !b->IsVisible || !node->HostWindow) return;
    const std::size_t axis = node->SplitAxis == ImGuiAxis_X ? 0u : 1u;
    ImRect bb;
    bb.Min = a->Pos;
    bb.Max = b->Pos;
    bb.Min[axis] += a->Size[axis];
    bb.Max[axis ^ 1] += b->Size[axis ^ 1];
    const int nodeId = static_cast<int>(node->ID);
    const ImGuiID seed = ImHashData(&nodeId, sizeof(nodeId), node->HostWindow->ID);
    const ImGuiID id = ImHashStr("##Splitter", 0, seed);
    const bool active = g.ActiveId == id;
    const bool hovered = g.HoveredId == id && g.HoveredIdTimer >= 0.08f;
    if (!active && !hovered) return;
    const ThemeColors& c = colors();
    const float thickness = 3.0f;
    const ImVec2 center = bb.GetCenter();
    ImRect bar = bb;
    bar.Min[axis] = center[axis] - thickness * 0.5f;
    bar.Max[axis] = center[axis] + thickness * 0.5f;
    bar.Min[axis ^ 1] += 4.0f; // short of the cards' rounded corners
    bar.Max[axis ^ 1] -= 4.0f;
    node->HostWindow->DrawList->AddRectFilled(bar.Min, bar.Max, (active ? c.textMuted : c.textFaint).u32(), thickness * 0.5f);
}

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
    for (int n = 0; n < g.DockContext.Nodes.Data.Size; ++n) {
        auto* node = static_cast<ImGuiDockNode*>(g.DockContext.Nodes.Data[n].val_p);
        if (node && node->IsSplitNode() && node->IsVisible) drawSplitter(node);
    }
    return result;
}

} // namespace ayana::editor
