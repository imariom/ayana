#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/scene/Scene.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Scene files (.scene), version 2 (D-034): a diff-friendly text format written
// and read through reflection, so every reflected component is saved without
// format code of its own.
//
//   ayana-scene 2
//   name "Main"
//
//   entity 3f2a...e1 {                  the entity's Guid
//     parent 9b0c...44                  the parent's Guid (roots have none)
//     EntityInfo {                      a component block: one line per field
//       name "Player"
//       tag "Player"
//       active true
//     }
//     Transform {
//       position (2 0.5 0)              vectors and quaternions in parentheses
//       rotation (0 0 0 1)
//       scale (1 1 1)
//     }
//     SpriteRenderer {
//       texture @7c1d...0a "Textures/player.png"    an asset: its Guid, then its path as a hint
//       ...
//     }
//   }
//
// On a prefab instance the Scripts list (D-095) is written as what it changed in the prefab's list:
// `changed [...]`, `added [...]`, `removed [ids]` and `order [ids]`; elsewhere as `entries [...]`.
//
// Values: numbers, true/false, "strings", enum names, Guids, (tuples),
// [lists] and { nested structs }. `#` starts a comment. Entities are written
// parents first and siblings in order, so loading keeps the hierarchy.
// Unknown components and fields are skipped with a warning (files from newer
// versions still open); missing fields keep their defaults. Version 1 files
// (D-025) still load.

namespace ayana::scene {

class PrefabLibrary;

inline constexpr int kSceneFileVersion = 2;

// `assets` resolves asset fields: written as the asset's Guid (when the file
// is known) and read back by Guid, so references survive renames. Without it
// asset fields are written as plain paths and read from the path hint.
//
// Prefab instances (D-037) are written as the prefab plus their overrides; they
// need `prefabs` (or `assets`, from which a temporary library is made) to be
// expanded on load and compared on save.
std::string writeScene(const Scene& scene, const assets::AssetDatabase* assets = nullptr,
                       PrefabLibrary* prefabs = nullptr);
// `warnings` collects non-fatal problems (unknown components, missing assets).
std::optional<Scene> readScene(std::string_view text, std::string* error = nullptr,
                               const assets::AssetDatabase* assets = nullptr,
                               std::vector<std::string>* warnings = nullptr, PrefabLibrary* prefabs = nullptr);

bool saveSceneFile(const Scene& scene, const std::filesystem::path& path, std::string* error = nullptr,
                   const assets::AssetDatabase* assets = nullptr, PrefabLibrary* prefabs = nullptr);
std::optional<Scene> loadSceneFile(const std::filesystem::path& path, std::string* error = nullptr,
                                   const assets::AssetDatabase* assets = nullptr,
                                   std::vector<std::string>* warnings = nullptr, PrefabLibrary* prefabs = nullptr);

// Rewrites every asset field (AYANA_FIELD(Asset = ...)) equal to `from` to `to`,
// in every component of every entity. Returns how many fields changed. The
// editor calls it when an asset file moves.
usize renameAssetReferences(Scene& scene, std::string_view from, std::string_view to);

} // namespace ayana::scene
