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
    // A normal map (D-278): one key, gone again when it holds colors.
    TextureImport{.normalMap = true}.store(s);
    CHECK(TextureImport::from(s).normalMap);
    CHECK(s.size() == 3); // with the unknown key and the model's scale
    TextureImport{}.store(s);
    CHECK_FALSE(TextureImport::from(s).normalMap);
    CHECK(s.size() == 2);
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

namespace {
// A picture with a bit of everything: gradients, hard edges and grain.
assets::ImageData busy(u32 width, u32 height, bool normals) {
    assets::ImageData image{width, height, {}};
    u32 seed = 7;
    for (u32 y = 0; y < height; ++y)
        for (u32 x = 0; x < width; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const int grain = static_cast<int>(seed >> 28) - 8;
            const bool brick = (x / 16 + (y / 8) % 2) % 2 == 0;
            const auto c = [&](u32 v) { return static_cast<u8>(std::clamp(static_cast<int>(v) + grain, 0, 255)); };
            if (normals) {
                const float nx = std::sin(static_cast<float>(x) * 0.2f) * 0.5f, ny = std::cos(static_cast<float>(y) * 0.15f) * 0.5f;
                const auto n = [](float v) { return static_cast<u8>(std::lround(v * 127.5f + 127.5f)); };
                image.rgba.insert(image.rgba.end(), {n(nx), n(ny), n(std::sqrt(1.0f - nx * nx - ny * ny)), 255});
            } else {
                image.rgba.insert(image.rgba.end(), {c(brick ? 150 : 90), c(x * 200 / width), c(y * 200 / height), static_cast<u8>(brick ? 255 : 128)});
            }
        }
    return image;
}
// Decibels between two pictures, of their first `channels`. More is closer; 40 and up is hard to see.
double closeness(const std::vector<u8>& a, std::span<const u8> b, usize channels) {
    double sum = 0;
    for (usize i = 0; i < a.size(); i += 4)
        for (usize c = 0; c < channels; ++c) {
            const double d = static_cast<double>(a[i + c]) - static_cast<double>(b[i + c]);
            sum += d * d;
        }
    const double mean = sum / (static_cast<double>(a.size() / 4) * static_cast<double>(channels));
    return 10.0 * std::log10(255.0 * 255.0 / std::max(mean, 1e-9));
}
} // namespace

TEST_CASE("compression: a quarter of the memory, and close to the picture, closer at higher quality") {
    using enum assets::TextureUse;
    using assets::TextureQuality;
    for (const assets::TextureUse use : {Color, Data, Normal}) {
        CAPTURE(static_cast<int>(use));
        const assets::ImageData image = busy(128, 64, use == Normal);
        const std::vector<u8> chain = assets::mipChain(image, use == Color);
        double before = 0;
        for (const TextureQuality q : {TextureQuality::Fast, TextureQuality::Normal, TextureQuality::Best}) {
            const assets::PackedTexture t = assets::compressTexture(chain, 128, 64, use, q);
            CHECK((t.packing == (use == Normal ? assets::TexturePacking::Bc5 : assets::TexturePacking::Bc7)));
            CHECK(t.bytes.size() >= chain.size() / 4);
            CHECK(t.bytes.size() < chain.size() / 4 + 100); // the smallest levels take a whole block
            const double db = closeness(assets::decompressTexture(t.bytes, 128, 64, t.packing), chain, use == Normal ? 2 : 4);
            CHECK(db > (use == Normal ? 44.0 : 34.0));
            CHECK(db > before - 0.05);
            before = db;
        }
        const assets::PackedTexture plain = assets::compressTexture(chain, 128, 64, use, TextureQuality::Uncompressed);
        CHECK((plain.packing == assets::TexturePacking::Rgba8));
        CHECK(plain.bytes == chain);
    }
}

