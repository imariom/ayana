// The 3D Scene view's outlines (TODO 2.10, D-254): colliders, as physics has them, and what a selected camera sees.

#include "SceneGeometry.h"
#include "SceneViewPanel.h"

#include "../app/Theme.h"
#include "../app/UiKinds.h"

#include <ayana/scene/Senses.h>
#include <ayana/scripting/ScriptSystem.h>
#include <ayana/render/Mesh.h>
#include <ayana/render/VirtualMesh.h>
#include <ayana/scene/Physics3D.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace ayana::editor {

using math::mat4;
using math::quat;
using math::vec3;
using math::vec4;

namespace {

// Lines in the world, cut off where they pass behind the camera.
struct Lines {
    ImDrawList* dl;
    const ViewInfo& view;
    ImU32 color;
    float thick;

    void line(vec3 a, vec3 b) const {
        constexpr float kNear = 1e-3f;
        vec4 p = view.viewProj * vec4(a, 1.0f), q = view.viewProj * vec4(b, 1.0f);
        if (p.w < kNear && q.w < kNear) return;
        const auto cut = [](vec4 in, vec4 out) { return in + (out - in) * ((in.w - kNear) / (in.w - out.w)); };
        if (p.w < kNear) p = cut(q, p);
        else if (q.w < kNear) q = cut(p, q);
        const auto at = [&](vec4 c) { return ImVec2{view.min.x + (c.x / c.w * 0.5f + 0.5f) * view.w, view.min.y + (0.5f - c.y / c.w * 0.5f) * view.h}; };
        const ImVec2 s = at(p), t = at(q);
        const auto outside = [](float m, float n, float low, float high) { return (m < low && n < low) || (m > high && n > high); };
        if (outside(s.x, t.x, view.min.x, view.max.x) || outside(s.y, t.y, view.min.y, view.max.y)) return;
        dl->AddLine(s, t, color, thick);
    }
    // Part of a circle around `middle`, from x towards y.
    void arc(vec3 middle, vec3 x, vec3 y, float angle) const {
        const int sides = std::max(8, static_cast<int>(angle * 8.0f));
        const auto point = [&](int i) {
            const float a = angle * static_cast<float>(i) / static_cast<float>(sides);
            return middle + x * std::cos(a) + y * std::sin(a);
        };
        for (int i = 0; i < sides; ++i) line(point(i), point(i + 1));
    }
    // A box from its eight corners: the bits of an index say which side of x, y and z it's on.
    void box(const std::array<vec3, 8>& c) const {
        for (int i = 0; i < 8; ++i)
            for (const int bit : {1, 2, 4})
                if (!(i & bit)) line(c[static_cast<usize>(i)], c[static_cast<usize>(i | bit)]);
    }
};

// How far and how wide it sees, how near it notices anyone, and in Play whom it's aware of (D-410).
void drawSenses(const EditorContext& ctx, Lines& lines, scene::EntityId e, const scene::SensesComponent& senses) {
    const ThemeColors& c = colors();
    const scene::Gaze g = scene::gazeOf(*ctx.scene, e, senses);
    const vec3 side = math::cross(g.up, g.ahead);
    const float half = std::clamp(senses.angle, 0.0f, 360.0f) * 0.5f * math::kPi / 180.0f, r = std::max(senses.sight, 0.0f);
    lines.color = c.gizmoLight.u32();
    lines.thick = 1.5f;
    const vec3 from = g.ahead * std::cos(half) - side * std::sin(half), across = math::cross(g.up, from);
    lines.arc(g.eyes, from * r, across * r, half * 2.0f);
    if (senses.angle < 360.0f) {
        lines.line(g.eyes, g.eyes + from * r);
        lines.line(g.eyes, g.eyes + (g.ahead * std::cos(half) + side * std::sin(half)) * r);
    }
    if (senses.nearby > 0.0f) {
        lines.color = c.gizmoLight.withAlpha(0.45f).u32();
        lines.thick = 1.0f;
        lines.arc(g.eyes, g.ahead * senses.nearby, side * senses.nearby, math::kTwoPi);
    }
    const scene::SenseSystem* playing = ctx.playing && ctx.scripts ? ctx.scripts->senses() : nullptr;
    if (const auto* k = playing ? playing->clue(e) : nullptr) {
        lines.color = (k->noticed ? c.statusError : c.statusWarning).u32();
        lines.thick = 2.0f;
        lines.line(g.eyes, k->place);
        lines.arc(k->place, g.ahead * 0.3f, side * 0.3f, math::kTwoPi);
    }
}

} // namespace

