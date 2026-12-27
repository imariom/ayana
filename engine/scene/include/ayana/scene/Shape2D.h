#pragma once

// Vector shapes and paths (TODO 6.6, D-379): what a Shape 2D's edge is, how a path is cut into triangles, and going along it.

#include "ayana/math/Math.h"
#include "ayana/render/Sprite.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ayana::scene {

// The points of a path, its curves cut into lines that are at most `tolerance` off, in the object's own units. A closed one doesn't
// repeat its first point. At most 2048 points, however fine.
std::vector<math::vec2> pathLine(std::span<const PathPoint> points, bool closed, float tolerance);
// The edge of any shape in the same way, counter-clockwise when it's closed. Empty when it has no size.
std::vector<math::vec2> shapeEdge(const Shape2D& shape, float tolerance);
// Where the handles of one of a path's points are, from the point: its own, those of a smooth curve, or none.
void pathHandles(std::span<const PathPoint> points, bool closed, usize index, math::vec2& in, math::vec2& out);
// Adds a point where a path is nearest to `p`, without changing its form. Its place among the points; -1 without a path.
int addPathPoint(std::vector<PathPoint>& points, bool closed, math::vec2 p);
// Whether it has an inside. An open path hasn't.
bool shapeCloses(const Shape2D& shape);
// Cuts an outline into triangles, three places in it each, counter-clockwise. One that crosses itself is cut as well as it can be.
std::vector<i32> triangulate(std::span<const math::vec2> outline);

// The box around a shape with its outline, strips and glow, in the object's own units: x0, y0, x1, y1. Nothing without a size.
std::optional<math::vec4> shapeBounds(const Shape2D& shape);
// Whether a point, in the object's own units, is on it: inside, or within `reach` of its edge.
bool shapeHit(const Shape2D& shape, math::vec2 p, float reach);

// Along a path, or the edge of another shape: how long it is, where it is after `distance` units, and which way it goes there (of length
// 1). A closed one goes round; an open one stays at its ends.
struct PathPlace {
    math::vec2 at{}, along{1.0f, 0.0f};
};
float pathLength(std::span<const math::vec2> line, bool closed);
PathPlace pathPlace(std::span<const math::vec2> line, bool closed, float distance);
// How far along it is nearest to a point.
float pathNearest(std::span<const math::vec2> line, bool closed, math::vec2 p);

// A collider as physics makes it: one of the shape Outline becomes a Polygon with the edge of the object's Shape 2D (a Circle for a round
// one, which rolls), or, when that has no inside, stays an Outline whose points are a line that's `radius` thick to each side. Any other is as it was.
Collider2D colliderAsMade(const Scene& scene, EntityId id, const Collider2D& collider);

// A path's triangles, as they're drawn: the inside, a strip for each of its edges, and its outline.
struct ShapeMesh {
    struct Part {
        std::shared_ptr<const std::vector<render::SpriteShape::Corner>> corners;
        i32 strip = -1; // of `edges`; else the inside, or the outline
        bool outline = false;
    };
    std::vector<Part> parts;
    // What it was made from.
    std::vector<PathPoint> points;
    std::vector<PathEdge> edges;
    std::vector<float> aspects;
    bool closed = false, filled = false;
    float outlineWidth = 0.0f, glow = 0.0f, tolerance = 0.0f;
    math::vec2 textureSize{};
};
// The path's triangles for being seen with `tolerance`; the ones it has if they still fit. `aspects`: how much wider than high each strip's picture is.
std::shared_ptr<const ShapeMesh> shapeMesh(const Shape2D& shape, float tolerance, std::span<const float> aspects);

} // namespace ayana::scene
