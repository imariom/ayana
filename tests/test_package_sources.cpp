// Where a project's packages come from (TODO 7.2 b, D-405).
#include <ayana/packaging/Package.h>
#include <ayana/packaging/PackageSources.h>
#include <ayana/core/Files.h>
#include <ayana/platform/Platform.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <random>

using namespace ayana;
using namespace ayana::packaging;
namespace fs = std::filesystem;

namespace {
struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::weakly_canonical(fs::temp_directory_path()) / ("ayana-packages-" + std::to_string(rd()));
        fs::create_directories(path / "Game/Assets");
        write("Game/project.ayana", "name = Game\n");
    }
    ~TempDir() {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) { // Git's are read-only
            std::error_code one;
            fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, one);
        }
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    void write(const fs::path& file, std::string_view text) const {
        fs::create_directories((path / file).parent_path());
        std::ofstream(path / file, std::ios::binary) << text;
    }
    std::string read(const fs::path& file) const { return readTextFile(path / file).value_or("(none)"); }
    bool has(const fs::path& file) const { return fs::exists(path / file); }
    void talk(const fs::path& folder, std::string_view version) const {
        write(folder / "package.ayana", "id = studio.talk\nname = Talk\nversion = " + std::string(version) + "\n");
        write(folder / "Assets/talk.lua", "-- " + std::string(version) + "\n");
    }
    PackageOptions options(bool force = false) const { return {path / "Game", force, {}}; }
    PackageResult add(const std::string& source, bool force = false) const {
        PackageResult r;
        const auto s = parsePackageSource(source, path, r.error);
        return s ? installPackage(options(force), *s) : r;
    }
    PackageLock lock() const {
        std::string error;
        const auto l = readPackageLock(path / "Game", error);
        CHECK(error == "");
        return l.value_or(PackageLock{});
    }
    std::string git(std::vector<std::string> args) const {
        args.insert(args.begin(), {"git", "-C", (path / "repo").string(), "-c", "user.name=Test", "-c", "user.email=test@example.com", "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false"});
        std::string said;
        const int code = platform::runProgram(args, &said);
        CHECK_MESSAGE(code == 0, said);
        return said.substr(0, said.find('\n'));
    }
};
const fs::path kPlace = "Game/Packages/studio.talk";
} // namespace

TEST_CASE("a package's source, as it's written") {
    TempDir dir;
    fs::create_directories(dir.path / "a folder");
    std::string error;
    const auto parsed = [&](std::string_view text) { return parsePackageSource(text, dir.path, error); };
    const auto git = parsed("https://example.com/studio/talk.git#v1.2.0:packages/talk");
    REQUIRE(git);
    CHECK((git->kind == PackageSource::Kind::Git));
    CHECK(git->where == "https://example.com/studio/talk.git");
    CHECK(git->revision == "v1.2.0");
    CHECK(git->folder == "packages/talk");
    CHECK(git->text() == "https://example.com/studio/talk.git#v1.2.0:packages/talk");
    for (const std::string good : {"git@example.com:studio/talk.git#feature/one", "ssh://git@example.com:22/talk.git", "https://example.com/talk#:talk"}) {
        CAPTURE(good);
        const auto s = parsed(good);
        REQUIRE(s);
        CHECK((s->kind == PackageSource::Kind::Git));
        CHECK(s->text() == good);
    }
    CHECK((parsed("a folder")->kind == PackageSource::Kind::Folder));
    CHECK((parsed("talk.ZIP")->kind == PackageSource::Kind::Zip));
    for (const std::string bad : {"", "nothing here", "http://example.com/talk.git", "git://example.com/talk", "ext::sh -c anything", "ext::sh", "https://name:word@example.com/talk.git",
                            "https://token@example.com/talk.git", "ssh://-oProxyCommand=x/talk", "ssh://a:b@example.com/x", "https://example.com/talk.git#--upload-pack=x", "https://example.com/talk.git#a:../up",
                            "https://example.com/talk.git#a b", "https://example.com/talk.git#+a", "https://example.com/talk.zip", "https:///talk", "ftp://example.com/x"}) {
        CAPTURE(bad);
        error.clear();
        CHECK_FALSE(parsed(bad));
        CHECK(error != "");
    }
}

