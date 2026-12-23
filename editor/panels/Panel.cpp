#include "Panel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/TabLayout.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <cmath>
#include <format>

namespace ayana::editor {

ImU32 Panel::iconColor() const { return colors().iconDefault.u32(); }

ImVec2 Panel::windowPadding() const { return {metrics().windowPadding + 6.0f, metrics().windowPadding + 4.0f}; }

const std::string& Panel::windowName() {
    if (m_windowName.empty() || m_nameSelected != m_tabSelected) {
        const ThemeMetrics& m = metrics();
        ImFont* font = fonts().semibold; // every tab title (D-070)
        const float titleW = ui::textSize(font, m.fontTab, m_title).x;
        const float wanted = tabs::tabWidth(titleW);
        const float labelW = ImMax(1.0f, wanted - tabs::imguiOverhead());
        const float space = ui::textSize(fonts().regular, m.fontUi, " ").x;
        const int count = static_cast<int>(std::round(labelW / space));
        m_windowName.assign(static_cast<std::size_t>(ImMax(count, 1)), ' ');
        m_windowName += "###";
        m_windowName += m_id;
        m_nameSelected = m_tabSelected;
    }
    return m_windowName;
}

void pushDockChromeStyle() {
    const ThemeMetrics& m = metrics();
    // Tab bars and title bars take the frame height: make it the panel header height.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {tabs::kFramePaddingX, (m.panelHeader - m.fontUi) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, {tabs::kInnerSpacingX, ImGui::GetStyle().ItemInnerSpacing.y});
    // ImGui only provides interaction for tabs, close buttons and splitters; DockChrome draws them.
    ImGui::PushStyleColor(ImGuiCol_Text, 0);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, 0);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    // Splitters and resize borders: no fill of their own; DockChrome draws a thin neutral bar (D-073).
    ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, 0);
    ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, 0);
}

void popDockChromeStyle() {
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
}

