#pragma once

#include "../app/EditorContext.h"

#include <ayana/scene/Procedural.h>

#include <imgui.h>

#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// What the 3D Scene view's tools know about where things are (TODO 2.10, D-254).
namespace ayana::editor {

struct ViewInfo {
    ImVec2 min, max;
    float w = 1, h = 1;
    bool flat = false;
    math::mat4 view, viewProj;

    bool toScreen(math::vec3 p, ImVec2& out) const {
        const math::vec4 clip = viewProj * math::vec4(p, 1.0f);
        if (clip.w <= 1e-4f) return false;
        out = {min.x + (clip.x / clip.w * 0.5f + 0.5f) * w, min.y + (0.5f - clip.y / clip.w * 0.5f) * h};
        return true;
    }
};

inline ViewInfo makeView(const EditorContext& ctx, ImVec2 min, ImVec2 max) {
    ViewInfo v;
    v.min = min;
    v.max = max;
    v.w = max.x - min.x;
    v.h = max.y - min.y;
    v.flat = ctx.is2D();
    v.view = v.flat ? math::mat4::identity() : ctx.camera->view();
    v.viewProj = v.flat ? ctx.camera2D->viewProj(ctx.viewportWidth, ctx.viewportHeight, ctx.framebufferScale)
                        : ctx.camera->projection(v.w / v.h) * v.view;
    return v;
}

struct Ray {
    math::vec3 origin, dir;
};

// 3D ray through a screen point.
inline Ray mouseRay(const EditorContext& ctx, const ViewInfo& v, ImVec2 mouse) {
    const float nx = (mouse.x - v.min.x) / v.w * 2.0f - 1.0f;
    const float ny = 1.0f - (mouse.y - v.min.y) / v.h * 2.0f;
    const render::ViewRay r = ctx.camera->ray({nx, ny}, v.w / v.h);
    return {r.origin, r.direction};
}

// For handles that stay the same size on screen: the camera's distance, or in a flat view the distance at which the perspective shows as much.
inline float viewDistance(const EditorContext& ctx, math::vec3 p) {
    const render::Camera& c = *ctx.camera;
    return c.orthoHeight > 0.0f ? c.orthoHeight * 0.5f / std::tan(c.fovY * 0.5f) : math::length(p - c.position);
}
// The way from a place to who looks at it, one unit long.
inline math::vec3 toViewer(const EditorContext& ctx, math::vec3 p) {
    return ctx.camera->orthoHeight > 0.0f ? -ctx.camera->forward() : math::normalize(ctx.camera->position - p);
}

// How far along a ray (its direction one unit long) an object's mesh is: its triangles, from either side. `normal`: which way the surface faces
// there, towards where the ray comes from.
std::optional<float> hitMesh(const EditorContext& ctx, scene::EntityId e, const Ray& ray, math::vec3* normal = nullptr);

struct SurfaceHit {
    math::vec3 point{}, normal{0, 1, 0};
    scene::EntityId entity = scene::kNoEntity;
};
// What a ray meets first, apart from the selection and what's under it, unless `selected`.
std::optional<SurfaceHit> hitSurface(const EditorContext& ctx, const Ray& ray, bool selected = false);
// The ground for Scatters and Roads (D-296): every mesh, apart from what they placed.
scene::Ground editorGround(const EditorContext& ctx);
// The corners of an object's mesh, in its own space.
void eachCorner(const EditorContext& ctx, scene::EntityId e, const std::function<void(math::vec3)>& f);
// The selection and everything under it.
std::vector<scene::EntityId> selectedWithChildren(const EditorContext& ctx);
// The corner closest to a place on the screen, within `reach` points: of the selection, or of everything else.
std::optional<math::vec3> cornerNear(const EditorContext& ctx, const ViewInfo& v, ImVec2 mouse, float reach, bool ofSelection);

struct Bounds {
    math::vec3 min{}, max{};
    math::vec3 center() const { return (min + max) * 0.5f; }
    float radius() const { return math::length(max - min) * 0.5f; }
};
// The space that the selection and what's under it takes up: meshes, sprites and colliders. An object with none of these is a
// small ball around its place. Nullopt: nothing is selected.
std::optional<Bounds> selectionBounds(const EditorContext& ctx);

using Edge = std::array<math::vec3, 2>;
// The edges of a triangle mesh that show its form: those between triangles that lie in one plane are left out.
std::vector<Edge> formEdges(std::span<const math::vec3> points, std::span<const u32> corners);

} // namespace ayana::editor
