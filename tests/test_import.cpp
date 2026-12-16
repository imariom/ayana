#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Import.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>

using namespace ayana;
using namespace ayana::assets;
namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("ayana-import-" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

const fs::path kSandbox = fs::path(AYANA_SOURCE_DIR) / "samples/Sandbox/Assets";

std::vector<fs::path> files(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file()) out.push_back(it->path());
    return out;
}

ImageData plain(u32 w, u32 h, u8 r, u8 g, u8 b, u8 a) {
    ImageData i{.width = w, .height = h, .rgba = {}};
    for (u32 n = 0; n < w * h; ++n) i.rgba.insert(i.rgba.end(), {r, g, b, a});
    return i;
}

} // namespace

TEST_CASE("import: hashes match MurmurHash3's reference values") {
    CHECK(contentHash({}) == "00000000000000000000000000000000");
    const std::string fox = "The quick brown fox jumps over the lazy dog";
    CHECK(contentHash({reinterpret_cast<const u8*>(fox.data()), fox.size()}) == "e34bbc7bbc071b6c7a433ca9c49a9347");
}

TEST_CASE("import: settings round-trip, defaults aren't written and unknown keys stay") {
    ImportSettings s{{"future.setting", "some value"}};
    TextureImport{}.store(s);
    CHECK(s.size() == 1);
    TextureImport{.smooth = true, .maxSize = 512}.store(s);
    CHECK(s.size() == 3);
    CHECK((TextureImport::from(s) == TextureImport{.smooth = true, .maxSize = 512}));
    TextureImport{}.store(s);
    CHECK((s == ImportSettings{{"future.setting", "some value"}}));
    ModelImport{.scale = 0.01f}.store(s);
    CHECK(ModelImport::from(s).scale == 0.01f);
    for (const char* bad : {"0", "-1", "nan", "abc", ""})
        CHECK(ModelImport::from({{"model.scale", bad}}).scale == 1.0f);
    CHECK(TextureImport::from({{"texture.max_size", "big"}}).maxSize == 0);
}

TEST_CASE("import: a texture's sprite frames round-trip in order, and broken ones are left out") {
    const TextureImport t{.frames = {{.x = 3, .y = 5, .width = 17, .height = 9, .pivot = {0.25f, 0.1f}, .name = "left foot"},
                                     {.width = 4, .height = 4, .pivot = {-0.5f, 1.5f}}}};
    ImportSettings s{{"texture.filter", "smooth"}, {"future.setting", "some value"}};
    t.store(s);
    CHECK((TextureImport::from(s) == t));
    CHECK(s.size() == 3); // the filter was set back to its default
    t.store(s);
    CHECK(s.size() == 3);
    TextureImport{}.store(s);
    CHECK((s == ImportSettings{{"future.setting", "some value"}}));
    const ImportSettings broken{{"texture.frame", "1 2 3"}, {"texture.frame", "0 0 0 4 0 0"}, {"texture.frame", "-1 0 4 4 0 0"},
                                {"texture.frame", "a b c d e f"}, {"texture.frame", "1 2 3 4 0 0"}};
    REQUIRE(TextureImport::from(broken).frames.size() == 1);
    CHECK(TextureImport::from(broken).frames[0].x == 1);
    // Collision shapes (D-213), by frame.
    const TextureImport shaped{.frames = {{.width = 8, .height = 8}, {.x = 8, .width = 8, .height = 8, .shape = {{0, 8}, {4.5f, 0}, {8, 8}}}}};
    ImportSettings kept;
    shaped.store(kept);
    CHECK((TextureImport::from(kept) == shaped));
    for (const char* bad : {"1 0 0 4 4", "1 0 0 4 4 8", "1 0 0 4 x 8 8", "2 0 0 4 4 8 0", "-1 0 0 4 4 8 0", ""}) {
        kept.back().second = bad;
        CHECK(TextureImport::from(kept).frames[1].shape.empty());
    }
}

