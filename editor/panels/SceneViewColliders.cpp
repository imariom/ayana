// The Scene view's collider and shadow caster outlines, and the Edit Shape tool (polish 4.6 and 5.5, D-135, D-142).

#include "ColliderOverlay.h"
#include "SceneViewPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Widgets.h"
#include "../app/UiKinds.h"

#include <ayana/scene/Components.h>
#include <ayana/scene/LightQueries.h>
#include <ayana/scene/Shadows2D.h>
#include <ayana/scene/Shape2D.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ayana::editor {

using math::vec2;

void SceneViewPanel::drawColliders(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    drawColliderOutlines(*ctx.scene, ImGui::GetWindowDrawList(), *ctx.camera2D, min, max, ctx.framebufferScale,
                         [&ctx](scene::EntityId e) { return ctx.isSelected(e); },
                         !ctx.showColliders && ctx.tileTool != kEditCollider, // the selection's are always shown
                         [&ctx](scene::EntityId e) { return !drawnInScene(ctx, e); });
    // Shadow casters (D-142): their own outline color; all with View > Show > Shadow Casters or the Edit Shape
    // tool, else the selection's. A caster that uses its collider follows it, so it's drawn dashed-free on top.
    const bool all = ctx.showShadowCasters || ctx.tileTool == kEditCollider;
    const ThemeColors& c = colors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const render::Camera2D& cam = *ctx.camera2D;
    const vec2 view{max.x - min.x, max.y - min.y};
    dl->PushClipRect(min, max, true);
    for (const scene::EntityId e : ctx.scene->all()) {
        const scene::ShadowCaster2D* caster = ctx.scene->get<scene::ShadowCaster2D>(e);
        if (!caster || !caster->enabled || !drawnInScene(ctx, e)) continue;
        const bool selected = ctx.isSelected(e);
        if (!all && !selected) continue;
        for (const scene::ShadowOutline& o : scene::shadowOutlines(*ctx.scene, e)) { // several when a hole cuts it in two (D-461)
            if (o.points.size() < 3) continue;
            std::vector<ImVec2> pts;
            pts.reserve(o.points.size());
            for (const vec2 p : o.points) {
                const vec2 s = cam.worldToScreen(p, view, ctx.framebufferScale);
                pts.push_back({min.x + s.x, min.y + s.y});
            }
            dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), selected ? c.gizmoShadow.u32() : c.gizmoShadow.withAlpha(0.55f).u32(), selected ? 2.0f : 1.25f,
                            ImDrawFlags_Closed);
        }
    }
    // A selected shape that cuts a hole isn't drawn itself: where its edge is (D-461).
    for (const scene::EntityId e : ctx.scene->all()) {
        const scene::Shape2D* shape = ctx.scene->get<scene::Shape2D>(e);
        if (!shape || !shape->hole || !ctx.isSelected(e) || !drawnInScene(ctx, e)) continue;
        const ColliderFrame f = ColliderFrame::of(*ctx.scene, e);
        std::vector<ImVec2> pts;
        for (const vec2 p : scene::shapeEdge(*shape, 0.01f)) {
            const vec2 s = cam.worldToScreen(f.toWorld(p), view, ctx.framebufferScale);
            pts.push_back({min.x + s.x, min.y + s.y});
        }
        if (pts.size() >= 2) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), c.accent.u32(), 1.5f, scene::shapeCloses(*shape) ? ImDrawFlags_Closed : ImDrawFlags_None);
    }
    // Solid shadows (D-351): what characters would stand on, in the shadow color, filled faintly.
    for (const scene::EntityId e : ctx.scene->all()) {
        const bool selected = ctx.isSelected(e);
        if ((!all && !selected && !ctx.showColliders) || !ctx.scene->has<scene::SolidShadow2D>(e) || !drawnInScene(ctx, e)) continue;
        const auto halves = scene::solidShadow(*ctx.scene, e);
        if (!halves) continue;
        std::array<std::vector<ImVec2>, 2> pts;
        for (usize side = 0; side < 2; ++side) {
            const scene::ShadowHalf& h = (*halves)[side];
            const float cs = std::cos(h.angle), sn = std::sin(h.angle);
            for (const vec2 p : h.points) {
                const vec2 s = cam.worldToScreen(h.origin + vec2{p.x * cs - p.y * sn, p.x * sn + p.y * cs}, view, ctx.framebufferScale);
                pts[side].push_back({min.x + s.x, min.y + s.y});
            }
        }
        // One shape of both halves: from the first's corner round the far end to the other's, without where they meet.
        std::vector<ImVec2> whole(pts[0].begin(), pts[0].end() - 1);
        whole.insert(whole.end(), pts[1].begin() + 3, pts[1].end());
        whole.push_back(pts[1][0]);
        dl->AddConvexPolyFilled(whole.data(), static_cast<int>(whole.size()), c.gizmoShadow.withAlpha(selected ? 0.22f : 0.12f).u32());
        const ImU32 ink = selected ? c.gizmoShadow.u32() : c.gizmoShadow.withAlpha(0.55f).u32();
        dl->AddLine(pts[0][0], pts[0][1], ink, selected ? 2.0f : 1.25f);
        dl->AddLine(pts[1][0], pts[1].back(), ink, selected ? 2.0f : 1.25f);
    }
    dl->PopClipRect();
}

