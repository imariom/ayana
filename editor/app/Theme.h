#pragma once

#include <imgui.h>

#include <cstdint>
#include <string_view>

// Editor theme: every color, size and radius from docs/design/STYLE.md as a
// named token. Panels read tokens from here and never hard-code a value.

namespace ayana::editor {

// The editor's two themes: Dark gray (the default) and Light gray (D-301; they replace Dark, Dark Gray and Light).
enum class ThemeMode : std::uint8_t { DarkGray, LightGray };
inline bool isDarkMode(ThemeMode m) { return m == ThemeMode::DarkGray; }

// Accent presets (Preferences > Appearance). Violet is STYLE.md's; the others
// derive the link color and selection tint from their accent.
enum class AccentPreset : std::uint8_t { Neutral, Violet, Blue, Teal, Orange };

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
    Color bgStatusBar; // the bottom status bar: a band set apart from bg.window
    Color bgWindow, bgPanel, bgTabstrip, bgTabActive, bgRaised, bgInput, bgHover, bgSelected, bgBadge;
    Color textOnSelected;
    // Borders
    Color borderPanel, borderControl, borderDashed;
    // The Inspector's sections (D-317): a component's header strip, its line on top, what's under it, and a quieter strip
    // for a part of a component
    Color sectionHeader, sectionHeaderHover, sectionLine, sectionBody, sectionPart;
    // A slider's track, up to its handle and after it, and the handle
    Color sliderFill, sliderTrack, sliderHandle;
    // Text & icons
    Color textPrimary, textSecondary, textMuted, textFaint, iconDefault, iconGrip;
    // Buttons / menus
    Color buttonStrong, buttonStrongText; // light: neutral filled button
    Color button, buttonHover, buttonBorder; // a button in a panel or dialog: lighter than what's under it (D-319)
    Color checkFill, checkBorder, checkMark; // a checkbox: a dark (light: white) box, on or off, and its check (D-319)
    // Accents
    Color brand; // Ayana violet, used sparingly (D-086): logo, active tab (line and title), selected row's edge, 3D|2D, focus, avatar
    Color accent, accentText, onAccent;
    // Status
    Color statusOk, statusWarning, statusWarningRowBg, statusError, statusInfo, statusInfoText;
    Color playTint, playBanner, playChrome;
    // Play, Pause and Step in the top bar (D-313): a gray set apart from the bar, one icon color for all three, and the
    // icon on the accent of the one that's on.
    Color playGroup, playGroupHover, playGroupIcon, playGroupOnIcon;
    Color uiNavArrow; // the UI Designer's keyboard and gamepad navigation arrows (polish 3.16)
    // The UI Designer's selection, as design tools draw it (Figma-like blue): hover and selection outlines, the
    // handles' border, the distance guides and the size label; text on it, and the handles' fill.
    Color uiSelection, uiSelectionText, uiHandleFill;
    // Window buttons drawn by the editor (custom chrome on Windows / Linux)
    Color windowCloseHover, windowCloseHoverText;
    // Axes & gizmos
    Color axisX, axisY, axisZ, gizmoCenter;
    Color gizmoLight; // a selected 2D light's radius and a particle emitter's outline (D-088)
    Color gizmoShadow; // Shadow Caster 2D outlines and the Edit Shape tool's shadow handles (D-142)
    Color gizmoWater;  // a selected Water 2D: its rectangle, waterline and reflected band (D-143)
    Color gizmoTrigger; // a trigger's outline: apart from solid colliders' green
    Color gizmoCamera; // a selected camera's dead zone and bounds (D-218)
    Color gizmoWalk;   // a selected Navigation Mesh: where one can walk (D-264)
    Color gizmoSound;  // a selected Audio Source's near and far distances (D-209)
    Color gizmoBone;   // a selected Sprite Skin's bones (D-299)
    Color gizmoMesh;   // and its mesh's lines
    Color gizmoWeight; // and its selected bone, and how much each point follows it
    // Scene view overlays drawn over game art (all themes): tile brush preview tint and outline
    Color viewportBrushTint, viewportBrushOutline;
    Color viewportCellLine; // around the cells of an isometric or hexagonal tilemap
    Color onionBefore, onionAfter; // tints of the frames before and after the one shown, in the Animator (D-225)
    Color wireNumber, wirePair, wireColor, wireFour; // a graph's pins and wires, by how many numbers go along them: 1, 2, 3 and 4 (D-374)
    Color wireText, wireBool, wireStep; // and Flow's: a text, yes or no, and what comes next (D-428)
    // The Code panel (D-418): what the words of a script are, and what's behind them
    Color codeKeyword, codeConstant, codeType, codeFunction, codeString, codeNumber, codeComment, codeDirective;
    Color codeSelection, codeFound, codeLine, codeIndent;
    Color terrainMark; // the parts of a tile that are its terrain, in the Tile Palette (D-223)
    Color fieldX, fieldY, fieldZ;
    // One color per kind of object, for its icon wherever it shows (ObjectKinds.h, D-322). Not the brand violet's hue.
    Color kindCamera, kindLight, kindSprite, kindTilemap, kindMesh, kindEffect, kindAudio, kindUi;
    Color iconFolder;
    Color iconCSharp, iconLua, iconCpp;
    // The Profiler's bars (D-208): the game's logic, physics, rendering, and the editor itself
    Color chartGame, chartPhysics, chartRender, chartOther;
    // Floating shadows (menus, palette, dialogs)
    Color shadow;
};

