#include <ayana/assets/Mods.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/assets/Package.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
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
    CHECK((typeFromExtension(".cs") == AssetType::Script)); // C# (D-057)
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

TEST_CASE("a rewrite that keeps the write time and size is still a change (D-162)") {
    // A second write within the file system's clock tick (about 15.6 ms on Windows) keeps the write time: here it is
    // set back by hand, so the test doesn't depend on the tick.
    TempDir dir;
    const fs::path file = dir.path / "Prefabs/Crate.prefab";
    writeFile(file, "density 2");
    writeFile(dir.path / "old.txt", "settled");
    fs::last_write_time(dir.path / "old.txt", fs::file_time_type::clock::now() - std::chrono::hours(1));

    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    const auto time = fs::last_write_time(file);
    CHECK(db.find("Prefabs/Crate.prefab")->contentHash != 0); // just written: racy, so hashed
    CHECK(db.find("old.txt")->contentHash == 0);              // settled: its write time is enough
    CHECK(db.find("Prefabs/Crate.prefab")->revision == 0);

    writeFile(file, "density 5"); // same size
    fs::last_write_time(file, time);
    const auto changes = db.refresh();
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].path == "Prefabs/Crate.prefab");
    CHECK((changes[0].kind == AssetChange::Kind::Modified));
    CHECK(db.find("Prefabs/Crate.prefab")->revision == 1);

    // The same bytes again: no change, and the revision stays.
    writeFile(file, "density 5");
    fs::last_write_time(file, time);
    CHECK(db.refresh().empty());
    CHECK(db.find("Prefabs/Crate.prefab")->revision == 1);

    // Once the write time is older than the racy window, the file isn't hashed any more.
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(1));
    REQUIRE(db.refresh().size() == 1); // the time moved: a change
    CHECK(db.find("Prefabs/Crate.prefab")->contentHash == 0);
    CHECK(db.find("Prefabs/Crate.prefab")->revision == 2);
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
    CHECK(project->antiAlias); // unless it says otherwise, which it keeps
    auto changed = *project;
    changed.antiAlias = false;
    REQUIRE(saveProject(changed));
    CHECK_FALSE(openProject(dir.path)->antiAlias);

    TempDir empty;
    CHECK_FALSE(openProject(empty.path).has_value());
}

TEST_CASE("project input actions keep their order, kind and bindings (M3-G step 10)") {
    TempDir dir;
    writeFile(dir.path / "project.ayana", "name = G\naction.jump = button: space, pad_a\naction.steer = axis:  j/l ,pad_right_x\n"
                                          "action.empty = vector:\n");
    fs::create_directories(dir.path / "Assets");
    auto project = openProject(dir.path);
    REQUIRE(project.has_value());
    REQUIRE(project->inputActions.size() == 3);
    CHECK(project->inputActions[0] == InputActionSetting{"jump", "button", {"space", "pad_a"}});
    CHECK(project->inputActions[1] == InputActionSetting{"steer", "axis", {"j/l", "pad_right_x"}});
    CHECK(project->inputActions[2] == InputActionSetting{"empty", "vector", {}});
    REQUIRE(saveProject(*project));
    const auto again = openProject(dir.path);
    REQUIRE(again.has_value());
    CHECK(again->inputActions == project->inputActions);
}

TEST_CASE("project physics materials: friction, bounciness, density by name (M3-G step 15)") {
    TempDir dir;
    writeFile(dir.path / "project.ayana", "name = G\nmaterial.Ice = 0.02 0 1\nmaterial.Rubber = 0.9 2 1.5\nmaterial.Bad = x\n");
    fs::create_directories(dir.path / "Assets");
    auto project = openProject(dir.path);
    REQUIRE(project.has_value());
    REQUIRE(project->physicsMaterials.size() == 3);
    CHECK(project->physicsMaterials[0] == PhysicsMaterialSetting{"Ice", 0.02f, 0.0f, 1.0f});
    CHECK(project->physicsMaterials[1].bounciness == 1.0f); // clamped to 0 .. 1
    CHECK(project->physicsMaterials[2] == PhysicsMaterialSetting{"Bad"}); // not numbers: the defaults
    REQUIRE(saveProject(*project));
    CHECK(openProject(dir.path)->physicsMaterials == project->physicsMaterials);
}

