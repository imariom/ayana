// Loading textures and models in the background (D-206), with a real device.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/core/Files.h>
#include <ayana/core/JobSystem.h>
#include <ayana/render/Atlas.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/AssetPreloader.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>

using namespace ayana;
namespace fs = std::filesystem;

namespace {

const fs::path kSandbox = fs::path(AYANA_SOURCE_DIR) / "samples/Sandbox/Assets";

// A project folder with one texture in several copies, and everything that loads it.
struct Rig {
    fs::path dir = fs::temp_directory_path() / ("ayana-preload-" + std::to_string(std::random_device{}()));
    std::unique_ptr<rhi::Device> device;
    assets::AssetDatabase db;
    JobSystem jobs{3};
    render::TextureCache textures;
    render::ModelCache models;
    scene::AssetPreloader preloader;

    explicit Rig(int copies) {
        fs::create_directories(dir);
        for (int i = 0; i < copies; ++i)
            fs::copy_file(kSandbox / "Textures/tileset.png", dir / ("t" + std::to_string(i) + ".png"));
        if (const rhi::BackendInfo* backend = rhi::findBackend()) device = rhi::createDevice(*backend);
    }
    void open() {
        REQUIRE(device);
        REQUIRE(db.open(dir));
        db.setCacheFolder(dir / "cache");
        textures.init(*device, db);
        models.init(*device, db);
        preloader.init(db, jobs, &textures, &models);
    }
    void write(const std::string& name, const std::string& text) { std::ofstream(dir / name, std::ios::binary) << text; }
    // Frames until `path` is ready. False after 20 seconds.
    bool finish(const std::string& path) {
        for (int i = 0; i < 20000 && preloader.progress(path) < 1.0f; ++i) {
            preloader.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return preloader.progress(path) >= 1.0f;
    }
    ~Rig() {
        if (device) device->waitIdle();
        models.shutdown();
        textures.shutdown();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;
};

} // namespace

TEST_CASE("preload: a scene's textures, its prefabs' and its animators' load in the background") {
    Rig rig(4);
    scene::registerReflection();
    const auto sprite = [](const std::string& texture) {
        scene::Scene s;
        scene::SpriteRenderer r;
        r.texture = texture;
        s.set(s.create("Thing"), r);
        return s;
    };
    rig.write("walk.anim", "texture = t2.png\ncolumns = 1\nrows = 1\nframes = 0\n");
    rig.write("hero.animator", "state = Walk 1 walk.anim\nstart = Walk\n");
    scene::Scene s = sprite("t0.png");
    scene::SpriteRenderer second;
    second.texture = "t1.png";
    s.set(s.create("Other"), second);
    scene::Animator2D animator;
    animator.animator = "hero.animator";
    s.set(s.create("Hero"), animator);
    std::string error;
    REQUIRE_MESSAGE(scene::saveSceneFile(s, rig.dir / "level.scene", &error), error);
    rig.open();
    CHECK(scene::assetReferences(s) == std::vector<std::string>{"hero.animator", "t0.png", "t1.png"});

    CHECK(rig.preloader.progress("level.scene") == 0.0f);
    REQUIRE_MESSAGE(rig.preloader.start("level.scene", error), error);
    CHECK(rig.textures.loading("t0.png"));
    CHECK(rig.textures.loading("t2.png")); // through the animator and its clip
    CHECK_FALSE(rig.textures.loading("t3.png")); // nothing names it
    REQUIRE(rig.finish("level.scene"));
    CHECK_FALSE(rig.textures.loading("t0.png"));
    const render::CachedTexture* t = rig.textures.get("t0.png");
    REQUIRE(t);
    CHECK(t->texture);
    CHECK_FALSE(t->failed);
    CHECK_FALSE(t->preview); // the editor's only

    CHECK_FALSE(rig.preloader.start("nothing.scene", error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("preload: using an asset before it's ready waits for it") {
    Rig rig(6);
    rig.open();
    std::string error;
    for (int i = 0; i < 6; ++i) REQUIRE(rig.preloader.start("t" + std::to_string(i) + ".png", error));
    const render::CachedTexture* t = rig.textures.get("t5.png");
    REQUIRE(t);
    CHECK(t->texture);
    CHECK(rig.preloader.progress("t5.png") == 1.0f);
    // The rest are dropped safely by shutdown.
}

TEST_CASE("preload: a file that changes or can't be read while it loads") {
    Rig rig(1);
    rig.write("broken.png", "not a picture");
    rig.open();
    std::string error;
    REQUIRE(rig.preloader.start("broken.png", error));
    REQUIRE(rig.finish("broken.png")); // a failure is an end too
    const render::CachedTexture* broken = rig.textures.get("broken.png");
    CHECK((!broken || broken->failed));

    REQUIRE(rig.preloader.start("t0.png", error));
    fs::copy_file(kSandbox / "Textures/coin.png", rig.dir / "t0.png", fs::copy_options::overwrite_existing);
    rig.textures.onAssetsChanged(rig.db.refresh());
    const render::CachedTexture* t = rig.textures.get("t0.png");
    REQUIRE(t);
    render::TextureCache fresh;
    fresh.init(*rig.device, rig.db);
    CHECK(t->width == fresh.get("t0.png")->width); // the new file's
    fresh.shutdown();
}

TEST_CASE("preload: a game uses the small textures packed when it was built (D-274)") {
    Rig rig(0);
    fs::create_directories(rig.dir / "Sprites");
    fs::create_directories(rig.dir / "Alone");
    for (const char* name : {"coin.png", "slime.png", "player.png"}) fs::copy_file(kSandbox / "Textures" / name, rig.dir / "Sprites" / name);
    fs::copy_file(kSandbox / "Textures/sky.png", rig.dir / "Alone/sky.png"); // alone in its folder: not packed
    REQUIRE(rig.db.open(rig.dir));
    std::vector<std::string> written;
    std::string error;
    const fs::path imported = rig.dir / "imported";
    REQUIRE_MESSAGE(render::buildAtlases(rig.db, rig.dir / "cache", imported, written, error), error);
    CHECK(written == std::vector<std::string>{"Atlases/0.png", "Atlases/atlases.txt"});
    const auto index = render::parseBuiltAtlasIndex(readTextFile(imported / render::kBuiltAtlasIndex).value_or(""));
    REQUIRE(index);
    CHECK(index->entries.size() == 3);
    CHECK_FALSE(index->entries.contains("Alone/sky.png"));
    std::vector<std::string> again; // the same project packs the same way
    const fs::path second = rig.dir / "imported2";
    REQUIRE(render::buildAtlases(rig.db, rig.dir / "cache", second, again, error));
    CHECK(readFile(imported / "Atlases/0.png") == readFile(second / "Atlases/0.png"));

    rig.db.setCacheFolder(imported); // as in a packaged game, where it's the pack's Imported/
    rig.textures.init(*rig.device, rig.db);
    rig.models.init(*rig.device, rig.db);
    rig.preloader.init(rig.db, rig.jobs, &rig.textures, &rig.models);
    CHECK(rig.textures.builtAtlas());
    REQUIRE(rig.preloader.start("Sprites/coin.png", error));
    REQUIRE(rig.finish("Sprites/coin.png"));
    const render::CachedTexture* coin = rig.textures.get("Sprites/coin.png");
    const render::CachedTexture* slime = rig.textures.get("Sprites/slime.png");
    const render::CachedTexture* sky = rig.textures.get("Alone/sky.png");
    REQUIRE((coin && slime && sky));
    CHECK_FALSE(coin->failed);
    CHECK(coin->texture == slime->texture); // one page from the start, no packing while running
    CHECK(sky->texture != coin->texture);
    CHECK((coin->width == 64 && coin->height == 16));
    const render::BuiltAtlas::Entry& e = index->entries.at("Sprites/coin.png");
    const auto page = assets::loadImage(imported / e.page);
    REQUIRE(page);
    CHECK(coin->region.x == doctest::Approx(static_cast<float>(e.x) / static_cast<float>(page->width)));
    CHECK(coin->region.w == doctest::Approx(static_cast<float>(e.y + e.height) / static_cast<float>(page->height)));
    // The page holds the coin's pixels where the region says.
    const auto file = assets::loadImage(rig.dir / "Sprites/coin.png");
    REQUIRE(file);
    usize wrong = 0;
    for (u32 y = 0; y < file->height; ++y)
        for (u32 x = 0; x < file->width; ++x)
            wrong += std::memcmp(file->rgba.data() + (usize{y} * file->width + x) * 4,
                                 page->rgba.data() + (usize{e.y + y} * page->width + e.x + x) * 4, 4) != 0;
    CHECK(wrong == 0);
    rig.textures.update();
    CHECK(coin->texture == rig.textures.get("Sprites/coin.png")->texture); // nothing packs it again
}