bool Panel::begin(bool ownWindow) {
    const ThemeColors& c = colors();
    ImGuiWindow* existing = ImGui::FindWindowByName(windowId().c_str());
    // Floating: not docked, or alone in a floating dock node. A window alone in a node of the main dock space has
    // DockIsActive false too (the Hierarchy, the Inspector), but it's docked: its card (and outline) come from
    // DockChrome and its own background must stay transparent, or it paints over the outline.
    bool floating = false;
    if (existing) {
        if (!existing->DockNode) floating = true;
        else floating = !existing->DockIsActive && ImGui::DockNodeGetRootNode(existing->DockNode)->IsFloatingNode();
    }

    pushDockChromeStyle();
    // A floating window draws its own title (below): ImGui's close button, which takes the clicks, keeps the same
    // margin from the right edge as the icon has from the left.
    const bool ownTitle = floating && !existing->DockIsActive;
    if (ownTitle) ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {tabs::kLeftPad, ImGui::GetStyle().FramePadding.y});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, windowPadding());
    // Docked: the card background is drawn by DockChrome. Floating: a plain card.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, floating ? c.bgPanel.u32() : 0);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, c.bgTabstrip.u32());
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, c.bgTabstrip.u32());
    ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, c.bgTabstrip.u32());
    // When floating, unless it's being undocked at a size (m_undock), which this would replace.
    if (!(GImGui->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize))
        ImGui::SetNextWindowSize({380.0f, 460.0f}, ImGuiCond_FirstUseEver);
    if (floating) {
        const SizeLimits l = sizeLimits();
        ImGui::SetNextWindowSizeConstraints(l.min, l.max);
    }
    if (ownWindow) { // even over the main window, so that it's always the same kind of thing
        ImGuiWindowClass own;
        own.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        ImGui::SetNextWindowClass(&own);
    }
    const bool visible = ImGui::Begin(windowName().c_str(), &open, windowFlags());
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(ownTitle ? 2 : 1);
    popDockChromeStyle();

    // Floating (undocked) window: draw the tab-style title like a docked tab.
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (!w->DockIsActive && !(w->Flags & ImGuiWindowFlags_NoTitleBar)) {
        const ThemeMetrics& m = metrics();
        ImDrawList* dl = w->DrawList;
        const ImRect title = w->TitleBarRect();
        dl->PushClipRect(title.Min, title.Max, false);
        dl->AddLine({title.Min.x, title.Max.y - 0.5f}, {title.Max.x, title.Max.y - 0.5f}, c.borderPanel.u32());
        const float cy = (title.Min.y + title.Max.y) * 0.5f;
        float x = title.Min.x + tabs::kLeftPad;
        ui::drawIcon(dl, m_icon, {x + tabs::tabIconSize() * 0.5f, cy}, tabs::tabIconSize(), iconColor());
        x += tabs::tabIconSize() + tabs::kIconGap;
        const ImVec2 ts = ui::textSize(fonts().semibold, m.fontTab, m_title);
        ui::drawText(dl, fonts().semibold, m.fontTab, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), m_title);
        const ImVec2 xc{title.Max.x - tabs::kLeftPad - tabs::closeSize() * 0.5f, cy}; // ImGui's close button
        // Not clipped: the title is outside the area for the window's contents.
        const auto over = [&](ImVec2 min, ImVec2 max) { return GImGui->HoveredWindow == w && ImGui::IsMouseHoveringRect(min, max, false); };
        const bool hot = over({xc.x - 10, xc.y - 10}, {xc.x + 10, xc.y + 10});
        // On release, as ImGui's own menus: it closes every popup at the end of the frame of a press beside an item.
        if (over(title.Min, title.Max) && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) m_menuRequested = true;
        ui::debugRect(std::string("title.") + m_id, title.Min, title.Max);
        ui::drawIcon(dl, icons::kX, xc, m.iconSize - 2.0f, hot ? c.textPrimary.u32() : c.textFaint.u32());
        dl->PopClipRect();
        dl->PushClipRect(w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}, false);
        dl->AddRect(w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}, c.borderPanel.u32(), w->WindowRounding, 1.0f);
        dl->PopClipRect();
    }
    return visible;
}

void Panel::end() { ImGui::End(); }

float Panel::actionsWidth() const {
    const std::size_t n = headerActions().size();
    if (n == 0) return 0.0f;
    const float size = metrics().fieldHeight;
    return size * static_cast<float>(n) + 2.0f * static_cast<float>(n - 1);
}

void Panel::openActionMenu(const char* id) { ui::openMenu(id, m_actionMin, m_actionMax); }

void Panel::drawActions(EditorContext& ctx) {
    const std::vector<HeaderAction> actions = headerActions();
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float size = m.fieldHeight;
    ImGui::PushID("##panelActions");
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const HeaderAction& a = actions[i];
        if (i) ImGui::SameLine(0.0f, 2.0f);
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton("##a", {size, size});
        ui::debugRect(std::format("{}.action{}", m_id, i));
        const bool over = ImGui::IsItemHovered();
        const bool hover = over && !a.disabled;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (a.active) dl->AddRectFilled(p, {p.x + size, p.y + size}, c.bgSelected.u32(), metrics().radiusSmall);
        else if (hover) dl->AddRectFilled(p, {p.x + size, p.y + size}, c.bgHover.u32(), metrics().radiusSmall);
        ui::drawIcon(dl, a.icon, {p.x + size * 0.5f, p.y + size * 0.5f}, m.iconSize,
                     a.disabled ? c.textFaint.u32() : a.active ? c.accentText.u32() : hover ? c.textPrimary.u32() : c.iconDefault.u32());
        if (over && a.tooltip && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", a.tooltip);
        if (pressed && !a.disabled) {
            m_actionMin = p;
            m_actionMax = {p.x + size, p.y + size};
            onHeaderAction(ctx, static_cast<int>(i));
        }
        ImGui::PopID();
    }
    ImGui::PopID();
}

} // namespace ayana::editor
