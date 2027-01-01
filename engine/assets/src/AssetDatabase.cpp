#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Mods.h"

#include "ayana/assets/MapFile.h"
#include "ayana/assets/SpineFile.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <sstream>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>

namespace ayana::assets {

namespace fs = std::filesystem;

namespace {

// Files written this long before a scan are "racy" (D-162): longer than any file system's time step (FAT's 2 s).
constexpr std::chrono::seconds kRacyWindow{2};

// FNV-1a over the file's bytes; never 0, which means "not hashed". 0 too when it can't be read.
u64 hashFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return 0;
    u64 h = 1469598103934665603ull;
    char buf[64 * 1024];
    while (in.read(buf, sizeof(buf)) || in.gcount() > 0) {
        for (std::streamsize i = 0; i < in.gcount(); ++i) {
            h ^= static_cast<unsigned char>(buf[i]);
            h *= 1099511628211ull;
        }
    }
    return h == 0 ? 1 : h;
}

} // namespace

i64 AssetDatabase::fileClockNow() {
    return static_cast<i64>(fs::file_time_type::clock::now().time_since_epoch().count());
}

bool AssetDatabase::racyChanged(const AssetInfo& old, AssetInfo& now) const {
    if (old.contentHash == 0 || now.type == AssetType::Folder) return false;
    if (now.contentHash == 0) now.contentHash = hashFile(absolutePath(now.path));
    return now.contentHash != old.contentHash;
}

void AssetDatabase::hashRacy(Map& now, i64 scanStart) const {
    const i64 racyFrom = scanStart - static_cast<i64>(std::chrono::duration_cast<fs::file_time_type::duration>(kRacyWindow).count());
    for (auto& [path, info] : now) {
        if (info.type == AssetType::Folder || info.modified < racyFrom) {
            info.contentHash = 0; // settled: its write time tells changes apart again
        } else if (info.contentHash == 0) {
            info.contentHash = hashFile(absolutePath(path));
        }
    }
}

const char* toString(AssetType type) {
    switch (type) {
    case AssetType::Folder: return "FOLDER";
    case AssetType::Texture: return "TEXTURE";
    case AssetType::Model: return "MODEL";
    case AssetType::Script: return "SCRIPT";
    case AssetType::Audio: return "AUDIO";
    case AssetType::Scene: return "SCENE";
    case AssetType::Prefab: return "PREFAB";
    case AssetType::Shader: return "SHADER";
    case AssetType::Font: return "FONT";
    case AssetType::Ui: return "UI";
    case AssetType::Animation: return "ANIMATION";
    case AssetType::Animator: return "ANIMATOR";
    case AssetType::Strings: return "STRINGS";
    case AssetType::Material: return "MATERIAL";
    case AssetType::Sky: return "SKY";
    case AssetType::NavMesh: return "NAVMESH";
    case AssetType::Terrain: return "TERRAIN";
    case AssetType::Timeline: return "TIMELINE";
    case AssetType::Behavior: return "BEHAVIOR";
    case AssetType::Flow: return "FLOW";
    case AssetType::Data: return "DATA";
    case AssetType::Unknown: return "FILE";
    }
    return "FILE";
}

bool madeElsewhere(std::string_view path) {
    const usize dot = path.find_last_of('.');
    return dot != std::string_view::npos && (isMapFile(path.substr(dot + 1)) || path.substr(dot) == ".json");
}

