#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace ayana::assets {

// A game project on disk:
//   <root>/project.ayana   key = value settings (name, start scene, ...)
//   <root>/Assets/         everything the asset database manages
struct Project {
    std::string name;
    std::string startScene; // asset path, may be empty
    std::filesystem::path root;

    std::filesystem::path assetsDir() const { return root / "Assets"; }
};

// Reads <dir>/project.ayana. Returns nullopt (and logs) if it is missing or invalid.
std::optional<Project> openProject(const std::filesystem::path& dir);

} // namespace ayana::assets
