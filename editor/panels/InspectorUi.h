#pragma once

// The Inspector's game UI parts (polish 3.14, mockups 09 and 11): the Rect's anchor row with its preset popover,
// the Image's 9-slice border preview and editor, and which fields each UI component shows.

#include "../app/EditorContext.h"
#include "InspectorFields.h"

#include <ayana/reflect/Registry.h>
#include <ayana/scene/Ui.h>

#include <vector>

namespace ayana::editor::inspector {

// The Anchor row: an icon showing the anchors (a click opens the 4x4 preset popover: Alt also moves the element
// there, Shift also sets its pivot) and the presets by name.
void uiAnchorRow(EditorContext& ctx, scene::UiRect& rect, const std::vector<scene::EntityId>& targets);
// A preset applied to `targets` as the popover does: `move` (Alt) also puts the element there, `pivot` (Shift)
// also sets its pivot. One undo step.
void applyAnchorPreset(EditorContext& ctx, const scene::AnchorPreset& preset, const std::vector<scene::EntityId>& targets,
                       bool move, bool pivot);
// Scripted checks (--debug-ui-inspector): open the popover or the border editor on the next draw.
inline bool g_openAnchorPresets = false, g_openBorderEditor = false;

// Fields a UI Rect shows: the anchor values only when no preset matches.
bool uiRectFieldVisible(const reflect::FieldInfo& f, const void* object);
// Fields a UI Image shows for its Draw As mode.
bool uiImageFieldVisible(const reflect::FieldInfo& f, const void* object);
// Sliced images: the borders over a thumbnail, and Edit... for the border editor.
void uiImageBorders(EditorContext& ctx, scene::UiImage& image, const std::vector<scene::EntityId>& targets);

// The Text section as drawn (polish 3.15, mockup 09): the text, font and its family's styles, size with
// Auto-fit, color, alignment buttons, wrap and overflow, letter and line spacing; then Outline and Shadow as
// sections of their own, with switches. `changed` copies a field to the other selected texts.
// `openFonts` opens the font picker (the Fonts... button beside the Font row).
void uiTextSection(EditorContext& ctx, const reflect::TypeInfo& type, scene::UiText& text, const FieldChanged& changed,
                   const std::function<void()>& openFonts);
// The Button section as drawn (polish 3.16, mockup 11): Transition, then tabs for the five states with each
// one's tint (or image), text color, scale with the time it takes, and sound.
void uiButtonSection(EditorContext& ctx, const reflect::TypeInfo& type, scene::UiButton& button, const FieldChanged& changed);
// The Navigation section for a selectable element: Automatic, Explicit (its neighbours) or Skip, and First Focus
// (its canvas's first selected element).
void uiNavigationSection(EditorContext& ctx, scene::EntityId id);
// The Events section (polish 3.17, mockup 11): On click (and On value changed, On submit) and the element's
// other handlers, each a "Target · Script.Method" picker of the methods the scene's scripts have; + Add event.
void uiEventsSection(EditorContext& ctx, scene::EntityId id);
// Fields the UI controls' own sections hide: their calls are in the Events section.
bool uiControlFieldVisible(const reflect::FieldInfo& f, const void* object);
// Script access: the lines that reach this element from C# and Lua (mockup 09).
void uiScriptAccess(EditorContext& ctx, scene::EntityId id);

} // namespace ayana::editor::inspector