AssetType typeFromExtension(std::string_view extension) {
    std::string ext(extension);
    if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "tga" || ext == "bmp") return AssetType::Texture;
    if (ext == "aseprite" || ext == "ase") return AssetType::Texture; // its frames as a sheet (D-282)
    if (ext == "picture") return AssetType::Texture; // what a camera draws into (D-451)
    if (ext == "cube") return AssetType::Texture; // a look (D-449)
    if (ext == "gltf" || ext == "glb") return AssetType::Model;
    if (ext == "lua" || ext == "luau" || ext == "cs") return AssetType::Script; // C# (D-057)
    if (ext == "wav" || ext == "ogg" || ext == "mp3" || ext == "flac") return AssetType::Audio;
    if (ext == "scene") return AssetType::Scene;
    if (ext == "prefab" || isMapFile(ext)) return AssetType::Prefab; // a map of LDtk's or Tiled's is placed as one (D-376)
    if (ext == "slang" || ext == "shader") return AssetType::Shader;           // .shader: how a material draws (D-354)
    if (ext == "ttf" || ext == "otf" || ext == "ttc") return AssetType::Font; // D-101
    if (ext == "ui") return AssetType::Ui;                                     // a UI document (D-104)
    if (ext == "anim") return AssetType::Animation;                            // a sprite animation clip (D-190)
    if (ext == "animator") return AssetType::Animator;                         // a sprite animator (D-190)
    if (ext == "timeline") return AssetType::Timeline;                         // a cutscene (D-365)
    if (ext == "behavior") return AssetType::Behavior;                         // what a character does (D-411)
    if (ext == "flow") return AssetType::Flow;                                 // a graph that writes a script (D-427)
    if (ext == "material") return AssetType::Material;                         // how a mesh looks (D-238)
    if (ext == "terrain") return AssetType::Terrain;                           // a landscape (D-367)
    if (ext == "navmesh") return AssetType::NavMesh;                           // where one can walk (D-264)
    if (ext == "hdr") return AssetType::Sky;                                   // all that's around (D-259)
    if (ext == "strings") return AssetType::Strings;                           // a language's strings (D-191)
    if (ext == "json" || ext == "csv" || ext == "tsv" || ext == "txt" || ext == "xml" || ext == "toml" || ext == "yaml" || ext == "yml" || ext == "atlas" || isMapPartFile(ext)) return AssetType::Data; // for scripts to read (D-375)
    return AssetType::Unknown;
}