TEST_CASE("project sorting layers: listed back to front, always with Default (D-214)") {
    TempDir dir;
    fs::create_directories(dir.path / "Assets");
    const auto open = [&](const char* text) {
        writeFile(dir.path / "project.ayana", text);
        auto project = openProject(dir.path);
        REQUIRE(project.has_value());
        return *project;
    };
    CHECK(open("name = G\n").sortingLayers == std::vector<SortingLayer>{{"Default"}});
    Project p = open("name = G\nsorting_layer.Back = order\nsorting_layer.Default = order\nsorting_layer.Actors = y\n"
                     "sorting_layer.Actors = order\n"); // named twice: the first counts
    CHECK(p.sortingLayers == std::vector<SortingLayer>{{"Back"}, {"Default"}, {"Actors", true}});
    REQUIRE(saveProject(p));
    CHECK(openProject(dir.path)->sortingLayers == p.sortingLayers);
    CHECK(open("name = G\nsorting_layer.Front = order\n").sortingLayers == std::vector<SortingLayer>{{"Default"}, {"Front"}});

    p = open("name = G\n"); // nothing to say: nothing written
    REQUIRE(saveProject(p));
    std::ifstream in(dir.path / "project.ayana");
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    CHECK(text.find("sorting_layer") == std::string::npos);
}

TEST_CASE("a project file with lines that aren't settings opens, and says so (polish 6.1)") {
    auto ring = std::make_shared<ayana::LogRingBuffer>(64);
    ayana::Logger::get().addSink(ring);
    TempDir dir;
    writeFile(dir.path / "project.ayana", "name = Kept\n{{{ garbage\nstart_scene Scenes/Main.scene\n");
    fs::create_directories(dir.path / "Assets");
    const auto project = openProject(dir.path);
    ayana::Logger::get().removeSink(ring.get());
    REQUIRE(project.has_value());
    CHECK(project->name == "Kept");
    CHECK(project->startScene.empty());
    std::vector<ayana::LogEntry> entries;
    ring->copySince(0, entries);
    const bool warned = std::ranges::any_of(entries, [](const ayana::LogEntry& e) {
        return e.message.find("2 lines that aren't 'key = value' (the first is line 2)") != std::string::npos;
    });
    CHECK(warned);
}

// --- .meta sidecars (D-034) ---------------------------------------------------------------

TEST_CASE("assets get a .meta Guid that survives reopening") {
    TempDir dir;
    writeFile(dir.path / "Textures/a.png", "x");
    writeFile(dir.path / "Scripts/b.lua", "y");
    writeFile(dir.path / "Scripts/Player.cs", "public class Player {}");
    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    const Guid a = db.guidOf("Textures/a.png");
    // Script assets are plain text with stable Guids in every language (M3-B readiness item g).
    const Guid cs = db.guidOf("Scripts/Player.cs");
    CHECK_FALSE(cs.isNull());
    CHECK((db.find("Scripts/Player.cs")->type == AssetType::Script));
    const Guid b = db.guidOf("Scripts/b.lua");
    CHECK_FALSE(a.isNull());
    CHECK_FALSE(b.isNull());
    CHECK(a != b);
    CHECK(fs::exists(dir.path / "Textures/a.png.meta"));
    CHECK(db.find("Textures/a.png.meta") == nullptr); // sidecars aren't listed
    CHECK(db.guidOf("Textures").isNull());            // folders have none
    REQUIRE(db.find(a) != nullptr);
    CHECK(db.find(a)->path == "Textures/a.png");

    AssetDatabase again;
    REQUIRE(again.open(dir.path));
    CHECK(again.guidOf("Textures/a.png") == a);
    CHECK(again.guidOf("Scripts/b.lua") == b);
    CHECK(again.guidOf("Scripts/Player.cs") == cs);
}

