#include "ayana/scene/CameraFollow.h"

#include "ayana/core/Log.h"

#include <ayana/render/Camera2D.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ayana::scene {

using math::vec2;

namespace {

// Where one axis of the camera goes: toward the target once that leaves the dead zone, and not past the bounds.
float follow(float from, float target, float deadZone, float smoothing, float dt) {
    const float half = std::max(0.0f, deadZone) * 0.5f;
    const float goal = std::clamp(from, target - half, target + half);
    if (smoothing <= 0.0f) return goal;
    return from + (goal - from) * (1.0f - std::exp(-dt / smoothing)); // the same at any frame rate
}

float inside(float at, float lo, float hi, float view) {
    if (hi < lo) std::swap(lo, hi);
    if (hi - lo <= view) return (lo + hi) * 0.5f; // less than a view: in the middle
    return std::clamp(at, lo + view * 0.5f, hi - view * 0.5f);
}

} // namespace

void updateCameraFollow(Scene& scene, float dt, vec2 wholeScreen, float density) {
    if (!(wholeScreen.x > 0.0f) || !(wholeScreen.y > 0.0f) || !(density > 0.0f)) return;
    std::vector<EntityId> ids;
    scene.world().view<CameraFollow2D>().each([&](EntityId id, CameraFollow2D& f) {
        if (f.enabled && scene.isActiveInHierarchy(id)) ids.push_back(id);
    });
    for (const EntityId id : ids) {
        CameraFollow2D& f = *scene.get<CameraFollow2D>(id);
        render::Camera2D camera;
        const vec2 screenPixels = scene.screenPartOf(id).drawnSize(wholeScreen); // D-452; large pixels when it's drawn small (D-458)
        if (!scene.camera2D(id, camera, screenPixels.y / density)) {
            if (!f.started) log::warn("'{}' has a Camera Follow 2D, which needs a Camera in Orthographic 2D mode", scene.name(id));
            f.started = true;
            continue;
        }
        if (f.target == ecs::Entity{} || !scene.exists(f.target)) continue;
        const math::mat4 world = scene.worldMatrix(id), targetWorld = scene.worldMatrix(f.target);
        const vec2 target{targetWorld.cols[3].x, targetWorld.cols[3].y}, goal = target + f.offset, at{world.cols[3].x, world.cols[3].y};
        const float scale = camera.screenPixelsPerUnit(density);
        const vec2 view = screenPixels * (1.0f / scale);
        // `exact` is where it is before rounding to pixels. A script that moved the camera moved it.
        constexpr float kMoved = 1e-3f;
        const bool first = !f.started;
        if (first || std::abs(at.x - f.placed.x) > kMoved || std::abs(at.y - f.placed.y) > kMoved) f.exact = at;
        f.started = true;
        const vec2 before = f.exact;
        f.exact = {follow(before.x, goal.x, first ? 0.0f : f.deadZone.x, first ? 0.0f : f.smoothing.x, dt),
                   follow(before.y, goal.y, first ? 0.0f : f.deadZone.y, first ? 0.0f : f.smoothing.y, dt)};
        if (f.useBounds)
            f.exact = {inside(f.exact.x, f.boundsMin.x, f.boundsMax.x, view.x), inside(f.exact.y, f.boundsMin.y, f.boundsMax.y, view.y)};
        if (!std::isfinite(f.exact.x) || !std::isfinite(f.exact.y)) {
            f.exact = before;
            continue;
        }
        vec2 placed = f.exact;
        if (camera.pixelPerfect) {
            // While it moves, the target stays a whole number of pixels from the middle of the view. Rounding the two
            // apart would have it shiver by a pixel.
            const auto snap = [&](float exact, float was, float follows) {
                if (exact == was) return std::round(exact * scale) / scale;
                return (std::round(follows * scale) - std::round((follows - exact) * scale)) / scale;
            };
            placed = {snap(f.exact.x, before.x, target.x), snap(f.exact.y, before.y, target.y)};
        }
        const EntityId parent = scene.parent(id);
        const math::mat4 toLocal = parent == kNoEntity ? math::mat4::identity() : math::inverse(scene.worldMatrix(parent));
        const math::vec3 local = math::transformPoint(toLocal, {placed.x, placed.y, world.cols[3].z});
        if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z)) continue; // a parent scaled to zero
        scene.transform(id).position = local;
        f.placed = placed;
    }
}

} // namespace ayana::scene