TEST_CASE("compression: sizes that aren't multiples of four, down to one pixel") {
    for (const auto& [w, h] : {std::pair{1u, 1u}, {2u, 7u}, {5u, 3u}, {33u, 18u}}) {
        const assets::ImageData image = busy(w, h, false);
        const assets::PackedTexture t = assets::compressTexture(assets::mipChain(image, true), w, h, assets::TextureUse::Color, assets::TextureQuality::Normal);
        usize blocks = 0;
        for (u32 x = w, y = h;; x = std::max(1u, x / 2), y = std::max(1u, y / 2)) {
            blocks += usize{(x + 3) / 4} * ((y + 3) / 4);
            if (x == 1 && y == 1) break;
        }
        CHECK(t.bytes.size() == blocks * 16);
        const std::vector<u8> shown = assets::decompressTexture(t.bytes, w, h, t.packing);
        REQUIRE(shown.size() == image.rgba.size());
        if (w > 16) CHECK(closeness(shown, image.rgba, 4) > 34.0); // a handful of pixels can be too different for one block
    }
    CHECK(assets::decompressTexture({}, 4, 4, assets::TexturePacking::Bc7).empty());
}

TEST_CASE("compression: it's set per texture and per model, and kept") {
    ImportSettings s;
    TextureImport{.quality = assets::TextureQuality::Best}.store(s);
    CHECK((s == ImportSettings{{"texture.compression", "best"}}));
    CHECK((TextureImport::from(s).quality == assets::TextureQuality::Best));
    CHECK((TextureImport::from({{"texture.compression", "unheard of"}}).quality == assets::TextureQuality::Normal));
    ModelImport{.textures = assets::TextureQuality::Uncompressed}.store(s);
    CHECK((ModelImport::from(s).textures == assets::TextureQuality::Uncompressed));

    const fs::path dir = fs::temp_directory_path() / "ayana_compression_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto tga = [&](const char* name, const assets::ImageData& image) { // uncompressed, 32 bits, from the top
        std::ofstream f(dir / name, std::ios::binary);
        const u8 head[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<u8>(image.width), static_cast<u8>(image.width >> 8), static_cast<u8>(image.height), static_cast<u8>(image.height >> 8), 32, 0x28};
        f.write(reinterpret_cast<const char*>(head), sizeof(head));
        for (usize i = 0; i < image.rgba.size(); i += 4)
            for (const usize c : {usize{2}, usize{1}, usize{0}, usize{3}}) f.put(static_cast<char>(image.rgba[i + c]));
    };
    tga("wall.tga", busy(256, 128, false));
    tga("palette.tga", busy(64, 64, false));
    const auto import = [&](const char* name, assets::TextureQuality q, bool blocks = true) {
        return *assets::importMaterialTexture(dir / name, {.quality = q}, assets::TextureUse::Color, blocks, dir / "cache");
    };
    const assets::PackedTexture made = import("wall.tga", assets::TextureQuality::Normal);
    CHECK((made.packing == assets::TexturePacking::Bc7));
    REQUIRE(fs::is_regular_file(dir / "cache" / made.kept));
    CHECK(import("wall.tga", assets::TextureQuality::Normal).bytes == made.bytes);
    CHECK(import("wall.tga", assets::TextureQuality::Best).kept != made.kept);
    CHECK((import("wall.tga", assets::TextureQuality::Uncompressed).packing == assets::TexturePacking::Rgba8));
    CHECK((import("wall.tga", assets::TextureQuality::Normal, false).packing == assets::TexturePacking::Rgba8)); // a device without blocks
    CHECK((import("palette.tga", assets::TextureQuality::Best).packing == assets::TexturePacking::Rgba8));       // too small to be worth it
    // The kept file alone is enough, as in a packaged game.
    fs::create_directories((dir / "shipped" / made.kept).parent_path());
    fs::copy_file(dir / "cache" / made.kept, dir / "shipped" / made.kept);
    CHECK(assets::importMaterialTexture(dir / "wall.tga", {}, assets::TextureUse::Color, true, dir / "shipped")->bytes == made.bytes);
    CHECK(std::distance(fs::recursive_directory_iterator(dir / "shipped"), fs::recursive_directory_iterator()) == 2);
    fs::remove_all(dir);
}