TEST_CASE("moving a file with its .meta keeps the Guid and reports a move") {
    TempDir dir;
    writeFile(dir.path / "Textures/a.png", "x");
    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    const Guid a = db.guidOf("Textures/a.png");
    fs::create_directories(dir.path / "Art");
    fs::rename(dir.path / "Textures/a.png", dir.path / "Art/hero.png");
    fs::rename(dir.path / "Textures/a.png.meta", dir.path / "Art/hero.png.meta");
    const std::vector<AssetChange> changes = db.refresh();
    const auto moved = std::find_if(changes.begin(), changes.end(),
                                    [](const AssetChange& c) { return c.kind == AssetChange::Kind::Moved; });
    REQUIRE(moved != changes.end());
    CHECK(moved->from == "Textures/a.png");
    CHECK(moved->path == "Art/hero.png");
    CHECK(std::none_of(changes.begin(), changes.end(),
                       [](const AssetChange& c) { return c.kind == AssetChange::Kind::Removed; }));
    CHECK(db.guidOf("Art/hero.png") == a);
    CHECK(db.find(a)->path == "Art/hero.png");
}

TEST_CASE("a copied .meta gets a new Guid; an orphaned .meta is removed") {
    TempDir dir;
    writeFile(dir.path / "a.png", "x");
    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    const Guid a = db.guidOf("a.png");
    fs::copy_file(dir.path / "a.png", dir.path / "b.png");
    fs::copy_file(dir.path / "a.png.meta", dir.path / "b.png.meta");
    db.refresh();
    CHECK(db.guidOf("a.png") == a); // the original keeps its identity
    CHECK_FALSE(db.guidOf("b.png").isNull());
    CHECK(db.guidOf("b.png") != a);

    fs::remove(dir.path / "a.png");
    db.refresh();
    CHECK_FALSE(fs::exists(dir.path / "a.png.meta"));
    CHECK(db.find(a) == nullptr);
}

TEST_CASE("a malformed .meta is replaced") {
    TempDir dir;
    writeFile(dir.path / "a.png", "x");
    writeFile(dir.path / "a.png.meta", "not a meta file");
    AssetDatabase db;
    REQUIRE(db.open(dir.path));
    CHECK_FALSE(db.guidOf("a.png").isNull());
    std::ifstream in(dir.path / "a.png.meta");
    std::string first;
    std::getline(in, first);
    CHECK(first == "ayana-meta 1");
}

// --- Projects and the Hub's recent list (D-038) ----------------------------------------------

TEST_CASE("projects: settings round trip, template copy, version compare") {
    TempDir dir;
    writeFile(dir.path / "Template/project.ayana", "name = Template\nstart_scene = Scenes/Main.scene\n");
    writeFile(dir.path / "Template/Assets/Scenes/Main.scene", "ayana-scene 2\n");
    writeFile(dir.path / "Template/.git/HEAD", "ref");
    CHECK(copyProjectFolder(dir.path / "Template", dir.path / "Game", "My Game", "0.1.0").empty());
    CHECK_FALSE(fs::exists(dir.path / "Game/.git"));
    const auto p = openProject(dir.path / "Game");
    REQUIRE(p);
    CHECK(p->name == "My Game");
    CHECK(p->startScene == "Scenes/Main.scene");
    CHECK(p->engineVersion == "0.1.0");
    // A second copy into the same (now non-empty) folder is refused.
    CHECK_FALSE(copyProjectFolder(dir.path / "Template", dir.path / "Game", "Again", "0.1.0").empty());

    Project q = *p;
    q.targets = {"macOS", "Linux"};
    REQUIRE(saveProject(q));
    const auto r = openProject(dir.path / "Game");
    REQUIRE(r);
    CHECK(r->targets == std::vector<std::string>{"macOS", "Linux"});

    // Gravity (D-132): the default isn't written; another value survives a save; nonsense falls back.
    CHECK(r->gravity == ayana::math::vec2{0.0f, -20.0f});
    {
        std::ifstream in(dir.path / "Game/project.ayana");
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        CHECK(text.find("gravity") == std::string::npos);
    }
    Project g = *r;
    g.gravity = {1.5f, -9.81f};
    REQUIRE(saveProject(g));
    CHECK(openProject(dir.path / "Game")->gravity == ayana::math::vec2{1.5f, -9.81f});
    writeFile(dir.path / "Odd/project.ayana", "name = Odd\ngravity = down\n");
    writeFile(dir.path / "Odd/Assets/.keep", "");
    CHECK(openProject(dir.path / "Odd")->gravity == ayana::math::vec2{0.0f, -20.0f});
    REQUIRE(saveProject(*r));

    // Collision layers (D-041): names and a symmetric matrix survive a save.
    Project l = *r;
    CHECK(l.layerNames[0] == "Default");
    CHECK(l.layersCollide(3, 5));
    l.layerNames[3] = "Player";
    l.layerNames[5] = "Pickups";
    l.setLayersCollide(3, 5, false);
    CHECK_FALSE(l.layersCollide(5, 3));
    REQUIRE(saveProject(l));
    const auto lr = openProject(dir.path / "Game");
    REQUIRE(lr);
    CHECK(lr->layerNames[3] == "Player");
    CHECK(lr->layerNames[5] == "Pickups");
    CHECK_FALSE(lr->layersCollide(3, 5));
    CHECK_FALSE(lr->layersCollide(5, 3));
    CHECK(lr->layersCollide(3, 3));
    CHECK(lr->layersCollide(0, 5));

    CHECK(compareVersions("0.1.0", "0.1.0") == 0);
    CHECK(compareVersions("0.0.9", "0.1.0") < 0);
    CHECK(compareVersions("0.10.0", "0.9.9") > 0);
    CHECK(compareVersions("1.2", "1.2.0") == 0);
}

