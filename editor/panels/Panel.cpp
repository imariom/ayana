#include "Panel.h"

#include "../app/Fonts.h"
#include "../app/Widgets.h"

#include <cmath>

namespace ayana::editor {

ImU32 Panel::iconColor() const { return colors().iconDefault.u32(); }

ImVec2 Panel::windowPadding() const { return {metrics().windowPadding + 6.0f, metrics().windowPadding + 4.0f}; }

const std::string& Panel::windowName() {
    if (m_windowName.empty()) {
        // Reserve room for: grip, type icon, semibold title (DockChrome draws them).
        const ThemeMetrics& m = metrics();
        const float content = m.gripWidth + 8.0f + m.iconSize + 8.0f +
                              ui::textSize(fonts().semibold, m.fontUi + 0.5f, m_title).x + 6.0f;
        const float space = ui::textSize(fonts().regular, m.fontUi, " ").x;
        const int count = static_cast<int>(std::ceil(content / space));
        m_windowName.assign(static_cast<std::size_t>(count), ' ');
        m_windowName += "###";
        m_windowName += m_id;
    }
    return m_windowName;
}

bool Panel::begin() {
    const ThemeMetrics& m = metrics();
    // Dock tab bars take the frame height at Begin time: make it the header height.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        {ImGui::GetStyle().FramePadding.x, (m.panelHeader - m.fontUi) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, windowPadding());
    // Docked windows may update their node's splitters and tab bar during
    // Begin: use the same chrome colors as the dockspace (see EditorApp).
    ImGui::PushStyleColor(ImGuiCol_WindowBg, 0); // card background drawn by DockChrome
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, colors().accent.withAlpha(0.45f).u32());
    ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, colors().accent.u32());
    ImGui::PushStyleColor(ImGuiCol_Text, colors().textFaint.u32()); // tab close button
    const bool visible = ImGui::Begin(windowName().c_str(), &open, windowFlags());
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(2);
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
