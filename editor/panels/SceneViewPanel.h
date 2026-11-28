#pragma once

#include "Panel.h"

#include <ayana/math/Math.h>

namespace ayana::editor {

// The Scene panel: shows the renderer's offscreen target as an image, sized
// to the panel in physical pixels, with the viewport overlays from the
// mockup (view chips, stats, axis gizmo, tool strip, camera hint).
class SceneViewPanel final : public Panel {
public:
    SceneViewPanel();
    SizeLimits sizeLimits() const override { return {{360.0f, 260.0f}, {FLT_MAX, FLT_MAX}}; }
    ~SceneViewPanel() override;

    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;
    void releaseTarget(EditorContext& ctx);
    bool showsAddTabButton() const override { return true; }

protected:
    ImGuiWindowFlags windowFlags() const override {
        return ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    }
    ImVec2 windowPadding() const override { return {0.0f, 0.0f}; }

private:
    void ensureTarget(EditorContext& ctx, u32 width, u32 height);
    void drawOverlays(EditorContext& ctx, ImVec2 min, ImVec2 max);
    void drawAxisGizmo(EditorContext& ctx, ImVec2 center, float radius);
    // Translate gizmo on the selected object (Select and Move tools).
    void drawMoveGizmo(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // 2D tilemap tools (brush, rect, fill, eraser, picker) on the selected tilemap.
    void handleTileTools(EditorContext& ctx, ImVec2 min, ImVec2 max);
    // Collider outlines (2D view): all faint, the selected entity's bright.
    void drawColliders(EditorContext& ctx, ImVec2 min, ImVec2 max);

    bool m_lit = true;
    int m_dragAxis = -1;          // axis being dragged by the move gizmo, or -1
    math::vec3 m_dragStartPos{};  // object position when the drag started
    ImVec2 m_dragStartMouse{};
    ImGuiID m_viewportId = 0;
    bool m_painting = false;      // a tile tool stroke is in progress
    i32 m_lastCell[2] = {0, 0};
    i32 m_rectStart[2] = {0, 0};
};

} // namespace ayana::editor
