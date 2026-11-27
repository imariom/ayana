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
// Revised 2026-11-27 at the owner's request: ~10% denser than the STYLE.md
// values, and no corner radius above 6 pt (docs/DECISIONS.md D-014).
struct ThemeMetrics {
    // Typography
    float fontUi = 12.5f;
    float fontMenu = 13.0f;
    float fontCaption = 11.0f;
    float fontMono = 11.5f;
    float fontHeading = 20.0f;
    float fontLogo = 19.0f;
    float iconSize = 14.0f;
    float iconToolbar = 14.0f;
    // Heights
    float titleBarHeight = 46.0f;
    float toolbarHeight = 48.0f;
    float toolbarControl = 34.0f;
    float statusBarHeight = 30.0f;
    float panelHeader = 36.0f;
    float tabHeight = 30.0f;
    float rowHeight = 26.0f;
    float componentRow = 30.0f;
    float inputHeight = 27.0f;
    float fieldHeight = 30.0f; // search and command fields, filter chips, header name field
    float iconButton = 26.0f;
    float menuRow = 26.0f;
    float chipHeight = 27.0f;
    float checkboxSize = 16.0f;
    float avatarSize = 30.0f;
    float logoSize = 22.0f;
    float assetTile = 84.0f;
    // Toolbar widths
    float layoutChipWidth = 200.0f;
    float segmentWidth = 46.0f;
    float playButtonWidth = 84.0f;
    float toolbarSquare = 38.0f;
    float buildButtonWidth = 120.0f;
    // Spacing
    float unit = 4.0f;
    float panelGap = 6.0f;
    float windowPadding = 6.0f;
    float treeIndent = 16.0f;
    float gripWidth = 11.0f;
    // Radii (maximum 6 pt)
    float radiusPanel = 6.0f;
    float radiusTab = 6.0f;
    float radiusButton = 6.0f;
    float radiusInput = 5.0f;
    float radiusChip = 4.0f;
    float radiusSmall = 3.0f; // checkboxes, small hover backgrounds, progress bars
    float radiusOverlayChip = 5.0f;
    float radiusPill = 6.0f;
    float radiusDialog = 6.0f;
    float radiusMenu = 6.0f;
    float menuPadding = 5.0f;
    // Default dock sizes (section 5)
    float hierarchyWidth = 260.0f;
    float inspectorWidth = 320.0f;
    float bottomDockHeight = 240.0f;
    float assetsShare = 0.64f;
    // Status bar
    float progressWidth = 180.0f;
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