// Section 3 and 4 of STYLE.md (sizes in points; the renderer scales for HiDPI).
// Denser UI with corner radii of at most 6 pt (docs/DECISIONS.md D-014);
// keep these values in sync with STYLE.md sections 3–6.
struct ThemeMetrics {
    // Typography
    float fontUi = 12.5f;    // every row, label, field and button; panels use the same (D-314)
    float fontTitle = 13.5f; // an object's name, a panel's empty state
    float fontMenu = 13.0f;
    float fontCaption = 11.0f;
    float fontMono = 11.5f;
    float fontHeading = 20.0f;
    float fontTopBar = 12.5f;
    float iconSize = 14.0f;
    float iconTopBar = 15.0f;
    // Heights
    float topBarHeight = 40.0f;  // the single top bar (STYLE.md section 5)
    float topBarControl = 28.0f; // its buttons, fields, segmented toggle
    float statusBarHeight = 30.0f;
    float panelHeader = 24.0f; // D-070: VS Code-like, a third lower than STYLE.md's 36
    float tabHeight = 24.0f;   // the active tab fills the strip
    float fontTab = 11.5f;     // tab titles
    float codeTabs = 34.0f;    // the Code panel's strip of open files
    float headerButton = 20.0f; // panel header actions and "+"
    float rowHeight = 26.0f;
    float componentRow = 24.0f;
    float inputHeight = 27.0f;
    float fieldHeight = 30.0f; // search and command fields, filter chips, header name field
    float iconButton = 26.0f;
    float menuRow = 24.0f;
    float chipHeight = 27.0f;
    float checkboxSize = 14.0f;
    float avatarSize = 24.0f;
    float logoSize = 18.0f;
    float assetTile = 84.0f;
    float toolStripButton = 34.0f; // Scene view tool strip (max)
    // Top bar widths and breakpoints
    float playButtonWidth = 66.0f;
    float windowButtonWidth = 46.0f;   // minimize / maximize / close (Windows, Linux)
    float topBarCompactWidth = 1200.0f; // below: no scene name, the Layout button is its icon
    float topBarNarrowWidth = 900.0f;   // below: the "A" instead of the logo
    // Spacing
    float unit = 4.0f;
    float panelGap = 6.0f;
    float windowPadding = 6.0f;
    float treeIndent = 16.0f;
    float gripWidth = 11.0f;
    // Radii. Panels, dialogs and menus at most 6 pt; everything inside them at most 2 pt (D-312).
    float radiusPanel = 2.0f; // as what's inside (D-395)
    float radiusTab = 2.0f; // D-069 (STYLE.md had 6)
    float radiusCodeTab = 7.0f; // the shown file's tab in the Code panel, at its top and at its foot (D-433)
    float radiusButton = 2.0f;
    float radiusInput = 2.0f;
    float radiusChip = 2.0f;
    float radiusSmall = 2.0f; // checkboxes, small hover backgrounds, progress bars
    float radiusCard = 2.0f;  // cards and blocks inside a panel or dialog
    float radiusOverlayChip = 2.0f;
    float radiusPill = 2.0f;
    float radiusDialog = 6.0f;
    float radiusMenu = 10.0f;   // menus and dropdown lists (D-315)
    float radiusTooltip = 3.0f;
    float radiusMenuRow = 5.0f; // the row under the mouse in one
    // Default dock sizes (section 5)
    float hierarchyWidth = 260.0f;
    float inspectorWidth = 320.0f;
    float bottomDockHeight = 240.0f;
    float assetsShare = 0.64f;
    // Status bar
    float progressWidth = 180.0f;
};