TEST_CASE("projects: the game's version, icon and window (D-333)") {
    TempDir dir;
    fs::create_directories(dir.path / "Assets");
    Project p;
    p.name = "Hop";
    p.root = dir.path;
    REQUIRE(saveProject(p));
    std::ifstream plain(dir.path / "project.ayana");
    const std::string text(std::istreambuf_iterator<char>(plain), {});
    CHECK(text.find("window") == std::string::npos); // the usual ones aren't written
    p.gameVersion = "2.1";
    p.icon = "Textures/icon.png";
    p.windowWidth = 800;
    p.windowHeight = 600;
    p.startFullscreen = true;
    REQUIRE(saveProject(p));
    const auto back = openProject(dir.path);
    REQUIRE(back);
    CHECK(back->gameVersion == "2.1");
    CHECK(back->icon == "Textures/icon.png");
    CHECK(back->windowWidth == 800);
    CHECK(back->windowHeight == 600);
    CHECK(back->startFullscreen);
}

TEST_CASE("recent projects: most recent first, no duplicates, persisted") {
    TempDir dir;
    const fs::path file = dir.path / "recent.txt";
    fs::create_directories(dir.path / "A");
    fs::create_directories(dir.path / "B");
    {
        RecentProjects recent(file);
        recent.load();
        CHECK(recent.entries().empty());
        recent.touch(dir.path / "A", 100);
        recent.touch(dir.path / "B", 200);
        recent.touch(dir.path / "A", 300); // reopened: back on top, once
        REQUIRE(recent.entries().size() == 2);
        CHECK(recent.entries()[0].path.filename() == "A");
    }
    RecentProjects again(file);
    again.load();
    REQUIRE(again.entries().size() == 2);
    CHECK(again.entries()[0].lastOpened == 300);
    again.remove(again.entries()[1].path);
    CHECK(again.entries().size() == 1);
}

