#include "ayana/packaging/PackageSources.h"

#include <ayana/assets/Import.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Files.h>
#include <ayana/platform/Platform.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <random>
#include <sstream>

namespace ayana::packaging {

namespace fs = std::filesystem;

namespace {
constexpr usize kMostFiles = 200'000;

std::string trimmed(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n"), last = s.find_last_not_of(" \t\r\n");
    return first == std::string_view::npos ? std::string() : std::string(s.substr(first, last - first + 1));
}
std::string utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
fs::path pathOf(std::string_view s) { return fs::path(std::u8string(s.begin(), s.end())); }
bool letterOrDigit(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

// What Git is given never starts with '-' or '+' (an option, or "even if it went back") and has no character with a meaning of its own.
bool plainPath(std::string_view s) {
    if (s.empty() || s.size() > 200 || s.front() == '/' || s.back() == '/' || s.find("..") != s.npos || s.find("//") != s.npos) return false;
    if (s.front() == '-' || s.front() == '+') return false;
    return std::ranges::all_of(s, [](char c) { return letterOrDigit(c) || c == '.' || c == '_' || c == '-' || c == '/' || c == '+'; });
}
bool isCommit(std::string_view s) {
    return (s.size() == 40 || s.size() == 64) && std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
// "git@host:path", as Git's own short way of writing ssh.
bool shortSsh(std::string_view s) {
    const usize at = s.find('@'), colon = s.find(':'), slash = s.find('/');
    return at != s.npos && at > 0 && colon != s.npos && at < colon && (slash == s.npos || colon < slash) && s.find('\\') == s.npos;
}

// A folder that goes when this does. In the project, so that what's in it can be renamed into place.
struct Workplace {
    fs::path path;
    explicit Workplace(const fs::path& project) {
        std::random_device random;
        path = project / "Library" / "Packages" / std::format("{:08x}{:08x}", random(), random());
        std::error_code ec;
        fs::create_directories(path, ec);
        if (ec) path.clear();
    }
    ~Workplace() {
        if (path.empty()) return;
        removeAll(path);
        std::error_code ec;
        fs::remove(path.parent_path(), ec); // when it's empty
    }
    Workplace(const Workplace&) = delete;
    Workplace& operator=(const Workplace&) = delete;

    // Git makes its files read-only, which on Windows also keeps them from being deleted.
    static bool removeAll(const fs::path& folder) {
        std::error_code ec;
        fs::remove_all(folder, ec);
        if (!ec) return true;
        std::error_code each;
        for (fs::recursive_directory_iterator it(folder, each), end; !each && it != end; it.increment(each)) {
            std::error_code one;
            if (!it->is_symlink(one)) fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, one);
        }
        ec.clear();
        fs::remove_all(folder, ec);
        return !ec;
    }
};

// A folder's files, without hidden ones and links. nullopt: it can't be read, or there are too many.
std::optional<std::vector<fs::path>> filesIn(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code each;
        const bool link = it->is_symlink(each), inside = it->is_directory(each);
        if (link || utf8(it->path().filename()).starts_with('.')) {
            if (inside) it.disable_recursion_pending();
            continue;
        }
        if (!inside && it->is_regular_file(each)) out.push_back(it->path().lexically_relative(folder));
        if (out.size() > kMostFiles) return std::nullopt;
    }
    if (ec) return std::nullopt;
    std::ranges::sort(out, {}, utf8);
    return out;
}

// The package in what was fetched: right there, or in its only folder, as in the .zip files that GitHub makes.
fs::path packageIn(const fs::path& folder) {
    std::error_code ec;
    if (fs::is_regular_file(folder / assets::kPackageFile, ec)) return folder;
    fs::path only;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code each;
        if (!it->is_directory(each) || !fs::is_regular_file(it->path() / assets::kPackageFile, each)) continue;
        if (!only.empty()) return {};
        only = it->path();
    }
    return only;
}

std::string lastLines(const std::string& said) {
    const std::string s = trimmed(said);
    return s.size() > 600 ? s.substr(s.size() - 600) : s;
}

// Gets one commit into `to`, and says which. The user's own Git, so that its keys and passwords work.
bool fetchGit(const PackageSource& source, const std::string& commit, const fs::path& to, std::string& got, std::string& error) {
    std::error_code ec;
    const fs::path files = fs::absolute(to / "files", ec), store = fs::absolute(to / "git", ec);
    fs::create_directories(files, ec);
    std::string said;
    const auto git = [&](std::vector<std::string> args) {
        std::vector<std::string> all{"git", "--git-dir=" + utf8(store), "--work-tree=" + utf8(files), "-c", "protocol.ext.allow=never", "-c", "core.symlinks=false",
                                     "-c", "core.autocrlf=false", "-c", "core.hooksPath=" + utf8(to / "none"), "-c", "advice.detachedHead=false"};
        all.insert(all.end(), args.begin(), args.end());
        said.clear();
        return platform::runProgram(all, &said);
    };
    const int started = git({"init", "--quiet"});
    if (started != 0) {
        error = started < 0 ? "Git isn't installed, or can't be found" : lastLines(said);
        return false;
    }
    const std::string wanted = !commit.empty() ? commit : source.revision.empty() ? "HEAD" : source.revision;
    const std::string address = source.where;
    if (git({"fetch", "--quiet", "--depth=1", "--no-tags", "--no-recurse-submodules", "--", address, wanted}) != 0) {
        error = std::format("{}: {}", address, lastLines(said));
        // Some servers only give a commit along with the branch or tag that has it.
        if (!isCommit(wanted) || git({"fetch", "--quiet", "--no-recurse-submodules", "--", address, "+refs/heads/*:refs/remotes/from/*", "+refs/tags/*:refs/tags/*"}) != 0 ||
            git({"cat-file", "-e", wanted + "^{commit}"}) != 0)
            return false;
        got = wanted;
    } else if (git({"rev-parse", "--verify", "--quiet", "FETCH_HEAD^{commit}"}) != 0) {
        error = std::format("{}: '{}' isn't a commit", address, wanted);
        return false;
    } else {
        got = trimmed(said);
    }
    if (!isCommit(got) || (!commit.empty() && got != commit)) {
        error = std::format("{}: another commit came than {}", address, wanted);
        return false;
    }
    if (git({"checkout", "--quiet", "--detach", got}) != 0) {
        error = std::format("{}: {}", address, lastLines(said));
        return false;
    }
    error.clear();
    return true;
}

} // namespace

