#pragma once

#include "Theme.h"

#include <ayana/rhi/Types.h>
#include <imgui.h>

#include <span>
#include <string_view>

// Small custom widgets that implement STYLE.md section 6 on top of Dear
// ImGui. All colors come from theme tokens.

namespace ayana::editor::ui {

// --- Text & icons ---
ImVec2 textSize(ImFont* font, float size, std::string_view text);
void drawText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view text);
// Draws an icon glyph centered in a square of `size` at `center`.
void drawIcon(ImDrawList* dl, const char* icon, ImVec2 center, float size, ImU32 color);
// The Ayana "A" mark (top bar, Project Hub). `background`: the color behind it (the triangle's cutout).
void drawLogo(ImDrawList* dl, ImVec2 pos, float size, ImU32 background);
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
bool dragFloat(const char* id, float* v, float speed, float lo, float hi, const char* format,
               ImGuiSliderFlags flags = 0);
bool searchField(const char* id, char* buffer, int bufferSize, const char* hint, float width, float height,
                 const char* keycap = nullptr);
void keycap(std::string_view text);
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