TEST_CASE("import: shrinking keeps the shape, and transparent pixels don't darken edges") {
    CHECK(shrinkImage(plain(8, 4, 10, 20, 30, 255), 0).width == 8);
    CHECK(shrinkImage(plain(8, 4, 10, 20, 30, 255), 8).width == 8);
    const ImageData half = shrinkImage(plain(9, 3, 200, 100, 50, 255), 4);
    CHECK(half.width == 4);
    CHECK(half.height == 1);
    CHECK(std::abs(half.rgba[0] - 200) <= 1);
    CHECK(half.rgba[3] == 255);
    ImageData edge = plain(2, 1, 255, 0, 0, 255); // opaque red beside transparent black
    std::fill(edge.rgba.begin() + 4, edge.rgba.end(), u8{0});
    const ImageData one = shrinkImage(edge, 1);
    CHECK(one.rgba[0] == 255);
    CHECK(one.rgba[3] == 128);
}

TEST_CASE("import: a texture is made once, per content and settings, and a damaged result is made again") {
    const TempDir dir;
    const fs::path cache = dir.path / "Library" / "Cache", source = kSandbox / "Textures" / "tileset.png";
    const auto first = importTexture(source, {}, cache);
    REQUIRE(first);
    CHECK(files(cache).size() == 1);
    CHECK(fs::exists(dir.path / "Library" / ".gitignore"));
    const auto again = importTexture(source, {}, cache);
    REQUIRE(again);
    CHECK(again->image.rgba == first->image.rgba);
    CHECK(files(cache).size() == 1);

    const auto small = importTexture(source, {.maxSize = 16}, cache);
    REQUIRE(small);
    CHECK(std::max(small->image.width, small->image.height) == 16);
    CHECK(small->sourceWidth == first->sourceWidth);
    CHECK(files(cache).size() == 2);
    // The filter is how it's drawn, not how it's made.
    REQUIRE(importTexture(source, {.smooth = true}, cache));
    CHECK(files(cache).size() == 2);

    for (const fs::path& f : files(cache)) {
        fs::resize_file(f, fs::file_size(f) / 2);
    }
    const auto remade = importTexture(source, {}, cache);
    REQUIRE(remade);
    CHECK(remade->image.rgba == first->image.rgba);

    std::string error;
    CHECK_FALSE(importTexture(dir.path / "missing.png", {}, cache, &error));
    CHECK_FALSE(error.empty());
    CHECK(importTexture(source, {}, {})); // no cache folder: just imports
}

TEST_CASE("import: a kept result really is used") {
    const TempDir dir;
    const fs::path cache = dir.path / "Cache", source = kSandbox / "Textures" / "tileset.png";
    REQUIRE(importTexture(source, {}, cache));
    const auto kept = files(cache);
    REQUIRE(kept.size() == 1);
    fs::last_write_time(kept[0], fs::file_time_type::clock::now() - std::chrono::hours(48));
    const auto before = fs::last_write_time(kept[0]);
    REQUIRE(importTexture(source, {}, cache));
    CHECK(fs::last_write_time(kept[0]) > before); // reading it marks it used; making it again would too, but...
    std::ifstream in(kept[0], std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(in), {}).starts_with("AYIMPORT"));
}