struct Theme {
    ThemeMode mode = ThemeMode::DarkGray;
    AccentPreset accent = AccentPreset::Neutral;
    bool comfortable = false; // density: taller rows and fields
    ThemeColors colors;
    ThemeMetrics metrics;
};

// The Project Hub's own colors (the 2026-12 Hub mockups, docs/design/mockups/hub), in the theme's dark or light gray
// (D-300).
struct HubColors {
    Color bg, line;                        // the window, and the lines under the title bar and over the status bar
    Color field, fieldBorder;              // search, inputs, secondary buttons, the segmented control
    Color segmentSelected;                 // the chosen tab
    Color card, cardHeader, cardBorder;    // the recent-projects list and template cards
    Color rowSelected, rowBar;             // a chosen row, and the bar at its left
    Color selectedTint;                    // a chosen template or target: violet over the field
    Color chip, imageEmpty;                // target and tag chips; the Empty project's picture
    Color button, buttonHover;             // the row's ⋮ when it's shown
    Color menu, menuGlass, menuBorder, menuHover, menuLine; // menuGlass: over what's blurred behind an open menu (D-315)
    Color textPrimary, textSecondary, textMuted, textFaint;
    Color accent, accentHover, onAccent, accentLine;
    Color windowBorder;                    // the 1 px line around the Hub and the splash
    Color splashText, splashVersion;       // the splash's tagline and version, on its picture (the same in both themes)
    Color danger, ok;
    Color dropBorder;
    Color tileBg[6], tileText[6];          // a project without a picture: its initial on one of these
};
const HubColors& hubColors();

// The Project Hub's motion (D-304): durations in seconds, distances in points. Everything eases out (cubic).
struct HubMotion {
    float page = 0.18f;      // a page sliding and fading in (Projects <-> Templates, New project, Open project)
    float pageSlide = 28.0f; // how far it slides
    float hubFadeIn = 0.25f; // the Hub after the splash
    float splashOut = 0.20f; // the splash fading out, at its end
    float segment = 0.16f;   // the chosen tab's background sliding to the new tab
    float hover = 0.10f;     // hover and selection colors
    float menu = 0.12f;      // menus and tooltips fading in
    float menuScale = 0.96f; // and growing from this size
    float stagger = 0.02f;   // the gap between list items coming in
    float itemIn = 0.20f;    // one item's fade
    float itemRise = 6.0f;   // and how far it rises
};
inline constexpr HubMotion kHubMotion{};

const Theme& theme();
const ThemeColors& colors();
const ThemeMetrics& metrics();
// A panel can draw with other metrics (the compact Inspector, D-076): metrics() returns them until the scope ends.
ThemeMetrics compactMetrics(); // VS Code-like density: 22px inputs and rows, 12px text, 68px asset tiles
class ScopedMetrics {
public:
    explicit ScopedMetrics(const ThemeMetrics& m);
    ~ScopedMetrics();
    ScopedMetrics(const ScopedMetrics&) = delete;
    ScopedMetrics& operator=(const ScopedMetrics&) = delete;

private:
    ThemeMetrics m_saved;
};

// Switches the active theme and re-applies the Dear ImGui style.
void setTheme(ThemeMode mode);
void setAccent(AccentPreset accent);
// Compact (STYLE.md) or comfortable density: row, input and field heights.
void setDensity(bool comfortable);
// The code font size (Console, script fields, the Lua prompt).
void setCodeFontSize(float points);
// Another theme's colors (the Preferences theme cards preview them).
ThemeColors themeColors(ThemeMode mode, AccentPreset accent);
// Linear blend of two colors (t = 0: a, 1: b).
Color mixColors(Color a, Color b, float t);
// The accent's own color, for the Preferences swatches.
Color accentSwatch(AccentPreset accent);
// Maps theme tokens onto ImGuiStyle (called by setTheme()).
void applyImGuiStyle(const Theme& t);

const char* toString(ThemeMode mode);
// "dark-gray" / "light-gray", and the names of the older themes (dark, gray: Dark gray; light: Light gray).
ThemeMode themeModeFromString(std::string_view name);
const char* displayName(ThemeMode mode); // "Dark gray", "Light gray"

} // namespace ayana::editor
