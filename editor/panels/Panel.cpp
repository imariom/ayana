#include "Panel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/TabLayout.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <cmath>

namespace ayana::editor {

ImU32 Panel::iconColor() const { return colors().iconDefault.u32(); }

ImVec2 Panel::windowPadding() const { return {metrics().windowPadding + 6.0f, metrics().windowPadding + 4.0f}; }

const std::string& Panel::windowName() {
    if (m_windowName.empty() || m_nameSelected != m_tabSelected) {
        const ThemeMetrics& m = metrics();
        ImFont* font = m_tabSelected ? fonts().semibold : fonts().regular;
        const float titleW = ui::textSize(font, m.fontUi + 0.5f, m_title).x;
        const float wanted = m_tabSelected ? tabs::selectedWidth(titleW) : tabs::unselectedWidth(titleW);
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
    // ImGui only provides interaction for tabs and close buttons; DockChrome
    // draws them. Splitters are painted with Border / ResizeGrip* colors.
    ImGui::PushStyleColor(ImGuiCol_Text, 0);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, 0);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, colors().accent.withAlpha(0.45f).u32());
    ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, colors().accent.u32());
}

void popDockChromeStyle() {
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
}

bool Panel::begin() {
    const ThemeColors& c = colors();
    ImGuiWindow* existing = ImGui::FindWindowByName(windowId().c_str());
    const bool floating = existing && !existing->DockIsActive;

    pushDockChromeStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, windowPadding());
    // Docked: the card background is drawn by DockChrome. Floating: a plain card.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, floating ? c.bgPanel.u32() : 0);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, c.bgTabstrip.u32());
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, c.bgTabstrip.u32());
    ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, c.bgTabstrip.u32());
    ImGui::SetNextWindowSize({380.0f, 460.0f}, ImGuiCond_FirstUseEver); // when floating
    if (floating) {
        const SizeLimits l = sizeLimits();
        ImGui::SetNextWindowSizeConstraints(l.min, l.max);
    }
    const bool visible = ImGui::Begin(windowName().c_str(), &open, windowFlags());
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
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
        ui::drawIcon(dl, icons::kGripVertical, {x + m.gripWidth * 0.5f, cy}, m.gripWidth + 1.0f, c.iconGrip.u32());
        x += m.gripWidth + tabs::kGripGap;
        ui::drawIcon(dl, m_icon, {x + m.iconSize * 0.5f, cy}, m.iconSize, iconColor());
        x += m.iconSize + tabs::kIconGap;
        const ImVec2 ts = ui::textSize(fonts().semibold, m.fontUi + 0.5f, m_title);
        ui::drawText(dl, fonts().semibold, m.fontUi + 0.5f, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), m_title);
        const ImVec2 xc{title.Max.x - tabs::closeCenterFromRight(), cy};
        const bool hot = ImGui::IsMouseHoveringRect({xc.x - 10, xc.y - 10}, {xc.x + 10, xc.y + 10}) &&
                         GImGui->HoveredWindow == w;
        ui::drawIcon(dl, icons::kX, xc, m.iconSize - 1.0f, hot ? c.textPrimary.u32() : c.textFaint.u32());
        dl->PopClipRect();
        dl->PushClipRect(w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}, false);
        dl->AddRect(w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}, c.borderPanel.u32(), w->WindowRounding, 1.0f);
        dl->PopClipRect();
    }
    return visible;
}

void Panel::end() { ImGui::End(); }

void PlaceholderPanel::draw(EditorContext&) {
    const ThemeColors& c = colors();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const std::string msg = std::string(title()) + " arrives in " + m_milestone + ".";
    const ImVec2 ts = ui::textSize(fonts().regular, metrics().fontUi, msg);
    ImGui::SetCursorPos({ImGui::GetCursorPosX() + (avail.x - ts.x) * 0.5f, ImGui::GetCursorPosY() + avail.y * 0.45f});
    ui::text(msg, fonts().regular, metrics().fontUi, c.textMuted.u32());
}

} // namespace ayana::editor