std::string PackageSource::text() const {
    std::string out = where;
    if (!revision.empty() || !folder.empty()) out += "#" + revision;
    if (!folder.empty()) out += ":" + folder;
    return out;
}

std::optional<PackageSource> parsePackageSource(std::string_view given, const fs::path& relativeTo, std::string& error) {
    const std::string text = trimmed(given);
    const auto fail = [&](std::string why) {
        error = std::move(why);
        return std::nullopt;
    };
    if (text.empty()) return fail("a folder, a .zip or a Git address is needed");
    if (std::ranges::any_of(text, [](char c) { return static_cast<unsigned char>(c) < 32; })) return fail("it has characters that can't be typed");
    PackageSource s;
    const usize scheme = text.find("://");
    const bool isShort = scheme == text.npos && shortSsh(text);
    if (scheme != text.npos || isShort || text.find("::") != text.npos) {
        const std::string kind = scheme == text.npos ? "" : text.substr(0, scheme);
        if (!isShort && kind != "https" && kind != "ssh" && kind != "file")
            return fail(kind == "http" || kind == "git" ? std::format("'{}://' isn't encrypted: use https:// or ssh://", kind) : "a Git address starts with https://, ssh:// or git@");
        s.kind = PackageSource::Kind::Git;
        const usize hash = text.find('#');
        s.where = text.substr(0, hash);
        if (hash != text.npos) {
            s.revision = text.substr(hash + 1);
            if (const usize colon = s.revision.find(':'); colon != s.revision.npos) {
                s.folder = s.revision.substr(colon + 1);
                s.revision.resize(colon);
                if (!plainPath(s.folder)) return fail(std::format("'{}' can't be a folder in a repository", s.folder));
            }
            if (!s.revision.empty() && !plainPath(s.revision)) return fail(std::format("'{}' can't be a tag, a branch or a commit", s.revision));
        }
        if (s.where.find(' ') != s.where.npos || s.where.find("::") != s.where.npos || s.where.front() == '-') return fail("that isn't a Git address");
        if (kind == "https" && s.where.ends_with(".zip")) return fail("a .zip on the internet has to be downloaded first");
        if (!isShort && kind != "file") {
            const std::string_view host = std::string_view(s.where).substr(scheme + 3);
            const std::string_view login = host.substr(0, host.find('/'));
            const usize at = login.rfind('@');
            // It would be written into the lock file, which is shared.
            if (at != login.npos && (kind == "https" || login.substr(0, at).find(':') != login.npos)) return fail("leave the name and password out of the address: Git has its own place for them");
            const std::string_view name = at == login.npos ? login : login.substr(at + 1);
            if (name.empty() || name.front() == '-' || login.front() == '-') return fail("that isn't a Git address");
        }
        return s;
    }
    fs::path path = pathOf(text);
    std::error_code ec;
    if (path.is_relative()) path = relativeTo / path;
    path = fs::weakly_canonical(path, ec).lexically_normal();
    if (path.filename().empty()) path = path.parent_path();
    std::string ending = utf8(path.extension());
    std::ranges::transform(ending, ending.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    if (fs::is_directory(path, ec)) s.kind = PackageSource::Kind::Folder;
    else if (ending == ".zip") s.kind = PackageSource::Kind::Zip;
    else return fail(std::format("'{}' isn't a folder, a .zip or a Git address", text));
    s.where = utf8(path);
    return s;
}

std::optional<PackageLock> readPackageLock(const fs::path& project, std::string& error) {
    const fs::path file = project / "Packages" / kLockFile;
    std::error_code ec;
    if (!fs::exists(file, ec)) return PackageLock{};
    const auto text = readTextFile(file);
    const auto fail = [&](std::string why) {
        error = std::format("Packages/{}: {}", kLockFile, why);
        return std::nullopt;
    };
    if (!text) return fail("it can't be read");
    std::istringstream in(*text);
    std::string line;
    PackageLock lock;
    LockedPackage* entry = nullptr;
    bool first = true;
    for (int number = 1; std::getline(in, line); ++number) {
        line = trimmed(line);
        if (line.empty() || line[0] == '#') continue;
        if (first) {
            if (line != "ayana-packages 1") return fail("it isn't one, or it's from a newer Ayana");
            first = false;
        } else if (line.front() == '[' && line.back() == ']') {
            const std::string id = line.substr(1, line.size() - 2);
            if (!assets::validPackageId(id) || lock.contains(id)) return fail(std::format("line {}: '{}' isn't a package's id, or is there twice (after a merge?)", number, id));
            entry = &lock[id];
        } else if (const usize eq = line.find('='); eq != line.npos && entry) {
            const std::string key = trimmed(line.substr(0, eq)), value = trimmed(line.substr(eq + 1));
            if (key == "version") entry->version = value;
            else if (key == "from") entry->from = value;
            else if (key == "commit") entry->commit = value;
            else if (key == "contents") entry->contents = value;
        } else {
            return fail(std::format("line {} can't be read (after a merge?)", number));
        }
    }
    for (const auto& [id, e] : lock)
        if (!assets::validVersion(e.version) || e.from.empty() || e.contents.empty() || (!e.commit.empty() && !isCommit(e.commit))) return fail(std::format("[{}] isn't complete", id));
    return lock;
}

std::string packageLockText(const PackageLock& lock) {
    std::string out = "ayana-packages 1\n# The packages that were installed, and exactly which. Ayana writes this file: commit it, with the packages.\n";
    for (const auto& [id, e] : lock) {
        out += std::format("\n[{}]\nversion = {}\nfrom = {}\n", id, e.version, e.from);
        if (!e.commit.empty()) out += std::format("commit = {}\n", e.commit);
        out += std::format("contents = {}\n", e.contents);
    }
    return out;
}

bool writePackageLock(const fs::path& project, const PackageLock& lock, std::string& error) {
    const fs::path file = project / "Packages" / kLockFile;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path partial = file;
    partial += ".partial";
    {
        std::ofstream out(partial, std::ios::binary | std::ios::trunc);
        out << packageLockText(lock);
        out.close();
        if (!out) {
            error = "can't write " + file.string();
            fs::remove(partial, ec);
            return false;
        }
    }
    fs::rename(partial, file, ec);
    if (ec) error = std::format("can't write {}: {}", file.string(), ec.message());
    return !ec;
}

std::string packageContents(const fs::path& folder) {
    const auto files = filesIn(folder);
    if (!files) return {};
    std::string all;
    for (const fs::path& file : *files) {
        if (file.extension() == ".meta") continue;
        auto bytes = readFile(folder / file);
        if (!bytes) return {};
        // Git may have changed how a text's lines end since: that's no change.
        auto to = bytes->begin();
        for (auto at = bytes->begin(); at != bytes->end(); ++at)
            if (*at != '\r' || at + 1 == bytes->end() || *(at + 1) != '\n') *to++ = *at;
        bytes->erase(to, bytes->end());
        all += utf8(file) + '\n' + assets::contentHash(*bytes) + '\n';
    }
    return assets::contentHash({reinterpret_cast<const u8*>(all.data()), all.size()});
}

bool packageChanged(const fs::path& project, const std::string& id, const LockedPackage& locked) {
    return packageContents(project / "Packages" / id) != locked.contents;
}

std::vector<std::string> missingPackages(const fs::path& project, const PackageLock& lock) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& [id, e] : lock)
        if (!fs::is_regular_file(project / "Packages" / id / assets::kPackageFile, ec)) out.push_back(id);
    return out;
}

