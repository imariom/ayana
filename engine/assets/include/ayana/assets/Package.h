#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Packages (TODO 7.2, D-404): things to add to a project, in a folder of their own.
//
//   <project>/Packages/<id>/package.ayana   key = value: what it is, and what it needs
//   <project>/Packages/<id>/Assets/         its files. As assets they're "Packages/<id>/Textures/a.png"
//
// package.ayana:
//   id = studio.dialogue         lower-case letters, digits, '.', '-' and '_'; the folder has the same name
//   name = Dialogue
//   version = 1.2.0
//   description = ... author = ... license = ...
//   engine = 0.1.0               the oldest Ayana it works with
//   needs.studio.quests = 1.0    another package, this version or a later one

namespace ayana::assets {

inline constexpr std::string_view kPackages = "Packages"; // the folder, and what its assets' paths start with
inline constexpr std::string_view kPackageFile = "package.ayana";

struct Package {
    std::string id, name, version = "1.0.0", description, author, license, engine;
    std::map<std::string, std::string> needs; // package -> the oldest version that will do
    std::filesystem::path root;
};

// Safe as a folder's name everywhere, and never a path.
bool validPackageId(std::string_view id);
// One to four numbers with dots between: "1", "1.2.0".
bool validVersion(std::string_view version);

// What `text`, a package.ayana, says. nullopt, with `error` set, when it isn't one.
std::optional<Package> parsePackage(std::string_view text, std::string& error);
// The package in a folder, on disk or in a packaged game.
std::optional<Package> readPackage(const std::filesystem::path& folder, std::string& error);
// Those in a project's Packages folder, by id. What can't be used is left out, and why is in `problems`.
std::vector<Package> installedPackages(const std::filesystem::path& packagesFolder, std::vector<std::string>* problems = nullptr);
// What's missing or too old among these: one sentence for each.
std::vector<std::string> unmetNeeds(const std::vector<Package>& packages, std::string_view engineVersion);

} // namespace ayana::assets
