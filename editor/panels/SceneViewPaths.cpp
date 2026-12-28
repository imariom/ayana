// The Edit Shape tool on a Shape 2D's path (TODO 6.6, D-379): its points, the handles of its curves, and how each point is joined.

#include "ColliderEdit.h"
#include "SceneViewPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Widgets.h"

#include <ayana/scene/Shape2D.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace ayana::editor {

using math::vec2;

void SceneViewPanel::toolHint(ImVec2 min, ImVec2 max, const char* text, bool raised) const {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, text);
    const float y = max.y - 14.0f - m.chipHeight - (raised ? m.chipHeight + 6.0f : 0.0f);
    const ImVec2 p{IM_ROUND((min.x + max.x - ts.x) * 0.5f - 12.0f), y};
    dl->AddRectFilled(p, {p.x + ts.x + 24.0f, p.y + m.chipHeight}, c.bgWindow.withAlpha(0.85f).u32(), m.radiusOverlayChip);
    ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 12.0f, IM_ROUND(p.y + (m.chipHeight - ts.y) * 0.5f)}, c.textPrimary.u32(), text);
}

bool SceneViewPanel::handlePathTool(EditorContext& ctx, ImVec2 min, ImVec2 max, scene::EntityId e) {
    scene::Shape2D& shape = *ctx.scene->get<scene::Shape2D>(e);
    std::vector<scene::PathPoint>& points = shape.points;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const render::Camera2D& cam = *ctx.camera2D;
    const vec2 view{max.x - min.x, max.y - min.y};
    const ColliderFrame f = ColliderFrame::of(*ctx.scene, e);
    const auto toScreen = [&](vec2 own) {
        const vec2 s = cam.worldToScreen(f.toWorld(own), view, ctx.framebufferScale);
        return ImVec2{min.x + s.x, min.y + s.y};
    };
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    const vec2 u = f.toCollider(cam.screenToWorld({mouse.x - min.x, mouse.y - min.y}, view, ctx.framebufferScale));
    const bool over = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    const float snap = ctx.snapEnabled != io.KeyCtrl ? ctx.snapMove : 0.0f;
    const auto snapped = [&](vec2 v) { return snap > 0.0f ? vec2{std::round(v.x / snap) * snap, std::round(v.y / snap) * snap} : v; };
    const auto close = [&](ImVec2 p, float by) { return ImLengthSqr(ImVec2(p.x - mouse.x, p.y - mouse.y)) <= by * by; };
    const int count = static_cast<int>(points.size());
    const bool closes = scene::shapeCloses(shape);
    if (m_shapePoint >= count) m_shapePoint = -1;

    // How the selected point is joined: a switch at the bottom middle.
    bool overSwitch = false;
    if (m_shapePoint >= 0) {
        scene::PathPoint& at = points[static_cast<usize>(m_shapePoint)];
        const char* labels[3] = {"Corner", "Smooth", "Free"};
        float w = 0.0f;
        for (const char* l : labels) w += ui::textSize(fonts().regular, m.fontUi, l).x + 24.0f;
        const float h = m.chipHeight - 3.0f;
        ImVec2 p{IM_ROUND((min.x + max.x - w) * 0.5f), max.y - 14.0f - h};
        overSwitch = ImGui::IsMouseHoveringRect(p, {p.x + w, p.y + h});
        dl->AddRectFilled(p, {p.x + w, p.y + h}, c.bgWindow.withAlpha(0.85f).u32(), m.radiusOverlayChip);
        dl->AddRect(p, {p.x + w, p.y + h}, c.borderControl.u32(), m.radiusOverlayChip);
        for (int i = 0; i < 3; ++i) {
            const float lw = ui::textSize(fonts().regular, m.fontUi, labels[i]).x + 24.0f;
            const auto joint = static_cast<scene::PathJoint>(i);
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##joint", {lw, h}) && at.joint != joint) {
                if (joint == scene::PathJoint::Free) { // it starts as the curve it was; a corner as a smooth one
                    if (at.joint == scene::PathJoint::Corner) at.joint = scene::PathJoint::Smooth;
                    vec2 in, out;
                    scene::pathHandles(points, closes, static_cast<usize>(m_shapePoint), in, out);
                    at.handleIn = in, at.handleOut = out;
                }
                at.joint = joint;
                ctx.commands->markEdit("Change Path Point");
            }
            ui::debugRect(std::string("path.") + labels[i]);
            const bool on = at.joint == joint;
            if (on || ImGui::IsItemHovered())
                dl->AddRectFilled({p.x + 2.0f, p.y + 2.0f}, {p.x + lw - 2.0f, p.y + h - 2.0f}, on ? c.bgSelected.u32() : c.bgHover.u32(), (h - 4.0f) * 0.5f);
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, labels[i]);
            ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 12.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)}, on ? c.textPrimary.u32() : c.textSecondary.u32(), labels[i]);
            ImGui::PopID();
            p.x += lw;
        }
    }

    // Under the mouse: a handle of the selected point, else a point, else the line.
    int hovered = -1, hoveredHandle = 0;
    if (over || m_colliderPart >= 0) {
        if (m_shapePoint >= 0 && points[static_cast<usize>(m_shapePoint)].joint == scene::PathJoint::Free) {
            const scene::PathPoint& at = points[static_cast<usize>(m_shapePoint)];
            if (close(toScreen(at.at + at.handleOut), 7.0f)) hovered = m_shapePoint, hoveredHandle = 1;
            else if (close(toScreen(at.at + at.handleIn), 7.0f)) hovered = m_shapePoint, hoveredHandle = -1;
        }
        for (int i = 0; i < count && hovered < 0; ++i)
            if (close(toScreen(points[static_cast<usize>(i)].at), 8.0f)) hovered = i;
    }
    const std::vector<vec2> line = scene::pathLine(points, closes, 0.01f);
    std::vector<ImVec2> drawn;
    for (const vec2 p : line) drawn.push_back(toScreen(p));
    const vec2 nearest = scene::pathPlace(line, closes, scene::pathNearest(line, closes, u)).at;
    const bool onLine = over && !overSwitch && hovered < 0 && line.size() >= 2 && close(toScreen(nearest), 8.0f);

    if (onLine && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        m_shapePoint = scene::addPathPoint(points, closes, u);
        ctx.commands->markEdit("Add Path Point");
    } else if (hovered >= 0 && over && !overSwitch && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ctx.flying) {
        m_shapePoint = m_colliderPart = hovered;
        m_pathHandle = hoveredHandle;
        m_colliderGrab = u;
        const scene::PathPoint& at = points[static_cast<usize>(hovered)];
        m_colliderSize = hoveredHandle > 0 ? at.handleOut : hoveredHandle < 0 ? at.handleIn : at.at; // where the drag began
    } else if (over && !overSwitch && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_shapePoint = -1;
    }
    if (m_colliderPart >= count || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_colliderPart = -1;
    if (m_colliderPart >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        scene::PathPoint& at = points[static_cast<usize>(m_colliderPart)];
        const scene::PathPoint before = at;
        const vec2 to = m_colliderSize + (u - m_colliderGrab);
        if (m_pathHandle == 0) {
            at.at = snapped(to);
        } else { // the other handle stays in line with it, unless Alt is held
            vec2& moved = m_pathHandle > 0 ? at.handleOut : at.handleIn;
            vec2& other = m_pathHandle > 0 ? at.handleIn : at.handleOut;
            moved = to;
            const float l = math::length(moved);
            if (!io.KeyAlt && l > 1e-5f) other = moved * (-math::length(other) / l);
        }
        if (at != before) ctx.commands->markEdit("Edit Path");
    }
    if (m_shapePoint >= 0)
        ctx.deleteInTool = [this, &ctx, e] {
            scene::Shape2D* s = ctx.scene->exists(e) ? ctx.scene->get<scene::Shape2D>(e) : nullptr;
            if (ctx.selected != e || ctx.tileTool != kEditCollider || !s) return false; // stale: the object goes
            if (m_shapePoint < 0 || m_shapePoint >= static_cast<int>(s->points.size())) return false;
            if (s->points.size() <= (s->closed ? 3u : 2u)) return true; // it keeps these
            s->points.erase(s->points.begin() + m_shapePoint);
            m_shapePoint = -1;
            ctx.commands->markEdit("Delete Path Point");
            return true;
        };

    const ImU32 ink = c.accent.u32();
    if (drawn.size() >= 2) dl->AddPolyline(drawn.data(), static_cast<int>(drawn.size()), ink, onLine ? 3.0f : 1.5f, closes ? ImDrawFlags_Closed : ImDrawFlags_None);
    const int active = m_colliderPart >= 0 ? m_colliderPart : hovered;
    if (m_shapePoint >= 0 && m_shapePoint < static_cast<int>(points.size()) && points[static_cast<usize>(m_shapePoint)].joint == scene::PathJoint::Free) {
        const scene::PathPoint& at = points[static_cast<usize>(m_shapePoint)];
        for (const vec2 h : {at.handleIn, at.handleOut}) {
            const ImVec2 a = toScreen(at.at), b = toScreen(at.at + h);
            dl->AddLine(a, b, ink, 1.25f);
            dl->AddRectFilled({b.x - 3.5f, b.y - 3.5f}, {b.x + 3.5f, b.y + 3.5f}, close(b, 7.0f) ? ink : c.gizmoCenter.u32(), 1.0f);
            dl->AddRect({b.x - 3.5f, b.y - 3.5f}, {b.x + 3.5f, b.y + 3.5f}, ink, 1.0f, 1.25f);
        }
    }
    for (int i = 0; i < static_cast<int>(points.size()); ++i) {
        const ImVec2 p = toScreen(points[static_cast<usize>(i)].at);
        dl->AddCircleFilled(p, 4.5f, i == active || i == m_shapePoint ? ink : c.gizmoCenter.u32(), 12);
        dl->AddCircle(p, 4.5f, ink, 12, 1.5f);
    }
    toolHint(min, max, m_shapePoint >= 0 ? "Drag a point · double-click the line to add one · Delete removes the selected point" : "Drag a point · double-click the line to add one", m_shapePoint >= 0);
    if (active >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    return active >= 0 || onLine || overSwitch;
}

} // namespace ayana::editor
