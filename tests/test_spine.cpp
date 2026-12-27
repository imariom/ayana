// Characters made in Spine, as prefabs, clips and an animator (TODO 6.5, D-378). The character is written for these tests.
#include "Damage.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/SpineFile.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/SpineImport.h>
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace ayana;
using namespace ayana::scene;
using math::vec2;
namespace fs = std::filesystem;

namespace {

// A 64 x 64 picture: a body (20 x 40), a sword (10 x 30, turned in the page), an axe, and a red body and flag.
constexpr const char* kAtlas = R"(hero.png
size: 64,64
filter: Linear,Linear
body
bounds: 0,0,20,40
sword
bounds: 20,0,10,30
rotate: 90
axe
bounds: 20,10,20,20
flag
bounds: 0,40,20,20
red-body
bounds: 40,10,16,36
offsets: 2,1,20,40
red-flag
bounds: 20,40,20,20
)";
// The same before Spine 4.
constexpr const char* kOldAtlas = R"(
hero.png
size: 64,64
format: RGBA8888
filter: Linear,Linear
repeat: none
body
  rotate: false
  xy: 0, 0
  size: 20, 40
  orig: 20, 40
  offset: 0, 0
  index: -1
sword
  rotate: true
  xy: 20, 0
  size: 10, 30
  orig: 10, 30
  offset: 0, 0
  index: -1
)";

// Hips 100 above the root; an arm of two bones of 40 straight up from (10, 120); a goal at (50, 120), which is 40 away.
std::string hero(const std::string& constraints = "", const std::string& more = "") {
    return R"({"skeleton":{"hash":"x","spine":"4.1.17","width":60,"height":200},
"bones":[{"name":"root"},{"name":"hip","parent":"root","y":100},
 {"name":"arm","parent":"hip","length":40,"rotation":90,"x":10,"y":20},{"name":"hand","parent":"arm","length":40,"x":40},
 {"name":"goal","parent":"root","x":50,"y":120},{"name":"tag","parent":"root","length":10}],
"slots":[{"name":"body","bone":"hip","attachment":"body"},{"name":"sword","bone":"hand","color":"ff800080","attachment":"sword","blend":"additive"},
 {"name":"flag","bone":"hip","attachment":"flag"}],)" +
           constraints + R"("skins":[{"name":"default","attachments":{"body":{"body":{"y":20,"width":20,"height":40}},
 "sword":{"sword":{"x":15,"rotation":-90,"width":10,"height":30},"axe":{"x":10,"width":20,"height":20}},
 "flag":{"flag":{"type":"mesh","uvs":[0,0,1,0,1,1,0,1],"triangles":[0,1,2,0,2,3],"vertices":[0,40,20,40,20,20,0,20],"hull":4,"width":20,"height":20}}}},
 {"name":"red","attachments":{"body":{"body":{"path":"red-body","y":20,"width":20,"height":40}},
 "flag":{"flag":{"type":"linkedmesh","skin":"default","parent":"flag","path":"red-flag","width":20,"height":20}}}}],
"events":{"hit":{}},
"animations":{"idle":{},"wave":{
 "bones":{"hip":{"translate":[{},{"time":1,"x":50}]},
  "arm":{"rotate":[{"curve":[0.5,0,0.5,90]},{"time":1,"value":90}]},
  "hand":{"rotate":[{"value":30,"curve":"stepped"},{"time":0.5,"value":-30}]}},
 "slots":{"sword":{"attachment":[{"time":0.5,"name":"axe"},{"time":0.8}]},"body":{"rgba":[{"color":"ffffffff"},{"time":1,"color":"ff000000"}]}},
 "drawOrder":[{"time":0.5,"offsets":[{"slot":"sword","offset":-1}]}],
 "events":[{"time":0.5,"name":"hit"}],
 "attachments":{"default":{"flag":{"flag":{"deform":[{},{"time":1,"vertices":[10]}]}}}}})" +
           more + "}}";
}

