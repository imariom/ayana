#include "ayana/assets/Project.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <sstream>
#include <utility>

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
    const bool packed = inPack(dir); // a packaged game's (core/Files.h)
    const std::filesystem::path root = packed ? dir : std::filesystem::weakly_canonical(dir, ec);
    const std::optional<std::string> text = readTextFile(root / "project.ayana");
    if (!text) {
        log::error("Not an Ayana project (no project.ayana): {}", dir.string());
        return std::nullopt;
    }
    std::istringstream file(*text);
    Project project;
    project.root = root;
    project.name = root.filename().string();
    std::string line;
    bool listsLayers = false; // a file that lists sorting layers lists them all
    int lineNumber = 0, unreadable = 0, firstUnreadable = 0; // lines that aren't `key = value` (polish 6.1)
    while (std::getline(file, line)) {
        ++lineNumber;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            if (unreadable++ == 0) firstUnreadable = lineNumber;
            continue;
        }
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (key == "name") project.name = value;
        else if (key == "start_scene") project.startScene = value;
        else if (key == "engine_version") project.engineVersion = value;
        else if (key == "language") project.language = value;
        else if (key == "game_version") project.gameVersion = value;
        else if (key == "analytics_url") project.analyticsUrl = value;
        else if (key == "icon") project.icon = value;
        else if (key == "mods") project.mods = value == "on";
        else if (key == "window") { // 1280 x 720, or that and "fullscreen"
            std::istringstream in(value);
            u32 w = 0, h = 0;
            char x = 0;
            std::string mode;
            if (in >> w >> x >> h && x == 'x' && w >= 64 && h >= 64 && w <= 16384 && h <= 16384) {
                project.windowWidth = w;
                project.windowHeight = h;
            }
            project.startFullscreen = in >> mode && mode == "fullscreen";
        }
        else if (key == "scripting") project.scripting = value;
        else if (key == "anti_aliasing") project.antiAlias = value != "off";
        else if (key == "gravity_3d") {
            std::istringstream in(value);
            math::vec3 g;
            if (in >> g.x >> g.y >> g.z && std::isfinite(g.x) && std::isfinite(g.y) && std::isfinite(g.z)) project.gravity3D = g;
            else log::warn("project.ayana: gravity_3d '{}' isn't three numbers; using (0, -9.81, 0)", value);
        }
        else if (key == "gravity") {
            float x = 0.0f, y = 0.0f;
            std::istringstream in(value);
            if (in >> x >> y && std::isfinite(x) && std::isfinite(y)) project.gravity = {x, y};
            else log::warn("project.ayana: gravity '{}' isn't two numbers; using (0, -20)", value);
        }
        else if (key.starts_with("layer.") || key.starts_with("collides.")) {
            const bool name = key[0] == 'l';
            int index = -1;
            const std::string_view n = std::string_view(key).substr(name ? 6 : 9);
            std::from_chars(n.data(), n.data() + n.size(), index);
            if (index < 0 || index >= 16) continue;
            if (name) project.layerNames[static_cast<usize>(index)] = value;
            else {
                unsigned mask = 0xFFFF;
                std::from_chars(value.data() + (value.starts_with("0x") ? 2 : 0), value.data() + value.size(), mask, 16);
                project.layerMasks[static_cast<usize>(index)] = static_cast<u16>(mask);
            }
        } else if (key.starts_with("material.")) {
            PhysicsMaterialSetting mat;
            mat.name = key.substr(9);
            std::istringstream in(value);
            float f = 0.0f, b = 0.0f, d = 0.0f;
            if (in >> f >> b >> d && std::isfinite(f) && std::isfinite(b) && std::isfinite(d)) {
                mat.friction = std::max(0.0f, f);
                mat.bounciness = std::clamp(b, 0.0f, 1.0f);
                mat.density = std::max(0.0f, d);
            } else {
                log::warn("project.ayana: material '{}' isn't three numbers (friction, bounciness, density); using defaults",
                          mat.name);
            }
            project.physicsMaterials.push_back(std::move(mat));
        } else if (key.starts_with("sorting_layer.")) {
            const std::string name = key.substr(14);
            if (value != "order" && value != "y")
                log::warn("project.ayana: sorting layer '{}' is '{}', not 'order' or 'y'; using 'order'", name, value);
            if (!std::exchange(listsLayers, true)) project.sortingLayers.clear();
            const bool twice = std::ranges::any_of(project.sortingLayers, [&](const SortingLayer& l) { return l.name == name; });
            if (!name.empty() && !twice) project.sortingLayers.push_back({name, value == "y"});
        } else if (key.starts_with("action.")) {
            InputActionSetting a;
            a.name = key.substr(7);
            const auto colon = value.find(':');
            a.kind = trim(value.substr(0, colon));
            if (colon != std::string::npos) {
                std::istringstream list(value.substr(colon + 1));
                for (std::string b; std::getline(list, b, ',');)
                    if (!trim(b).empty()) a.bindings.push_back(trim(b));
            }
            project.inputActions.push_back(std::move(a));
        } else if (key == "targets") {
            std::istringstream list(value);
            for (std::string t; std::getline(list, t, ',');)
                if (!trim(t).empty()) project.targets.push_back(trim(t));
        }
    }
    if (unreadable > 0)
        log::warn("project.ayana: {} line{} that aren't 'key = value' (the first is line {}); the project's other settings "
                  "are used, and the rest keep their defaults",
                  unreadable, unreadable == 1 ? "" : "s", firstUnreadable);
    if (!packed && !std::filesystem::is_directory(project.assetsDir(), ec)) {
        log::error("Project {} has no Assets folder", project.name);
        return std::nullopt;
    }
    // A hand-edited file may disagree with itself: a pair collides only if both sides say so.
    for (int a = 0; a < 16; ++a)
        for (int b = 0; b < 16; ++b)
            if (!project.layersCollide(b, a)) project.setLayersCollide(a, b, false);
    if (project.layerNames[0].empty()) project.layerNames[0] = "Default";
    if (std::ranges::none_of(project.sortingLayers, [](const SortingLayer& l) { return l.name == "Default"; }))
        project.sortingLayers.insert(project.sortingLayers.begin(), {"Default"});
    return project;
}