TEST_CASE("a package from a folder: installed, changed, updated, removed and restored") {
    TempDir dir;
    dir.talk("shared/talk", "1.0");
    dir.write("shared/talk/.git/config", "not copied");
    PackageResult r = dir.add("shared/talk");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(r.package.version == "1.0");
    CHECK(r.before == "");
    CHECK(dir.read(kPlace / "Assets/talk.lua") == "-- 1.0\n");
    CHECK_FALSE(dir.has(kPlace / ".git"));
    CHECK_FALSE(dir.has("Game/Library/Packages")); // nothing's left behind
    CHECK(dir.lock().at("studio.talk").from == "../shared/talk"); // not this computer's folders
    CHECK(dir.lock().at("studio.talk").commit == "");

    // What the editor writes beside a file isn't a change, and stays when it's updated: scenes refer to it.
    dir.write(kPlace / "Assets/talk.lua.meta", "ayana-meta 1\n");
    dir.write(kPlace / "Assets/gone.lua.meta", "ayana-meta 1\n");
    dir.write(kPlace / "Assets/talk.lua", "-- 1.0\r\n"); // Git on Windows
    CHECK_FALSE(packageChanged(dir.path / "Game", "studio.talk", dir.lock().at("studio.talk")));
    dir.talk("shared/talk", "1.1");
    r = updatePackage(dir.options(), "studio.talk");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(r.before == "1.0");
    CHECK(dir.read(kPlace / "Assets/talk.lua") == "-- 1.1\n");
    CHECK(dir.has(kPlace / "Assets/talk.lua.meta"));
    CHECK_FALSE(dir.has(kPlace / "Assets/gone.lua.meta"));

    // The user's own changes aren't lost by accident.
    dir.write(kPlace / "Assets/talk.lua", "-- mine\n");
    std::string error;
    CHECK_FALSE(updatePackage(dir.options(), "studio.talk").ok);
    CHECK_FALSE(removePackage(dir.options(), "studio.talk", error));
    CHECK(dir.read(kPlace / "Assets/talk.lua") == "-- mine\n");
    CHECK(updatePackage(dir.options(true), "studio.talk").ok);
    CHECK(dir.read(kPlace / "Assets/talk.lua") == "-- 1.1\n");

    // Missing: exactly the same comes back, or nothing does.
    fs::remove_all(dir.path / kPlace);
    CHECK((missingPackages(dir.path / "Game", dir.lock()) == std::vector<std::string>{"studio.talk"}));
    CHECK(packageGame({.project = dir.path / "Game"}).error.find("restore") != std::string::npos);
    dir.write("shared/talk/Assets/talk.lua", "-- another\n");
    auto restored = restorePackages(dir.options());
    REQUIRE(restored.size() == 1);
    CHECK_FALSE(restored[0].ok);
    CHECK_FALSE(dir.has(kPlace));
    dir.talk("shared/talk", "1.1");
    restored = restorePackages(dir.options());
    REQUIRE(restored.size() == 1);
    CHECK_MESSAGE(restored[0].ok, restored[0].error);
    CHECK(restorePackages(dir.options()).empty());

    CHECK_MESSAGE(removePackage(dir.options(), "studio.talk", error), error);
    CHECK_FALSE(dir.has(kPlace));
    CHECK(dir.lock().empty());
    CHECK_FALSE(removePackage(dir.options(), "../..", error));
    CHECK(dir.has("Game/project.ayana"));
}

TEST_CASE("a package can be looked at before it's in the project") {
    TempDir dir;
    dir.talk("shared/talk", "1.0");
    dir.write("shared/talk/Assets/Talker.CS", "");
    dir.write("shared/talk/README.md", "hello");
    std::string error;
    {
        const auto fetched = fetchPackage(dir.options(), *parsePackageSource("shared/talk", dir.path, error), {}, nullptr, error);
        REQUIRE_MESSAGE(fetched, error);
        CHECK_FALSE(dir.has("Game/Packages"));
        const PackageHolds holds = packageHolds(fetched->files);
        CHECK((holds.kinds == std::vector<std::pair<std::string, usize>>{{"C# scripts", 1}, {"Lua scripts", 1}, {"Other files", 1}}));
        CHECK(holds.files == 3);
        CHECK(holds.unlimitedCode);
        CHECK(fetched->loses == "");
    }
    CHECK_FALSE(dir.has("Game/Library/Packages")); // not wanted: gone
    dir.talk(kPlace, "0.1");
    const auto fetched = fetchPackage(dir.options(), *parsePackageSource("shared/talk", dir.path, error), {}, nullptr, error);
    REQUIRE(fetched);
    CHECK(fetched->loses != "");
    CHECK(fetched->before == "0.1");
}