assets::SpineFile read(const std::string& json) {
    std::string error;
    std::optional<assets::SpineFile> f = assets::readSpineFile(json, &error);
    REQUIRE_MESSAGE(f, error);
    return std::move(*f);
}
usize boneNamed(const assets::SpineFile& f, std::string_view name) {
    for (usize i = 0; i < f.bones.size(); ++i)
        if (f.bones[i].name == name) return i;
    FAIL("no such bone");
    return 0;
}
void near(vec2 a, vec2 b, float by = 0.01f) {
    CHECK_MESSAGE(math::length(a - b) <= by, "(", a.x, ", ", a.y, ") should be (", b.x, ", ", b.y, ")");
}
float turnOf(const Place2D& p) { return math::degrees(std::atan2(p.x.y, p.x.x)); }

struct Project {
    fs::path root = fs::temp_directory_path() / ("ayana-spine-" + std::to_string(std::random_device{}()));
    assets::AssetDatabase db;
    Project() { fs::create_directories(root); }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;
    void write(const std::string& name, const std::string& text) {
        fs::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary) << text;
    }
};

} // namespace

TEST_CASE("spine: bones, curves, steps and a move over time") {
    const assets::SpineFile f = read(hero());
    CHECK(f.warnings.empty());
    const usize hip = boneNamed(f, "hip"), arm = boneNamed(f, "arm"), hand = boneNamed(f, "hand");
    std::vector<Place2D> p = spinePose(f, nullptr, 0.0f);
    near(p[hip].at, {0, 100});
    near(p[arm].at, {10, 120});
    near(p[hand].at, {10, 160});
    near(p[hand].point({40, 0}), {10, 200});

    REQUIRE(f.animations.size() == 2);
    const assets::SpineAnimation& wave = f.animations[1];
    CHECK(wave.seconds == doctest::Approx(1.0f));
    p = spinePose(f, &wave, 0.25f);
    near(p[hip].at, {12.5f, 100}); // straight
    CHECK(turnOf(p[arm]) > 90.0f);
    CHECK(turnOf(p[arm]) < 105.0f); // the curve starts slowly
    CHECK(turnOf(p[hand]) - turnOf(p[arm]) == doctest::Approx(30.0f)); // held
    p = spinePose(f, &wave, 0.5f);
    CHECK(turnOf(p[arm]) == doctest::Approx(135.0f).epsilon(0.002)); // and is halfway in the middle
    CHECK(turnOf(p[hand]) - turnOf(p[arm]) == doctest::Approx(-30.0f));
}

TEST_CASE("spine: constraints reach, follow and go along a path") {
    const auto reach = [](const std::string& how) { return read(hero(R"("ik":[{"name":"grab","bones":["arm","hand"],"target":"goal")" + how + "}],")); };
    {
        const assets::SpineFile f = reach("");
        const usize arm = boneNamed(f, "arm"), hand = boneNamed(f, "hand");
        const std::vector<Place2D> p = spinePose(f, nullptr, 0.0f);
        near(p[hand].point({40, 0}), {50, 120}); // at the goal, with three sides of 40
        near(p[hand].at, {30, 120 - 34.641f});
        CHECK(turnOf(p[arm]) == doctest::Approx(-60.0f));
    }
    {
        const assets::SpineFile f = reach(R"(,"bendPositive":false)");
        near(spinePose(f, nullptr, 0.0f)[boneNamed(f, "hand")].at, {30, 120 + 34.641f}); // the elbow on the other side
    }
    {
        const assets::SpineFile f = reach(R"(,"mix":0)");
        near(spinePose(f, nullptr, 0.0f)[boneNamed(f, "hand")].at, {10, 160}); // not at all
    }
    {
        const assets::SpineFile f = read(hero(R"("transform":[{"name":"stick","bones":["tag"],"target":"hand","x":5,"rotation":-90}],)"));
        const Place2D tag = spinePose(f, nullptr, 0.0f)[boneNamed(f, "tag")];
        near(tag.at, {10, 165}); // 5 along the hand, which points up
        CHECK(turnOf(tag) == doctest::Approx(0.0f).epsilon(0.001));
    }
    {
        // A straight path 90 long, from the hip to its right: halfway along it.
        std::string json = hero(R"("path":[{"name":"rail","bones":["tag"],"target":"flag","position":0.5}],)");
        const std::string mesh = R"("flag":{"type":"mesh")";
        json.insert(json.find(mesh), R"("rail":{"type":"path","lengths":[90],"vertexCount":6,"vertices":[-30,0,0,0,30,0,60,0,90,0,120,0]},)");
        json.replace(json.find(R"("attachment":"flag")"), 19, R"("attachment":"rail")");
        const assets::SpineFile f = read(json);
        const Place2D tag = spinePose(f, nullptr, 0.0f)[boneNamed(f, "tag")];
        near(tag.at, {45, 100}, 0.5f);
        CHECK(std::abs(turnOf(tag)) < 0.5f);
    }
}

