#pragma once

#include "ayana/core/Types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ayana::assets {

// A game project on disk:
//   <root>/project.ayana   key = value settings (name, start scene, ...)
//   <root>/Assets/         everything the asset database manages
struct Project {
    std::string name;
    std::string startScene;               // asset path, may be empty
    std::string engineVersion;            // the engine version that last saved the project ("" = unknown)
    std::vector<std::string> targets;     // build targets ("macOS", "Windows", ...)
    std::filesystem::path root;

    std::filesystem::path assetsDir() const { return root / "Assets"; }
    std::filesystem::path thumbnail() const { return root / "thumbnail.png"; } // optional, shown by the Hub
};

// Reads <dir>/project.ayana. Returns nullopt (and logs) if it is missing or invalid.
std::optional<Project> openProject(const std::filesystem::path& dir);
// Writes <project.root>/project.ayana. Returns false on failure.
bool saveProject(const Project& project);

// Copies a project folder (a template) to `to`, skipping hidden files, and sets
// its name and engine version. `to` must not exist or be empty. Empty on success.
std::string copyProjectFolder(const std::filesystem::path& from, const std::filesystem::path& to,
                              const std::string& name, const std::string& engineVersion);

// "0.1.0" < "0.10.0": compares dotted numbers. -1, 0 or 1.
int compareVersions(std::string_view a, std::string_view b);

// Projects the user opened, most recent first (the Project Hub, D-038), kept in a text file:
//   <unix seconds> <tab> <project folder>
class RecentProjects {
public:
    struct Entry {
        std::filesystem::path path;
        i64 lastOpened = 0; // unix seconds
    };

    explicit RecentProjects(std::filesystem::path file) : m_file(std::move(file)) {}
    void load();
    bool save() const;

    // Records an opening (moves the project to the top). Saves.
    void touch(const std::filesystem::path& path, i64 now);
    void remove(const std::filesystem::path& path);
    const std::vector<Entry>& entries() const { return m_entries; } // most recent first

private:
    std::filesystem::path m_file;
    std::vector<Entry> m_entries;
};

} // namespace ayana::assets