namespace {

// The name, extension and type of a file, from its path.
void describeFile(AssetInfo& info) {
    const fs::path path(info.path);
    info.name = path.stem().string();
    info.extension = path.extension().string();
    if (!info.extension.empty()) info.extension.erase(0, 1);
    std::transform(info.extension.begin(), info.extension.end(), info.extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    info.type = typeFromExtension(info.extension);
}

// A character made in Spine is placed as a prefab (D-378): its file is known by what it starts with.
void describeContent(AssetInfo& info, const fs::path& file) {
    if (info.extension != "json") return;
    const std::optional<std::vector<u8>> start = readFile(file, 0, std::min<u64>(fileSize(file).value_or(0), 1024));
    if (start && isSpineJson({reinterpret_cast<const char*>(start->data()), start->size()})) info.type = AssetType::Prefab;
}

} // namespace

bool AssetDatabase::open(const fs::path& root, const fs::path& packages) {
    std::error_code ec;
    m_packed = inPack(root);
    if (!m_packed && !fs::is_directory(root, ec)) {
        log::error("Asset folder not found: {}", root.string());
        return false;
    }
    m_root = m_packed ? root.lexically_normal() : fs::weakly_canonical(root, ec);
    m_packagesFolder = packages.empty() ? fs::path() : m_packed ? packages.lexically_normal() : fs::weakly_canonical(packages, ec);
    m_problems.clear();
    m_mods.clear();
    m_replaced.clear();
    m_assets.clear();
    m_byGuid.clear();
    findPackages();
    if (m_packed) {
        m_assets = scanPack();
        for (const auto& [path, info] : m_assets)
            if (info.guid) m_byGuid.emplace(info.guid, path);
    } else {
        const i64 scanStart = fileClockNow();
        Map now = scan();
        assignGuids(now);
        hashRacy(now, scanStart);
        m_assets = std::move(now);
    }
    ++m_version;
    log::info("Asset database: {} entries in {}", m_assets.size(), m_root.string());
    return true;
}

void AssetDatabase::findPackages() {
    if (m_packagesFolder.empty()) return m_packages.clear();
    std::vector<std::string> problems;
    m_packages = installedPackages(m_packagesFolder, &problems);
    for (const std::string& p : problems)
        if (std::ranges::find(m_problems, p) == m_problems.end()) log::warn("{}", p);
    m_problems = std::move(problems);
}

namespace {
AssetInfo folderAt(std::string path) {
    AssetInfo f;
    f.type = AssetType::Folder;
    f.name = path.substr(path.find_last_of('/') + 1);
    f.path = std::move(path);
    return f;
}
std::string prefixOf(const Package& p) { return std::string(kPackages) + "/" + p.id + "/"; }
} // namespace

AssetDatabase::Map AssetDatabase::scan() const {
    Map out;
    // Packages first: a folder of the project's own with the very same path would be in their way.
    for (const Package& p : m_packages) {
        const std::string prefix = prefixOf(p);
        out.emplace(std::string(kPackages), folderAt(std::string(kPackages)));
        out.emplace(prefix.substr(0, prefix.size() - 1), folderAt(prefix.substr(0, prefix.size() - 1)));
        scanFolder(p.root / "Assets", prefix, out);
    }
    scanFolder(m_root, {}, out);
    return out;
}

void AssetDatabase::scanFolder(const fs::path& root, const std::string& prefix, Map& out) const {
    std::error_code ec;
    auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::directory_entry& e = *it;
        const std::string filename = e.path().filename().string();
        if (!filename.empty() && filename[0] == '.') { // hidden files and folders (.git, .DS_Store)
            if (e.is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (e.path().extension() == kMetaExtension) continue; // sidecars aren't assets
        AssetInfo info;
        info.path = prefix + fs::relative(e.path(), root, ec).generic_string();
        if (prefix.empty() && absolutePath(info.path) != e.path()) continue; // a package has this path
        if (e.is_directory(ec)) {
            info.type = AssetType::Folder;
            info.name = filename;
        } else if (e.is_regular_file(ec)) {
            describeFile(info);
            describeContent(info, e.path());
            info.size = static_cast<u64>(e.file_size(ec));
            info.modified = static_cast<i64>(e.last_write_time(ec).time_since_epoch().count());
            std::error_code mec;
            const fs::path meta = fs::path(e.path()) += kMetaExtension;
            const auto metaTime = fs::last_write_time(meta, mec);
            info.metaModified = mec ? 0 : static_cast<i64>(metaTime.time_since_epoch().count());
        } else {
            continue;
        }
        out.emplace(info.path, std::move(info));
    }
}

std::vector<AssetChange> AssetDatabase::refresh() {
    std::vector<AssetChange> changes;
    if (!isOpen() || m_packed || !m_mods.empty()) return changes;
    const i64 scanStart = fileClockNow();
    findPackages();
    Map now = scan();
    assignGuids(now);
    // A path that disappeared and a new path with the same Guid: the file moved.
    std::unordered_map<Guid, std::string> removed;
    for (const auto& [path, info] : m_assets)
        if (!now.contains(path) && info.guid) removed.emplace(info.guid, path);
    std::vector<std::string> movedFrom;
    for (auto& [path, info] : now) {
        auto old = m_assets.find(path);
        if (old == m_assets.end()) {
            if (const auto r = info.guid ? removed.find(info.guid) : removed.end(); r != removed.end()) {
                changes.push_back({AssetChange::Kind::Moved, path, info.type, r->second});
                movedFrom.push_back(r->second);
            } else {
                changes.push_back({AssetChange::Kind::Added, path, info.type});
            }
        } else if (old->second.modified != info.modified || old->second.size != info.size ||
                   old->second.settings != info.settings || racyChanged(old->second, info)) {
            changes.push_back({AssetChange::Kind::Modified, path, info.type});
            info.revision = old->second.revision + 1;
        } else {
            info.revision = old->second.revision;
        }
    }
    hashRacy(now, scanStart);
    for (const auto& [path, info] : m_assets)
        if (!now.contains(path) && std::find(movedFrom.begin(), movedFrom.end(), path) == movedFrom.end())
            changes.push_back({AssetChange::Kind::Removed, path, info.type});
    std::sort(changes.begin(), changes.end(), [](const AssetChange& a, const AssetChange& b) { return a.path < b.path; });
    // .meta-only edits (a Guid changed by hand or by git) update the index without a change entry.
    m_assets = std::move(now);
    if (!changes.empty()) ++m_version;
    return changes;
}

const AssetInfo* AssetDatabase::find(std::string_view path) const {
    auto it = m_assets.find(path);
    return it == m_assets.end() ? nullptr : &it->second;
}

const AssetInfo* AssetDatabase::find(const Guid& guid) const {
    const auto it = m_byGuid.find(guid);
    return it == m_byGuid.end() ? nullptr : find(it->second);
}

Guid AssetDatabase::guidOf(std::string_view path) const {
    const AssetInfo* a = find(path);
    return a ? a->guid : Guid{};
}

std::string metaText(const Guid& guid, const ImportSettings& settings) {
    std::string text = "ayana-meta 1\nguid " + guid.toString() + '\n';
    for (const auto& [key, value] : settings) text += key + ' ' + value + '\n';
    return text;
}

namespace {

// Reads a .meta file: the Guid (null if missing or malformed) and the import settings.
void readMeta(const fs::path& meta, AssetInfo& out) {
    out.guid = {};
    out.settings.clear();
    std::istringstream in(readTextFile(meta).value_or(std::string()));
    std::string line;
    if (!std::getline(in, line) || line.rfind("ayana-meta", 0) != 0) return;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const usize space = line.find(' ');
        if (space == std::string::npos) continue;
        const std::string key = line.substr(0, space), value = line.substr(space + 1);
        if (key == "guid") out.guid = Guid::parse(value).value_or(Guid{});
        else out.settings.emplace_back(key, value);
    }
}

bool writeMeta(const fs::path& meta, const AssetInfo& asset) {
    std::ofstream out(meta, std::ios::binary | std::ios::trunc);
    out << metaText(asset.guid, asset.settings);
    return static_cast<bool>(out);
}

} // namespace

AssetDatabase::Map AssetDatabase::scanPack() const {
    Map out;
    for (const Package& p : m_packages) scanPackFolder(p.root / "Assets", prefixOf(p), out);
    scanPackFolder(m_root, {}, out);
    return out;
}

void AssetDatabase::scanPackFolder(const fs::path& root, const std::string& prefix, Map& out) const {
    for (const PackedFile& f : packedFiles(root).value_or(std::vector<PackedFile>{})) {
        if (f.path.ends_with(kMetaExtension)) continue;
        AssetInfo info;
        info.path = prefix + f.path;
        info.size = f.size;
        describeFile(info);
        describeContent(info, absolutePath(info.path));
        readMeta(fs::path(absolutePath(info.path)) += kMetaExtension, info);
        for (usize slash = info.path.find('/'); slash != std::string::npos; slash = info.path.find('/', slash + 1))
            out.emplace(info.path.substr(0, slash), folderAt(info.path.substr(0, slash)));
        out.emplace(info.path, std::move(info));
    }
}

void AssetDatabase::assignGuids(Map& now) {
    std::unordered_map<Guid, std::string> byGuid;
    // Paths in order, but files that already had their Guid keep it when a copy shows up with the same one.
    std::vector<AssetInfo*> files;
    for (auto& [path, info] : now)
        if (info.type != AssetType::Folder) files.push_back(&info);
    std::stable_partition(files.begin(), files.end(), [&](const AssetInfo* a) { return m_assets.contains(a->path); });

    for (AssetInfo* a : files) {
        const fs::path meta = fs::path(absolutePath(a->path)) += kMetaExtension;
        const auto old = m_assets.find(a->path);
        if (old != m_assets.end() && old->second.metaModified == a->metaModified && a->metaModified != 0) {
            a->guid = old->second.guid; // unchanged .meta: skip the read
            a->settings = old->second.settings;
        } else if (a->metaModified != 0) {
            readMeta(meta, *a);
        }
        const bool duplicate = a->guid && byGuid.contains(a->guid);
        if (!a->guid || duplicate) {
            if (duplicate) log::warn("Assets: '{}' has the same Guid as '{}' (copied .meta?); giving it a new one", a->path,
                                     byGuid.at(a->guid));
            a->guid = Guid::generate();
            if (!writeMeta(meta, *a)) log::error("Assets: can't write {}", meta.string());
            std::error_code ec;
            const auto t = fs::last_write_time(meta, ec);
            a->metaModified = ec ? 0 : static_cast<i64>(t.time_since_epoch().count());
        }
        byGuid.emplace(a->guid, a->path);
    }
    m_byGuid = std::move(byGuid);
    removeOrphans(m_root);
    for (const Package& p : m_packages) removeOrphans(p.root / "Assets");
}

// .meta files whose asset is gone (deleted outside the editor).
void AssetDatabase::removeOrphans(const fs::path& root) const {
    std::error_code ec;
    auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
    std::vector<fs::path> orphans;
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path& p = it->path();
        const std::string filename = p.filename().string();
        if (!filename.empty() && filename[0] == '.') {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (p.extension() != kMetaExtension) continue;
        fs::path asset = p;
        asset.replace_extension();
        std::error_code aec;
        if (!fs::exists(asset, aec)) orphans.push_back(p);
    }
    for (const fs::path& p : orphans) {
        std::error_code rec;
        fs::remove(p, rec);
        log::info("Assets: removed {} (its asset is gone)", fs::relative(p, root, rec).generic_string());
    }
}

std::vector<const AssetInfo*> AssetDatabase::children(std::string_view folder) const {
    std::vector<const AssetInfo*> out;
    for (const auto& [path, info] : m_assets) {
        const std::string_view p = path;
        std::string_view parent;
        if (const auto slash = p.rfind('/'); slash != std::string_view::npos) parent = p.substr(0, slash);
        if (parent == folder) out.push_back(&info);
    }
    std::sort(out.begin(), out.end(), [](const AssetInfo* a, const AssetInfo* b) {
        const bool fa = a->type == AssetType::Folder, fb = b->type == AssetType::Folder;
        if (fa != fb) return fa;
        return a->path < b->path;
    });
    return out;
}

std::vector<const AssetInfo*> AssetDatabase::all() const {
    std::vector<const AssetInfo*> out;
    out.reserve(m_assets.size());
    for (const auto& [path, info] : m_assets) out.push_back(&info);
    return out;
}

namespace {

// The files of a mod's folder that count, by their path in it. No links: they could lead to any file of the player's.
std::map<std::string, fs::path> modFiles(const fs::path& root, const std::string& id) {
    std::map<std::string, fs::path> out;
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(root, ec))) return out;
    auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code each;
        const fs::path name = it->path().filename();
        const fs::file_status status = it->symlink_status(each);
        if (name.native().front() == '.') {
            if (fs::is_directory(status)) it.disable_recursion_pending();
            continue;
        }
        if (fs::is_directory(status) || name.extension() == kMetaExtension) continue;
        if (!fs::is_regular_file(status) || !allowedInMod(name)) {
            log::warn("Mods/{}: {} isn't used: mods hold Lua, scenes, pictures, sounds, .glb models and data", id, name.string());
            continue;
        }
        out.emplace(fs::relative(it->path(), root, each).generic_string(), it->path());
    }
    return out;
}