TEST_CASE("spine: a character is a prefab with parts, outfits and an animator") {
    Project project;
    project.write("Art/hero-pro.json", hero());
    project.write("Art/hero.atlas", kAtlas);
    project.write("Art/tiny.json", R"({"skeleton":{"spine":"4.2.1"},"bones":[{"name":"root"}]})"); // less than what's looked at of a file
    project.write("Data/plain.json", R"({"bones":3,"items":[]})");
    REQUIRE(project.db.open(project.root));
    REQUIRE(project.db.find("Art/hero-pro.json"));
    CHECK((project.db.find("Art/hero-pro.json")->type == assets::AssetType::Prefab));
    CHECK((project.db.find("Art/tiny.json")->type == assets::AssetType::Prefab));
    CHECK((project.db.find("Data/plain.json")->type != assets::AssetType::Prefab)); // any other JSON is what it was
    CHECK(assets::madeElsewhere("Art/hero-pro.json"));
    CHECK_FALSE(assets::madeElsewhere("Art/hero.prefab"));

    std::string error;
    std::optional<Scene> s = loadSceneFile(project.root / "Art/hero-pro.json", &error, &project.db);
    REQUIRE_MESSAGE(s, error);
    REQUIRE(s->size() == 1);
    const EntityId e = s->all().front();
    SpriteSkin* skin = s->get<SpriteSkin>(e);
    REQUIRE(skin);
    CHECK(skinReady(*skin));
    CHECK(s->get<SpriteRenderer>(e)->texture == "Art/hero.png");
    CHECK(s->get<Animator2D>(e)->animator == "Art/hero-pro.json");
    CHECK(outfitsOf(*skin) == std::vector<std::string>{"red"});

    const auto places = [&] {
        std::vector<vec2> all;
        skinnedPoints(*skin, all);
        return all;
    };
    const auto partOf = [&](std::string_view shape, std::string_view outfit) -> const SpritePart* {
        for (const SpritePart& p : skin->parts)
            if (p.shape == shape && p.outfit == outfit) return &p;
        return nullptr;
    };
    // At rest: 100 pixels to a unit, so the body is from (-0.1, 1) to (0.1, 1.4).
    const SpritePart* body = partOf("body", "");
    REQUIRE(body);
    vec2 lo{9, 9}, hi{-9, -9};
    for (i32 i = 0; i < body->points; ++i) {
        const vec2 p = places()[static_cast<usize>(body->firstPoint + i)];
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    near(lo, {-0.1f, 1.0f}, 1e-3f);
    near(hi, {0.1f, 1.4f}, 1e-3f);

    // From the back: the body, the sword (which adds its light), the flag: three runs.
    const auto meshes = [&] { return skinMeshes(*skin, {}, {1, 1}, false, 0.0f, {0, 0, 1, 1}, {0.64f, 0.64f}); };
    std::vector<SkinMesh> drawn = meshes();
    REQUIRE(drawn.size() == 3);
    CHECK_FALSE(drawn[0].additive);
    CHECK(drawn[1].additive);
    CHECK_FALSE(drawn[2].additive);
    // The sword's picture lies on its side in the page: 30 wide and 10 high there.
    lo = {9, 9}, hi = {-9, -9};
    for (const vec2 uv : drawn[1].mesh.uvs) {
        lo = {std::min(lo.x, uv.x), std::min(lo.y, uv.y)};
        hi = {std::max(hi.x, uv.x), std::max(hi.y, uv.y)};
    }
    near(lo * 64.0f, {20, 0});
    near(hi * 64.0f, {50, 10});

    // Dressed in red: its body, trimmed in the atlas, and a flag with the plain one's mesh.
    skin->outfit = "red";
    drawn = meshes();
    REQUIRE(drawn.size() == 3);
    lo = {9, 9}, hi = {-9, -9};
    for (const vec2 p : drawn[0].mesh.corners) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    near(lo, {-0.08f, 1.01f}, 1e-3f); // 2 cut off at the left and 1 at the bottom
    near(hi, {0.08f, 1.37f}, 1e-3f);
    CHECK(partOf("flag", "red"));
    CHECK(drawn[2].mesh.corners.size() == 6);

    // It's Spine's file: a scene never writes over it.
    CHECK_FALSE(saveSceneFile(*s, project.root / "Art/hero-pro.json", &error, &project.db));
    CHECK(error.find("Spine") != std::string::npos);
    CHECK(fs::file_size(project.root / "Art/hero-pro.json") == hero().size());

    // Without its atlas it says so.
    fs::remove(project.root / "Art/hero.atlas");
    project.db.refresh();
    CHECK_FALSE(loadSceneFile(project.root / "Art/hero-pro.json", &error, &project.db));
    CHECK(error.find("atlas") != std::string::npos);
}

TEST_CASE("spine: its animations play as states, with their events, once if asked") {
    std::string error;
    const assets::SpineFile f = read(hero());
    std::vector<std::string> warnings;
    const std::optional<assets::SpineAtlas> atlas = assets::readSpineAtlas(kAtlas, &error);
    REQUIRE_MESSAGE(atlas, error);
    Scene s("Test");
    const EntityId e = s.create("Hero");
    s.set(e, SpriteRenderer{});
    s.set(e, spineSkin(f, *atlas, 0.01f, warnings));
    CHECK(warnings.empty());
    const std::string own = "state = Wave 1 hero.json#wave\nstart = Wave\nonce = Wave\nstate = Rest 1 hero.json#idle\ntransition = Wave -> Rest : end\n";
    AnimatorSystem2D system([&](const std::string& path) -> std::optional<std::string> {
        if (path == "hero.json") return hero();
        if (path == "own.animator") return own;
        return std::nullopt;
    });
    REQUIRE(system.animator("hero.json"));
    CHECK(system.animator("hero.json")->states.size() == 2);
    CHECK(system.animator("hero.json")->start == "idle");
    CHECK_FALSE(system.clip("hero.json#nothing"));

    Animator2D a;
    a.animator = "hero.json";
    s.set(e, a);
    REQUIRE_MESSAGE(system.play(s, e, "wave", error), error);
    s.get<Animator2D>(e)->fadeLeft = 0.0f;
    SpriteSkin& skin = *s.get<SpriteSkin>(e);
    std::vector<vec2> points;
    int hits = 0;
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i)
            for (const auto& event : system.update(s, 1.0f / 60.0f)) hits += event.name == "hit";
        skinnedPoints(skin, points);
    };
    const auto slotNow = [&](usize slot) { return slot < skin.showing.size() ? skin.showing[slot].shape : skin.slots[slot].shape; };
    run(29);
    CHECK(hits == 0);
    CHECK(slotNow(1) == "sword");
    run(3);
    CHECK(hits == 1);
    CHECK(slotNow(1) == "axe");
    // The flag's first corner is pulled right by 10 over the second, and the hips moved by 50: 32 frames of it.
    const SpritePart* flag = nullptr;
    for (const SpritePart& p : skin.parts)
        if (p.shape == "flag" && p.outfit.empty()) flag = &p;
    REQUIRE(flag);
    near(points[static_cast<usize>(flag->firstPoint)], {0.6f * 32.0f / 60.0f, 1.4f}, 0.002f);
    near(points[static_cast<usize>(flag->firstPoint) + 1], {0.2f + 0.5f * 32.0f / 60.0f, 1.4f}, 0.002f);
    run(20);
    CHECK(slotNow(1).empty()); // nothing in its hand
    run(45);
    CHECK(hits == 2); // round again
    CHECK(system.state(s, e) == "wave");

    // In an animator of one's own, with `once`: it ends, and goes on to the next.
    s.get<Animator2D>(e)->animator = "own.animator";
    hits = 0;
    run(55);
    CHECK(system.state(s, e) == "Wave");
    run(10);
    CHECK(system.state(s, e) == "Rest");
    CHECK(hits == 1);
    run(30);
    near(points[static_cast<usize>(flag->firstPoint)], {0.0f, 1.4f}, 1e-3f); // back as it's set up
}

