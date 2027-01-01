#pragma once

#include <ayana/core/Types.h>
#include <ayana/math/Math.h>

#include <span>
#include <vector>

namespace ayana::physics {

// Cuts an outline (its corners in order, either way round; it may be concave) into convex pieces of at most
// `maxCorners` corners, counter-clockwise: what Box2D collides with (D-212). Empty when it has no area, crosses itself
// or has a corner that isn't a number.
std::vector<std::vector<math::vec2>> convexPieces(std::span<const math::vec2> outline, usize maxCorners = 8);
// The same from triangles that it's cut into already, three places in `points` each, counter-clockwise: for one with holes (D-461).
std::vector<std::vector<math::vec2>> convexPieces(std::span<const math::vec2> points, std::span<const i32> triangles, usize maxCorners = 8);

} // namespace ayana::physics
