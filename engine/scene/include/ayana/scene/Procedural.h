#pragma once

// Procedural content (TODO 4.21, D-296): Scatter and Road (Components.h) evaluated into placed objects. What they place
// depends only on their rules, where their object is, and the ground; the ground is asked for, so that the editor (its
// meshes) and a game (its colliders) give their own.

#include "ayana/scene/Scene.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ayana::scene {

struct GroundHit {
    math::vec3 point{}, normal{0, 1, 0};
};
// What's first along the segment, if anything.
using Ground = std::function<std::optional<GroundHit>(math::vec3 from, math::vec3 to)>;

// One object to place, in the world.
struct Placement {
    std::string name;
    std::string model;                         // or:
    render::MeshId mesh = render::MeshId::Cube;
    math::vec3 color{1, 1, 1};
    math::vec3 position{}, scale{1, 1, 1};
    math::quat rotation{};
};

// What a Scatter or a Road on `id` would place now. Empty when it has neither, or is off.
std::vector<Placement> plan(const Scene& scene, EntityId id, const Ground& ground);
// Of its rules and where it is: what was built from is kept (Scatter::built, Road::built), so that a change shows.
u64 rulesHash(const Scene& scene, EntityId id);
// Whether what it placed is out of date; and whether any Scatter or Road's is.
bool stale(const Scene& scene, EntityId id);
bool anyStale(const Scene& scene);

// Puts what it plans in place of what it placed before (its children with Generated), and marks it up to date.
// Returns how many it placed.
usize generate(Scene& scene, EntityId id, const Ground& ground);
// Every Scatter and Road whose rules changed since, generated again. Returns how many were.
usize generateStale(Scene& scene, const Ground& ground);

// The cell of a Scatter's box a point (in its object's space) is in, or -1 outside; and the box's cells across X and Z.
i32 scatterCell(const Scatter& s, math::vec3 local);
std::pair<i32, i32> scatterCells(const Scatter& s);

} // namespace ayana::scene