TEST_CASE("spine: files from before version 4 read the same") {
    std::string json = hero();
    const auto change = [&](const std::string& a, const std::string& b) {
        const usize at = json.find(a);
        REQUIRE_MESSAGE(at != std::string::npos, a);
        json.replace(at, a.size(), b);
    };
    change("4.1.17", "3.8.99");
    change(R"([{"curve":[0.5,0,0.5,90]},{"time":1,"value":90}])", R"([{"angle":0,"curve":0.5,"c2":0,"c3":0.5},{"time":1,"angle":90}])");
    change(R"([{"value":30,"curve":"stepped"},{"time":0.5,"value":-30}])", R"([{"angle":30,"curve":"stepped"},{"time":0.5,"angle":-30}])");
    change(R"("rgba")", R"("color")");
    change(R"("attachments":{"default":{"flag":{"flag":{"deform":[{},{"time":1,"vertices":[10]}]}}}})", R"("deform":{"default":{"flag":{"flag":[{},{"time":1,"vertices":[10]}]}}})");
    const assets::SpineFile now = read(hero()), old = read(json);
    CHECK(old.warnings.empty());
    for (const float t : {0.0f, 0.2f, 0.45f, 0.7f, 1.0f}) {
        const std::vector<Place2D> a = spinePose(now, &now.animations[1], t), b = spinePose(old, &old.animations[1], t);
        REQUIRE(a.size() == b.size());
        for (usize i = 0; i < a.size(); ++i) {
            near(a[i].at, b[i].at, 0.05f);
            near(a[i].x, b[i].x, 0.002f);
        }
    }
    REQUIRE(old.animations[1].bends.size() == 1);
    CHECK(old.animations[1].colors.size() == now.animations[1].colors.size());

    const std::optional<assets::SpineAtlas> a = assets::readSpineAtlas(kAtlas), b = assets::readSpineAtlas(kOldAtlas);
    REQUIRE(a);
    REQUIRE(b);
    for (const char* name : {"body", "sword"}) {
        REQUIRE(b->find(name));
        near(a->find(name)->place({0.25f, 0.75f}), b->find(name)->place({0.25f, 0.75f}));
    }
}

