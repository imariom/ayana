#pragma once

#include "Theme.h"

#include <ayana/rhi/Types.h>
#include <imgui.h>
#include <string>

#include <span>
#include <string_view>
#include <utility>
#include <vector>

// Small custom widgets that implement STYLE.md section 6 on top of Dear
// ImGui. All colors come from theme tokens.

namespace ayana::editor::ui {

// --- Menus and context menus (STYLE.md section 7, mockup 04) ---
// A floating card (radius 6, 5px padding, soft shadow) of 26px rows: the label in Inter 13 (text.secondary),
// the shortcut right-aligned in JetBrains Mono (text.muted), "›" for submenus, a check for checked items, the
// highlighted row in menu.highlight (light theme: button.strong with white text). They wrap Dear ImGui's popups
// and menu items, so hover-to-open submenus, keyboard navigation and closing behave as ImGui's do.
// Pair each begin that returns true with its end: beginPopup*/endPopup, beginMenu/endMenu,
// beginMenuBarMenu/endMenuBarMenu.
bool beginPopup(const char* id, ImGuiWindowFlags flags = 0);
bool beginPopupContextItem(const char* id = nullptr, ImGuiPopupFlags flags = ImGuiPopupFlags_MouseButtonRight);
bool beginPopupContextWindow(const char* id = nullptr, ImGuiPopupFlags flags = ImGuiPopupFlags_MouseButtonRight);
void endPopup();
bool beginMenu(const char* label, bool enabled = true); // a submenu row inside a menu
void endMenu();
bool beginMenuBarMenu(const char* label, bool enabled = true); // a top-level menu in an ImGui menu bar
void endMenuBarMenu();
bool menuItem(const char* label, const char* shortcut = nullptr, bool checked = false, bool enabled = true);
bool menuItem(const char* label, const char* shortcut, bool* checked, bool enabled = true); // toggles *checked
void menuSeparator();
void menuHeading(std::string_view text); // a small uppercase section label ("SCENES")
// Menus with icons, as the Project Hub's (D-313): 32 pt rows with an icon at the left, the shortcut at the right, the
// Hub's colors and corners, and its fade when they open. For the top bar's menus. `icon` may be null; a checked row
// shows its check there. They wrap ImGui's menus like the ones above.
bool beginIconPopup(const char* id, float width, bool growFromRight = false);
void endIconPopup();
bool beginIconMenu(const char* icon, const char* label, bool enabled = true); // a submenu row
void endIconMenu();
bool iconMenuItem(const char* icon, const char* label, const char* shortcut = nullptr, bool checked = false,
                  bool enabled = true, bool danger = false);
void iconMenuSeparator();
void setMenuMotion(bool on); // off: icon menus open at once (Reduce motion, checks, screenshots)
// True while any popup or menu is open: buttons don't show their tooltips over it.
bool anyPopupOpen();

// --- Text & icons ---
ImVec2 textSize(ImFont* font, float size, std::string_view text);
void drawText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view text);
// Draws an icon glyph centered in a square of `size` at `center`.
void drawIcon(ImDrawList* dl, const char* icon, ImVec2 center, float size, ImU32 color);
// Inline icon as a layout item (size x size).
void icon(const char* icon, ImU32 color, float size = 0.0f);
// Text in a specific font/size/color as a layout item.
void text(std::string_view str, ImFont* font, float size, ImU32 color);

// --- Buttons ---
bool iconButton(const char* id, const char* icon, float size = 0.0f, const char* tooltip = nullptr,
                bool active = false);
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
bool beginDialog(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0, bool closeButton = true);
// The large soft shadow around a floating card at `min`..`max`, drawn only outside the card.
void dialogShadow(ImDrawList* dl, ImVec2 min, ImVec2 max);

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
