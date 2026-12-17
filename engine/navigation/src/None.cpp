#include "ayana/scene/Navigation.h"

namespace ayana::scene {

// Built with AYANA_NAVIGATION off.
std::vector<u8> buildNavMesh(std::span<const math::vec3>, const NavigationMesh&, math::vec3, std::string* error) {
    if (error) *error = "this build has no navigation (AYANA_NAVIGATION)";
    return {};
}
std::unique_ptr<NavMap> openNavMesh(std::span<const u8>, std::string* error) {
    if (error) *error = "this build has no navigation (AYANA_NAVIGATION)";
    return nullptr;
}

} // namespace ayana::scene