TEST_CASE("package files: ids, versions, needs, and what isn't one (TODO 7.2)") {
    for (const char* good : {"a", "studio.quests", "my-pack_2"}) CHECK(validPackageId(good));
    for (const char* bad : {"", "..", "a..b", "../up", "a/b", "A", ".hidden", "end.", "con", "com1.x", "a b"}) CHECK_FALSE(validPackageId(bad));
    for (const char* good : {"1", "1.2", "10.0.3.4"}) CHECK(validVersion(good));
    for (const char* bad : {"", ".", "1.", "1..2", "v1", "1.2-b", "1.2.3.4.5", "99999999"}) CHECK_FALSE(validVersion(bad));

    std::string error;
    const auto p = parsePackage("# hi\nid = studio.talk\nversion = 1.2\nneeds.studio.quests = 1.1\nlater = yes\n", error);
    REQUIRE(p);
    CHECK(p->name == "studio.talk");
    CHECK(p->needs.at("studio.quests") == "1.1");
    for (const char* bad : {"", "id = X\nversion = 1", "id = a", "id = a\nversion = one", "id = a\nversion = 1\nneeds.../b = 1", "id = a\nversion = 1\nwhat"}) {
        error.clear();
        CHECK_FALSE(parsePackage(bad, error));
        CHECK_FALSE(error.empty());
    }

    Package quests;
    quests.id = quests.name = "studio.quests";
    quests.version = "1.0.9";
    CHECK(unmetNeeds({*p}, "0.1.0").size() == 1);
    CHECK(unmetNeeds({*p, quests}, "0.1.0").size() == 1);
    quests.version = "1.10";
    CHECK(unmetNeeds({*p, quests}, "0.1.0").empty());
    quests.engine = "0.2";
    CHECK(unmetNeeds({*p, quests}, "0.1.0").size() == 1);
}

TEST_CASE("a player's mods: their files, the game's they replace, and what isn't used (D-408)") {
    TempDir dir;
    const fs::path a = dir.path / "Assets", at = dir.path / "Mods";
    writeFile(a / "Data/words.txt", "the game's");
    writeFile(a / "Scripts/main.lua", "game");
    writeFile(dir.path / "secret.txt", "secret");
    writeFile(at / "ann.hats/package.ayana", "id = ann.hats\nname = Hats\nversion = 1.0\n");
    writeFile(at / "ann.hats/Assets/Scripts/main.lua", "x");
    writeFile(at / "ann.hats/Assets/Scripts/Evil.cs", "x");
    writeFile(at / "ann.hats/Assets/Look.slang", "x");
    writeFile(at / "ann.hats/Assets/run.exe", "x");
    writeFile(at / "ann.hats/Replace/Data/words.txt", "Ann's");
    writeFile(at / "ann.hats/Replace/Data/none.txt", "x");
    writeFile(at / "ben.words/package.ayana", "id = ben.words\nversion = 2.0\n");
    writeFile(at / "ben.words/Replace/Data/words.txt", "Ben's");
    writeFile(at / "cleo.more/package.ayana", "id = cleo.more\nversion = 1.0\nneeds.nobody.has = 1.0\n");
    writeFile(at / "dan.more/package.ayana", "id = dan.more\nversion = 1.0\nneeds.cleo.more = 1.0\n");
    std::error_code ec;
    fs::create_symlink(dir.path / "secret.txt", at / "ann.hats/Assets/link.txt", ec); // (Windows may not allow it)

    Mods mods;
    mods.open(at, "0.1.0");
    REQUIRE(mods.all().size() == 4);
    CHECK(mods.used().size() == 2);
    CHECK_FALSE(mods.all()[2].problem.empty());
    CHECK_FALSE(mods.all()[3].problem.empty()); // what it needs isn't used
    const std::string both = mods.fingerprint();
    CHECK_FALSE(both.empty());

    AssetDatabase db;
    REQUIRE(db.open(a));
    db.addMods(mods.used());
    CHECK(db.refresh().empty());
    REQUIRE(db.find("Mods/ann.hats/Scripts/main.lua"));
    CHECK(db.guidOf("Mods/ann.hats/Scripts/main.lua"));
    CHECK(readTextFile(db.absolutePath("Mods/ann.hats/Scripts/main.lua")) == "x");
    CHECK_FALSE(fs::exists(at / "ann.hats/Assets/Scripts/main.lua.meta"));
    for (const char* no : {"Scripts/Evil.cs", "Look.slang", "run.exe", "link.txt"}) CHECK_FALSE(db.find(std::string("Mods/ann.hats/") + no));
    CHECK(readTextFile(db.absolutePath("Data/words.txt")) == "Ben's"); // the later id
    CHECK(db.replaced("Data/words.txt"));
    CHECK_FALSE(db.replaced("Scripts/main.lua"));
    CHECK_FALSE(db.find("Data/none.txt"));
    CHECK(readTextFile(db.absolutePath("Scripts/main.lua")) == "game");
    CHECK(db.absolutePath("Mods/ann.hats/../../../secret.txt").empty());
    CHECK(db.absolutePath("../secret.txt").empty());
    CHECK(db.absolutePath((dir.path / "secret.txt").generic_string()).empty());

    // Switched off: from the next start.
    CHECK_FALSE(mods.setEnabled("nobody", false));
    CHECK(mods.setEnabled("ben.words", false));
    CHECK(mods.used().size() == 2);
    mods.open(at, "0.1.0");
    CHECK(mods.used().size() == 1);
    CHECK(mods.fingerprint() != both);
    REQUIRE(db.open(a));
    db.addMods(mods.used());
    CHECK(readTextFile(db.absolutePath("Data/words.txt")) == "Ann's");
}

