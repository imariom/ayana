#pragma once

#include "Panel.h"

#include <ayana/math/Math.h>

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::editor {

// The tile cell a world coordinate falls in, kept inside int's range: a missing mouse position (-FLT_MAX) or a far
// zoom would otherwise make the conversion undefined (found by UBSan, D-161).
inline i32 cellAt(float v) {
    const float f = std::floor(v);
    if (!(f > -1.0e9f)) return -1'000'000'000; // also NaN
    if (f > 1.0e9f) return 1'000'000'000;
    return static_cast<i32>(f);
}

// World units between two labels and between two ticks of the 2D view's rulers (D-220), for a view with this many screen
// points and art pixels in a world unit.
struct RulerSteps {
    float label = 1.0f, tick = 1.0f;
};
RulerSteps rulerSteps(float pointsPerUnit, float pixelsPerUnit);

// The Scene panel: shows the renderer's offscreen target as an image, sized
// to the panel in physical pixels, with the viewport overlays from the
// mockup (view chips, stats, axis gizmo, tool strip, camera hint).
class SceneViewPanel final : public Panel {
public:
    SceneViewPanel();
    SizeLimits sizeLimits() const override { return {{360.0f, 260.0f}, {FLT_MAX, FLT_MAX}}; }
    ~SceneViewPanel() override;

    void draw(EditorContext& ctx) override;
    void releaseTarget(EditorContext& ctx);
    bool showsAddTabButton() const override { return true; }

protected:
    ImGuiWindowFlags windowFlags() const override {
        return ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    }
    ImVec2 windowPadding() const override { return {0.0f, 0.0f}; }

private:
    void ensureTarget(EditorContext& ctx, u32 width, u32 height);
    void contextMenu(EditorContext& ctx, ImVec2 min, ImVec2 max);
    void drawOverlays(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // World units along the top and left edges of the 2D view, as wide and high as rulerSize (0 when they're off).
    void drawRulers(EditorContext& ctx, ImVec2 min, ImVec2 max);
    ImVec2 rulerSize(const EditorContext& ctx) const;
    // The ball of axes at the top right of the 3D view (D-470): a click on an end looks from there, a drag turns the view.
    void drawAxisGizmo(EditorContext& ctx, ImVec2 center);
    void drawViewButtons(EditorContext& ctx, ImVec2 top, float bottom); // and under it, to drag: closer, and sideways
    // Move / Rotate / Scale gizmo on the selection (SceneViewTools.cpp).
    // Returns true while the mouse is over a handle or dragging one.
    bool drawTransformGizmo(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // Click to select (and in 2D drag to move) objects under the cursor.
    void handlePicking(EditorContext& ctx, ImVec2 min, ImVec2 max, bool gizmoHot);
    scene::EntityId pick(EditorContext& ctx, ImVec2 min, ImVec2 max, ImVec2 mouse) const;
    void drawSelectedDots(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // Camera and light icons in the 3D view.
    void drawSceneIcons(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // Colliders (all with Show > Colliders, else the selection's), and what a selected camera sees, in the 3D view.
    void drawSenseOutlines(EditorContext& ctx, ImVec2 min, ImVec2 max); // of what's selected, in 2D and 3D (D-410)
    void drawOutlines3D(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // The selected light's reach in the 3D view, with handles for its range and a spot's width. True while one is hovered or
    // dragged.
    bool drawLightGizmo(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // Assets dropped on the view (textures become sprites).
    void handleDrop(EditorContext& ctx, ImVec2 min, ImVec2 max);
    void handleShortcuts(EditorContext& ctx);
    // Rect tool (T): the selection's rectangle in its own XY plane, with corner / edge handles that
    // resize it (the opposite side stays put; Alt: around the center, Shift: keep the aspect).
    bool drawRectTool(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // 2D tilemap tools (brush, rect, fill, eraser, picker) on the selected tilemap.
    void drawTileGrid(EditorContext& ctx, ImVec2 min, ImVec2 max);
    void handleTileTools(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // Collider outlines (2D view): all faint, the selection's bright; with Show > Colliders off, only the
    // selection's (SceneViewColliders.cpp).
    void drawColliders(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // The Edit Collider tool (D-135): handles on the selected object's Collider 2D. True while one is hovered or
    // dragged (picking stays off).
    bool handleColliderTool(EditorContext& ctx, ImVec2 min, ImVec2 max);
    bool handlePathTool(EditorContext& ctx, ImVec2 min, ImVec2 max, scene::EntityId e); // a Shape 2D's path (SceneViewPaths.cpp)
    void toolHint(ImVec2 min, ImVec2 max, const char* text, bool raised) const;
    void handleExtensionTool(EditorContext& ctx, ImVec2 min, ImVec2 max); // a tool of a package's (D-407)
    bool m_extensionHeld = false; // it was pressed in the view
    bool handleScatterBrush(EditorContext& ctx, ImVec2 min, ImVec2 max); // D-296: true while it paints

    // A selected light's radius, and a selected emitter's spawn area and direction (2D view).
    void drawEffectGizmos(EditorContext& ctx, ImVec2 min, ImVec2 max);

    // Gizmo drag state.
    bool m_axisDragged = false;   // the mouse moved since it was pressed on the ball of axes: no click
    int m_gizmoPart = -1;         // 0..2 = axis, 3 = center (free move / uniform scale), 4..6 = plane, 7 = corner, -1 = none
    int m_gizmoMode = 1;          // tool when the drag started: 1 move, 2 rotate, 3 scale
    ImVec2 m_dragStartMouse{};
    math::vec3 m_startWorld{};    // world position when the drag started
    math::vec3 m_startScale{1, 1, 1};
    math::quat m_startRotation{};
    math::vec3 m_startHit{};      // 3D free move: point on the camera plane
    std::optional<math::vec3> m_corner; // V: the selection's corner under the mouse, or where it's been brought
    math::vec3 m_cornerOffset{};  // from the object to it
    float m_startAngle = 0.0f;    // rotate: mouse angle around the gizmo center
    // The edges of Convex and Mesh colliders, by what they're made of, and the model's revision they were made from.
    struct FormEdges {
        u64 revision = 0;
        std::vector<std::array<math::vec3, 2>> edges;
    };
    std::unordered_map<std::string, FormEdges> m_formEdges;
    int m_lightPart = -1;         // the light handle being dragged
    math::vec3 m_lightAlong{};    // and the way from the light to it when that began
    // Rect tool drag: the rectangle when it started (center, half size, its axes) and the grab point.
    int m_rectPart = -1;          // 0..3 corners, 4..7 edges, 8 inside (move)
    math::vec3 m_rectCenter{}, m_rectAxisX{1, 0, 0}, m_rectAxisY{0, 1, 0};
    math::vec2 m_rectHalf{0.5f, 0.5f};
    math::vec3 m_rectGrab{};
    // 2D: dragging the picked object itself.
    bool m_freeDrag = false;
    math::vec2 m_freeOffset{};
    // The other selected objects' world positions when a move started: they move by the same amount.
    std::vector<std::pair<scene::EntityId, math::vec3>> m_groupStart;
    void captureGroup(EditorContext& ctx);
    void moveGroup(EditorContext& ctx, math::vec3 delta);
    // Edit Collider drag: the handle, and the collider's size, offset and radius when it started.
    int m_colliderPart = -1;      // 0..3 corners / 4..7 edges (box, capsule edges), 8 the middle, 9..12 circle radius
    math::vec2 m_colliderSize{}, m_colliderOffset{}, m_colliderGrab{};
    float m_colliderRadius = 0.0f;
    int m_pathHandle = 0;       // of that point, being dragged: -1 the one in, 1 the one out, 0 the point itself
    int m_shapePoint = -1;      // the selected polygon point of a Shadow Caster 2D (D-142)
    bool m_editShadow = false;  // with both a collider and a caster of its own: edit the caster
    ImGuiID m_viewportId = 0;
    bool m_painting = false;      // a tile tool stroke is in progress
    i32 m_lastCell[2] = {0, 0};
    i32 m_rectStart[2] = {0, 0};
    int m_strokeTool = 0;         // the tool it started with, whatever is held since
};

} // namespace ayana::editor