TEST_CASE("what can't be installed changes nothing") {
    TempDir dir;
    dir.talk(kPlace, "0.1"); // the project's own work
    dir.talk("shared/talk", "1.0");
    CHECK_FALSE(dir.add("shared/talk").ok);
    CHECK(dir.read(kPlace / "Assets/talk.lua") == "-- 0.1\n");
    CHECK_FALSE(dir.has("Game/Packages/packages.lock"));
    dir.write("shared/late/package.ayana", "id = late\nversion = 1\nengine = 900.0\n");
    CHECK(dir.add("shared/late").error.find("needs Ayana 900.0") != std::string::npos);
    dir.write("shared/up/package.ayana", "id = ../up\nversion = 1\n");
    CHECK_FALSE(dir.add("shared/up").ok);
    CHECK_FALSE(dir.add("shared").ok); // several: which?
    fs::create_directories(dir.path / "empty");
    CHECK_FALSE(dir.add("empty").ok);
    // Missing something else isn't an error: it can be installed next.
    dir.write("shared/quest/package.ayana", "id = quest\nversion = 1\nneeds.studio.journal = 2.0\n");
    const PackageResult r = dir.add("shared/quest");
    CHECK_MESSAGE(r.ok, r.error);
    CHECK(r.problems.size() == 1);
    // A lock file with a merge's leftovers is left alone.
    dir.write("Game/Packages/packages.lock", "ayana-packages 1\n<<<<<<< HEAD\n[a]\n");
    CHECK_FALSE(dir.add("shared/quest", true).ok);
    CHECK(dir.read("Game/Packages/packages.lock").find("<<<<<<<") != std::string::npos);
}

