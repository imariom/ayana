#pragma once

#include "ayana/scene/Scene.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Scene files (.scene): a line-based, diff-friendly text format, version 1.
//
//   ayana-scene 1
//   name "Main"
//   entity 0 "Player"                      file-local id, name
//     parent -1                            file id of the parent (-1 = root)
//     active 1
//     tag "Player"
//     transform px py pz  qx qy qz qw  sx sy sz
//     sprite enabled 1 texture "Textures/player.png" columns 6 ...
//     ...one line per component (key / value pairs)...
//   end
//
// Entities are written parents first, siblings in order, so loading keeps
// the hierarchy order. Asset references are paths (stable IDs come with the
// M2 serializer, which replaces this format; D-025).

namespace ayana::scene {

inline constexpr int kSceneFileVersion = 1;

std::string writeScene(const Scene& scene);
std::optional<Scene> readScene(std::string_view text, std::string* error = nullptr);

bool saveSceneFile(const Scene& scene, const std::filesystem::path& path, std::string* error = nullptr);
std::optional<Scene> loadSceneFile(const std::filesystem::path& path, std::string* error = nullptr);

} // namespace ayana::scene
