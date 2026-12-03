#pragma once

// The game UI's element kinds as the editor shows them (polish 3.13): the Add Element panel's tiles, the UI
// Elements panel's type labels and icons, and placing a new element where it was dropped.

#include "EditorCommands.h"

#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>

#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ayana::editor {

struct EditorContext;

struct UiKind {
    const char* label;
    EditorCommands::Create create;
    const char* icon;
};
// The twelve kinds in the Add Element panel's order (mockup 09).
std::span<const UiKind> uiKinds();

// Dragged from the Add Element panel: an EditorCommands::Create.
inline constexpr const char* kPayloadUiKind = "AYANA_UI_KIND";

// What an element is, for its row: "Canvas", "Panel", "Image", "Text", "Button", "Row", "Progress", ...
const char* uiTypeName(const scene::Scene& s, scene::EntityId e);
const char* uiTypeIcon(const scene::Scene& s, scene::EntityId e);
// Whether the element belongs in the UI Elements tree (a canvas, or something with a UI Rect under one).
bool isUiElement(const scene::Scene& s, scene::EntityId e);

// Adds `kind` under `parent` (a UI element or canvas; none: the usual choice) and, when `at` is given (canvas
// units, the canvas's coordinates), centres it there unless a layout places it. Selects it. One undo step.
scene::EntityId createUiElement(EditorContext& ctx, EditorCommands::Create kind, scene::EntityId parent,
                                std::optional<math::vec2> at = std::nullopt);
// Centres an element at `at` (canvas units) on the axes its anchors don't stretch, unless a layout places it.
void placeUiElementAt(EditorContext& ctx, scene::EntityId e, math::vec2 at);
// Makes a UI element reusable (polish 3.18): wraps it in a small canvas that takes its place (its rectangle) and
// saves that as a UI document in UI/. Returns an error, or "".
std::string saveUiComponent(EditorContext& ctx, scene::EntityId element);

// --- The eye and the lock (D-128): how the designer shows an element, without changing the game ---

// Whether the designer shows the element: active in the game, or shown with the eye; not hidden with the eye; and
// the same for each element above it.
bool uiShownInDesigner(const scene::Scene& s, scene::EntityId e);
// The element's own eye: shown in the designer (its parents aside).
bool uiShownInDesignerSelf(const scene::Scene& s, scene::EntityId e);
// Locked: it or an element above it. Not picked on the canvas, moved, resized or edited.
bool uiLocked(const scene::Scene& s, scene::EntityId e);
bool uiLockedSelf(const scene::Scene& s, scene::EntityId e);
// The eye: shows a hidden element in the designer, or hides a shown one. One undo step.
void toggleUiShownInDesigner(EditorContext& ctx, scene::EntityId e);
void toggleUiLocked(EditorContext& ctx, scene::EntityId e);

// While it lives, the scene's active flags are as the designer shows them (the eye), for laying out and drawing
// the designer's canvas. Restored when it ends, except a flag something else changed meanwhile. `apply` false
// (playing): nothing changes.
class UiDesignerView {
public:
    UiDesignerView(scene::Scene& s, bool apply);
    ~UiDesignerView();
    UiDesignerView(const UiDesignerView&) = delete;
    UiDesignerView& operator=(const UiDesignerView&) = delete;

private:
    scene::Scene& m_scene;
    std::vector<std::pair<scene::EntityId, bool>> m_changed; // the entity and its value in the game
};

} // namespace ayana::editor
