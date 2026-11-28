#include "ayana/assets/Project.h"

#include "ayana/core/Log.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <sstream>

namespace ayana::assets {

namespace {
std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r");
    const auto last = s.find_last_not_of(" \t\r");
    return first == std::string::npos ? std::string() : s.substr(first, last - first + 1);
}
} // namespace

std::optional<Project> openProject(const std::filesystem::path& dir) {
    std::error_code ec;
    const std::filesystem::path root = std::filesystem::weakly_canonical(dir, ec);
    std::ifstream file(root / "project.ayana");
    if (!file) {
        log::error("Not an Ayana project (no project.ayana): {}", dir.string());
        return std::nullopt;
    }
    Project project;
    project.root = root;
    project.name = root.filename().string();
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (key == "name") project.name = value;
        else if (key == "start_scene") project.startScene = value;
        else if (key == "engine_version") project.engineVersion = value;
        else if (key == "targets") {
            std::istringstream list(value);
            for (std::string t; std::getline(list, t, ',');)
                if (!trim(t).empty()) project.targets.push_back(trim(t));
        }
    }
    if (!std::filesystem::is_directory(project.assetsDir(), ec)) {
        log::error("Project {} has no Assets folder", project.name);
        return std::nullopt;
    }
    return project;
}

bool saveProject(const Project& project) {
    std::ofstream f(project.root / "project.ayana", std::ios::binary | std::ios::trunc);
    f << "# Ayana project settings (key = value)\n";
    f << "name = " << project.name << '\n';
    if (!project.startScene.empty()) f << "start_scene = " << project.startScene << '\n';
    if (!project.engineVersion.empty()) f << "engine_version = " << project.engineVersion << '\n';
    if (!project.targets.empty()) {
        f << "targets = ";
        for (usize i = 0; i < project.targets.size(); ++i) f << (i ? ", " : "") << project.targets[i];
        f << '\n';
    }
    return static_cast<bool>(f);
}

std::string copyProjectFolder(const std::filesystem::path& from, const std::filesystem::path& to, const std::string& name,
                              const std::string& engineVersion) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(from / "project.ayana", ec)) return "the template has no project.ayana";
    if (fs::exists(to, ec) && !fs::is_empty(to, ec)) return "the folder isn't empty";
    fs::create_directories(to, ec);
    if (ec) return ec.message();
    auto it = fs::recursive_directory_iterator(from, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path& p = it->path();
        if (p.filename().string().starts_with('.')) { // .git, .DS_Store, editor caches
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        const fs::path target = to / fs::relative(p, from, ec);
        if (it->is_directory(ec)) fs::create_directories(target, ec);
        else fs::copy_file(p, target, fs::copy_options::overwrite_existing, ec);
        if (ec) return ec.message();
    }
    if (ec) return ec.message();
    std::optional<Project> project = openProject(to);
    if (!project) return "the copy isn't a valid project";
    project->name = name;
    project->engineVersion = engineVersion;
    return saveProject(*project) ? std::string() : "can't write project.ayana";
}

int compareVersions(std::string_view a, std::string_view b) {
    auto next = [](std::string_view& s) -> long {
        long v = 0;
        const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
        s.remove_prefix(static_cast<usize>(r.ptr - s.data()));
        if (!s.empty() && s.front() == '.') s.remove_prefix(1);
        return v;
    };
    while (!a.empty() || !b.empty()) {
        const long x = next(a), y = next(b);
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

// ---- RecentProjects ----

void RecentProjects::load() {
    m_entries.clear();
    std::ifstream f(m_file);
    std::string line;
    while (std::getline(f, line)) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        Entry e;
        const auto r = std::from_chars(line.data(), line.data() + tab, e.lastOpened);
        if (r.ec != std::errc{}) continue;
        e.path = line.substr(tab + 1);
        if (!e.path.empty()) m_entries.push_back(std::move(e));
    }
    std::stable_sort(m_entries.begin(), m_entries.end(), [](const Entry& x, const Entry& y) { return x.lastOpened > y.lastOpened; });
}

bool RecentProjects::save() const {
    std::error_code ec;
    std::filesystem::create_directories(m_file.parent_path(), ec);
    std::ofstream f(m_file, std::ios::binary | std::ios::trunc);
    for (const Entry& e : m_entries) f << e.lastOpened << '\t' << e.path.string() << '\n';
    return static_cast<bool>(f);
}

void RecentProjects::touch(const std::filesystem::path& path, i64 now) {
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, ec);
    remove(canonical);
    m_entries.insert(m_entries.begin(), Entry{canonical, now});
    save();
}

void RecentProjects::remove(const std::filesystem::path& path) {
    std::erase_if(m_entries, [&](const Entry& e) { return e.path == path; });
    save();
}

} // namespace ayana::assets