// The same for the same path on every computer: a mod needn't come with .meta files.
Guid guidFromPath(std::string_view path) {
    const auto hash = [&](u64 h) {
        for (const char c : path) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
        return h;
    };
    return {hash(0xcbf29ce484222325ull), hash(0x9e3779b97f4a7c15ull)};
}

} // namespace

void AssetDatabase::addMods(const std::vector<Package>& mods) {
    if (!isOpen()) return;
    m_mods = mods;
    for (const Package& mod : mods) {
        const std::string prefix = "Mods/" + mod.id + "/";
        for (const auto& [name, file] : modFiles(mod.root / "Assets", mod.id)) {
            AssetInfo info;
            info.path = prefix + name;
            describeFile(info);
            describeContent(info, file);
            info.size = fileSize(file).value_or(0);
            readMeta(fs::path(file) += kMetaExtension, info);
            if (!info.guid || m_byGuid.contains(info.guid)) info.guid = guidFromPath(info.path); // the game's own files keep theirs
            m_byGuid.emplace(info.guid, info.path);
            for (usize slash = info.path.find('/'); slash != std::string::npos; slash = info.path.find('/', slash + 1))
                m_assets.emplace(info.path.substr(0, slash), folderAt(info.path.substr(0, slash)));
            m_assets.insert_or_assign(info.path, std::move(info));
        }
        for (const auto& [name, file] : modFiles(mod.root / "Replace", mod.id)) {
            const auto own = m_assets.find(name);
            if (own == m_assets.end() || own->second.type == AssetType::Folder || name.starts_with("Mods/")) {
                log::warn("Mods/{}: Replace/{} isn't used: the game has no such file", mod.id, name);
                continue;
            }
            own->second.size = fileSize(file).value_or(0);
            if (!m_replaced.insert_or_assign(name, file).second) log::warn("Mods/{}: its {} is used, not another mod's", mod.id, name);
        }
    }
    ++m_version;
}

