#include "Theme.h"

namespace ayana::editor {

namespace {

constexpr Color H(std::uint32_t rgb) { return Color::hex(rgb); }

ThemeColors makeShared() {
    ThemeColors c{};
    c.accent = H(0x7C5CFF);
    c.logoCrossbar = H(0xC9BBFF);
    c.onAccent = H(0xFFFFFF);
    c.axisX = H(0xFF5A5A);
    c.axisY = H(0x5BE37D);
    c.axisZ = H(0x4C8DFF);
    c.gizmoCenter = H(0xFFFFFF);
    c.iconCamera = H(0x5AA9FF);
    c.iconLight = H(0xFFC24B);
    c.iconTerrain = H(0x3DDC97);
    c.iconFolder = H(0x7C5CFF);
    c.iconFolderScene = H(0xE3A64A);
    c.iconEnemy = H(0xFF6B6B);
    c.iconRocks = H(0xC9A27A);
    c.iconCSharp = H(0xA996FF);
    c.iconLua = H(0x8FB8FF);
    c.iconCpp = H(0x6FD3A8);
    return c;
}

ThemeColors makeDark() {
    ThemeColors c = makeShared();
    c.bgWindow = H(0x0B0B0E);
    c.bgStatusBar = H(0x1E1E23);
    c.bgPanel = H(0x141417);
    c.bgTabstrip = H(0x111114);
    c.bgTabActive = H(0x1B1B20);
    c.bgRaised = H(0x1D1D22);
    c.bgInput = H(0x0C0C0F);
    c.bgHover = H(0x242429);
    c.bgSelected = H(0x2A2440);
    c.textOnSelected = H(0xFFFFFF);
    c.bgBadge = H(0x34343C);
    c.borderPanel = H(0x24242A);
    c.borderControl = H(0x2B2B32);
    c.borderDashed = H(0x4A4A55);
    c.textPrimary = H(0xE8E8EC);
    c.textSecondary = H(0xC4C4CC);
    c.textMuted = H(0x9C9CA8);
    c.textFaint = H(0x8A8A96);
    c.iconDefault = H(0xB5B5BE);
    c.iconGrip = H(0x80808C);
    c.buttonStrong = H(0x1B1B20); // dark uses the raised secondary button
    c.buttonStrongText = H(0xE8E8EC);
    c.menuHighlight = H(0x242429);
    c.menuHighlightText = H(0xE8E8EC);
    c.accentText = H(0xA996FF);
    c.statusOk = H(0x3DDC97);
    c.statusWarning = H(0xFFC24B);
    c.statusWarningRowBg = H(0x2A2412);
    c.statusError = H(0xFF6B6B);
    c.statusInfo = H(0x5AA9FF);
    c.statusInfoText = H(0x8FB8FF);
    c.playTint = H(0xF4A46A);
    c.playBanner = H(0x3A2A12);
    c.playChrome = H(0x17130C);
    c.windowCloseHover = H(0xC42B1C);
    c.windowCloseHoverText = H(0xFFFFFF);
    c.fieldX = H(0xFF6B6B);
    c.fieldY = H(0x5BE37D);
    c.fieldZ = H(0x5AA9FF);
    c.shadow = Color{0, 0, 0, 153}; // rgba(0,0,0,.6)
    return c;
}

ThemeColors makeLight() {
    ThemeColors c = makeShared();
    c.bgWindow = H(0xE9E9EC);
    c.bgStatusBar = H(0xDCDCE1);
    c.bgPanel = H(0xFAFAFB);
    c.bgTabstrip = H(0xEFEFF2);
    c.bgTabActive = H(0xFFFFFF);
    c.bgRaised = H(0xF1F1F4);
    c.bgInput = H(0xFFFFFF);
    c.bgHover = H(0xE6E6EB);
    c.bgSelected = H(0xECEAFB);
    c.textOnSelected = H(0x17171B);
    c.bgBadge = H(0xE6E6EB);
    c.borderPanel = H(0xE2E2E7);
    c.borderControl = H(0xDCDCE2);
    c.borderDashed = H(0xA8A8B4);
    c.textPrimary = H(0x17171B);
    c.textSecondary = H(0x3F3F4A);
    c.textMuted = H(0x5E5E6A);
    c.textFaint = H(0x6E6E7A);
    c.iconDefault = H(0x4A4A55);
    c.iconGrip = H(0x80808C); // not specified for light; dark value reads well on both
    c.buttonStrong = H(0x1F1F24);
    c.buttonStrongText = H(0xFFFFFF);
    c.menuHighlight = H(0x1F1F24);
    c.menuHighlightText = H(0xFFFFFF);
    c.accentText = H(0x5B3FD6);
    c.statusOk = H(0x1F9D63);
    c.statusWarning = H(0x9A6400);
    c.statusWarningRowBg = H(0xFFF4DA);
    c.statusError = H(0xC2362F);
    c.statusInfo = H(0x2F64C4);
    c.statusInfoText = H(0x2F64C4);
    c.playTint = H(0x9A4E12);
    c.playBanner = H(0xF3DDB5);
    c.playChrome = H(0xF6E9D2);
    c.windowCloseHover = H(0xC42B1C);
    c.windowCloseHoverText = H(0xFFFFFF);
    c.fieldX = H(0xC2362F);
    c.fieldY = H(0x2FAE55);
    c.fieldZ = H(0x2F7FD6);
    c.shadow = Color{0, 0, 0, 56}; // rgba(0,0,0,.22)
    return c;
}

Theme g_theme = {ThemeMode::Dark, makeDark(), {}};

} // namespace

const Theme& theme() { return g_theme; }
const ThemeColors& colors() { return g_theme.colors; }
const ThemeMetrics& metrics() { return g_theme.metrics; }

const char* toString(ThemeMode mode) { return mode == ThemeMode::Dark ? "dark" : "light"; }

void setTheme(ThemeMode mode) {
    g_theme.mode = mode;
    g_theme.colors = mode == ThemeMode::Dark ? makeDark() : makeLight();
    applyImGuiStyle(g_theme);
}

void applyImGuiStyle(const Theme& t) {
    const ThemeColors& c = t.colors;
    const ThemeMetrics& m = t.metrics;
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowPadding = {m.windowPadding + 3.0f, m.windowPadding};
    s.FramePadding = {m.unit * 2.0f, (m.inputHeight - m.fontUi) * 0.5f};
    s.ItemSpacing = {m.unit * 1.75f, m.unit * 1.25f};
    s.ItemInnerSpacing = {m.unit * 1.25f, m.unit * 1.25f};
    s.CellPadding = {m.unit * 2.0f, m.unit};
    s.IndentSpacing = m.treeIndent;
    s.ScrollbarSize = 8.0f;
    s.GrabMinSize = 8.0f;

    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.TabBorderSize = 0.0f;
    s.TabBarBorderSize = 0.0f;
    s.TabBarOverlineSize = 0.0f;
    s.DockingSeparatorSize = m.panelGap;

    s.WindowRounding = m.radiusPanel;
    s.ChildRounding = m.radiusInput;
    s.FrameRounding = m.radiusInput;
    s.PopupRounding = m.radiusMenu;
    s.ScrollbarRounding = m.radiusInput;
    s.GrabRounding = m.radiusChip;
    s.TabRounding = m.radiusTab;

    s.WindowMenuButtonPosition = ImGuiDir_None;
    s.TabCloseButtonMinWidthSelected = -1.0f; // always visible on the active tab
    s.TabCloseButtonMinWidthUnselected = 0.0f; // on hover for inactive tabs
    s.SeparatorTextBorderSize = 1.0f;
    s.SelectableTextAlign = {0.0f, 0.5f};
    s.DisabledAlpha = 0.4f; // STYLE.md section 7

    ImVec4* col = s.Colors;
    const ImVec4 clear{0, 0, 0, 0};
    col[ImGuiCol_Text] = c.textPrimary.vec4();
    col[ImGuiCol_TextDisabled] = c.textMuted.vec4();
    col[ImGuiCol_WindowBg] = c.bgPanel.vec4();
    col[ImGuiCol_ChildBg] = clear;
    col[ImGuiCol_PopupBg] = c.bgPanel.vec4();
    col[ImGuiCol_Border] = c.borderPanel.vec4();
    col[ImGuiCol_BorderShadow] = clear;
    col[ImGuiCol_FrameBg] = c.bgInput.vec4();
    col[ImGuiCol_FrameBgHovered] = c.bgInput.vec4();
    col[ImGuiCol_FrameBgActive] = c.bgInput.vec4();
    col[ImGuiCol_TitleBg] = clear; // dock headers are drawn by DockChrome
    col[ImGuiCol_TitleBgActive] = clear;
    col[ImGuiCol_TitleBgCollapsed] = clear;
    col[ImGuiCol_MenuBarBg] = c.bgWindow.vec4();
    col[ImGuiCol_ScrollbarBg] = clear;
    col[ImGuiCol_ScrollbarGrab] = c.bgBadge.vec4();
    col[ImGuiCol_ScrollbarGrabHovered] = c.borderDashed.vec4();
    col[ImGuiCol_ScrollbarGrabActive] = c.borderDashed.vec4();
    col[ImGuiCol_CheckMark] = c.onAccent.vec4();
    col[ImGuiCol_SliderGrab] = c.accent.vec4();
    col[ImGuiCol_SliderGrabActive] = c.accent.vec4();
    col[ImGuiCol_Button] = c.bgTabActive.vec4();
    col[ImGuiCol_ButtonHovered] = c.bgHover.vec4();
    col[ImGuiCol_ButtonActive] = c.bgHover.vec4();
    col[ImGuiCol_Header] = c.bgSelected.vec4();
    col[ImGuiCol_HeaderHovered] = c.bgHover.vec4();
    col[ImGuiCol_HeaderActive] = c.bgSelected.vec4();
    col[ImGuiCol_Separator] = c.borderPanel.vec4();
    col[ImGuiCol_SeparatorHovered] = c.borderPanel.vec4();
    col[ImGuiCol_SeparatorActive] = c.accent.vec4();
    col[ImGuiCol_ResizeGrip] = clear;
    col[ImGuiCol_ResizeGripHovered] = clear;
    col[ImGuiCol_ResizeGripActive] = clear;
    col[ImGuiCol_InputTextCursor] = c.textPrimary.vec4();
    // Tabs are drawn by DockChrome; ImGui only provides interaction.
    col[ImGuiCol_Tab] = clear;
    col[ImGuiCol_TabHovered] = clear;
    col[ImGuiCol_TabSelected] = clear;
    col[ImGuiCol_TabSelectedOverline] = clear;
    col[ImGuiCol_TabDimmed] = clear;
    col[ImGuiCol_TabDimmedSelected] = clear;
    col[ImGuiCol_TabDimmedSelectedOverline] = clear;
    col[ImGuiCol_DockingPreview] = c.accent.withAlpha(0.35f).vec4();
    col[ImGuiCol_DockingEmptyBg] = clear;
    col[ImGuiCol_TableHeaderBg] = c.bgTabstrip.vec4();
    col[ImGuiCol_TableBorderStrong] = c.borderPanel.vec4();
    col[ImGuiCol_TableBorderLight] = c.borderPanel.vec4();
    col[ImGuiCol_TableRowBg] = clear;
    col[ImGuiCol_TableRowBgAlt] = clear;
    col[ImGuiCol_TextSelectedBg] = c.accent.withAlpha(0.35f).vec4();
    col[ImGuiCol_DragDropTarget] = c.accent.vec4();
    col[ImGuiCol_NavCursor] = c.accent.vec4();
    col[ImGuiCol_NavWindowingHighlight] = c.accent.vec4();
    col[ImGuiCol_NavWindowingDimBg] = c.bgWindow.withAlpha(0.6f).vec4();
    col[ImGuiCol_ModalWindowDimBg] = c.bgWindow.withAlpha(0.6f).vec4();
    col[ImGuiCol_PlotHistogram] = c.accent.vec4();
    col[ImGuiCol_PlotLines] = c.accent.vec4();
}

} // namespace ayana::editor
