#include "ayana/scene/Physics3D.h"

namespace ayana::scene {

std::unique_ptr<Physics3D> createPhysics3D() { return nullptr; } // built with AYANA_PHYSICS_3D off

std::vector<math::vec3> convexHull(std::span<const math::vec3>) { return {}; }

} // namespace ayana::scene
