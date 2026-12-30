#include "ayana/assets/Package.h"

#include "ayana/assets/Project.h"
#include "ayana/core/Files.h"
#include "ayana/core/Types.h"

#include <algorithm>
#include <format>
#include <set>
#include <sstream>

namespace ayana::assets {

namespace fs = std::filesystem;

namespace {
std::string trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    const auto last = s.find_last_not_of(" \t\r");
    return first == std::string_view::npos ? std::string() : std::string(s.substr(first, last - first + 1));
}
} // namespace

bool validPackageId(std::string_view id) {
    const auto plain = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (id.empty() || id.size() > 64 || !plain(id.front()) || !plain(id.back()) || id.find("..") != std::string_view::npos) return false;
    if (!std::ranges::all_of(id, [&](char c) { return plain(c) || c == '.' || c == '-' || c == '_'; })) return false;
    const std::string_view stem = id.substr(0, id.find('.')); // names that Windows keeps for devices
    static constexpr std::string_view kTaken[] = {"con", "prn", "aux", "nul"};
    return std::ranges::find(kTaken, stem) == std::end(kTaken) && !(stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' && stem[3] <= '9');
}

bool validVersion(std::string_view v) {
    int numbers = 0, digits = 0;
    for (const char c : v) {
        if (c >= '0' && c <= '9') {
            if (++digits > 6) return false;
            if (digits == 1) ++numbers;
        } else if (c == '.' && digits > 0) {
            digits = 0;
        } else {
            return false;
        }
    }
    return digits > 0 && numbers <= 4;
}

std::optional<Package> parsePackage(std::string_view text, std::string& error) {
    Package p;
    p.version.clear();
    std::istringstream in{std::string(text)};
    std::string line;
    for (int number = 1; std::getline(in, line); ++number) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            error = std::format("line {} isn't 'key = value'", number);
            return std::nullopt;
        }
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "id") p.id = value;
        else if (key == "name") p.name = value;
        else if (key == "version") p.version = value;
        else if (key == "description") p.description = value;
        else if (key == "author") p.author = value;
        else if (key == "license") p.license = value;
        else if (key == "engine") p.engine = value;
        else if (key.starts_with("needs.")) {
            const std::string id = key.substr(6);
            if (!validPackageId(id) || !validVersion(value)) {
                error = std::format("line {}: 'needs' is a package's id and a version, as in needs.studio.quests = 1.0", number);
                return std::nullopt;
            }
            p.needs[id] = value;
        } // else: from a newer Ayana
    }
    if (!validPackageId(p.id)) error = p.id.empty() ? "it has no id" : std::format("'{}' can't be an id: use lower-case letters, digits, '.', '-' and '_'", p.id);
    else if (!validVersion(p.version)) error = std::format("'{}' isn't a version, as 1.2.0 is", p.version);
    else if (!p.engine.empty() && !validVersion(p.engine)) error = std::format("engine: '{}' isn't a version", p.engine);
    else {
        if (p.name.empty()) p.name = p.id;
        return p;
    }
    return std::nullopt;
}

std::optional<Package> readPackage(const fs::path& folder, std::string& error) {
    const std::optional<std::string> text = readTextFile(folder / kPackageFile);
    if (!text) {
        error = std::format("there's no {} in it", kPackageFile);
        return std::nullopt;
    }
    std::optional<Package> p = parsePackage(*text, error);
    if (p) p->root = folder;
    return p;
}

std::vector<Package> installedPackages(const fs::path& packagesFolder, std::vector<std::string>* problems) {
    std::set<std::string> folders;
    if (inPack(packagesFolder)) {
        for (const PackedFile& f : packedFiles(packagesFolder).value_or(std::vector<PackedFile>{}))
            if (const usize slash = f.path.find('/'); slash != std::string::npos) folders.insert(f.path.substr(0, slash));
    } else {
        std::error_code ec;
        for (fs::directory_iterator it(packagesFolder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code each;
            const std::string name = it->path().filename().string();
            if (it->is_directory(each) && !name.starts_with('.')) folders.insert(name);
        }
    }
    std::vector<Package> out;
    for (const std::string& name : folders) {
        std::string error;
        std::optional<Package> p = readPackage(packagesFolder / name, error);
        if (p && p->id != name) {
            error = std::format("its id is '{}', and its folder has to have the same name", p->id);
            p.reset();
        }
        if (p) out.push_back(std::move(*p));
        else if (problems) problems->push_back(std::format("Packages/{} isn't used: {}", name, error));
    }
    return out;
}

std::vector<std::string> unmetNeeds(const std::vector<Package>& packages, std::string_view engineVersion) {
    std::vector<std::string> out;
    for (const Package& p : packages) {
        if (!p.engine.empty() && validVersion(engineVersion) && compareVersions(engineVersion, p.engine) < 0)
            out.push_back(std::format("{} needs Ayana {} or later", p.name, p.engine));
        for (const auto& [id, version] : p.needs) {
            const auto it = std::ranges::find(packages, id, &Package::id);
            if (it == packages.end()) out.push_back(std::format("{} needs the package {} {} or later, which isn't here", p.name, id, version));
            else if (compareVersions(it->version, version) < 0) out.push_back(std::format("{} needs {} {} or later, and {} is here", p.name, it->name, version, it->version));
        }
    }
    return out;
}

} // namespace ayana::assets
