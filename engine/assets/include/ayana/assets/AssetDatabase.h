#pragma once

#include "ayana/core/Types.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets {

enum class AssetType : u8 { Folder, Texture, Model, Script, Audio, Scene, Shader, Unknown };

const char* toString(AssetType type);
// Classifies a file extension (".png", "png", ".LUA", ...).
AssetType typeFromExtension(std::string_view extension);

struct AssetInfo {
    std::string path;      // relative to the Assets folder, '/' separators: "Textures/player.png"
    std::string name;      // file name without extension ("player"); folders: folder name
    std::string extension; // lower case, without the dot ("png"); empty for folders
    AssetType type = AssetType::Unknown;
    u64 size = 0;
    i64 modified = 0;      // last write time (file clock ticks), for change detection
};

struct AssetChange {
    enum class Kind : u8 { Added, Modified, Removed };
    Kind kind;
    std::string path;
    AssetType type;
};

// Index of every file and folder under a project's Assets folder. Assets are
// identified by their relative path (stable IDs come with serialization, M2).
// refresh() rescans the folder and reports what changed since the last scan;
// the editor calls it periodically to reload modified files.
class AssetDatabase {
public:
    // Scans `root`. Returns false if it is not a directory.
    bool open(const std::filesystem::path& root);
    bool isOpen() const { return !m_root.empty(); }
    const std::filesystem::path& root() const { return m_root; }

    // Rescans; returns additions, modifications and removals (sorted by path).
    std::vector<AssetChange> refresh();

    const AssetInfo* find(std::string_view path) const;
    // Direct children of a folder ("" = the Assets root): folders first, then files, by name.
    std::vector<const AssetInfo*> children(std::string_view folder) const;
    std::vector<const AssetInfo*> all() const;
    std::filesystem::path absolutePath(std::string_view path) const;

    // Incremented whenever refresh() finds a change; lets views cache their listings.
    u64 version() const { return m_version; }

private:
    std::map<std::string, AssetInfo, std::less<>> scan() const;

    std::filesystem::path m_root;
    std::map<std::string, AssetInfo, std::less<>> m_assets;
    u64 m_version = 0;
};

} // namespace ayana::assets
