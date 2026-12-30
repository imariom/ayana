#pragma once

#include "Theme.h"

#include <ayana/rhi/Types.h>
#include <imgui.h>
#include <map>
#include <string>

#include <initializer_list>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

// Small custom widgets that implement STYLE.md section 6 on top of Dear
// ImGui. All colors come from theme tokens.

namespace ayana::editor::ui {

// --- Menus, context menus and dropdown lists (STYLE.md section 6, D-314) ---
// One look for all of them, on every system (D-315): frosted, with round corners, 24 px rows, Inter 13, the shortcut at the
// right, "›" for submenus, and the row under the mouse in the brand color. Shortcuts are given as in the menu bar's model
// ("Mod+D", "Del") and shown the system's way (⌘D, ⌫; Ctrl+D, Del). A menu where a row has an icon or a check leaves room for them at the left of every row; one without
// doesn't. They wrap Dear ImGui's popups, so hover-to-open submenus, keyboard navigation and closing behave as ImGui's do.
// Pair each begin that returns true with its end: beginPopup*/endPopup, beginMenu/endMenu,
// beginMenuBarMenu/endMenuBarMenu, beginCombo/endCombo.

// Opens a menu below the last item (its button), or below the rect given: above it or by its right edge where
// there's more room. Instead of ImGui::OpenPopup, which opens at the mouse, over the button.
void openMenu(const char* id);
void openMenu(const char* id, ImVec2 min, ImVec2 max);
bool beginPopup(const char* id, float minWidth = 0.0f);
bool beginPopupContextItem(const char* id = nullptr, ImGuiPopupFlags flags = ImGuiPopupFlags_MouseButtonRight);
bool beginPopupContextWindow(const char* id = nullptr, ImGuiPopupFlags flags = ImGuiPopupFlags_MouseButtonRight);
void endPopup();
bool beginMenu(const char* label, bool enabled = true, const char* icon = nullptr); // a submenu row inside a menu
void endMenu();
bool beginMenuBarMenu(const char* label, bool enabled = true); // a top-level menu in an ImGui menu bar
void endMenuBarMenu();
bool menuItem(const char* label, const char* shortcut = nullptr, bool checked = false, bool enabled = true);
bool menuItem(const char* label, const char* shortcut, bool* checked, bool enabled = true); // toggles *checked
// `icon` may be null; a checked row shows its check there.
bool iconMenuItem(const char* icon, const char* label, const char* shortcut = nullptr, bool checked = false,
                  bool enabled = true);
void menuSeparator();
void menuHeading(std::string_view text); // a small label above a group of rows
// Shortcuts that people have changed: a menu that writes the usual keys shows the ones they are now (D-334).
void setChangedShortcuts(std::map<std::string, std::string, std::less<>> usualToNow);
std::string menuShortcut(std::string_view keys); // "Mod+Shift+S" as this system writes it
const char* revealLabel();                       // "Show in Finder" / "Show in Explorer" / "Show in File Manager"
void setMenuMotion(bool on); // off: menus open at once (Reduce motion, checks, screenshots)
// A dropdown field and its list: as ImGui::BeginCombo / Selectable / EndCombo, looking like the fields and the menus.
bool beginCombo(const char* id, const char* preview, ImGuiComboFlags flags = 0);
bool comboItem(const char* label, bool selected = false);
void endCombo();
// True while any popup or menu is open: buttons don't show their tooltips over it.
bool anyPopupOpen();

// A slider from `lo` to `hi` (D-317): a thin track and a round handle, `width` wide and as tall as an input. `step`: only
// multiples of it from `lo` on (0: any value). True when it moved.
bool slider(const char* id, float& v, float lo, float hi, float step, float width);

// --- Text & icons ---
ImVec2 textSize(ImFont* font, float size, std::string_view text);
// The text, or its start and "…" when it's wider than `width`.
std::string shortened(ImFont* font, float size, std::string_view text, float width);
void drawText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view text);
// Draws an icon glyph centered in a square of `size` at `center`.
void drawIcon(ImDrawList* dl, const char* icon, ImVec2 center, float size, ImU32 color);
// Inline icon as a layout item (size x size).
void icon(const char* icon, ImU32 color, float size = 0.0f);
// Text in a specific font/size/color as a layout item.
void text(std::string_view str, ImFont* font, float size, ImU32 color);

// --- Buttons ---
// A sentence or two in a tooltip, on lines of a comfortable length (D-396).
void helpTooltip(std::string_view text);
bool iconButton(const char* id, const char* icon, float size = 0.0f, const char* tooltip = nullptr,
                bool active = false, bool filled = false); // filled: with a button's background, as beside a field
// Accent-filled button, one per screen.
bool primaryButton(const char* id, const char* icon, std::string_view label, ImVec2 size);
// Neutral raised button with a control border.
bool secondaryButton(const char* id, const char* icon, std::string_view label, ImVec2 size, bool disabled = false);
// Full-width dashed button ("Add Component").
bool dashedButton(const char* id, const char* icon, std::string_view label, float height);
// Text link in accent.text.
bool linkButton(const char* id, std::string_view label);

