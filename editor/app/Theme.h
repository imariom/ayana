#pragma once

#include <imgui.h>

#include <cstdint>

// Editor theme: every color, size and radius from docs/design/STYLE.md as a
// named token. Panels read tokens from here and never hard-code a value.

namespace ayana::editor {

enum class ThemeMode : std::uint8_t { Dark, Light };

struct Color {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;

    constexpr ImU32 u32() const { return IM_COL32(r, g, b, a); }
    constexpr ImVec4 vec4() const { return {r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f}; }
    constexpr Color withAlpha(float alpha) const {
        return {r, g, b, static_cast<std::uint8_t>(alpha * 255.0f + 0.5f)};
    }
    static constexpr Color hex(std::uint32_t rgb) {
        return {static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>(rgb >> 8),
                static_cast<std::uint8_t>(rgb), 255};
    }
};

// Section 2 of STYLE.md.
struct ThemeColors {
    // Surfaces
    Color bgWindow, bgPanel, bgTabstrip, bgTabActive, bgRaised, bgInput, bgHover, bgSelected, bgBadge;
    Color textOnSelected;
    // Borders
    Color borderPanel, borderControl, borderDashed;
    // Text & icons
    Color textPrimary, textSecondary, textMuted, textFaint, iconDefault, iconGrip;
    // Buttons / menus
    Color buttonStrong, buttonStrongText; // light: neutral filled button
    Color menuHighlight, menuHighlightText;
    // Accents
    Color accent, accentText, logoCrossbar, onAccent;
    // Status
    Color statusOk, statusWarning, statusWarningRowBg, statusError, statusInfo, statusInfoText;
    Color playTint, playBanner, playChrome;
    // Axes & gizmos
    Color axisX, axisY, axisZ, gizmoCenter;
    Color fieldX, fieldY, fieldZ;
    // Object-type icon colors
    Color iconCamera, iconLight, iconTerrain, iconFolder, iconFolderScene, iconEnemy, iconRocks;
    Color iconCSharp, iconLua, iconCpp;
    // Floating shadows (menus, palette, dialogs)
    Color shadow;
};

// Section 3 and 4 of STYLE.md (sizes in points; the renderer scales for HiDPI).
struct ThemeMetrics {
    // Typography
    float fontUi = 13.5f;
    float fontMenu = 14.0f;
    float fontCaption = 12.0f;
    float fontMono = 12.5f;
    float fontHeading = 22.0f;
    float fontLogo = 21.0f;
    float iconSize = 16.0f;
    float iconToolbar = 16.0f;
    // Heights
    float titleBarHeight = 52.0f;
    float toolbarHeight = 54.0f;
    float toolbarControl = 38.0f;
    float statusBarHeight = 34.0f;
    float panelHeader = 40.0f;
    float tabHeight = 34.0f;
    float rowHeight = 29.0f;
    float componentRow = 34.0f;
    float inputHeight = 30.0f;
    float iconButton = 30.0f;
    float menuRow = 28.0f;
    float chipHeight = 30.0f;
    // Spacing
    float unit = 4.0f;
    float panelGap = 8.0f;
    float windowPadding = 8.0f;
    float treeIndent = 18.0f;
    float gripWidth = 12.0f;
    // Radii
    float radiusPanel = 10.0f;
    float radiusTab = 8.0f;
    float radiusButton = 8.0f;
    float radiusInput = 6.0f;
    float radiusChip = 5.0f;
    float radiusOverlayChip = 7.0f;
    float radiusPill = 14.0f;
    float radiusDialog = 14.0f;
    float radiusMenu = 10.0f;
    float menuPadding = 6.0f;
    // Default dock sizes (section 5)
    float hierarchyWidth = 270.0f;
    float inspectorWidth = 340.0f;
    float bottomDockHeight = 262.0f;
    float assetsShare = 0.64f;
    // Status bar
    float progressWidth = 200.0f;
};

struct Theme {
    ThemeMode mode = ThemeMode::Dark;
    ThemeColors colors;
    ThemeMetrics metrics;
};

const Theme& theme();
const ThemeColors& colors();
const ThemeMetrics& metrics();

// Switches the active theme and re-applies the Dear ImGui style.
void setTheme(ThemeMode mode);
// Maps theme tokens onto ImGuiStyle (called by setTheme()).
void applyImGuiStyle(const Theme& t);

const char* toString(ThemeMode mode);

} // namespace ayana::editor