std::optional<FetchedPackage> fetchPackage(const PackageOptions& options, const PackageSource& given, const std::string& wantedId, const LockedPackage* exactly, std::string& error) {
    const auto fail = [&](std::string why) {
        error = std::move(why);
        return std::nullopt;
    };
    const auto step = [&](const std::string& what) {
        if (options.progress) options.progress(what);
    };
    PackageSource source = given;
    std::error_code ec;
    if (source.kind != PackageSource::Kind::Git && pathOf(source.where).is_absolute()) { // so that the project can be somewhere else on another computer
        const fs::path near = pathOf(source.where).lexically_relative(fs::weakly_canonical(options.project, ec));
        if (!near.empty()) source.where = utf8(near);
    }
    if (!fs::is_regular_file(options.project / "project.ayana", ec)) return fail("no project at " + options.project.string());
    const std::optional<PackageLock> lock = readPackageLock(options.project, error);
    if (!lock) return std::nullopt;
    const auto work = std::make_shared<Workplace>(options.project);
    if (work->path.empty()) return fail("can't write in " + (options.project / "Library").string());

    FetchedPackage out;
    LockedPackage& entry = out.entry;
    entry.from = source.text();
    fs::path from;
    step("Getting " + entry.from);
    if (source.kind == PackageSource::Kind::Git) {
        if (!fetchGit(source, exactly ? exactly->commit : std::string(), work->path / "fetched", entry.commit, error)) return std::nullopt;
        const fs::path all = work->path / "fetched" / "files";
        from = source.folder.empty() ? packageIn(all) : all / pathOf(source.folder);
    } else {
        fs::path where = pathOf(source.where);
        if (where.is_relative()) where = options.project / where;
        if (source.kind == PackageSource::Kind::Zip) {
            if (!readZip(where, work->path / "fetched", error)) return std::nullopt;
            where = work->path / "fetched";
        } else if (!fs::is_directory(where, ec)) {
            return fail("there's no folder " + where.string());
        }
        from = packageIn(where);
    }
    if (from.empty()) return fail(std::format("{}: there's no {} in it, or in one folder of it", entry.from, assets::kPackageFile));
    std::optional<assets::Package> package = assets::readPackage(from, error);
    if (!package) return fail(std::format("{}: {}", entry.from, error));
    const std::string id = package->id;
    if (!wantedId.empty() && id != wantedId) return fail(std::format("{} is the package {} now, not {}", entry.from, id, wantedId));
    if (!package->engine.empty() && assets::compareVersions(versionString(), package->engine) < 0)
        return fail(std::format("{} {} needs Ayana {} or later; this is {}", package->name, package->version, package->engine, versionString()));
    entry.version = package->version;

    // What's there now.
    const fs::path place = options.project / "Packages" / id;
    const bool there = fs::exists(fs::symlink_status(place, ec));
    if (there) {
        const auto known = lock->find(id);
        if (known == lock->end()) out.loses = std::format("Packages/{} is the project's own: nothing says it was installed", id);
        else if (packageChanged(options.project, id, known->second)) out.loses = std::format("Packages/{} was changed since it was installed, and that would be lost", id);
        std::string none;
        if (const auto old = assets::readPackage(place, none)) out.before = old->version;
    }

    step(std::format("Copying {} {}", package->name, package->version));
    const auto files = filesIn(from);
    if (!files) return fail(entry.from + ": its files can't be read, or are too many");
    const fs::path made = work->path / "new";
    for (const fs::path& file : *files) {
        fs::create_directories((made / file).parent_path(), ec);
        if (!fs::copy_file(from / file, made / file, fs::copy_options::none, ec)) return fail(std::format("can't copy {}: {}", utf8(file), ec.message()));
        fs::permissions(made / file, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::add, ec);
    }
    entry.contents = packageContents(made);
    if (entry.contents.empty()) return fail("can't read what was copied");
    if (exactly && entry.contents != exactly->contents) return fail(std::format("{}: its files aren't the ones that {} {} was installed with", entry.from, id, exactly->version));
    // A .meta says which file a scene means: those that the editor made stay, unless the package brings its own.
    if (there)
        for (const fs::path& file : filesIn(place).value_or(std::vector<fs::path>{})) {
            if (file.extension() != ".meta" || fs::exists(made / file, ec)) continue;
            fs::path subject = made / file;
            if (fs::exists(subject.replace_extension(), ec)) fs::copy_file(place / file, made / file, ec);
        }
    out.package = std::move(*package);
    out.package.root = place;
    out.files = made;
    out.place = work;
    error.clear();
    return out;
}