fs::path AssetDatabase::absolutePath(std::string_view path) const {
    if (!m_mods.empty()) {
        // A mod's scripts may ask for any path: none leads out of the game's files and the mods'.
        const fs::path asked(path);
        if (asked.has_root_path() || std::ranges::find(asked, fs::path("..")) != asked.end()) return {};
        if (const auto r = m_replaced.find(path); r != m_replaced.end()) return r->second;
        if (path.starts_with("Mods/")) {
            const std::string_view rest = path.substr(5), id = rest.substr(0, rest.find('/'));
            if (const auto p = std::ranges::find(m_mods, id, &Package::id); p != m_mods.end())
                return id.size() == rest.size() ? p->root / "Assets" : p->root / "Assets" / fs::path(rest.substr(id.size() + 1));
        }
    }
    if (path.starts_with(kPackages) && !m_packages.empty()) {
        std::string_view rest = path.substr(kPackages.size());
        if (rest.empty()) return m_packagesFolder;
        if (rest.front() == '/') {
            rest.remove_prefix(1);
            const std::string_view id = rest.substr(0, rest.find('/'));
            if (const auto p = std::ranges::find(m_packages, id, &Package::id); p != m_packages.end())
                return id.size() == rest.size() ? p->root / "Assets" : p->root / "Assets" / fs::path(rest.substr(id.size() + 1));
        }
    }
    return m_root / fs::path(path);
}

std::string AssetDatabase::assetPath(const fs::path& file) const {
    if (!isOpen() || file.empty()) return {};
    const auto within = [&](const fs::path& root) -> std::string {
        std::error_code ec; // (a folder can be reached by two paths, through a link)
        const fs::path rel = m_packed ? file.lexically_relative(root) : fs::relative(file, root, ec);
        return ec || rel.empty() || *rel.begin() == ".." || rel == "." ? std::string() : rel.generic_string();
    };
    for (const Package& p : m_packages)
        if (std::string rel = within(p.root / "Assets"); !rel.empty()) return prefixOf(p) + rel;
    return within(m_root);
}

} // namespace ayana::assets