TEST_CASE("import: models keep their geometry, scale, and follow the files a .gltf refers to") {
    const TempDir dir;
    const fs::path cache = dir.path / "Cache";
    for (const char* name : {"rock.glb", "tree.gltf"}) {
        const fs::path source = kSandbox / "Models" / name;
        const auto direct = loadModel(source);
        const auto made = importModel(source, {}, cache), kept = importModel(source, {}, cache);
        REQUIRE(direct);
        REQUIRE(made);
        REQUIRE(kept);
        REQUIRE(kept->meshes.size() == direct->meshes.size());
        CHECK(kept->triangleCount() == direct->triangleCount());
        CHECK(kept->materials.size() == direct->materials.size());
        for (usize i = 0; i < direct->meshes.size(); ++i) {
            CHECK(kept->meshes[i].indices == direct->meshes[i].indices);
            CHECK(kept->meshes[i].material == direct->meshes[i].material);
            CHECK(kept->meshes[i].vertices.back().position.y == direct->meshes[i].vertices.back().position.y);
        }
        const auto twice = importModel(source, {.scale = 2.0f}, cache);
        REQUIRE(twice);
        CHECK(twice->boundsMax.y == doctest::Approx(direct->boundsMax.y * 2.0f));
    }

    // One triangle, its positions in another file.
    const auto writeTriangle = [&](float top) {
        const float p[9] = {0, 0, 0, 1, 0, 0, 0, top, 0};
        std::ofstream(dir.path / "my tri.bin", std::ios::binary).write(reinterpret_cast<const char*>(p), sizeof(p));
    };
    writeTriangle(1.0f);
    std::ofstream(dir.path / "tri.gltf") << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
        "nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
        "buffers":[{"uri":"my%20tri.bin","byteLength":36}],"bufferViews":[{"buffer":0,"byteLength":36}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,9,0]}]})";
    std::string error;
    auto tri = importModel(dir.path / "tri.gltf", {}, cache, &error);
    REQUIRE_MESSAGE(tri, error);
    CHECK(tri->bufferFiles == std::vector<std::string>{"my tri.bin"});
    CHECK(tri->boundsMax.y == 1.0f);
    writeTriangle(5.0f); // the .gltf itself is the same
    tri = importModel(dir.path / "tri.gltf", {}, cache);
    REQUIRE(tri);
    CHECK(tri->boundsMax.y == 5.0f);
}

TEST_CASE("import: pruning removes what was used longest ago") {
    const TempDir dir;
    for (int i = 0; i < 4; ++i) {
        const fs::path f = dir.path / std::to_string(i);
        std::ofstream(f) << std::string(100, 'x');
        fs::last_write_time(f, fs::file_time_type::clock::now() - std::chrono::hours(10 - i));
    }
    CHECK(pruneImportCache(dir.path, 1000) == 0);
    CHECK(pruneImportCache(dir.path, 250) == 2);
    CHECK_FALSE(fs::exists(dir.path / "0"));
    CHECK(fs::exists(dir.path / "3"));
    CHECK(pruneImportCache(dir.path / "missing", 0) == 0);
}

TEST_CASE("import: the asset database reads settings, and changing them changes only that asset") {
    const TempDir dir;
    for (const char* name : {"a.png", "b.png"}) fs::copy_file(kSandbox / "Textures" / "tileset.png", dir.path / name);
    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    const Guid guid = db.guidOf("a.png");
    CHECK(db.find("a.png")->settings.empty());
    std::ofstream(dir.path / "a.png.meta", std::ios::binary) << metaText(guid, {{"texture.filter", "smooth"}});
    fs::last_write_time(dir.path / "a.png.meta", fs::file_time_type::clock::now() + std::chrono::seconds(2)); // past the clock's step
    const auto changes = db.refresh();
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].path == "a.png");
    CHECK((changes[0].kind == AssetChange::Kind::Modified));
    CHECK(TextureImport::from(db.find("a.png")->settings).smooth);
    CHECK(db.guidOf("a.png") == guid);
    CHECK(db.refresh().empty());
    // A copy made with its .meta gets an id of its own and keeps the settings.
    fs::copy_file(dir.path / "a.png", dir.path / "c.png");
    fs::copy_file(dir.path / "a.png.meta", dir.path / "c.png.meta");
    db.refresh();
    CHECK(db.guidOf("c.png") != guid);
    CHECK(TextureImport::from(db.find("c.png")->settings).smooth);
    AssetDatabase reopened;
    REQUIRE(reopened.open(dir.path));
    CHECK(reopened.guidOf("c.png") == db.guidOf("c.png"));
    CHECK(TextureImport::from(reopened.find("c.png")->settings).smooth);
}
