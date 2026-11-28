#pragma once

#include "ayana/scene/Scene.h"

#include <optional>
#include <string>
#include <string_view>

namespace ayana::scene {

// Parses a version 1 scene file (D-025). Used by readScene() for old files.
std::optional<Scene> readSceneV1(std::string_view text, std::string* error);

} // namespace ayana::scene
