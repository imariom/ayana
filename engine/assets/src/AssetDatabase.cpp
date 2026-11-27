#include "ayana/assets/AssetDatabase.h"

#include "ayana/core/Log.h"

#include <algorithm>
#include <cctype>

namespace ayana::assets {

namespace fs = std::filesystem;

const char* toString(AssetType type) {
    switch (type) {
    case AssetType::Folder: return "FOLDER";
    case AssetType::Texture: return "TEXTURE";
    case AssetType::Model: return "MODEL";
    case AssetType::Script: return "SCRIPT";
    case AssetType::Audio: return "AUDIO";
    case AssetType::Scene: return "SCENE";
    case AssetType::Shader: return "SHADER";
    case AssetType::Unknown: return "FILE";
    }
    return "FILE";
}

AssetType typeFromExtension(std::string_view extension) {
    std::string ext(extension);
    if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "tga" || ext == "bmp") return AssetType::Texture;
    if (ext == "gltf" || ext == "glb") return AssetType::Model;
    if (ext == "lua" || ext == "luau") return AssetType::Script;
    if (ext == "wav" || ext == "ogg" || ext == "mp3" || ext == "flac") return AssetType::Audio;
    if (ext == "scene") return AssetType::Scene;
    if (ext == "slang") return AssetType::Shader;
    return AssetType::Unknown;
}

bool AssetDatabase::open(const fs::path& root) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        log::error("Asset folder not found: {}", root.string());
        return false;
    }
    m_root = fs::weakly_canonical(root, ec);
    m_assets = scan();
    ++m_version;
    log::info("Asset database: {} entries in {}", m_assets.size(), m_root.string());
    return true;
}

std::map<std::string, AssetInfo, std::less<>> AssetDatabase::scan() const {
    std::map<std::string, AssetInfo, std::less<>> out;
    std::error_code ec;
    auto it = fs::recursive_directory_iterator(m_root, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::directory_entry& e = *it;
        const std::string filename = e.path().filename().string();
        if (!filename.empty() && filename[0] == '.') { // hidden files and folders (.git, .DS_Store)
            if (e.is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        AssetInfo info;
        info.path = fs::relative(e.path(), m_root, ec).generic_string();
        if (e.is_directory(ec)) {
            info.type = AssetType::Folder;
            info.name = filename;
        } else if (e.is_regular_file(ec)) {
            info.name = e.path().stem().string();
            info.extension = e.path().extension().string();
            if (!info.extension.empty()) info.extension.erase(0, 1);
            std::transform(info.extension.begin(), info.extension.end(), info.extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            info.type = typeFromExtension(info.extension);
            info.size = static_cast<u64>(e.file_size(ec));
            info.modified = static_cast<i64>(e.last_write_time(ec).time_since_epoch().count());
        } else {
            continue;
        }
        out.emplace(info.path, std::move(info));
    }
    return out;
}

std::vector<AssetChange> AssetDatabase::refresh() {
    std::vector<AssetChange> changes;
    if (!isOpen()) return changes;
    auto now = scan();
    for (const auto& [path, info] : now) {
        auto old = m_assets.find(path);
        if (old == m_assets.end()) changes.push_back({AssetChange::Kind::Added, path, info.type});
        else if (old->second.modified != info.modified || old->second.size != info.size)
            changes.push_back({AssetChange::Kind::Modified, path, info.type});
    }
    for (const auto& [path, info] : m_assets)
        if (!now.contains(path)) changes.push_back({AssetChange::Kind::Removed, path, info.type});
    std::sort(changes.begin(), changes.end(), [](const AssetChange& a, const AssetChange& b) { return a.path < b.path; });
    if (!changes.empty()) {
        m_assets = std::move(now);
        ++m_version;
    }
    return changes;
}

const AssetInfo* AssetDatabase::find(std::string_view path) const {
    auto it = m_assets.find(path);
    return it == m_assets.end() ? nullptr : &it->second;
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

fs::path AssetDatabase::absolutePath(std::string_view path) const { return m_root / fs::path(path); }

} // namespace ayana::assets