bool SceneViewPanel::handleColliderTool(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    // The Edit Shape tool (D-135, D-142): the selected object's Collider 2D, or its Shadow Caster 2D's own shape.
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const scene::EntityId e = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity;
    scene::Collider2D* col = e ? ctx.scene->get<scene::Collider2D>(e) : nullptr;
    scene::ShadowCaster2D* caster = e ? ctx.scene->get<scene::ShadowCaster2D>(e) : nullptr;
    const bool ownCaster = caster && !caster->useCollider; // a caster that uses the collider is edited as the collider
    const auto chip = [&](const char* text, bool raised) { // a hint at the bottom middle (raised: above the switch)
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, text);
        const float y = max.y - 14.0f - m.chipHeight - (raised ? m.chipHeight + 6.0f : 0.0f);
        const ImVec2 p0{IM_ROUND((min.x + max.x - ts.x) * 0.5f - 12.0f), y};
        dl->AddRectFilled(p0, {p0.x + ts.x + 24.0f, p0.y + m.chipHeight}, c.bgWindow.withAlpha(0.85f).u32(),
                          m.radiusOverlayChip);
        ui::drawText(dl, fonts().regular, m.fontUi, {p0.x + 12.0f, IM_ROUND(p0.y + (m.chipHeight - ts.y) * 0.5f)},
                     c.textPrimary.u32(), text);
    };
    ctx.deleteInTool = nullptr;
    // A Shape 2D (D-379), unless its collider or shadow has a shape of its own to edit.
    scene::Shape2D* drawn = e ? ctx.scene->get<scene::Shape2D>(e) : nullptr;
    if (drawn && ((col && col->shape != scene::ColliderShape2D::Outline) || ownCaster)) drawn = nullptr;
    if (drawn && drawn->kind == scene::ShapeKind::Path) return handlePathTool(ctx, min, max, e);
    if (!drawn && col && col->shape == scene::ColliderShape2D::Outline) col = nullptr; // nothing to edit without a shape
    if (!col && !ownCaster && !drawn) { // say what the tool needs
        m_colliderPart = -1;
        m_shapePoint = -1;
        chip("Edit Shape: select an object with a Shape 2D, Collider 2D or Shadow Caster 2D", false);
        return false;
    }
    const bool shadow = ownCaster && (!col || m_editShadow);

    // Both: a switch between them, at the bottom middle.
    if (col && ownCaster && !drawn) {
        const char* labels[2] = {"Collider", "Shadow"};
        float w = 0.0f;
        for (const char* l : labels) w += ui::textSize(fonts().regular, m.fontUi, l).x + 24.0f;
        const float h = m.chipHeight - 3.0f;
        ImVec2 p{IM_ROUND((min.x + max.x - w) * 0.5f), max.y - 14.0f - h};
        dl->AddRectFilled(p, {p.x + w, p.y + h}, c.bgWindow.withAlpha(0.85f).u32(), metrics().radiusOverlayChip);
        dl->AddRect(p, {p.x + w, p.y + h}, c.borderControl.u32(), metrics().radiusOverlayChip);
        for (int i = 0; i < 2; ++i) {
            const float lw = ui::textSize(fonts().regular, m.fontUi, labels[i]).x + 24.0f;
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##shapeTarget", {lw, h})) {
                m_editShadow = i == 1;
                m_shapePoint = -1;
            }
            const bool on = (i == 1) == shadow;
            if (on || ImGui::IsItemHovered())
                dl->AddRectFilled({p.x + 2.0f, p.y + 2.0f}, {p.x + lw - 2.0f, p.y + h - 2.0f},
                                  on ? c.bgSelected.u32() : c.bgHover.u32(), (h - 4.0f) * 0.5f);
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, labels[i]);
            ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 12.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                         on ? c.textPrimary.u32() : c.textSecondary.u32(), labels[i]);
            ImGui::PopID();
            p.x += lw;
        }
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
    const vec2 u = f.toCollider(mouseWorld); // the mouse in shape units
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    const ImGuiIO& io = ImGui::GetIO();
    const float snap = ctx.snapEnabled != io.KeyCtrl ? ctx.snapMove : 0.0f;
    const ImU32 handleBorder = shadow ? c.gizmoShadow.u32() : c.accent.u32();

    // --- A polygon, the collider's or the caster's: its points ---
    if (!drawn && (shadow ? caster->shape == scene::ShadowShape2D::Polygon : col->shape == scene::ColliderShape2D::Polygon)) {
        std::vector<vec2>& pts = shadow ? caster->points : col->points;
        vec2& offset = shadow ? caster->offset : col->offset;
        const char* editStep = shadow ? "Edit Shadow Shape" : "Edit Collider";
        const ImU32 hot = shadow ? c.gizmoShadow.u32() : c.accent.u32();
        if (m_shapePoint >= static_cast<int>(pts.size())) m_shapePoint = -1;
        std::vector<ImVec2> screen;
        for (const vec2 p : pts) screen.push_back(toScreen(f.toWorld(offset + p)));
        const ImVec2 middle = toScreen(f.toWorld(offset));
        // Hover: a point, else the middle.
        int hovered = -1;
        float best = 8.0f * 8.0f;
        for (usize i = 0; i < screen.size(); ++i) {
            const float d = ImLengthSqr(ImVec2(screen[i].x - mouse.x, screen[i].y - mouse.y));
            if (d <= best) {
                best = d;
                hovered = static_cast<int>(i);
            }
        }
        if (hovered < 0 && ImLengthSqr(ImVec2(middle.x - mouse.x, middle.y - mouse.y)) <= 64.0f) hovered = kColliderMiddle + 1000;
        if (!overViewport && m_colliderPart < 0) hovered = -1;
        const auto snapped = [&](vec2 v) {
            return snap > 0.0f ? vec2{std::round(v.x / snap) * snap, std::round(v.y / snap) * snap} : v;
        };
        // Near an edge (in points): the tool's, so a click there doesn't pick another object.
        std::vector<vec2> sp(screen.size());
        for (usize i = 0; i < screen.size(); ++i) sp[i] = {screen[i].x, screen[i].y};
        float edgeDistance = 0.0f;
        const int edge = nearestPolygonEdge(sp, {mouse.x, mouse.y}, edgeDistance);
        const bool nearEdge = overViewport && hovered < 0 && edge >= 0 && edgeDistance <= 8.0f;
        if (nearEdge && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { // a new point there
            {
                m_shapePoint = insertPolygonPoint(pts, edge, snapped(u - offset));
                ctx.commands->markEdit(shadow ? "Add Shadow Point" : "Add Collider Point");
            }
        } else if (hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ctx.flying) {
            m_colliderPart = hovered;
            m_colliderGrab = u;
            m_colliderOffset = offset;
            if (hovered < static_cast<int>(pts.size())) {
                m_shapePoint = hovered;
                m_colliderSize = pts[static_cast<usize>(hovered)]; // the point where the drag began
            }
        } else if (overViewport && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered < 0) {
            m_shapePoint = -1;
        }
        if (m_colliderPart >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_colliderPart = -1;
        if (m_colliderPart >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
            if (m_colliderPart < static_cast<int>(pts.size())) {
                const vec2 moved = snapped(m_colliderSize + (u - m_colliderGrab));
                if (moved != pts[static_cast<usize>(m_colliderPart)]) {
                    pts[static_cast<usize>(m_colliderPart)] = moved;
                    ctx.commands->markEdit(editStep);
                }
            } else {
                const vec2 moved = snapped(m_colliderOffset + (u - m_colliderGrab));
                if (moved != offset) {
                    offset = moved;
                    ctx.commands->markEdit(editStep);
                }
            }
        }
        // Delete removes the selected point (Edit > Delete asks the tool first).
        if (m_shapePoint >= 0)
            ctx.deleteInTool = [this, &ctx, e, shadow] {
                if (ctx.selected != e || ctx.tileTool != kEditCollider) return false; // stale: the object goes
                scene::ShadowCaster2D* sc = ctx.scene->exists(e) ? ctx.scene->get<scene::ShadowCaster2D>(e) : nullptr;
                scene::Collider2D* cc = ctx.scene->exists(e) ? ctx.scene->get<scene::Collider2D>(e) : nullptr;
                std::vector<vec2>* points = shadow ? (sc ? &sc->points : nullptr) : cc ? &cc->points : nullptr;
                if (!points || !removePolygonPoint(*points, m_shapePoint)) return m_shapePoint >= 0; // keeps three
                m_shapePoint = -1;
                ctx.commands->markEdit(shadow ? "Delete Shadow Point" : "Delete Collider Point");
                return true;
            };
        // Draw: the points (the selected one filled), the middle as a ring.
        const int active = m_colliderPart >= 0 ? m_colliderPart : hovered;
        for (usize i = 0; i < screen.size(); ++i) {
            const bool on = static_cast<int>(i) == active || static_cast<int>(i) == m_shapePoint;
            dl->AddCircleFilled(screen[i], 4.5f, on ? hot : c.gizmoCenter.u32(), 12);
            dl->AddCircle(screen[i], 4.5f, handleBorder, 12, 1.5f);
        }
        dl->AddCircleFilled(middle, 4.5f, active >= 1000 ? hot : c.gizmoCenter.u32(), 16);
        dl->AddCircle(middle, 4.5f, handleBorder, 16, 1.5f);
        if (pts.size() >= 3)
            chip(m_shapePoint >= 0 ? "Drag a point · double-click an edge to add one · Delete removes the selected point"
                                   : "Drag a point · double-click an edge to add one",
                 col && ownCaster);
        if (active >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (nearEdge && active < 0) { // where a double-click would add a point
            const vec2 a = sp[static_cast<usize>(edge)], b = sp[(static_cast<usize>(edge) + 1) % sp.size()];
            dl->AddLine({a.x, a.y}, {b.x, b.y}, hot, 3.0f);
        }
        return active >= 0 || nearEdge;
    }
    m_shapePoint = -1;

    // --- A box, circle or capsule: the collider's handles, on the collider or the caster's own shape ---
    scene::Collider2D shape = drawn ? scene::Collider2D{.size = drawn->size} : shadow ? casterAsCollider(*caster) : *col;
    const bool circle = shape.shape == scene::ColliderShape2D::Circle;
    const bool capsule = shape.shape == scene::ColliderShape2D::Capsule;
    struct Handle {
        int part;
        ImVec2 at;
    };
    std::vector<Handle> handles;
    if (circle) {
        const float r = shape.radius * std::max(f.scale.x, f.scale.y); // world units, as physics makes it
        const vec2 center = f.toWorld(shape.offset);
        const float cs = std::cos(f.angle), sn = std::sin(f.angle);
        for (int i = 0; i < 4; ++i) {
            const vec2 d = colliderHandleDirection(4 + i);
            handles.push_back({9 + i, toScreen(center + vec2{(d.x * cs - d.y * sn) * r, (d.x * sn + d.y * cs) * r})});
        }
    } else {
        const vec2 half{std::abs(shape.size.x) * 0.5f, std::abs(shape.size.y) * 0.5f};
        for (int i = capsule ? 4 : 0; i < 8; ++i) { // a capsule: width and height only
            const vec2 d = colliderHandleDirection(i);
            handles.push_back({i, toScreen(f.toWorld(shape.offset + vec2{d.x * half.x, d.y * half.y}))});
        }
    }
    if (!drawn) handles.push_back({8, toScreen(f.toWorld(shape.offset))}); // a shape's middle is the object

    // Hover: the nearest handle within reach.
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
        m_colliderSize = shape.size;
        m_colliderOffset = shape.offset;
        m_colliderRadius = shape.radius;
        m_colliderGrab = u;
    }
    if (m_colliderPart >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_colliderPart = -1;

    if (m_colliderPart >= 0 && m_colliderPart < 1000 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        const scene::Collider2D before = shape;
        const ColliderDrag drag{m_colliderPart, m_colliderSize, m_colliderOffset, m_colliderGrab, m_colliderRadius};
        dragColliderHandle(shape, drag, f, mouseWorld, io.KeyAlt || drawn, snap);
        if (shape.size != before.size || shape.offset != before.offset || shape.radius != before.radius) {
            if (drawn) drawn->size = shape.size;
            else if (shadow) setCasterFromCollider(*caster, shape);
            else *col = shape;
            ctx.commands->markEdit(drawn ? "Edit Shape" : shadow ? "Edit Shadow Shape" : "Edit Collider");
        }
    }

    // Draw the handles over the outline: squares for size, a ring for the middle.
    const int active = m_colliderPart >= 0 ? m_colliderPart : hovered;
    for (const Handle& h : handles) {
        if (h.part == 8) {
            dl->AddCircleFilled(h.at, 4.5f, h.part == active ? handleBorder : c.gizmoCenter.u32(), 16);
            dl->AddCircle(h.at, 4.5f, handleBorder, 16, 1.5f);
            continue;
        }
        const float r = (h.part < 4) ? 4.5f : 3.5f;
        dl->AddRectFilled({h.at.x - r, h.at.y - r}, {h.at.x + r, h.at.y + r},
                          h.part == active ? handleBorder : c.gizmoCenter.u32(), 1.0f);
        dl->AddRect({h.at.x - r, h.at.y - r}, {h.at.x + r, h.at.y + r}, handleBorder, 1.0f, 1.0f);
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