namespace {
PackageResult put(const PackageOptions& options, const PackageSource& source, const std::string& id, const LockedPackage* exactly) {
    PackageResult result;
    const auto fail = [&](std::string why) {
        result.error = std::move(why);
        return result;
    };
    std::string error;
    const auto fetched = fetchPackage(options, source, id, exactly, error);
    if (!fetched) return fail(error);
    if (!fetched->loses.empty() && !options.force) return fail(fetched->loses);
    auto lock = readPackageLock(options.project, error);
    if (!lock) return fail(error);
    const fs::path &place = fetched->package.root, old = fetched->files.parent_path() / "old";
    const std::string& name = fetched->package.id;
    std::error_code ec;
    const bool there = fs::exists(fs::symlink_status(place, ec));
    fs::create_directories(place.parent_path(), ec);
    if (there) fs::rename(place, old, ec);
    if (ec) return fail(std::format("can't move Packages/{} away: {}", name, ec.message()));
    fs::rename(fetched->files, place, ec);
    if (!ec) (*lock)[name] = fetched->entry;
    if (ec || !writePackageLock(options.project, *lock, error)) {
        const std::string why = ec ? ec.message() : error;
        std::error_code back;
        if (!ec) fs::rename(place, fetched->files, back);
        if (there) fs::rename(old, place, back);
        return fail(std::format("can't put Packages/{} in place: {}", name, why));
    }
    result.package = fetched->package;
    result.before = fetched->before;
    result.problems = assets::unmetNeeds(assets::installedPackages(options.project / "Packages"), versionString());
    result.ok = true;
    return result;
}
} // namespace