// --- Dialogs ---
// A modal dialog in the editor's style (STYLE.md: floating card, radius 6, soft shadow): BeginPopupModal
// without ImGui's title bar, then our title row with a close button (sets *open = false when given).
// End it with ImGui::EndPopup() like any popup.
// A window that floats over the editor and leaves it usable (Preferences, D-318): moved by any empty place, resized by its
// edges, `size` large at first and in the middle. Like a dialog, a window of the system's when panels can be. Pair with
// ImGui::End(), always.
void beginFloatingWindow(const char* name, ImVec2 size, ImVec2 minSize);
// Its title row, 40 points high, with a close button. True when that's clicked or Esc is pressed.
bool floatingTitle(std::string_view title);
bool beginDialog(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0, bool closeButton = true);
// The large soft shadow around a floating card at `min`..`max`, drawn only outside the card.
void dialogShadow(ImDrawList* dl, ImVec2 min, ImVec2 max);

// --- Rows, checkboxes in rows, empty panels (D-314): the same in every panel ---
// A list or tree row's background: selected (filled and outlined), hovered, or none.
void rowBackground(ImDrawList* dl, ImVec2 min, ImVec2 max, bool selected, bool hovered);
void rowChevron(ImDrawList* dl, ImVec2 center, bool open);
// A checkbox as tall as the other fields, so a row with one keeps its height.
bool checkboxField(const char* id, bool& value);

// While it lives, the number, checkbox and combo fields drawn show "—": the selected objects' values differ (D-391).
// `chosen` is then also true when what was typed or picked is the value the first object already has: the others don't.
class Mixed {
public:
    explicit Mixed(bool on);
    ~Mixed();
    Mixed(const Mixed&) = delete;
    Mixed& operator=(const Mixed&) = delete;
    bool chosen() const;

private:
    bool m_before, m_beforeChosen;
};
bool mixed();
// Over the last item, for ImGui's own fields: the same "—", unless it's being edited.
void mixedCover(float keepRight = 0.0f);
// What a panel shows when it has nothing to show: an icon, what's missing and what to do, in the middle, with buttons
// under it. Returns the button pressed, or -1.
struct EmptyAction {
    const char* id;
    const char* icon;
    std::string label;
};
int emptyState(const char* icon, std::string_view title, std::string_view hint, std::initializer_list<EmptyAction> actions = {});

// A line of a difference, as wide as there's room: '-' goes, '+' comes, ' ' stays. number 0: none is shown.
void diffLine(char sign, int number, std::string_view text);

// --- Toggles ---
// Segmented control (3D | 2D). Returns true when the selection changed.
bool segmented(const char* id, std::span<const char* const> labels, int& selected, float height, float segmentWidth,
               float fontSize = 0.0f); // 0: fontUi + 0.5
// Accent checkbox (16 pt).
bool checkbox(const char* id, bool& value);

// --- Fields ---
// DragFloat with its value left-aligned (ImGui centers drag text). Uses the
// current font; behaves exactly like ImGui::DragFloat.
// For scripted checks: while a list is set, debugRect(name) appends the last item's rect under that name, so
// a check can click it with the mouse. Does nothing otherwise.
struct DebugRect {
    std::string name;
    ImVec2 min, max;
};
void collectDebugRects(std::vector<DebugRect>* out);
void debugRect(std::string_view name);
void debugRect(std::string_view name, ImVec2 min, ImVec2 max); // something drawn, not an item
// For scripted checks: when set, dragFloat appends the rect of every field it draws.
void collectDragFieldRects(std::vector<std::pair<ImVec2, ImVec2>>* out);
bool dragFloat(const char* id, float* v, float speed, float lo, float hi, const char* format,
               ImGuiSliderFlags flags = 0);
bool searchField(const char* id, char* buffer, int bufferSize, const char* hint, float width, float height,
                 const char* keycap = nullptr);
void keycap(std::string_view text);
// Paths are drawn in the system's monospace font (fonts().path, D-310): ImGui text, tooltips and fields inside a
// PathFont use it, at the editor's monospace size (or `size`).
struct PathFont {
    explicit PathFont(float size = 0.0f);
    ~PathFont();
    PathFont(const PathFont&) = delete;
    PathFont& operator=(const PathFont&) = delete;
};
void badge(std::string_view text, ImU32 bg, ImU32 fg, ImFont* font = nullptr);

// Combo-like chip used in toolbars and viewport overlays: label + chevron.
bool dropdownChip(const char* id, const char* icon, std::string_view label, float height, ImU32 bg, ImU32 border,
                  float radius, float minWidth = 0.0f);

// An engine texture as an ImGui texture id (0 for an invalid handle): for
// ImGui::Image / ImDrawList::AddImage. Drawn by ImGuiRenderer through the RHI.
ImTextureID texture(rhi::TextureHandle handle);

// Hover/press helper for custom items: returns the color for a background.
ImU32 hoverColor(bool hovered, bool held, ImU32 normal, ImU32 hover);

} // namespace ayana::editor::ui