TEST_CASE("a package from a .zip, and .zip files that aren't what they say") {
    TempDir dir;
    dir.talk("talk-1.0", "1.0");
    dir.write("talk-1.0/Assets/long.txt", std::string(100'000, 'a')); // compressed
    dir.write("talk-1.0/Assets/\xC3\xA9t\xC3\xA9.txt", "summer");
    std::string error;
    REQUIRE_MESSAGE(writeZip(dir.path / "talk-1.0", dir.path / "talk.zip", error), error);
    PackageResult r = dir.add("talk.zip");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(dir.read(kPlace / "Assets/long.txt") == std::string(100'000, 'a'));
    CHECK(dir.read(kPlace / fs::path(u8"Assets/\u00e9t\u00e9.txt")) == "summer");
    CHECK(dir.lock().at("studio.talk").from == "../talk.zip");

    const std::string whole = dir.read("talk.zip");
    int number = 0;
    const auto tried = [&](const std::string& bytes) {
        dir.write("bad.zip", bytes);
        const fs::path to = dir.path / ("out" + std::to_string(number++));
        fs::create_directories(to);
        return readZip(dir.path / "bad.zip", to, error);
    };
    CHECK(tried(whole));
    const auto renamed = [&](std::string_view from, std::string_view to) { // the same length
        std::string s = whole;
        REQUIRE(from.size() == to.size());
        for (usize at = 0; (at = s.find(from, at)) != s.npos; at += to.size()) s.replace(at, to.size(), to);
        return s;
    };
    for (const std::string name : {"../k-1.0/Assets/talk.lua", "/alk-1.0/Assets/talk.lua", "C:lk-1.0/Assets/talk.lua", "talk-1.0/Assets\\talk.lua", "talk-1.0/../../../tt.lua", "talk-1.0/Assets/talk.lu.",
                                   "talk-1.0/Assets/tal\xFF.lua", "talk-1.0/Assets/ta\xC0\xAF.lua", "talk-1.0/Assets/t\xED\xA0\x80.lua", "talk-1.0/Assets/talk.lu\xC3"}) {
        CAPTURE(name);
        CHECK_FALSE(tried(renamed("talk-1.0/Assets/talk.lua", name)));
    }
    CHECK_FALSE(dir.has("k-1.0"));
    CHECK_FALSE(tried(renamed("talk-1.0/Assets/talk.lua", "TALK-1.0/ASSETS/LONG.TXT"))); // twice, where case doesn't count
    CHECK_FALSE(tried(""));
    CHECK_FALSE(tried("PK"));
    // Cut short, and with each byte wrong in turn: refused or read, never a crash, and never outside its folder.
    for (usize size = 0; size < whole.size(); size += 7) CHECK_FALSE(tried(whole.substr(0, size)));
    std::mt19937 random(7);
    for (int i = 0; i < 1500; ++i) {
        std::string s = whole;
        s[random() % s.size()] = static_cast<char>(random());
        if (i % 3 == 0) s[random() % s.size()] = static_cast<char>(0xFF);
        dir.write("bad.zip", s);
        readZip(dir.path / "bad.zip", dir.path / "fuzz", error);
    }
    for (const auto& e : fs::directory_iterator(dir.path)) {
        const std::string name = e.path().filename().string();
        CHECK_MESSAGE((name.starts_with("out") || name == "fuzz" || name == "Game" || name == "talk-1.0" || name == "talk.zip" || name == "bad.zip"), name);
    }
}

TEST_CASE("a package from Git: a tag, a branch that moves on, a folder in it, and the very same commit again") {
    if (platform::runProgram({"git", "--version"}) != 0) {
        MESSAGE("no Git here: not tested");
        return;
    }
    TempDir dir;
    fs::create_directories(dir.path / "repo");
    dir.git({"init", "--quiet", "--initial-branch=main"});
    dir.talk("repo/packages/talk", "1.0");
    dir.git({"add", "-A"});
    dir.git({"commit", "--quiet", "-m", "one"});
    dir.git({"tag", "-a", "v1.0", "-m", "1.0"});
    const std::string one = dir.git({"rev-parse", "HEAD"});
    std::string url = (dir.path / "repo").generic_string();
    url = (url.starts_with('/') ? "file://" : "file:///") + url;

    PackageResult r = dir.add(url + "#v1.0:packages/talk");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(dir.lock().at("studio.talk").commit == one);
    CHECK_FALSE(dir.has(kPlace / ".git"));
    CHECK_FALSE(dir.add(url).ok); // it isn't at the top, nor in a folder there

    dir.talk("repo/packages/talk", "2.0");
    dir.git({"commit", "--quiet", "-am", "two"});
    const std::string two = dir.git({"rev-parse", "HEAD"});
    r = updatePackage(dir.options(), "studio.talk"); // a tag stays where it is
    CHECK(r.package.version == "1.0");
    r = updatePackage(dir.options(), "studio.talk", "main");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(r.before == "1.0");
    CHECK(r.package.version == "2.0");
    CHECK(dir.lock().at("studio.talk").commit == two);
    dir.git({"tag", "v0.9"});
    dir.git({"tag", "v0.10"});
    dir.git({"tag", "nightly"});
    std::string error;
    CHECK((packageVersions(*parsePackageSource(url, dir.path, error), error) == std::vector<std::string>{"v1.0", "v0.10", "v0.9"}));
    CHECK(error == "");
    CHECK(packageVersions(*parsePackageSource(url + "-gone", dir.path, error), error).empty());
    CHECK(error != "");
    CHECK_FALSE(updatePackage(dir.options(), "studio.talk", "no-such").ok);
    CHECK_FALSE(updatePackage(dir.options(), "studio.talk", "--all").ok);
    CHECK(dir.read(kPlace / "Assets/talk.lua") == "-- 2.0\n");

    // The branch moves on; what's restored is what was installed.
    dir.talk("repo/packages/talk", "3.0");
    dir.git({"commit", "--quiet", "-am", "three"});
    fs::remove_all(dir.path / kPlace);
    const auto restored = restorePackages(dir.options());
    REQUIRE(restored.size() == 1);
    REQUIRE_MESSAGE(restored[0].ok, restored[0].error);
    CHECK(restored[0].package.version == "2.0");
    CHECK(dir.lock().at("studio.talk").commit == two);
    CHECK_FALSE(dir.has("Game/Library/Packages"));
}