std::vector<std::string> packageVersions(const PackageSource& source, std::string& error) {
    std::vector<std::string> out;
    if (source.kind != PackageSource::Kind::Git) return out;
    std::string said;
    const int code = platform::runProgram({"git", "-c", "protocol.ext.allow=never", "ls-remote", "--quiet", "--tags", "--refs", "--", source.where}, &said);
    if (code != 0) {
        error = code < 0 ? "Git isn't installed, or can't be found" : std::format("{}: {}", source.where, lastLines(said));
        return out;
    }
    const auto number = [](std::string_view tag) { return tag.starts_with('v') ? tag.substr(1) : tag; };
    std::istringstream in(said);
    constexpr std::string_view kTags = "\trefs/tags/";
    for (std::string line; std::getline(in, line);)
        if (const usize at = line.find(kTags); at != line.npos)
            if (std::string tag = trimmed(line.substr(at + kTags.size())); assets::validVersion(number(tag))) out.push_back(std::move(tag));
    std::ranges::sort(out, [&](const std::string& a, const std::string& b) { return assets::compareVersions(number(a), number(b)) > 0; });
    return out;
}

PackageHolds packageHolds(const fs::path& folder) {
    struct Kind {
        const char* name;
        std::vector<std::string_view> endings;
        bool unlimited = false;
    };
    static const std::vector<Kind> kKinds = {
        {"Programs", {".dll", ".dylib", ".so", ".exe", ".sh", ".bat", ".cmd", ".ps1", ".py", ".csproj", ".targets", ".props"}, true},
        {"C++ files", {".cpp", ".cc", ".h", ".hpp", ".c", ".mm", ".cmake"}, true},
        {"C# scripts", {".cs"}, true},
        {"Lua scripts", {".lua", ".luau"}},
        {"Scenes", {".scene"}},
        {"Prefabs", {".prefab"}},
        {"Screens", {".ui"}},
        {"Models", {".glb", ".gltf"}},
        {"Pictures", {".png", ".jpg", ".jpeg", ".tga", ".bmp", ".hdr", ".aseprite", ".ase"}},
        {"Sounds", {".wav", ".ogg", ".mp3", ".flac"}},
        {"Materials and shaders", {".material", ".shader", ".slang", ".shadergraph"}},
        {"Fonts", {".ttf", ".otf"}},
    };
    std::vector<usize> counts(kKinds.size());
    PackageHolds out;
    usize others = 0;
    for (const fs::path& file : filesIn(folder).value_or(std::vector<fs::path>{})) {
        std::string ending = utf8(file.extension());
        std::ranges::transform(ending, ending.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (ending == ".meta" || file == fs::path(assets::kPackageFile)) continue;
        std::error_code ec;
        if (const auto size = fs::file_size(folder / file, ec); !ec) out.bytes += size;
        ++out.files;
        out.extendsEditor |= (ending == ".lua" || ending == ".luau") && file.parent_path() == fs::path("Editor");
        const auto it = std::ranges::find_if(kKinds, [&](const Kind& k) { return std::ranges::find(k.endings, ending) != k.endings.end(); });
        if (it == kKinds.end() && utf8(file.filename()) != "CMakeLists.txt") {
            ++others;
            continue;
        }
        const usize i = it == kKinds.end() ? 1 : static_cast<usize>(it - kKinds.begin()); // CMakeLists.txt: C++
        ++counts[i];
        out.unlimitedCode |= kKinds[i].unlimited;
    }
    for (usize i = 0; i < counts.size(); ++i)
        if (counts[i]) out.kinds.emplace_back(kKinds[i].name, counts[i]);
    if (others) out.kinds.emplace_back("Other files", others);
    return out;
}

PackageResult installPackage(const PackageOptions& options, const PackageSource& source) { return put(options, source, {}, nullptr); }

std::optional<PackageSource> lockedSource(const PackageOptions& options, const PackageLock& lock, const std::string& id, const std::string& revision, std::string& error) {
    const auto it = lock.find(id);
    if (it == lock.end()) {
        error = std::format("{} wasn't installed from anywhere", id);
        return std::nullopt;
    }
    auto source = parsePackageSource(it->second.from, options.project, error); // as untrusted as the project it came with
    if (!source) return std::nullopt;
    if (source->kind != PackageSource::Kind::Git) source->where = it->second.from;
    if (revision.empty()) return source;
    if (source->kind != PackageSource::Kind::Git) error = std::format("{} isn't from Git, so there's no '{}' of it", id, revision);
    else if (!plainPath(revision)) error = std::format("'{}' can't be a tag, a branch or a commit", revision);
    else {
        source->revision = revision;
        return source;
    }
    return std::nullopt;
}

PackageResult updatePackage(const PackageOptions& options, const std::string& id, const std::string& revision) {
    PackageResult result;
    if (const auto lock = readPackageLock(options.project, result.error))
        if (const auto source = lockedSource(options, *lock, id, revision, result.error)) return put(options, *source, id, nullptr);
    return result;
}

std::vector<PackageResult> restorePackages(const PackageOptions& options) {
    std::string error;
    const auto lock = readPackageLock(options.project, error);
    std::vector<PackageResult> out;
    if (!lock) {
        out.emplace_back().error = error;
        return out;
    }
    for (const std::string& id : missingPackages(options.project, *lock)) {
        const LockedPackage& e = lock->at(id);
        if (const auto source = lockedSource(options, *lock, id, {}, error)) out.push_back(put(options, *source, id, &e));
        else out.emplace_back().error = std::format("{}: {}", id, error);
    }
    return out;
}

bool removePackage(const PackageOptions& options, const std::string& id, std::string& error, const std::function<bool(const fs::path&)>& discard) {
    auto lock = readPackageLock(options.project, error);
    if (!lock) return false;
    const fs::path place = options.project / "Packages" / id;
    std::error_code ec;
    const bool there = assets::validPackageId(id) && fs::exists(fs::symlink_status(place, ec));
    const auto it = lock->find(id);
    if (!there && it == lock->end()) return error = std::format("there's no package {}", id), false;
    if (there && !options.force) {
        if (it == lock->end()) return error = std::format("Packages/{} is the project's own: nothing says where to get it again", id), false;
        if (packageChanged(options.project, id, it->second)) return error = std::format("Packages/{} was changed since it was installed, and that would be lost", id), false;
    }
    if (there && !(discard ? discard(place) : Workplace::removeAll(place))) return error = std::format("can't remove Packages/{}", id), false;
    if (it == lock->end()) return true;
    lock->erase(it);
    return writePackageLock(options.project, *lock, error);
}

} // namespace ayana::packaging
