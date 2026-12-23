#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Files.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>

using namespace ayana;
namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path = fs::temp_directory_path() / ("ayana files " + std::to_string(std::random_device{}()));
    TempDir() { fs::create_directories(path); }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    fs::path write(const std::string& name, const std::string& text) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << text;
        return path / name;
    }
};

// "(none)" if it can't be read.
std::string text(const fs::path& path) { return readTextFile(path).value_or("(none)"); }

} // namespace

TEST_CASE("files: a mounted pack reads like a folder") {
    TempDir dir;
    const fs::path pack = dir.path / "game.pak";
    std::string error;
    REQUIRE_MESSAGE(writePack(pack, {{"b.txt", dir.write("b", "second")}, {"Sub/a.txt", dir.write("a", "first")},
                                     {"empty", dir.write("e", "")}}, error), error);
    CHECK_FALSE(inPack(pack / "b.txt"));
    REQUIRE_MESSAGE(mountPack(pack, error), error);
    CHECK(text(pack / "b.txt") == "second");
    CHECK(text(pack / "Sub" / ".." / "Sub" / "a.txt") == "first");
    CHECK(text(pack / "empty").empty());
    CHECK_FALSE(readFile(pack / "Sub").has_value());
    CHECK_FALSE(readFile(pack / "c.txt").has_value());
    CHECK_FALSE(inPack(dir.path / "game.pak2" / "b.txt"));
    for (const fs::path& file : {pack / "b.txt", dir.path / "b"}) { // a part of one
        const auto part = readFile(file, 2, 3);
        REQUIRE(part);
        CHECK(std::string(part->begin(), part->end()) == "con");
        CHECK(readFile(file, 6, 0));
        CHECK_FALSE(readFile(file, 4, 3));
        CHECK_FALSE(readFile(file, 7, 0));
    }
    CHECK(text(dir.path / "b") == "second"); // the disk still works
    CHECK_FALSE(readFile(dir.path).has_value());
    const auto files = packedFiles(pack / "Sub");
    REQUIRE(files);
    REQUIRE(files->size() == 1);
    CHECK(files->front().path == "a.txt");
    CHECK(files->front().size == 5);
}

TEST_CASE("files: damaged packs are refused") {
    TempDir dir;
    const fs::path pack = dir.path / "good.pak";
    std::string error;
    REQUIRE(writePack(pack, {{"a", dir.write("a", "contents")}, {"b", dir.write("b", "more")}}, error));
    const std::string good = *readTextFile(pack);
    CHECK_FALSE(mountPack(dir.path / "none.pak", error));
    CHECK_FALSE(mountPack(dir.write("text.pak", std::string(100, 'x')), error));
    for (usize n = 0; n < good.size(); ++n) CHECK_FALSE(mountPack(dir.write("short.pak", good.substr(0, n)), error));
    // Any one byte of the header or the list changed: refused, or still within the file.
    for (usize i = 0; i < good.size(); ++i) {
        std::string bad = good;
        bad[i] = static_cast<char>(0xFF);
        const std::string name = "bad" + std::to_string(i) + ".pak";
        if (!mountPack(dir.write(name, bad), error)) continue;
        const auto files = packedFiles(dir.path / name);
        REQUIRE(files);
        for (const PackedFile& f : *files) CHECK(f.size <= good.size());
    }
}

TEST_CASE("files: a project and its assets open from a pack") {
    TempDir dir;
    const fs::path pack = dir.path / "project.pak";
    const std::string guid = "0123456789abcdef0123456789abcdef";
    std::string error;
    REQUIRE(writePack(pack,
                      {{"project.ayana", dir.write("p", "name = Packed\nstart_scene = Scenes/Main.scene\n")},
                       {"Assets/Scenes/Main.scene", dir.write("s", "ayana-scene 2\n")},
                       {"Assets/Scenes/Main.scene.meta", dir.write("m", "ayana-meta 1\nguid " + guid + "\ntexture.filter smooth\n")}},
                      error));
    REQUIRE(mountPack(pack, error));
    const auto project = assets::openProject(pack);
    REQUIRE(project);
    CHECK(project->name == "Packed");
    assets::AssetDatabase db;
    REQUIRE(db.open(project->assetsDir()));
    const assets::AssetInfo* scene = db.find("Scenes/Main.scene");
    REQUIRE(scene);
    CHECK(scene->guid.toString() == guid);
    CHECK(scene->settings.size() == 1);
    CHECK((scene->type == assets::AssetType::Scene));
    REQUIRE(db.find("Scenes"));
    CHECK((db.find("Scenes")->type == assets::AssetType::Folder));
    CHECK_FALSE(db.find("Scenes/Main.scene.meta"));
    CHECK(text(db.absolutePath("Scenes/Main.scene")) == "ayana-scene 2\n");
    CHECK(db.refresh().empty());
}
