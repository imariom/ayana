#include "ayana/assets/Project.h"

#include "ayana/core/Log.h"

#include <fstream>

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
    }
    if (!std::filesystem::is_directory(project.assetsDir(), ec)) {
        log::error("Project {} has no Assets folder", project.name);
        return std::nullopt;
    }
    return project;
}

} // namespace ayana::assets
