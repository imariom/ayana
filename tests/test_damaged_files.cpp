// Polish phase 6: damaged and hand-edited scene files. Each sample scene is corrupted many times with a fixed
// seed (bytes flipped, ranges cut or repeated, stray brackets, numbers swapped for extremes). Loading must fail
// cleanly or give a scene that saves, loads again and runs a few frames without crashing.
#include "Damage.h"

#include <ayana/render/RenderWorld.h>
#include <ayana/scene/Prefab.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace ayana;
using ayana::testing::mutate;
using ayana::testing::mutateBytes;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE("damaged scene files load cleanly or not at all, and what loads runs") {
    scene::registerReflection();
    const std::string root = AYANA_SOURCE_DIR;
    const char* files[] = {"/samples/Sandbox/Assets/Scenes/Main.scene", "/samples/Sandbox/Assets/Scenes/Physics.scene",
                           "/samples/Sandbox/Assets/Scenes/Effects.scene", "/samples/Sandbox/Assets/Prefabs/Coin.prefab",
                           "/samples/PlatformerCS/Assets/Scenes/Main.scene"};
    const int perFile = std::getenv("AYANA_FUZZ_ROUNDS") ? std::atoi(std::getenv("AYANA_FUZZ_ROUNDS")) : 400;
    int loaded = 0, refused = 0;
    for (const char* rel : files) {
        const std::string original = slurp(root + rel);
        REQUIRE(!original.empty());
        std::mt19937 rng(1234);
        for (int round = 0; round < perFile; ++round) {
            const std::string text = mutate(original, rng, round % 2 == 1); // odd rounds: numbers only, so more of them load
            std::string error;
            std::vector<std::string> warnings;
            std::optional<scene::Scene> s = scene::readScene(text, &error, nullptr, &warnings);
            if (!s) {
                ++refused;
                CHECK_MESSAGE(!error.empty(), rel, " round ", round, ": refused without saying why");
                continue;
            }
            ++loaded;
            const std::string again = scene::writeScene(*s);
            std::optional<scene::Scene> back = scene::readScene(again, &error);
            CHECK_MESSAGE(back.has_value(), rel, " round ", round, ": what it saved doesn't load: ", error);
            render::RenderWorld world;
            for (int f = 0; f < 3; ++f) {
                s->update(1.0f / 60.0f, true);
                s->buildRenderWorld(world, nullptr);
            }
        }
    }
    MESSAGE("loaded ", loaded, ", refused ", refused);
}

// --- Binary files: images, fonts, models, sounds (polish 6.1) ---------------------------------------------------

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/assets/Model.h>
#include <ayana/assets/Project.h>
#include <ayana/audio/AudioEngine.h>
#include <ayana/render/Font.h>

#include <filesystem>

