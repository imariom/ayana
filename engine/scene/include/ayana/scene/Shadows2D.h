#pragma once

#include "ayana/render/RenderWorld.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"

#include <span>
#include <vector>

// 2D shadows (D-141): casters as world-space outlines, and the CPU-built 1D shadow map row for each light that
// has Shadows on. Built on the CPU so it's the same on every backend and testable without a GPU.

namespace ayana::scene {

// A caster's closed outline in world space (corners in order; the last joins the first), and its bounds.
struct ShadowOutline {
    std::vector<math::vec2> points;
    math::vec2 min{}, max{};
};

// The outline of a Shadow Caster 2D on an object with world matrix `world` (and the object's Collider 2D, used when
// Use Collider is on). Empty when there's no shape (a polygon with fewer than three points).
ShadowOutline shadowOutline(const ShadowCaster2D& caster, const Collider2D* collider, const math::mat4& world);
// The same for an object of a scene, with its Shape 2D's edge where its collider or its caster asks for that (D-379).
ShadowOutline shadowOutline(const Scene& scene, EntityId id);
// All of them: a shape that a hole cuts in two (D-461) has more than one.
std::vector<ShadowOutline> shadowOutlines(const Scene& scene, EntityId id);
std::vector<ShadowOutline> shadowOutlines(const ShadowCaster2D& caster, const Collider2D* collider, const math::mat4& world);

// Every active caster in the scene: Shadow Caster 2D objects, and the merged cell rectangles of tile layers with
// Casts Shadows.
std::vector<ShadowOutline> gatherShadowCasters(const Scene& scene);

// Fills `row` (render::kShadowDirections floats) for a light at `center` with `radius`: in each direction, the
// distance (a fraction of the radius) past which it's in shadow. That's halfway through the first caster the
// direction meets, so the caster's far half is in its own shadow (D-137). 1 where nothing is in the way. Casters
// with the light inside them are ignored, so a lamp inside a house caster still lights around it.
void buildShadowRow(math::vec2 center, float radius, std::span<const ShadowOutline> casters, std::span<float> row);

// How far from a light at `center` its shadow starts in the direction `way` (one long), as buildShadowRow has it; infinity
// when nothing is in the way. For single points (D-351).
float shadowStart(math::vec2 center, math::vec2 way, std::span<const ShadowOutline> casters);

// The light that gets through in direction `angle` (radians) at `distance` (a fraction of the radius), from a
// row: 1 lit, 0 shadow. With softness, nearby directions are averaged over a width that grows with distance,
// as the light shader does. For tests and tools.
float shadowLight(std::span<const float> row, float angle, float distance, float softness);

} // namespace ayana::scene