void SceneViewPanel::drawSenseOutlines(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ViewInfo v = makeView(ctx, min, max);
    Lines lines{ImGui::GetWindowDrawList(), v, 0, 1.0f};
    lines.dl->PushClipRect(min, max, true);
    for (const scene::EntityId e : ctx.scene->all())
        if (const scene::SensesComponent* s = ctx.isSelected(e) && drawnInScene(ctx, e) ? ctx.scene->get<scene::SensesComponent>(e) : nullptr; s && s->enabled) drawSenses(ctx, lines, e, *s);
    lines.dl->PopClipRect();
}

void SceneViewPanel::drawOutlines3D(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const scene::Scene& s = *ctx.scene;
    const ThemeColors& c = colors();
    const ViewInfo v = makeView(ctx, min, max);
    Lines lines{ImGui::GetWindowDrawList(), v, 0, 1.0f};
    lines.dl->PushClipRect(min, max, true);

    for (const scene::EntityId e : s.all()) {
        const bool selected = ctx.isSelected(e);
        if (!drawnInScene(ctx, e)) continue;
        if (const scene::ReflectionProbe* probe = s.get<scene::ReflectionProbe>(e); probe && probe->enabled && selected) { // its room (D-358)
            lines.color = c.gizmoLight.u32();
            lines.thick = 1.5f;
            const mat4 w = s.worldMatrix(e);
            std::array<vec3, 8> corners;
            for (usize i = 0; i < 8; ++i)
                corners[i] = math::transformPoint(w, {(i & 1 ? 0.5f : -0.5f) * probe->size.x, (i & 2 ? 0.5f : -0.5f) * probe->size.y, (i & 4 ? 0.5f : -0.5f) * probe->size.z});
            lines.box(corners);
        }
        if (const scene::Decal* decal = s.get<scene::Decal>(e); decal && decal->enabled && selected) { // its box, and an arrow the way it falls (D-360)
            lines.color = c.accent.u32();
            lines.thick = 1.5f;
            const mat4 w = s.worldMatrix(e) * math::scaling(decal->size * 0.5f);
            std::array<vec3, 8> corners;
            for (usize i = 0; i < 8; ++i) corners[i] = math::transformPoint(w, {i & 1 ? 1.0f : -1.0f, i & 2 ? 1.0f : -1.0f, i & 4 ? 1.0f : -1.0f});
            lines.box(corners);
            const vec3 tip = math::transformPoint(w, {0, 0, -1});
            lines.line(math::transformPoint(w, {0, 0, 1}), tip);
            for (const vec3 side : {vec3{0.12f, 0, -0.6f}, vec3{-0.12f, 0, -0.6f}, vec3{0, 0.12f, -0.6f}, vec3{0, -0.12f, -0.6f}}) lines.line(tip, math::transformPoint(w, side));
        }
        if (const scene::AudioZone* zone = s.get<scene::AudioZone>(e); zone && zone->enabled && selected) { // where it's all there, and how far it's heard (D-366)
            const mat4 w = s.worldMatrix(e);
            const vec3 cols[3] = {w.cols[0].xyz(), w.cols[1].xyz(), w.cols[2].xyz()}, middle = w.cols[3].xyz();
            const vec3 scale{math::length(cols[0]), math::length(cols[1]), math::length(cols[2])};
            if (std::min({scale.x, scale.y, scale.z}) < 1e-6f) continue;
            const vec3 x = cols[0] / scale.x, y = cols[1] / scale.y, z = cols[2] / scale.z;
            for (const float more : {0.0f, std::max(zone->fade, 0.0f)}) {
                lines.color = c.gizmoSound.withAlpha(more > 0.0f ? 0.4f : 1.0f).u32();
                lines.thick = more > 0.0f ? 1.0f : 1.5f;
                if (zone->shape == scene::AudioZoneShape::Ball) {
                    const float r = std::abs(zone->radius) * std::max({scale.x, scale.y, scale.z}) + more;
                    lines.arc(middle, x * r, y * r, math::kTwoPi);
                    lines.arc(middle, y * r, z * r, math::kTwoPi);
                    lines.arc(middle, z * r, x * r, math::kTwoPi);
                    continue;
                }
                const vec3 half = vec3{std::abs(zone->size.x) * scale.x, std::abs(zone->size.y) * scale.y, std::abs(zone->size.z) * scale.z} * 0.5f + vec3{more, more, more};
                const auto corner = [&](usize i, float depth) { return middle + x * (i & 1 ? half.x : -half.x) + y * (i & 2 ? half.y : -half.y) + z * depth; };
                if (zone->shape == scene::AudioZoneShape::Rectangle2D) {
                    for (const auto& [from, to] : {std::pair<usize, usize>{0, 1}, {1, 3}, {3, 2}, {2, 0}}) lines.line(corner(from, 0.0f), corner(to, 0.0f));
                } else {
                    std::array<vec3, 8> corners;
                    for (usize i = 0; i < 8; ++i) corners[i] = corner(i, i & 4 ? half.z : -half.z);
                    lines.box(corners);
                }
            }
        }
        if (const scene::Joint3D* j = s.get<scene::Joint3D>(e); j && j->enabled && selected) { // where it holds, and what it turns about or moves along (D-364)
            using Kind = scene::JointKind3D;
            const mat4 w = s.worldMatrix(e);
            const vec3 held = math::transformPoint(w, j->anchor);
            const bool length = j->kind == Kind::Distance || j->kind == Kind::Spring || j->kind == Kind::Rope;
            const bool other = j->connected != ecs::Entity{} && s.exists(j->connected);
            const float size = 0.03f * (ctx.camera->orthoHeight > 0.0f ? ctx.camera->orthoHeight : std::max(math::length(held - ctx.camera->position), 0.1f)); // about the same on the screen near and far
            const auto knot = [&](vec3 at) {
                lines.arc(at, vec3{size, 0, 0} * 0.35f, vec3{0, size, 0} * 0.35f, math::kTwoPi);
                lines.arc(at, vec3{0, size, 0} * 0.35f, vec3{0, 0, size} * 0.35f, math::kTwoPi);
                lines.arc(at, vec3{0, 0, size} * 0.35f, vec3{size, 0, 0} * 0.35f, math::kTwoPi);
            };
            lines.color = c.gizmoLight.u32();
            lines.thick = 2.0f;
            knot(held);
            if (length || !j->autoConnect) {
                const vec3 end = other ? math::transformPoint(s.worldMatrix(j->connected), j->connectedAnchor) : held + j->connectedAnchor;
                lines.line(held, end);
                knot(end);
            } else if (other) {
                lines.line(held, s.worldMatrix(j->connected).cols[3].xyz());
            }
            if (j->kind == Kind::Hinge || j->kind == Kind::Slider || (j->kind == Kind::Ball && j->useLimits)) {
                const vec3 axis = math::length(j->axis) > 1e-6f ? math::normalize(math::rotate(s.worldRotation(e), j->axis)) : vec3{0, 1, 0};
                const vec3 side = math::normalize(math::cross(axis, std::abs(axis.y) < 0.9f ? vec3{0, 1, 0} : vec3{1, 0, 0})), front = math::cross(axis, side);
                const vec3 tip = held + axis * (size * 3.0f);
                lines.line(held - axis * (size * 3.0f), tip);
                for (const vec3 to : {side, -side}) lines.line(tip, tip - axis * (size * 0.8f) + to * (size * 0.4f));
                if (j->kind == Kind::Hinge) lines.arc(held, side * (size * 1.5f), front * (size * 1.5f), math::kTwoPi);
            }
        }
        if (const scene::Collider3D* col = s.get<scene::Collider3D>(e); col && col->enabled && (selected || ctx.showColliders)) {
            lines.color = (col->sensor ? c.gizmoTrigger : c.axisY).withAlpha(selected ? 1.0f : 0.45f).u32(); // as the 2D ones
            lines.thick = 1.0f; // thinner than the line around what's selected, which it often lies on (D-471)
            const mat4 w = s.worldMatrix(e);
            // As physics does: the object's scale sizes the shape, which then turns and moves with it.
            const vec3 cols[3] = {w.cols[0].xyz(), w.cols[1].xyz(), w.cols[2].xyz()};
            const vec3 scale{math::length(cols[0]), math::length(cols[1]), math::length(cols[2])};
            if (std::min({scale.x, scale.y, scale.z}) < 1e-6f) continue;
            const vec3 x = cols[0] / scale.x, y = cols[1] / scale.y, z = cols[2] / scale.z;
            const vec3 middle = math::transformPoint(w, col->offset);
            using Shape = scene::ColliderShape3D;
            if (col->shape == Shape::Box) {
                std::array<vec3, 8> corners;
                for (usize i = 0; i < 8; ++i)
                    corners[i] = math::transformPoint(w, col->offset + vec3{(i & 1 ? 0.5f : -0.5f) * col->size.x, (i & 2 ? 0.5f : -0.5f) * col->size.y, (i & 4 ? 0.5f : -0.5f) * col->size.z});
                lines.box(corners);
            } else if (col->shape == Shape::Sphere) {
                const float r = col->radius * std::max({scale.x, scale.y, scale.z});
                lines.arc(middle, x * r, y * r, math::kTwoPi);
                lines.arc(middle, y * r, z * r, math::kTwoPi);
                lines.arc(middle, z * r, x * r, math::kTwoPi);
            } else if (col->shape == Shape::Capsule) {
                const float r = col->radius * std::max(scale.x, scale.z), up = std::max(0.0f, col->height * scale.y * 0.5f - r);
                for (const float side : {1.0f, -1.0f}) {
                    const vec3 end = middle + y * (up * side);
                    lines.arc(end, x * r, z * r, math::kTwoPi);
                    lines.arc(end, x * r, y * (r * side), math::kPi);
                    lines.arc(end, z * r, y * (r * side), math::kPi);
                }
                for (const vec3 side : {x * r, -x * r, z * r, -z * r}) lines.line(middle + y * up + side, middle - y * up + side);
            } else { // Convex or Mesh: its own model, or the mesh the object shows
                const scene::MeshRenderer* mesh = s.get<scene::MeshRenderer>(e);
                const std::string& model = !col->model.empty() || !mesh ? col->model : mesh->model;
                const std::string& part = !col->model.empty() || !mesh ? col->part : mesh->part;
                const scene::RigidBody3D* body = s.get<scene::RigidBody3D>(e);
                const bool convex = col->shape == Shape::Convex || (body && body->enabled && body->type == physics::BodyType::Dynamic);
                const render::MeshId primitive = model.empty() && mesh ? mesh->mesh : render::MeshId::None;
                const render::CachedModel* m = !model.empty() && ctx.models ? ctx.models->get(model, part) : nullptr;
                if (primitive == render::MeshId::None && (!m || m->failed)) continue;
                const u64 revision = m ? m->revision + 1 : 1;
                FormEdges& form = m_formEdges[std::format("{}|{}|{}|{}", model, part, static_cast<int>(primitive), convex)];
                if (form.revision != revision) {
                    std::vector<vec3> points;
                    std::vector<u32> corners;
                    if (m) {
                        points = m->points;
                        corners = m->corners;
                    } else {
                        const render::MeshData data = primitive == render::MeshId::Sphere ? render::makeSphere(0.5f, 16, 8) : render::shapeOf(primitive);
                        for (const render::Vertex& vertex : data.vertices) points.push_back(vertex.position);
                        corners.assign(data.indices.begin(), data.indices.end());
                    }
                    if (convex) {
                        points = scene::convexHull(points);
                        corners.resize(points.size());
                        for (usize i = 0; i < corners.size(); ++i) corners[i] = static_cast<u32>(i);
                    }
                    form = {revision, formEdges(points, corners)};
                }
                // A detailed mesh would cover the view in lines, so it's shown only while it's selected.
                if (!selected && form.edges.size() > 600) continue;
                const mat4 at = math::translation(middle - w.cols[3].xyz()) * w;
                for (const Edge& edge : form.edges) lines.line(math::transformPoint(at, edge[0]), math::transformPoint(at, edge[1]));
            }
        }
        const scene::CameraComponent* camera = s.get<scene::CameraComponent>(e);
        if (!camera || !selected || camera->mode == scene::CameraComponent::Mode::Orthographic2D) continue;
        // What it sees, as 16:9, up to 30 units away: the far plane is often too far to look at.
        const mat4 w = s.worldMatrix(e);
        const auto unit = [](vec3 a) { return math::length(a) > 1e-6f ? math::normalize(a) : vec3{}; };
        const vec3 at = w.cols[3].xyz(), right = unit(w.cols[0].xyz()), up = unit(w.cols[1].xyz()), ahead = -unit(w.cols[2].xyz());
        constexpr float aspect = 16.0f / 9.0f;
        const bool flat = camera->mode == scene::CameraComponent::Mode::Orthographic3D;
        const float slope = std::tan(math::radians(std::clamp(camera->fovYDegrees, 1.0f, 179.0f)) * 0.5f);
        std::array<vec3, 8> corners;
        for (usize i = 0; i < 8; ++i) {
            const float depth = i & 4 ? std::min(camera->farPlane, 30.0f) : camera->nearPlane;
            const float half = flat ? camera->viewHeight * 0.5f : slope * depth;
            corners[i] = at + ahead * depth + right * ((i & 1 ? half : -half) * aspect) + up * (i & 2 ? half : -half);
        }
        lines.color = c.gizmoCamera.u32();
        lines.thick = 1.5f;
        lines.box(corners);
    }
    lines.dl->PopClipRect();
}

} // namespace ayana::editor