void Project::setLayersCollide(int a, int b, bool collide) {
    const auto bitA = static_cast<u16>(1u << a), bitB = static_cast<u16>(1u << b);
    u16& ma = layerMasks[static_cast<usize>(a)];
    u16& mb = layerMasks[static_cast<usize>(b)];
    ma = static_cast<u16>(collide ? ma | bitB : ma & ~bitB);
    mb = static_cast<u16>(collide ? mb | bitA : mb & ~bitA);
}

bool saveProject(const Project& project) {
    std::ofstream f(project.root / "project.ayana", std::ios::binary | std::ios::trunc);
    f << "# Ayana project settings (key = value)\n";
    f << "name = " << project.name << '\n';
    if (!project.startScene.empty()) f << "start_scene = " << project.startScene << '\n';
    if (!project.engineVersion.empty()) f << "engine_version = " << project.engineVersion << '\n';
    if (!project.language.empty()) f << "language = " << project.language << '\n';
    if (const Project usual; true) { // only what isn't usual
        if (project.gameVersion != usual.gameVersion) f << "game_version = " << project.gameVersion << '\n';
        if (!project.analyticsUrl.empty()) f << "analytics_url = " << project.analyticsUrl << '\n';
        if (project.mods) f << "mods = on\n";
        if (!project.icon.empty()) f << "icon = " << project.icon << '\n';
        if (project.windowWidth != usual.windowWidth || project.windowHeight != usual.windowHeight || project.startFullscreen)
            f << "window = " << project.windowWidth << " x " << project.windowHeight << (project.startFullscreen ? " fullscreen" : "") << '\n';
    }
    if (!project.scripting.empty()) f << "scripting = " << project.scripting << '\n';
    if (!project.targets.empty()) {
        f << "targets = ";
        for (usize i = 0; i < project.targets.size(); ++i) f << (i ? ", " : "") << project.targets[i];
        f << '\n';
    }
    if (const math::vec3 g = project.gravity3D; g != math::vec3{0.0f, -9.81f, 0.0f}) f << "gravity_3d = " << g.x << ' ' << g.y << ' ' << g.z << '\n';
    if (!project.antiAlias) f << "anti_aliasing = off\n";
    if (project.gravity.x != 0.0f || project.gravity.y != -20.0f)
        f << "gravity = " << project.gravity.x << ' ' << project.gravity.y << '\n';
    for (usize i = 0; i < 16; ++i)
        if (!project.layerNames[i].empty() && (i > 0 || project.layerNames[i] != "Default"))
            f << "layer." << i << " = " << project.layerNames[i] << '\n';
    for (usize i = 0; i < 16; ++i)
        if (project.layerMasks[i] != 0xFFFF) f << "collides." << i << " = " << std::format("0x{:04x}", project.layerMasks[i]) << '\n';
    for (const PhysicsMaterialSetting& mat : project.physicsMaterials)
        f << "material." << mat.name << " = " << mat.friction << ' ' << mat.bounciness << ' ' << mat.density << '\n';
    if (project.sortingLayers != std::vector<SortingLayer>{{"Default"}})
        for (const SortingLayer& l : project.sortingLayers) f << "sorting_layer." << l.name << " = " << (l.byY ? "y" : "order") << '\n';
    for (const InputActionSetting& a : project.inputActions) {
        f << "action." << a.name << " = " << a.kind << ':';
        for (usize i = 0; i < a.bindings.size(); ++i) f << (i ? ", " : " ") << a.bindings[i];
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
        const bool library = it.depth() == 0 && p.filename() == "Library"; // the editor's per-machine cache
        if (p.filename().string().starts_with('.') || library) { // .git, .DS_Store, editor caches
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

std::string applyProjectOverlay(const std::filesystem::path& overlay, const std::filesystem::path& to) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(overlay, ec)) return "the template overlay is missing";
    auto it = fs::recursive_directory_iterator(overlay, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path& p = it->path();
        if (p.filename().string().starts_with('.')) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        const fs::path rel = fs::relative(p, overlay, ec);
        if (rel == "remove.txt") continue;
        const fs::path target = to / rel;
        if (it->is_directory(ec)) fs::create_directories(target, ec);
        else fs::copy_file(p, target, fs::copy_options::overwrite_existing, ec);
        if (ec) return ec.message();
    }
    if (ec) return ec.message();
    std::ifstream list(overlay / "remove.txt");
    std::string line;
    while (std::getline(list, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        fs::remove_all(to / line, ec);
        fs::remove(fs::path(to / line) += ".meta", ec);
    }
    return {};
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