TEST_CASE("spine: damaged files are refused or play") {
    std::mt19937 rng(6005);
    const std::string whole = hero(R"("ik":[{"name":"grab","bones":["arm","hand"],"target":"goal"}],"transform":[{"name":"stick","order":1,"bones":["tag"],"target":"hand"}],)");
    int loaded = 0;
    for (int i = 0; i < 1500; ++i) {
        const std::optional<assets::SpineFile> f = assets::readSpineFile(testing::mutate(whole, rng, i % 2 == 0));
        const std::optional<assets::SpineAtlas> atlas = assets::readSpineAtlas(i % 3 ? std::string(kAtlas) : testing::mutate(kAtlas, rng, i % 2 == 0));
        if (!f || !atlas || atlas->pages.empty()) continue;
        ++loaded;
        std::vector<std::string> warnings;
        SpriteSkin skin = spineSkin(*f, *atlas, 0.01f, warnings);
        for (const assets::SpineAnimation& a : f->animations)
            if (const std::optional<AnimationClip2D> clip = spineClip(*f, a.name))
                for (const float t : {0.0f, 0.37f, 5.0f}) {
                    poseSpriteSkin(skin, &*clip, t);
                    (void)skinMeshes(skin, {}, {1, 1}, false, 0.0f, {0, 0, 1, 1}, {1, 1});
                }
    }
    CHECK(loaded > 200);
}
