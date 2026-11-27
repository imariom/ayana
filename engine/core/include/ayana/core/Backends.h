#pragma once

namespace ayana {

// Calls the registration function of every backend (platform, RHI) linked
// into the executable. Generated per executable by ayana_link_backends() in
// cmake/Modules.cmake.
void registerAllBackends();

} // namespace ayana
