// The Scene view's collider outlines and the Edit Collider tool (polish 4.6, D-135).

#include "ColliderOverlay.h"
#include "SceneViewPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Widgets.h"

#include <ayana/scene/Components.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ayana::editor {

using math::vec2;

void SceneViewPanel::drawColliders(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    drawColliderOutlines(*ctx.scene, ImGui::GetWindowDrawList(), *ctx.camera2D, min, max, ctx.framebufferScale,
                         [&ctx](scene::EntityId e) { return ctx.isSelected(e); },
                         !ctx.showColliders && ctx.tileTool != kEditCollider); // the selection's are always shown
}

bool SceneViewPanel::handleColliderTool(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const scene::EntityId e = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity;
    scene::Collider2D* col = e ? ctx.scene->get<scene::Collider2D>(e) : nullptr;
    if (!col) { // say what the tool needs
        m_colliderPart = -1;
        const char* hint = "Edit Collider: select an object with a Collider 2D";
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, hint);
        const ImVec2 p0{IM_ROUND((min.x + max.x - ts.x) * 0.5f - 12.0f), max.y - 14.0f - m.chipHeight};
        dl->AddRectFilled(p0, {p0.x + ts.x + 24.0f, p0.y + m.chipHeight}, c.bgWindow.withAlpha(0.85f).u32(),
                          m.radiusOverlayChip);
        ui::drawText(dl, fonts().regular, m.fontUi, {p0.x + 12.0f, IM_ROUND(p0.y + (m.chipHeight - ts.y) * 0.5f)},
                     c.textPrimary.u32(), hint);
        return false;
    }

    const render::Camera2D& cam = *ctx.camera2D;
    const vec2 view{max.x - min.x, max.y - min.y};
    const auto toScreen = [&](vec2 w) {
        const vec2 s = cam.worldToScreen(w, view, ctx.framebufferScale);
        return ImVec2{min.x + s.x, min.y + s.y};
    };
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const vec2 mouseWorld = cam.screenToWorld({mouse.x - min.x, mouse.y - min.y}, view, ctx.framebufferScale);
    const ColliderFrame f = ColliderFrame::of(*ctx.scene, e);
    const vec2 u = f.toCollider(mouseWorld); // the mouse in collider units

    // The handles for this shape.
    const bool circle = col->shape == scene::ColliderShape2D::Circle;
    const bool capsule = col->shape == scene::ColliderShape2D::Capsule;
    struct Handle {
        int part;
        ImVec2 at;
    };
    std::vector<Handle> handles;
    if (circle) {
        const float r = col->radius * std::max(f.scale.x, f.scale.y); // world units, as physics makes it
        const vec2 center = f.toWorld(col->offset);
        const float cs = std::cos(f.angle), sn = std::sin(f.angle);
        for (int i = 0; i < 4; ++i) {
            const vec2 d = colliderHandleDirection(4 + i);
            handles.push_back({9 + i, toScreen(center + vec2{(d.x * cs - d.y * sn) * r, (d.x * sn + d.y * cs) * r})});
        }
    } else {
        const vec2 half{std::abs(col->size.x) * 0.5f, std::abs(col->size.y) * 0.5f};
        for (int i = capsule ? 4 : 0; i < 8; ++i) { // a capsule: width and height only
            const vec2 d = colliderHandleDirection(i);
            handles.push_back({i, toScreen(f.toWorld(col->offset + vec2{d.x * half.x, d.y * half.y}))});
        }
    }
    handles.push_back({8, toScreen(f.toWorld(col->offset))});

    // Hover: the nearest handle within reach.
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    int hovered = -1;
    float best = 8.0f * 8.0f;
    for (const Handle& h : handles) {
        const float d = ImLengthSqr(ImVec2(h.at.x - mouse.x, h.at.y - mouse.y));
        if (d <= best) {
            best = d;
            hovered = h.part;
        }
    }
    if (!overViewport && m_colliderPart < 0) hovered = -1;

    if (hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ctx.flying) {
        m_colliderPart = hovered;
        m_colliderSize = col->size;
        m_colliderOffset = col->offset;
        m_colliderRadius = col->radius;
        m_colliderGrab = u;
    }
    if (m_colliderPart >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_colliderPart = -1;

    if (m_colliderPart >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        const ImGuiIO& io = ImGui::GetIO();
        const scene::Collider2D before = *col;
        const ColliderDrag drag{m_colliderPart, m_colliderSize, m_colliderOffset, m_colliderGrab, m_colliderRadius};
        dragColliderHandle(*col, drag, f, mouseWorld, io.KeyAlt, ctx.snapEnabled != io.KeyCtrl ? ctx.snapMove : 0.0f);
        if (col->size != before.size || col->offset != before.offset || col->radius != before.radius)
            ctx.commands->markEdit("Edit Collider");
    }

    // Draw the handles over the outline: squares for size, a ring for the middle.
    const int active = m_colliderPart >= 0 ? m_colliderPart : hovered;
    for (const Handle& h : handles) {
        if (h.part == 8) {
            dl->AddCircleFilled(h.at, 4.5f, h.part == active ? c.accent.u32() : c.gizmoCenter.u32(), 16);
            dl->AddCircle(h.at, 4.5f, c.accent.u32(), 16, 1.5f);
            continue;
        }
        const float r = (h.part < 4) ? 4.5f : 3.5f;
        dl->AddRectFilled({h.at.x - r, h.at.y - r}, {h.at.x + r, h.at.y + r},
                          h.part == active ? c.accent.u32() : c.gizmoCenter.u32(), 1.0f);
        dl->AddRect({h.at.x - r, h.at.y - r}, {h.at.x + r, h.at.y + r}, c.accent.u32(), 1.0f, 1.0f);
    }
    if (active >= 0) {
        ImGui::SetMouseCursor(active == 8 ? ImGuiMouseCursor_ResizeAll
                              : active >= 9 || active < 4 ? ImGuiMouseCursor_ResizeNWSE
                              : (active == 4 || active == 5) ? ImGuiMouseCursor_ResizeEW
                                                             : ImGuiMouseCursor_ResizeNS);
    }
    return active >= 0;
}

} // namespace ayana::editor
