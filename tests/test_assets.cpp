#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/assets/Project.h>
#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>

using namespace ayana;
using namespace ayana::assets;
namespace fs = std::filesystem;

namespace {

// 2x2 RGBA PNG: red, green / blue, white at 50% alpha.
constexpr std::array<u8, 76> kTinyPng = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00, 0x13, 0x49,
    0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x0c, 0x81, 0x34, 0x08, 0x34, 0x00, 0x00, 0x49,
    0x49, 0x09, 0x78, 0x28, 0xa0, 0xdb, 0x77, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

// A fresh temporary directory, removed at the end of the test.
struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("ayana-test-" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

void writeFile(const fs::path& p, std::string_view content) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << content;
}

} // namespace

TEST_CASE("asset types come from extensions") {
    CHECK((typeFromExtension(".png") == AssetType::Texture));
    CHECK((typeFromExtension("PNG") == AssetType::Texture));
    CHECK((typeFromExtension("lua") == AssetType::Script));
    CHECK((typeFromExtension(".glb") == AssetType::Model));
    CHECK((typeFromExtension("ogg") == AssetType::Audio));
    CHECK((typeFromExtension("scene") == AssetType::Scene));
    CHECK((typeFromExtension("xyz") == AssetType::Unknown));
}

TEST_CASE("decodeImage reads a PNG as RGBA") {
    const auto img = decodeImage(kTinyPng);
    REQUIRE(img.has_value());
    CHECK(img->width == 2);
    CHECK(img->height == 2);
    REQUIRE(img->rgba.size() == 16);
    CHECK(img->rgba[0] == 255); // red
    CHECK(img->rgba[5] == 255); // green
    CHECK(img->rgba[10] == 255); // blue
    CHECK(img->rgba[15] == 128); // alpha of the white pixel
    CHECK_FALSE(decodeImage(std::span<const u8>(kTinyPng.data(), 10)).has_value());
}

TEST_CASE("upscaleNearest repeats pixels") {
    const auto img = decodeImage(kTinyPng);
    REQUIRE(img.has_value());
    const ImageData big = upscaleNearest(*img, 3);
    CHECK(big.width == 6);
    CHECK(big.height == 6);
    CHECK(big.rgba[(2 * 6 + 2) * 4 + 0] == 255); // still red inside the first block
    CHECK(big.rgba[(2 * 6 + 3) * 4 + 1] == 255); // green starts at x = 3
}

TEST_CASE("asset database scans, lists and detects changes") {
    TempDir dir;
    writeFile(dir.path / "Textures/a.png", "x");
    writeFile(dir.path / "Textures/b.png", "y");
    writeFile(dir.path / "Scripts/player.lua", "print('hi')");
    writeFile(dir.path / ".hidden/secret.txt", "no");
    writeFile(dir.path / "readme.txt", "doc");

    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    CHECK(db.find(".hidden/secret.txt") == nullptr);
    const AssetInfo* lua = db.find("Scripts/player.lua");
    REQUIRE(lua != nullptr);
    CHECK((lua->type == AssetType::Script));
    CHECK(lua->name == "player");
    CHECK(lua->extension == "lua");

    const auto root = db.children("");
    REQUIRE(root.size() == 3);
    CHECK(root[0]->path == "Scripts"); // folders first, sorted
    CHECK(root[1]->path == "Textures");
    CHECK(root[2]->path == "readme.txt");
    CHECK(db.children("Textures").size() == 2);

    const u64 v = db.version();
    CHECK(db.refresh().empty());
    CHECK(db.version() == v);

    // Modify, add, remove.
    writeFile(dir.path / "Textures/a.png", "changed content");
    fs::last_write_time(dir.path / "Textures/a.png", fs::file_time_type::clock::now() + std::chrono::seconds(5));
    writeFile(dir.path / "Textures/c.png", "new");
    fs::remove(dir.path / "Textures/b.png");
    const auto changes = db.refresh();
    REQUIRE(changes.size() == 3);
    CHECK(changes[0].path == "Textures/a.png");
    CHECK((changes[0].kind == AssetChange::Kind::Modified));
    CHECK(changes[1].path == "Textures/b.png");
    CHECK((changes[1].kind == AssetChange::Kind::Removed));
    CHECK(changes[2].path == "Textures/c.png");
    CHECK((changes[2].kind == AssetChange::Kind::Added));
    CHECK(db.version() == v + 1);
}

TEST_CASE("project file is parsed") {
    TempDir dir;
    writeFile(dir.path / "project.ayana", "# comment\nname = My Game\nstart_scene = Scenes/Main.scene\n");
    fs::create_directories(dir.path / "Assets");
    const auto project = openProject(dir.path);
    REQUIRE(project.has_value());
    CHECK(project->name == "My Game");
    CHECK(project->startScene == "Scenes/Main.scene");
    CHECK(fs::equivalent(project->assetsDir(), dir.path / "Assets"));

    TempDir empty;
    CHECK_FALSE(openProject(empty.path).has_value());
}
