#include "SceneGeometry.h"

#include "../app/UiKinds.h"

#include <ayana/render/TerrainCache.h>
#include <ayana/scene/Terrain3D.h>
#include <ayana/scene/Shape2D.h>
#include <ayana/render/Mesh.h>
#include <ayana/render/VirtualMesh.h>
#include <ayana/scene/Sprites.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <tuple>

namespace ayana::editor {

using math::mat4;
using math::vec2;
using math::vec3;

namespace {

// How far a built-in mesh reaches from its middle.
vec3 halfOf(render::MeshId id) {
    switch (id) {
    case render::MeshId::Rock: return vec3(1.4f);
    case render::MeshId::Capsule: return {0.5f, 1.0f, 0.5f};
    case render::MeshId::Plane: return {0.5f, 0.0f, 0.5f};
    default: return vec3(0.5f);
    }
}

const render::CachedModel* modelOf(const EditorContext& ctx, const scene::MeshRenderer& mesh) {
    const render::CachedModel* m = ctx.models && !mesh.model.empty() ? ctx.models->get(mesh.model, mesh.part) : nullptr;
    return m && !m->failed ? m : nullptr;
}

// Grows a box by the corners of another, placed in the world.
struct Grow {
    Bounds box{{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    void point(vec3 p) {
        box.min = math::min(box.min, p);
        box.max = math::max(box.max, p);
    }
    void corners(const mat4& w, vec3 a, vec3 b) {
        for (int i = 0; i < 8; ++i) point(math::transformPoint(w, {i & 1 ? b.x : a.x, i & 2 ? b.y : a.y, i & 4 ? b.z : a.z}));
    }
    bool any() const { return box.min.x <= box.max.x; }
};

void add(const EditorContext& ctx, scene::EntityId e, Grow& to) {
    const scene::Scene& s = *ctx.scene;
    const mat4 w = s.worldMatrix(e);
    if (const scene::MeshRenderer* mesh = s.get<scene::MeshRenderer>(e)) {
        if (const render::CachedModel* m = modelOf(ctx, *mesh)) to.corners(w, m->boundsMin, m->boundsMax);
        else if (mesh->model.empty()) to.corners(w, -halfOf(mesh->mesh), halfOf(mesh->mesh));
    }
    if (const scene::SpriteRenderer* sprite = s.get<scene::SpriteRenderer>(e); sprite && ctx.textures)
        if (const render::CachedTexture* tex = ctx.textures->get(sprite->texture); tex && !tex->failed) {
            const scene::SpritePlacement p = scene::placeShown(*sprite, s.get<scene::SpriteSkin>(e), *tex, w);
            const vec2 half = p.size * 0.5f;
            to.point({p.center.x - half.x, p.center.y - half.y, w.cols[3].z});
            to.point({p.center.x + half.x, p.center.y + half.y, w.cols[3].z});
        }
    if (const scene::Shape2D* shape = s.get<scene::Shape2D>(e))
        if (const auto b = scene::shapeBounds(*shape)) to.corners(w, {b->x, b->y, 0.0f}, {b->z, b->w, 0.0f});
    if (const scene::Terrain3D* t = s.get<scene::Terrain3D>(e)) {
        const render::TerrainShape shape = scene::terrainShape(*t);
        to.corners(w, {-shape.size.x * 0.5f, shape.lowest, -shape.size.z * 0.5f}, {shape.size.x * 0.5f, shape.lowest + shape.size.y, shape.size.z * 0.5f});
    }
    if (const scene::Collider3D* c = s.get<scene::Collider3D>(e)) {
        using Shape = scene::ColliderShape3D;
        if (c->shape == Shape::Box) to.corners(w, c->offset - c->size * 0.5f, c->offset + c->size * 0.5f);
        else if (c->shape == Shape::Sphere || c->shape == Shape::Capsule) {
            const float up = c->shape == Shape::Sphere ? c->radius : std::max(c->radius, c->height * 0.5f);
            to.corners(w, c->offset - vec3{c->radius, up, c->radius}, c->offset + vec3{c->radius, up, c->radius});
        }
    }
    for (const scene::EntityId child : s.children(e)) add(ctx, child, to);
}

// Where a ray meets a triangle, from either side. `dir` can be of any length: the result is in its lengths.
std::optional<float> hitTriangle(vec3 origin, vec3 dir, vec3 a, vec3 b, vec3 c) {
    const vec3 ab = b - a, ac = c - a, p = math::cross(dir, ac);
    const float det = math::dot(ab, p);
    if (std::abs(det) < 1e-12f) return std::nullopt;
    const vec3 from = origin - a;
    const float u = math::dot(from, p) / det;
    if (u < 0.0f || u > 1.0f) return std::nullopt;
    const vec3 q = math::cross(from, ab);
    const float v = math::dot(dir, q) / det;
    if (v < 0.0f || u + v > 1.0f) return std::nullopt;
    const float t = math::dot(ac, q) / det;
    return t > 0.0f ? std::optional(t) : std::nullopt;
}

bool hitsBox(vec3 origin, vec3 dir, vec3 min, vec3 max) {
    float t0 = 0.0f, t1 = FLT_MAX;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(dir[i]) < 1e-8f) {
            if (origin[i] < min[i] || origin[i] > max[i]) return false;
            continue;
        }
        const float a = (min[i] - origin[i]) / dir[i], b = (max[i] - origin[i]) / dir[i];
        t0 = std::max(t0, std::min(a, b));
        t1 = std::min(t1, std::max(a, b));
        if (t0 > t1) return false;
    }
    return true;
}

} // namespace

static bool hasSurface(const scene::Scene& s, scene::EntityId e) { return s.has<scene::MeshRenderer>(e) || s.has<scene::Terrain3D>(e); }

std::optional<float> hitMesh(const EditorContext& ctx, scene::EntityId e, const Ray& ray, vec3* normal) {
    const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(e);
    if (const scene::Terrain3D* t = ctx.scene->get<scene::Terrain3D>(e); t && !mesh)
        if (const auto ground = ctx.materials && t->enabled ? ctx.materials->terrains->data(t->asset) : nullptr) return scene::hitGround(ctx.scene->worldMatrix(e), *t, *ground, ray.origin, ray.dir, normal);
    if (!mesh) return std::nullopt;
    // In the mesh's own space. The direction keeps its length there, so distances along it are the world's.
    const mat4 inv = math::inverse(ctx.scene->worldMatrix(e));
    const vec3 o = math::transformPoint(inv, ray.origin), d = math::transformDir(inv, ray.dir);
    std::optional<float> best;
    vec3 across{0, 1, 0}; // the nearest triangle's normal, in the mesh's space
    const auto nearest = [&](const auto& points, const auto& corners, const auto& at) {
        for (usize i = 0; i + 2 < corners.size(); i += 3)
            if (const auto t = hitTriangle(o, d, at(points[corners[i]]), at(points[corners[i + 1]]), at(points[corners[i + 2]])); t && (!best || *t < *best)) {
                best = t;
                const vec3 a = at(points[corners[i]]);
                across = math::cross(at(points[corners[i + 1]]) - a, at(points[corners[i + 2]]) - a);
            }
    };
    if (!mesh->model.empty()) {
        const render::CachedModel* m = modelOf(ctx, *mesh);
        if (m && hitsBox(o, d, m->boundsMin, m->boundsMax)) nearest(m->points, m->corners, [](vec3 p) { return p; });
    } else if (const vec3 half = halfOf(mesh->mesh) + vec3(0.001f); mesh->mesh != render::MeshId::None && hitsBox(o, d, -half, half)) {
        const render::MeshData& data = render::shapeOf(mesh->mesh);
        nearest(data.vertices, data.indices, [](const render::Vertex& v) { return v.position; });
    }
    if (best && normal) { // a normal goes to the world by the inverse's transpose
        const vec3 n{math::dot(inv.cols[0].xyz(), across), math::dot(inv.cols[1].xyz(), across), math::dot(inv.cols[2].xyz(), across)};
        *normal = math::normalize(n) * (math::dot(n, ray.dir) > 0.0f ? -1.0f : 1.0f);
    }
    return best;
}

std::vector<scene::EntityId> selectedWithChildren(const EditorContext& ctx) {
    std::vector<scene::EntityId> out;
    for (const scene::EntityId e : ctx.selectedRoots())
        if (ctx.scene->exists(e)) out.push_back(e);
    for (usize i = 0; i < out.size(); ++i) // grows as it goes
        for (const scene::EntityId child : ctx.scene->children(out[i])) out.push_back(child);
    return out;
}

std::optional<SurfaceHit> hitSurface(const EditorContext& ctx, const Ray& ray, bool selected) {
    const std::vector<scene::EntityId> own = selected ? std::vector<scene::EntityId>{} : selectedWithChildren(ctx);
    std::optional<SurfaceHit> best;
    float nearest = FLT_MAX;
    for (const scene::EntityId e : ctx.scene->all()) {
        if (!hasSurface(*ctx.scene, e) || !drawnInScene(ctx, e) || std::ranges::find(own, e) != own.end()) continue;
        vec3 normal;
        if (const std::optional<float> t = hitMesh(ctx, e, ray, &normal); t && *t < nearest) {
            nearest = *t;
            best = SurfaceHit{ray.origin + ray.dir * *t, normal, e};
        }
    }
    return best;
}

scene::Ground editorGround(const EditorContext& ctx) {
    if (!ctx.scene) return [](vec3, vec3) -> std::optional<scene::GroundHit> { return std::nullopt; };
    std::vector<scene::EntityId> solid; // listed once: what's placed is made and unmade meanwhile
    for (const scene::EntityId e : ctx.scene->all())
        if (hasSurface(*ctx.scene, e) && !ctx.scene->has<scene::Generated>(e) && ctx.scene->isActiveInHierarchy(e)) solid.push_back(e);
    return [&ctx, solid = std::move(solid)](vec3 from, vec3 to) -> std::optional<scene::GroundHit> {
        const float far = math::length(to - from);
        if (!(far > 0.0f)) return std::nullopt;
        const Ray ray{from, (to - from) * (1.0f / far)};
        std::optional<scene::GroundHit> best;
        float nearest = far;
        for (const scene::EntityId e : solid) {
            if (!ctx.scene->exists(e)) continue;
            vec3 normal;
            if (const std::optional<float> t = hitMesh(ctx, e, ray, &normal); t && *t >= 0.0f && *t < nearest) {
                nearest = *t;
                best = scene::GroundHit{ray.origin + ray.dir * *t, normal};
            }
        }
        return best;
    };
}

void eachCorner(const EditorContext& ctx, scene::EntityId e, const std::function<void(vec3)>& f) {
    const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(e);
    if (!mesh) return;
    if (!mesh->model.empty()) {
        if (const render::CachedModel* m = modelOf(ctx, *mesh))
            for (const vec3 p : m->points) f(p);
    } else if (mesh->mesh != render::MeshId::None) {
        for (const render::Vertex& v : shapeOf(mesh->mesh).vertices) f(v.position);
    }
}

std::optional<vec3> cornerNear(const EditorContext& ctx, const ViewInfo& v, ImVec2 mouse, float reach, bool ofSelection) {
    const std::vector<scene::EntityId> own = selectedWithChildren(ctx);
    std::optional<vec3> best;
    float score = FLT_MAX;
    const vec3 eye = ctx.camera->position, ahead = ctx.camera->forward();
    const auto look = [&](scene::EntityId e) {
        const mat4 w = ctx.scene->worldMatrix(e);
        eachCorner(ctx, e, [&](vec3 local) {
            const vec3 p = math::transformPoint(w, local);
            ImVec2 at;
            if (!v.toScreen(p, at)) return;
            const float away = std::hypot(at.x - mouse.x, at.y - mouse.y);
            if (away > reach) return;
            const float s = std::round(away) + math::dot(p - eye, ahead) * 1e-4f; // of those in one place on the screen, the closest to the eye
            if (s < score) {
                score = s;
                best = p;
            }
        });
    };
    if (ofSelection) std::ranges::for_each(own, look);
    else
        for (const scene::EntityId e : ctx.scene->all())
            if (ctx.scene->has<scene::MeshRenderer>(e) && drawnInScene(ctx, e) && std::ranges::find(own, e) == own.end()) look(e);
    return best;
}

std::optional<Bounds> selectionBounds(const EditorContext& ctx) {
    Grow all;
    for (const scene::EntityId e : ctx.selectedRoots()) {
        if (!ctx.scene->exists(e)) continue;
        Grow one;
        add(ctx, e, one);
        if (!one.any()) { // a light, a camera, an empty object
            const vec3 at = ctx.scene->worldMatrix(e).cols[3].xyz(), some{0.5f, 0.5f, 0.5f};
            one.box = {at - some, at + some};
        }
        all.point(one.box.min);
        all.point(one.box.max);
    }
    return all.any() ? std::optional(all.box) : std::nullopt;
}

std::vector<Edge> formEdges(std::span<const vec3> points, std::span<const u32> corners) {
    // Corners at the same place count as one, so that a hard edge, whose sides have their own vertices, has both its triangles.
    std::map<std::tuple<float, float, float>, u32> places;
    std::vector<vec3> at;
    const auto place = [&](vec3 p) {
        const auto [it, added] = places.try_emplace({p.x, p.y, p.z}, static_cast<u32>(at.size()));
        if (added) at.push_back(p);
        return it->second;
    };
    struct Side {
        vec3 normal{};
        bool shown = true; // until another triangle in the same plane shares it
    };
    std::map<std::pair<u32, u32>, Side> sides;
    for (usize i = 0; i + 2 < corners.size(); i += 3) {
        const u32 c[3] = {place(points[corners[i]]), place(points[corners[i + 1]]), place(points[corners[i + 2]])};
        const vec3 across = math::cross(at[c[1]] - at[c[0]], at[c[2]] - at[c[0]]);
        if (math::length(across) < 1e-12f) continue;
        const vec3 normal = math::normalize(across);
        for (int k = 0; k < 3; ++k) {
            const auto [it, added] = sides.try_emplace(std::minmax(c[k], c[(k + 1) % 3]), Side{normal, true});
            if (!added && math::dot(it->second.normal, normal) > 0.9995f) it->second.shown = false;
        }
    }
    std::vector<Edge> out;
    for (const auto& [ends, side] : sides)
        if (side.shown) out.push_back({at[ends.first], at[ends.second]});
    return out;
}

} // namespace ayana::editor
