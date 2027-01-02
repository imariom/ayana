#include "ColliderOverlay.h"

#include "../app/Theme.h"

#include <ayana/physics/Polygon.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Shape2D.h>
#include <ayana/scene/Tilemap.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ayana::editor {

using math::vec2;

void drawColliderOutlines(const scene::Scene& scene, ImDrawList* dl, const render::Camera2D& cam, ImVec2 min, ImVec2 max,
                          float fb, const std::function<bool(scene::EntityId)>& isSelected, bool onlySelected,
                          const std::function<bool(scene::EntityId)>& hidden) {
    const ThemeColors& c = colors();
    const vec2 view{max.x - min.x, max.y - min.y};
    auto toScreen = [&](vec2 w) {
        const vec2 s = cam.worldToScreen(w, view, fb);
        return ImVec2{min.x + s.x, min.y + s.y};
    };
    dl->PushClipRect(min, max, true);
    const ImVec4 solid = c.axisY.vec4();
    const ImVec4 trigger = c.gizmoTrigger.vec4();
    auto colorFor = [&](bool sensor, bool selected) {
        ImVec4 v = sensor ? trigger : solid;
        v.w = selected ? 1.0f : 0.45f;
        return ImGui::ColorConvertFloat4ToU32(v);
    };
    for (const scene::EntityId e : scene.all()) {
        if (!scene.isActiveInHierarchy(e)) continue;
        const bool selected = isSelected && isSelected(e);
        if ((onlySelected && !selected) || (hidden && hidden(e))) continue;
        const ColliderFrame f = ColliderFrame::of(scene, e);
        if (const scene::Collider2D* collider = scene.get<scene::Collider2D>(e)) {
            const scene::Collider2D col = scene::colliderAsMade(scene, e, *collider);
            const ImU32 color = colorFor(col.sensor, selected);
            constexpr float thick = 1.0f; // thinner than the line around what's selected (D-471)
            const vec2 o = col.offset;
            if (col.shape == scene::ColliderShape2D::Box) {
                const float hx = std::abs(col.size.x) * 0.5f, hy = std::abs(col.size.y) * 0.5f;
                const ImVec2 q[4] = {toScreen(f.toWorld({o.x - hx, o.y - hy})), toScreen(f.toWorld({o.x + hx, o.y - hy})),
                                     toScreen(f.toWorld({o.x + hx, o.y + hy})), toScreen(f.toWorld({o.x - hx, o.y + hy}))};
                dl->AddPolyline(q, 4, color, thick, ImDrawFlags_Closed);
            } else if (col.shape == scene::ColliderShape2D::Circle) {
                // As physics makes it: the radius scales with the larger of the two scales.
                const float r = col.radius * std::max(f.scale.x, f.scale.y);
                const ImVec2 center = toScreen(f.toWorld(o));
                const ImVec2 edge = toScreen(f.toWorld(o) + vec2{r, 0.0f});
                dl->AddCircle(center, std::abs(edge.x - center.x), color, 32, thick);
            } else if (col.shape == scene::ColliderShape2D::Polygon && col.region) { // with holes (D-461)
                for (const std::vector<vec2>& ring : col.region->rings) {
                    ImVector<ImVec2> pts;
                    for (const vec2 p : ring) pts.push_back(toScreen(f.toWorld(o + p)));
                    dl->AddPolyline(pts.Data, pts.Size, color, thick, ImDrawFlags_Closed);
                }
            } else if (col.shape == scene::ColliderShape2D::Polygon) {
                ImVector<ImVec2> pts;
                for (const vec2 p : col.points) pts.push_back(toScreen(f.toWorld(o + p)));
                // One that can't collide (crossed edges, too few corners) shows in the error color.
                const bool usable = !physics::convexPieces(col.points).empty();
                dl->AddPolyline(pts.Data, pts.Size, usable ? color : c.statusError.u32(), thick, ImDrawFlags_Closed);
            } else if (col.shape == scene::ColliderShape2D::Outline) { // a line without an inside (D-379)
                ImVector<ImVec2> pts;
                for (const vec2 p : col.points) pts.push_back(toScreen(f.toWorld(o + p)));
                dl->AddPolyline(pts.Data, pts.Size, color, thick);
            } else { // capsule: two half circles joined by lines (in world units, as physics builds it)
                const float wdt = std::abs(col.size.x * f.scale.x), hgt = std::abs(col.size.y * f.scale.y);
                const float r = wdt * 0.5f, half = std::max(0.0f, hgt * 0.5f - r);
                const ColliderFrame unit{f.position, {1.0f, 1.0f}, f.angle};
                const vec2 oc{o.x * f.scale.x, o.y * f.scale.y};
                ImVector<ImVec2> pts;
                for (int i = 0; i <= 12; ++i) { // top arc
                    const float a = math::kPi * static_cast<float>(i) / 12.0f;
                    pts.push_back(toScreen(unit.toWorld({oc.x + r * std::cos(a), oc.y + half + r * std::sin(a)})));
                }
                for (int i = 0; i <= 12; ++i) { // bottom arc
                    const float a = math::kPi + math::kPi * static_cast<float>(i) / 12.0f;
                    pts.push_back(toScreen(unit.toWorld({oc.x + r * std::cos(a), oc.y - half + r * std::sin(a)})));
                }
                dl->AddPolyline(pts.Data, pts.Size, color, thick, ImDrawFlags_Closed);
            }
            if (col.oneWay && !col.sensor) { // an arrow up through the platform: the way things pass (D-134)
                const ImVec2 from = toScreen(f.toWorld(o));
                const ImVec2 up = toScreen(f.toWorld(o + vec2{0.0f, 1.0f}));
                ImVec2 dir{up.x - from.x, up.y - from.y};
                const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                if (len > 1e-3f) {
                    dir = {dir.x / len, dir.y / len};
                    const ImVec2 tail{from.x - dir.x * 10.0f, from.y - dir.y * 10.0f};
                    const ImVec2 tip{from.x + dir.x * 10.0f, from.y + dir.y * 10.0f};
                    dl->AddLine(tail, tip, color, thick);
                    const ImVec2 side{-dir.y * 5.0f, dir.x * 5.0f};
                    const ImVec2 back{tip.x - dir.x * 6.0f, tip.y - dir.y * 6.0f};
                    dl->AddLine(tip, {back.x + side.x, back.y + side.y}, color, thick);
                    dl->AddLine(tip, {back.x - side.x, back.y - side.y}, color, thick);
                }
            }
        }
        if (const scene::Tilemap* tilemap = scene.get<scene::Tilemap>(e)) {
            const scene::TileGrid grid = tilemap->cells();
            scene::TileLayer ground; // all its layers together, as physics takes them (D-216)
            for (const scene::TileLayer& layer : tilemap->layers)
                if (layer.collision && layer.visible) layer.forEach([&](i32 x, i32 y, i32 tile) { ground.set(x, y, tile); });
            for (const std::vector<scene::CellCorner>& loop : scene::outlineCells(ground, grid)) {
                ImVector<ImVec2> pts;
                for (const scene::CellCorner& corner : loop) {
                    const math::vec2 p = grid.point(corner);
                    pts.push_back(toScreen({f.position.x + p.x * f.scale.x, f.position.y + p.y * f.scale.y}));
                }
                dl->AddPolyline(pts.Data, pts.Size, colorFor(false, selected), 1.0f, ImDrawFlags_Closed);
            }
        }
    }
    dl->PopClipRect();
}

} // namespace ayana::editor
