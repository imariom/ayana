#include "ayana/assets/Mods.h"

#include "ayana/assets/AssetDatabase.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

namespace ayana::assets {

namespace fs = std::filesystem;

namespace {
constexpr const char* kOff = "off.txt"; // the ids of those switched off, one on a line
}

bool allowedInMod(const fs::path& file) {
    std::string ending = file.extension().string();
    std::ranges::transform(ending, ending.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ending == ".cs" || ending == ".gltf") return false; // a .gltf names other files, anywhere
    const AssetType type = typeFromExtension(ending);
    return type != AssetType::Shader && type != AssetType::Flow && type != AssetType::Unknown;
}

void Mods::open(const fs::path& folder, std::string_view engineVersion) {
    m_folder = folder;
    m_all.clear();
    std::error_code ec;
    fs::create_directories(folder, ec);
    std::set<std::string, std::less<>> off;
    std::istringstream lines(readTextFile(folder / kOff).value_or(std::string()));
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) off.insert(line);
    }
    std::vector<std::string> problems;
    for (Package& p : installedPackages(folder, &problems)) {
        std::error_code each;
        if (fs::is_symlink(fs::symlink_status(p.root, each))) {
            log::warn("Mods/{} isn't used: it's a link to another place", p.id);
            continue;
        }
        const bool on = !off.contains(p.id);
        m_all.push_back({std::move(p), on, {}, on});
    }
    for (std::string p : problems) {
        if (p.starts_with("Packages/")) p.replace(0, 8, "Mods"); // as installedPackages says it
        log::warn("{}", p);
    }
    // One without what it needs isn't used, and then neither is one that needs that.
    for (bool again = true; again;) {
        again = false;
        const std::vector<Package> now = used();
        for (Mod& m : m_all) {
            if (!m.used) continue;
            std::vector<Package> with{m.package};
            for (const Package& p : now)
                if (p.id != m.package.id && m.package.needs.contains(p.id)) with.push_back(p);
            for (Package& p : with)
                if (p.id != m.package.id) p.needs.clear(), p.engine.clear(); // only what this one needs
            if (const std::vector<std::string> missing = unmetNeeds(with, engineVersion); !missing.empty()) {
                m.problem = missing.front();
                m.used = false;
                again = true;
                log::warn("Mods/{} isn't used: {}", m.package.id, m.problem);
            }
        }
    }
    for (const Mod& m : m_all)
        if (m.used) log::info("Mod: {} {}", m.package.name, m.package.version);
}

std::vector<Package> Mods::used() const {
    std::vector<Package> out;
    for (const Mod& m : m_all)
        if (m.used) out.push_back(m.package);
    return out;
}

bool Mods::setEnabled(std::string_view id, bool on) {
    const auto it = std::ranges::find_if(m_all, [&](const Mod& m) { return m.package.id == id; });
    if (it == m_all.end()) return false;
    it->enabled = on;
    std::ofstream out(m_folder / kOff, std::ios::binary | std::ios::trunc);
    for (const Mod& m : m_all)
        if (!m.enabled) out << m.package.id << '\n';
    out.close();
    if (!out) log::warn("Mods: {} can't be written, so the choice isn't kept", kOff);
    return true;
}

std::string Mods::fingerprint() const {
    u64 h = 0xcbf29ce484222325ull;
    bool any = false;
    for (const Mod& m : m_all) {
        if (!m.used) continue;
        any = true;
        for (const char c : m.package.id + " " + m.package.version + "\n") h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
    }
    return any ? std::format("{:016x}", h) : std::string();
}

} // namespace ayana::assets