TEST_CASE("a package's assets are assets of the project, on disk and in a pack (TODO 7.2)") {
    TempDir dir;
    const fs::path a = dir.path / "Assets", packs = dir.path / "Packages";
    writeFile(a / "Scenes/Main.scene", "s");
    AssetDatabase db;
    REQUIRE(db.open(a, packs)); // no such folder yet
    CHECK(db.packages().empty());

    writeFile(packs / "studio.talk/package.ayana", "id = studio.talk\nversion = 1.0\n");
    writeFile(packs / "studio.talk/Assets/Scripts/talk.lua", "x");
    writeFile(packs / "wrong/package.ayana", "id = other\nversion = 1.0\n");
    writeFile(packs / "wrong/Assets/x.lua", "x");
    CHECK_FALSE(db.refresh().empty()); // installed while it's open
    REQUIRE(db.packages().size() == 1);
    const std::string path = "Packages/studio.talk/Scripts/talk.lua";
    REQUIRE(db.find(path));
    const Guid guid = db.guidOf(path);
    CHECK(guid);
    CHECK(db.find(guid)->path == path);
    CHECK(fs::exists(packs / "studio.talk/Assets/Scripts/talk.lua.meta"));
    CHECK(readTextFile(db.absolutePath(path)) == "x");
    CHECK(db.assetPath(db.absolutePath(path)) == path);
    CHECK(db.assetPath(a / "Scenes/Main.scene") == "Scenes/Main.scene");
    CHECK(db.assetPath(dir.path / "elsewhere.txt").empty());
    CHECK(db.children("Packages").size() == 1);
    CHECK(db.children("Packages/studio.talk").size() == 1);
    CHECK_FALSE(db.find("Packages/wrong/x.lua"));
    CHECK(db.refresh().empty());

    // The project's own folder of that path doesn't get in the way.
    writeFile(a / "Packages/studio.talk/Scripts/talk.lua", "mine");
    db.refresh();
    CHECK(readTextFile(db.absolutePath(path)) == "x");
    CHECK(db.guidOf(path) == guid);

    std::string error;
    const fs::path pack = dir.path / "game.pak";
    const std::string inside = "Packages/studio.talk/";
    REQUIRE(writePack(pack, {{"Assets/Scenes/Main.scene", a / "Scenes/Main.scene"}, {inside + "package.ayana", packs / "studio.talk/package.ayana"},
        {inside + "Assets/Scripts/talk.lua", packs / "studio.talk/Assets/Scripts/talk.lua"}, {inside + "Assets/Scripts/talk.lua.meta", packs / "studio.talk/Assets/Scripts/talk.lua.meta"}}, error));
    REQUIRE(mountPack(pack, error));
    AssetDatabase packed;
    REQUIRE(packed.open(pack / "Assets", pack / "Packages"));
    CHECK(packed.guidOf(path) == guid);
    CHECK(readTextFile(packed.absolutePath(path)) == "x");

    fs::remove_all(packs / "studio.talk"); // removed again
    CHECK_FALSE(db.refresh().empty());
    CHECK(db.packages().empty());
}
