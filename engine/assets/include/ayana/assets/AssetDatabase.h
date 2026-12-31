#pragma once

#include "ayana/assets/Import.h"
#include "ayana/assets/Package.h"
#include "ayana/core/Guid.h"
#include "ayana/core/Types.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::assets {

enum class AssetType : u8 { Folder, Texture, Model, Script, Audio, Scene, Prefab, Shader, Font, Ui, Animation, Animator, Strings, Material, Sky, NavMesh, Timeline, Behavior, Terrain, Flow, Data, Unknown };

const char* toString(AssetType type);
// Prefabs and UI documents (D-104): object trees placed in scenes as linked instances.
inline bool isPrefabLike(AssetType t) { return t == AssetType::Prefab || t == AssetType::Ui; }
// Classifies a file extension (".png", "png", ".LUA", ...).
AssetType typeFromExtension(std::string_view extension);
// Whether a prefab, by its path, is another program's file, which Ayana only reads: a map (D-376), or a character of Spine's (D-378).
bool madeElsewhere(std::string_view prefabPath);

struct AssetInfo {
    std::string path;      // relative to the Assets folder, '/' separators: "Textures/player.png"
    Guid guid;             // from the asset's .meta file (null for folders)
    std::string name;      // file name without extension ("player"); folders: folder name
    std::string extension; // lower case, without the dot ("png"); empty for folders
    AssetType type = AssetType::Unknown;
    u64 size = 0;
    i64 modified = 0;      // last write time (file clock ticks), for change detection
    i64 metaModified = 0;  // the .meta file's last write time
    // Counts the changes refresh() reported for this file: caches compare it rather than `modified`, which a second
    // write within the file system's clock tick (about 15.6 ms on Windows) leaves unchanged (D-162).
    u64 revision = 0;
    ImportSettings settings; // how to import it, from the .meta file (D-205)
    u64 contentHash = 0;   // only for a file written just before the scan ("racy"); 0 = not hashed
};

struct AssetChange {
    enum class Kind : u8 { Added, Modified, Removed, Moved };
    Kind kind;
    std::string path;      // Moved: the new path
    AssetType type;
    std::string from = {}; // Moved: the old path
};

// Sidecar files (D-034): every asset file "X" has "X.meta" next to it with
//
//   ayana-meta 1
//   guid <32 hex digits>
//   texture.filter smooth      (import settings, when they aren't the defaults; assets/Import.h)
//
// The Guid is the asset's identity: scenes refer to assets by Guid, so moving
// or renaming a file together with its .meta (in the editor, in git, in a file
// manager) keeps every reference. Folders have no .meta.
inline constexpr std::string_view kMetaExtension = ".meta";
// What the .meta file of an asset with this Guid and these import settings says.
std::string metaText(const Guid& guid, const ImportSettings& settings);

// Index of every file and folder under a project's Assets folder. Each file
// has a Guid from its .meta sidecar: missing .meta files are created, .meta
// files whose asset is gone are deleted, and a Guid that appears twice (a file
// copied together with its .meta) is replaced in the copy.
// refresh() rescans the folder and reports what changed since the last scan
// (a file that kept its Guid but changed path is reported as Moved); the
// editor calls it periodically to reload modified files.
class AssetDatabase {
public:
    // Scans `root`, a folder on disk or in a mounted pack (core/Files.h; its assets never change). Returns false if
    // there isn't one. `packages` (Project::packagesDir(), which needn't exist) adds the assets of each package in it, as
    // "Packages/<id>/...": to all who ask, they are assets like the others (D-404).
    bool open(const std::filesystem::path& root, const std::filesystem::path& packages = {});
    // A game's mods (assets/Mods.h), once it's open: their files as "Mods/<id>/...", and those they use instead of the game's own.
    // Nothing is written in their folders, and refresh() finds no changes after this.
    void addMods(const std::vector<Package>& mods);
    bool replaced(std::string_view path) const { return m_replaced.contains(path); } // by a mod
    bool isOpen() const { return !m_root.empty(); }
    const std::filesystem::path& root() const { return m_root; }

    // Where import results are kept (Project::cacheDir()); empty, the default: nowhere.
    void setCacheFolder(std::filesystem::path folder) { m_cache = std::move(folder); }
    const std::filesystem::path& cacheFolder() const { return m_cache; }

    // Rescans; returns additions, modifications and removals (sorted by path). Changed import settings are a
    // modification of their asset.
    std::vector<AssetChange> refresh();

    const AssetInfo* find(std::string_view path) const;
    const AssetInfo* find(const Guid& guid) const;
    // The asset's Guid, or a null Guid if there is no such file.
    Guid guidOf(std::string_view path) const;
    // Direct children of a folder ("" = the Assets root): folders first, then files, by name.
    std::vector<const AssetInfo*> children(std::string_view folder) const;
    std::vector<const AssetInfo*> all() const;
    std::filesystem::path absolutePath(std::string_view path) const;
    // The other way: "" for a file that's in neither Assets nor a package's.
    std::string assetPath(const std::filesystem::path& file) const;
    const std::vector<Package>& packages() const { return m_packages; } // as of the last scan

    // Incremented whenever refresh() finds a change; lets views cache their listings.
    u64 version() const { return m_version; }

private:
    using Map = std::map<std::string, AssetInfo, std::less<>>;
    Map scan() const;
    Map scanPack() const;
    void scanFolder(const std::filesystem::path& root, const std::string& prefix, Map& out) const;
    void scanPackFolder(const std::filesystem::path& root, const std::string& prefix, Map& out) const;
    void findPackages();
    void removeOrphans(const std::filesystem::path& root) const;
    // A file written within kRacyWindow before the scan began may be written again in the same clock tick without its
    // write time changing, so its content is hashed; the next scan compares hashes when time and size match (as git
    // does for "racily clean" files, D-162). Returns whether a file whose time and size match `old` changed anyway.
    bool racyChanged(const AssetInfo& old, AssetInfo& now) const;
    void hashRacy(Map& now, i64 scanStart) const;
    // Reads or creates the .meta files of `now` (reusing m_assets' Guids when a
    // .meta didn't change), fixes duplicates and deletes orphaned .meta files.
    void assignGuids(Map& now);

    // Current time on the file clock, in its ticks (what AssetInfo::modified holds).
    static i64 fileClockNow();

    std::filesystem::path m_root;
    std::filesystem::path m_packagesFolder;
    std::vector<Package> m_packages;
    std::vector<Package> m_mods;
    std::map<std::string, std::filesystem::path, std::less<>> m_replaced; // the mods' files, by the path of the game's
    std::vector<std::string> m_problems; // said once
    std::filesystem::path m_cache;
    bool m_packed = false;
    Map m_assets;
    std::unordered_map<Guid, std::string> m_byGuid; // guid -> path
    u64 m_version = 0;
};

} // namespace ayana::assets