namespace {

std::vector<u8> bytesOf(const std::string& path) {
    const std::string s = slurp(path);
    return {s.begin(), s.end()};
}

int rounds(int normal) { return std::getenv("AYANA_FUZZ_ROUNDS") ? std::atoi(std::getenv("AYANA_FUZZ_ROUNDS")) : normal; }

std::filesystem::path scratch(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-damaged-" + std::string(name));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

void writeBytes(const std::filesystem::path& file, const std::vector<u8>& bytes) {
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

} // namespace

TEST_CASE("damaged images decode or are refused") {
    const std::string root = std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/";
    int decoded = 0;
    for (const char* rel : {"thumbnail.png", "Assets/Textures/slime.png", "Assets/Textures/clear.png"}) {
        const std::vector<u8> original = bytesOf(root + rel);
        REQUIRE(!original.empty());
        std::mt19937 rng(99);
        for (int round = 0; round < rounds(300); ++round) {
            const auto image = assets::decodeImage(mutateBytes(original, rng));
            if (!image) continue;
            ++decoded;
            CHECK(image->rgba.size() == static_cast<usize>(image->width) * static_cast<usize>(image->height) * 4);
        }
    }
    MESSAGE("decoded ", decoded);
}

TEST_CASE("damaged fonts load and draw, or are refused") {
    // Inter (TrueType outlines); AYANA_FUZZ_FONT adds another font for runs by hand (a CFF .otf, a .ttc).
    std::vector<std::string> files{std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Fonts/Inter-Regular.ttf"};
    if (const char* extra = std::getenv("AYANA_FUZZ_FONT")) files.emplace_back(extra);
    int loaded = 0;
    for (const std::string& file : files) {
    const std::vector<u8> original = bytesOf(file);
    REQUIRE(!original.empty());
    REQUIRE(render::Font::fromMemory(original)); // the undamaged font loads
    std::mt19937 rng(7);
    for (int round = 0; round < rounds(400); ++round) {
        const std::vector<u8> bytes = mutateBytes(original, rng);
        (void)render::describeFont(bytes);
        (void)render::extractFontFace(bytes, 0);
        const auto font = render::Font::fromMemory(bytes);
        if (!font) continue;
        ++loaded;
        (void)font->vmetrics(16.0f);
        u32 previous = 0;
        for (const char32_t c : U"Ag?é漢") {
            const u32 g = font->glyphIndex(c);
            (void)font->advance(g, 16.0f);
            (void)font->kerning(previous, g, 16.0f);
            const auto bitmap = font->rasterize(g, 24.0f);
            CHECK(bitmap.coverage.size() == static_cast<usize>(std::max(0, bitmap.width) * std::max(0, bitmap.height)));
            previous = g;
        }
        for (u32 g = 0; g < 64; ++g) (void)font->rasterize(g, 24.0f); // by index: fonts for other scripts too
    }
    }
    MESSAGE("loaded ", loaded);
}

TEST_CASE("damaged models load or are refused") {
    const std::string root = std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Models/";
    const auto dir = scratch("models");
    int loaded = 0;
    for (const char* rel : {"tree.gltf", "rock.glb"}) {
        const std::vector<u8> original = bytesOf(root + rel);
        REQUIRE(!original.empty());
        std::mt19937 rng(5);
        for (int round = 0; round < rounds(300); ++round) {
            const auto file = dir / rel;
            writeBytes(file, mutateBytes(original, rng));
            std::string error;
            if (assets::loadModel(file, &error)) ++loaded;
            else CHECK_MESSAGE(!error.empty(), rel, " round ", round, ": refused without saying why");
            error.clear();
            if (const auto parts = assets::loadModel(file, &error, assets::ModelForm::Parts))
                CHECK(scene::modelPrefab(*parts, rel, "Damaged").all().size() >= parts->nodes.size());
            if (!assets::loadModelImage(file, 0, &error)) CHECK(!error.empty()); // rock.glb has none
        }
    }
    MESSAGE("loaded ", loaded);
    std::filesystem::remove_all(dir);
}

TEST_CASE("damaged sounds play or are refused") {
    const std::string root = std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Audio/";
    const auto dir = scratch("audio");
    audio::AudioEngine engine;
    audio::AudioEngine::Options o;
    o.noDevice = true;
    REQUIRE(engine.init(o));
    engine.setAssetRoot(dir);
    std::vector<float> mix(2 * 4800);
    for (const char* rel : {"coin.wav", "jump.wav"}) {
        const std::vector<u8> original = bytesOf(root + rel);
        REQUIRE(!original.empty());
        std::mt19937 rng(11);
        for (int round = 0; round < rounds(200); ++round) {
            const std::string name = std::to_string(round) + "-" + rel; // a new name: no cached decode
            writeBytes(dir / name, mutateBytes(original, rng));
            engine.play(name);
            engine.readFrames(mix.data(), 4800);
            for (const float v : mix) REQUIRE(std::isfinite(v));
            engine.stopAll();
            engine.update();
        }
    }
    engine.shutdown();
    std::filesystem::remove_all(dir);
}

TEST_CASE("damaged project and .meta files open with defaults") {
    const std::string root = std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/";
    const std::string projectText = slurp(root + "project.ayana");
    const std::string metaText = slurp(root + "Assets/Textures/slime.png.meta");
    REQUIRE(!projectText.empty());
    REQUIRE(!metaText.empty());
    std::mt19937 rng(3);
    const auto dir = scratch("project");
    std::filesystem::create_directories(dir / "Assets/Textures");
    const std::vector<u8> png = bytesOf(root + "Assets/Textures/slime.png");
    for (int round = 0; round < rounds(200); ++round) {
        std::ofstream(dir / "project.ayana", std::ios::trunc) << mutate(projectText, rng, round % 2 == 1);
        writeBytes(dir / "Assets/Textures/slime.png", png);
        std::ofstream(dir / "Assets/Textures/slime.png.meta", std::ios::trunc) << mutate(metaText, rng, false);
        const auto project = assets::openProject(dir);
        REQUIRE(project.has_value());
        for (int a = 0; a < 16; ++a)
            for (int b = 0; b < 16; ++b) CHECK(project->layersCollide(a, b) == project->layersCollide(b, a));
        assets::AssetDatabase db;
        REQUIRE(db.open(dir / "Assets"));
        const assets::AssetInfo* info = db.find("Textures/slime.png");
        REQUIRE(info);
        CHECK(!info->guid.isNull()); // a damaged .meta gets a new Guid
    }
    std::filesystem::remove_all(dir);
}