namespace {
// A ball with bumps. `faceted`: every face has its own corners, with its own normal.
assets::ModelMesh bumpyBall(u32 around, u32 up, bool faceted) {
    assets::ModelMesh m;
    const auto corner = [&](u32 i, u32 k) {
        const float a = math::kTwoPi * static_cast<float>(i % around) / static_cast<float>(around), b = math::kPi * static_cast<float>(k) / static_cast<float>(up);
        const float r = 1.0f + 0.03f * std::sin(a * 5.0f) * std::sin(b * 4.0f);
        const math::vec3 n{std::sin(b) * std::cos(a), std::cos(b), std::sin(b) * std::sin(a)};
        return assets::ModelVertex{.position = n * r, .normal = n, .uv = {}};
    };
    for (u32 k = 0; k < up; ++k)
        for (u32 i = 0; i < around; ++i) {
            const assets::ModelVertex c[4] = {corner(i, k), corner(i + 1, k), corner(i + 1, k + 1), corner(i, k + 1)};
            for (const auto& [x, y, z] : {std::array{0, 1, 2}, std::array{0, 2, 3}}) {
                assets::ModelVertex v[3] = {c[x], c[y], c[z]};
                const math::vec3 across = math::cross(v[1].position - v[0].position, v[2].position - v[0].position);
                if (math::length(across) < 1e-9f) continue;
                for (assets::ModelVertex& p : v) {
                    if (faceted) p.normal = math::normalize(across);
                    usize at = m.vertices.size();
                    if (!faceted)
                        for (at = 0; at < m.vertices.size() && !(m.vertices[at].position == p.position); ++at) {}
                    if (at == m.vertices.size()) m.vertices.push_back(p);
                    m.indices.push_back(static_cast<u32>(at));
                }
            }
        }
    return m;
}
} // namespace

TEST_CASE("detail levels: each is simpler than the last, and as close to the mesh as it says") {
    for (const bool faceted : {false, true}) {
        CAPTURE(faceted);
        assets::ModelMesh m = bumpyBall(48, 24, faceted);
        assets::makeLevels(m);
        REQUIRE(m.levels.size() >= 3);
        usize before = m.indices.size();
        float error = 0.0f;
        for (const assets::ModelLevel& l : m.levels) {
            CHECK(l.indices.size() % 3 == 0);
            CHECK(l.indices.size() <= before * 4 / 5);
            CHECK(l.error >= error);
            CHECK(*std::ranges::max_element(l.indices) < m.vertices.size());
            float off = 0.0f; // the middles of its faces are on its surface: how far is the ball's?
            for (usize i = 0; i < l.indices.size(); i += 3) {
                const math::vec3 p = (m.vertices[l.indices[i]].position + m.vertices[l.indices[i + 1]].position + m.vertices[l.indices[i + 2]].position) / 3.0f;
                const float r = math::length(p), a = std::atan2(p.z, p.x), b = std::acos(std::clamp(p.y / r, -1.0f, 1.0f));
                off = std::max(off, std::abs(r - (1.0f + 0.03f * std::sin(a * 5.0f) * std::sin(b * 4.0f))));
            }
            CHECK(off < l.error * 3.0f + 0.01f);
            before = l.indices.size();
            error = l.error;
        }
    }
}

TEST_CASE("detail levels: none for small meshes, nor where the picture would smear") {
    assets::ModelMesh small = bumpyBall(8, 4, false);
    assets::makeLevels(small);
    CHECK(small.levels.empty());
    assets::ModelMesh palette = bumpyBall(24, 12, true); // each face from somewhere else in the picture
    for (usize i = 0; i < palette.vertices.size(); ++i) palette.vertices[i].uv = {static_cast<float>(i / 3 % 8) / 8.0f, static_cast<float>(i / 24 % 8) / 8.0f};
    const usize faces = palette.indices.size();
    assets::makeLevels(palette);
    for (const assets::ModelLevel& l : palette.levels)
        for (usize i = 0; i < l.indices.size(); i += 3)
            CHECK(palette.vertices[l.indices[i]].uv == palette.vertices[l.indices[i + 1]].uv); // still one place for a face
    CHECK(palette.indices.size() == faces);
    ImportSettings s;
    ModelImport{.levels = false}.store(s);
    CHECK((s == ImportSettings{{"model.detail_levels", "off"}}));
    CHECK(!ModelImport::from(s).levels);
}
