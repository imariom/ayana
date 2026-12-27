#pragma once

#include "ayana/assets/MapFile.h"
#include "ayana/scene/Scene.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ayana::scene {

class PrefabLibrary;

// An LDtk or Tiled map as a prefab (TODO 6.3, D-376): under one root an object for each level, with a Tilemap for its layers of
// tiles and an object for each of the map's. An object whose kind is the name of a prefab of the project is an instance of it.
// Everything has the same Guid each time, so that a scene's changes to an instance stay when the map is saved again.
// loadSceneFile() calls this for such files.
std::optional<Scene> importMap(const std::filesystem::path& file, std::string* error, const assets::AssetDatabase* assets,
                               std::vector<std::string>& warnings, PrefabLibrary* prefabs);

} // namespace ayana::scene
