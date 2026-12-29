#include <cmath>
#include <ayana/scene/Scene.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scene/Ui.h>
#include <ayana/reflect/Registry.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {
std::vector<std::string> names(const Scene& s, EntityId parent) {
    std::vector<std::string> out;
    for (EntityId id : s.children(parent)) out.push_back(s.info(id).name);
    return out;
}
} // namespace

TEST_CASE("destroy removes an entity and its descendants, other ids stay valid") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B", a);
    s.create("C", b);
    const EntityId d = s.create("D");
    s.destroy(a);
    CHECK(s.size() == 1);
    CHECK(!s.exists(a));
    CHECK(!s.exists(b));
    REQUIRE(s.exists(d));
    CHECK(s.info(d).name == "D");
    // A reused slot gets a new generation: old handles stay dead.
    const EntityId e = s.create("E");
    CHECK(e != a);
    CHECK_FALSE(s.exists(a));
    CHECK(s.exists(e));
}

TEST_CASE("setParent reorders siblings, keeps world transforms and rejects cycles") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B");
    const EntityId c = s.create("C");
    CHECK(s.setParent(c, kNoEntity, a));
    CHECK(names(s, kNoEntity) == std::vector<std::string>{"C", "A", "B"});

    s.transform(a).position = {10, 0, 0};
    s.transform(a).scale = {2, 2, 2};
    s.transform(a).rotation = math::quat::fromAxisAngle({0, 0, 1}, math::kHalfPi);
    s.transform(b).position = {1, 2, 3};
    const math::mat4 before = s.worldMatrix(b);
    CHECK(s.setParent(b, a));
    CHECK(s.parent(b) == a);
    const math::mat4 after = s.worldMatrix(b);
    for (int col = 0; col < 4; ++col)
        CHECK(math::nearlyEqual(after.cols[col], before.cols[col], 1e-4f));

    CHECK_FALSE(s.setParent(a, b)); // b is a's child: a cycle
    CHECK_FALSE(s.setParent(a, a));
    CHECK(s.parent(a) == kNoEntity);
}

TEST_CASE("unique names: the smallest number that's free, among the siblings alone") {
    Scene s;
    const EntityId box = s.create("Box");
    for (const char* n : {"Tree", "Tree (2)", "Tree (03)", "Tree (x)", "Treehouse", "Tree (99999999999999999999)"}) s.create(n);
    s.create("Bush", box);
    CHECK(s.uniqueName("Tree", kNoEntity) == "Tree (1)");
    CHECK(s.uniqueName("Tree (2)", kNoEntity) == "Tree (1)");
    s.create("Tree (1)");
    CHECK(s.uniqueName("Tree", kNoEntity) == "Tree (3)");
    CHECK(s.uniqueName("Bush", kNoEntity) == "Bush");
    CHECK(s.uniqueName("Bush", box) == "Bush (1)");
    CHECK(s.uniqueName("Bush (7)", kNoEntity) == "Bush");
}

TEST_CASE("duplicate copies the subtree next to the original with a unique name") {
    Scene s;
    const EntityId a = s.create("Cube");
    s.create("Child", a);
    const EntityId z = s.create("Z");
    const EntityId copy = s.duplicate(a);
    REQUIRE(copy != kNoEntity);
    CHECK(names(s, kNoEntity) == std::vector<std::string>{"Cube", "Cube (1)", "Z"});
    CHECK(names(s, copy) == std::vector<std::string>{"Child"});
    CHECK(s.info(s.duplicate(copy)).name == "Cube (2)");
    CHECK(s.info(z).name == "Z");
}

TEST_CASE("subtree + instantiate round trip (clipboard)") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B", a);
    s.create("C", b);
    const Scene clip = s.subtree(a);
    CHECK(clip.size() == 3);
    CHECK(clip.guid(clip.roots().front()) != s.guid(a)); // copies get new Guids
    s.destroy(a);
    const EntityId root = s.create("Root");
    const EntityId pasted = s.instantiate(clip, root);
    CHECK(s.parent(pasted) == root);
    CHECK(s.size() == 4);
    const std::vector<EntityId> kids = s.children(pasted);
    REQUIRE(kids.size() == 1);
    CHECK(names(s, kids[0]) == std::vector<std::string>{"C"});
}

TEST_CASE("copies point their entity references at the copied objects (D-194)") {
    // A menu: a canvas whose First Selected is its button, and a button whose On Click calls a script object.
    Scene menu;
    const EntityId script = menu.create("Menu Script");
    const EntityId canvas = menu.create("Canvas");
    const EntityId button = menu.create("Button", canvas);
    const EntityId outside = menu.create("Elsewhere");
    UiCanvas c;
    c.firstSelected = button;
    menu.set(canvas, c);
    UiButton b;
    b.onClick.target = script;
    menu.set(button, b);
    UiEvents events;
    events.handlers.push_back({UiEventKind::Hover, UiCall{outside, "hover"}});
    menu.set(button, events);

    // A whole scene added to one that already has objects (scene.load_additive, scene.load): the ids differ, and
    // the references follow, across the scene's top-level objects too.
    Scene all;
    all.create("Level");
    all.instantiate(menu, kNoEntity, kNoEntity);
    for (const EntityId e : all.all()) {
        if (all.name(e) != "Button") continue;
        CHECK(all.name(all.get<UiButton>(e)->onClick.target) == "Menu Script");
        CHECK(all.name(all.get<UiEvents>(e)->handlers.front().call.target) == "Elsewhere");
        CHECK(all.get<UiCanvas>(all.parent(e))->firstSelected == e);
    }

    // A duplicate in the same scene: its own parts are its own, what's outside stays.
    const EntityId copy = menu.duplicate(canvas);
    const EntityId copyButton = menu.children(copy).front();
    CHECK(menu.get<UiCanvas>(copy)->firstSelected == copyButton);
    CHECK(menu.get<UiButton>(copyButton)->onClick.target == script);
}

TEST_CASE("a scene copy is an independent snapshot") {
    Scene s;
    const EntityId a = s.create("A");
    const Scene snapshot = s;
    s.info(a).name = "Changed";
    s.create("B");
    CHECK(snapshot.size() == 1);
    CHECK(snapshot.info(a).name == "A");
}

// --- Scene files ------------------------------------------------------------------------

#include <ayana/scene/SceneFile.h>

TEST_CASE("scene files round-trip every component and the hierarchy order") {
    const Scene original = Scene::makeDefault();
    const std::string text = writeScene(original);
    std::string error;
    const auto loaded = readScene(text, &error);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(loaded->name() == original.name());
    CHECK(loaded->size() == original.size());
    CHECK(writeScene(*loaded) == text); // byte-identical second write

    // Spot checks: hierarchy, tilemap cells, components.
    auto find = [](const Scene& s, const char* name) {
        for (const EntityId e : s.all())
            if (s.name(e) == name) return e;
        return kNoEntity;
    };
    const EntityId level = find(*loaded, "Level");
    REQUIRE(level);
    const Tilemap* tm = loaded->get<Tilemap>(level);
    const Tilemap* tmOriginal = original.get<Tilemap>(find(original, "Level"));
    REQUIRE(tm);
    REQUIRE(tmOriginal);
    CHECK(tm->layers.size() == tmOriginal->layers.size());
    CHECK(tm->layers[1].get(-1, 2) == tmOriginal->layers[1].get(-1, 2));
    CHECK(loaded->name(loaded->parent(level)) == "2D Demo");
    const EntityId player = find(*loaded, "Player");
    REQUIRE(player);
    CHECK((loaded->get<Collider2D>(player)->shape == ColliderShape2D::Capsule));
    CHECK(loaded->get<Scripts>(player)->entries.at(0).path == "Scripts/player.lua");
}

TEST_CASE("scene files: strings with quotes, tags and disabled components") {
    Scene s("Odd \"name\"");
    const EntityId a = s.create("A \\ B");
    s.info(a).tag = "Enemy";
    s.set<SpriteRenderer>(a);
    s.get<SpriteRenderer>(a)->enabled = false;
    const auto loaded = readScene(writeScene(s));
    REQUIRE(loaded);
    CHECK(loaded->name() == "Odd \"name\"");
    const EntityId e = loaded->roots().front();
    CHECK(loaded->name(e) == "A \\ B");
    CHECK(loaded->info(e).tag == "Enemy");
    CHECK_FALSE(loaded->get<SpriteRenderer>(e)->enabled);
}

TEST_CASE("scene files report errors with line numbers") {
    std::string error;
    CHECK_FALSE(readScene("hello", &error));
    CHECK(error.find("not an Ayana scene") != std::string::npos);
    CHECK_FALSE(readScene("ayana-scene 99\n", &error));
    CHECK(error.find("unsupported scene version") != std::string::npos);
    CHECK_FALSE(readScene("ayana-scene 1\nentity 0 \"A\"\n  sprite fps fast\nend\n", &error));
    CHECK(error.find("line 3") != std::string::npos);
    CHECK_FALSE(readScene("ayana-scene 1\nentity 0 \"A\"\n", &error));
    CHECK(error.find("missing 'end'") != std::string::npos);
}

TEST_CASE("scene files keep entity Guids and report v2 errors") {
    const Scene original = Scene::makeDefault();
    const auto loaded = readScene(writeScene(original));
    REQUIRE(loaded);
    for (const EntityId e : original.all()) {
        const EntityId same = loaded->find(original.guid(e));
        REQUIRE(same != kNoEntity);
        CHECK(loaded->name(same) == original.name(e));
    }

    std::string error;
    const std::string head = "ayana-scene 2\nname \"S\"\n";
    const std::string a = "entity 0123456789abcdef0123456789abcdef {\n";
    CHECK_FALSE(readScene(head + a + "  Transform {\n    position (1 2)\n  }\n}\n", &error));
    CHECK(error.find("line 5") != std::string::npos);
    CHECK(error.find("3 numbers") != std::string::npos);
    CHECK_FALSE(readScene(head + a + "  Transform {\n", &error));
    CHECK(error.find("missing '}'") != std::string::npos);
    CHECK_FALSE(readScene(head + a + "}\n" + a + "}\n", &error));
    CHECK(error.find("appears twice") != std::string::npos);
    CHECK_FALSE(readScene(head + a + "  parent ffffffffffffffffffffffffffffffff\n}\n", &error));
    CHECK(error.find("parent") != std::string::npos);
    CHECK_FALSE(readScene(head + a + "  Collider2D {\n    shape Hexagon\n  }\n}\n", &error));
    CHECK(error.find("unknown value 'Hexagon'") != std::string::npos);

    // Unknown components and fields are skipped with a warning (newer files still open).
    std::vector<std::string> warnings;
    const auto lenient = readScene(head + a + "  Telepathy {\n    range 3\n  }\n  Light {\n    glow 1\n    intensity 4\n  }\n}\n",
                                   &error, nullptr, &warnings);
    REQUIRE(lenient);
    CHECK(warnings.size() == 2);
    const EntityId e = lenient->roots().front();
    CHECK(lenient->get<Light>(e)->intensity == 4.0f);
    CHECK(lenient->get<Light>(e)->color.x == Light{}.color.x); // missing fields keep their defaults
}

TEST_CASE("version 1 scene files still load (and save as version 2)") {
    const char* v1 = R"(ayana-scene 1
name "Old"
entity 0 "Root"
  parent -1
  active 1
  transform 1 2 3  0 0 0 1  1 1 1
end
entity 1 "Child"
  parent 0
  active 0
  tag "Enemy"
  transform 0 0 0  0 0 0 1  2 2 2
  sprite enabled 1 texture "Textures/player.png" columns 6 rows 1 first 0 count 1 fps 0 color 1 1 1 1 order 3 flip_x 0 ppu 16
end
)";
    std::string error;
    const auto s = readScene(v1, &error);
    REQUIRE_MESSAGE(s, error);
    CHECK(s->name() == "Old");
    REQUIRE(s->roots().size() == 1);
    const EntityId root = s->roots().front();
    CHECK(s->transform(root).position.z == 3.0f);
    const EntityId child = s->children(root).front();
    CHECK_FALSE(s->info(child).active);
    CHECK(s->get<SpriteRenderer>(child)->texture == "Textures/player.png");
    CHECK(s->get<SpriteRenderer>(child)->order == 3);
    const std::string v2 = writeScene(*s);
    CHECK(v2.find("ayana-scene 2") != std::string::npos);
    const auto again = readScene(v2, &error);
    REQUIRE_MESSAGE(again, error);
    CHECK(writeScene(*again) == v2);
}

TEST_CASE("renameAssetReferences rewrites asset fields only") {
    Scene s;
    const EntityId a = s.create("A");
    s.set(a, SpriteRenderer{.texture = "Textures/old.png"});
    addScript(s, a, ScriptLanguage::Lua, "Textures/old.png"); // same string, different field: also an asset field
    const EntityId b = s.create("Textures/old.png"); // a name is not an asset field
    CHECK(renameAssetReferences(s, "Textures/old.png", "Art/new.png") == 2);
    CHECK(s.get<SpriteRenderer>(a)->texture == "Art/new.png");
    CHECK(s.get<Scripts>(a)->entries.at(0).path == "Art/new.png");
    CHECK(s.name(b) == "Textures/old.png");
}

TEST_CASE("disabled components are skipped by rendering and physics") {
    Scene s;
    const EntityId cube = s.create("Cube");
    s.set<MeshRenderer>(cube);
    const EntityId sun = s.create("Sun");
    s.set<Light>(sun);
    render::RenderWorld world;
    s.buildRenderWorld(world);
    CHECK(world.draws.size() == 1);
    CHECK(world.sun.intensity > 0.0f);
    s.get<MeshRenderer>(cube)->enabled = false;
    s.get<Light>(sun)->enabled = false;
    s.buildRenderWorld(world);
    CHECK(world.draws.empty());
    CHECK(world.sun.intensity == 0.0f);
}

TEST_CASE("destroy in the middle of a long list with children before and after (regression: infinite loop)") {
    Scene s;
    std::vector<EntityId> roots;
    for (int i = 0; i < 20; ++i) roots.push_back(s.create("R" + std::to_string(i)));
    const EntityId group = s.create("Group");
    for (int i = 0; i < 16; ++i) s.create("Child", group);
    for (int i = 0; i < 20; ++i) s.create("After" + std::to_string(i));
    const EntityId victim = s.children(group)[7];
    s.destroy(victim);
    CHECK(!s.exists(victim));
    CHECK(s.children(group).size() == 15);
    s.destroy(roots[3]);
    s.destroy(group);
    CHECK(s.size() == 19 + 20);
    // Hierarchy lists and the World agree.
    CHECK(s.all().size() == s.size());
    for (const EntityId e : s.all()) {
        CHECK(s.exists(e));
        const std::vector<EntityId>& sibs = s.children(s.parent(e));
        CHECK(std::count(sibs.begin(), sibs.end(), e) == 1);
    }
}

TEST_CASE("the Sandbox's committed scenes load and keep their content") {
    const std::filesystem::path dir = std::filesystem::path(AYANA_SOURCE_DIR) / "samples/Sandbox/Assets/Scenes";
    assets::AssetDatabase db; // the coins and slimes are prefab instances: loading needs the project's assets
    REQUIRE(db.open(dir.parent_path()));
    std::string error;
    std::vector<std::string> warnings;
    const auto main = loadSceneFile(dir / "Main.scene", &error, &db, &warnings);
    CHECK(warnings.empty());
    REQUIRE_MESSAGE(main, error);
    usize coins = 0, enemies = 0;
    bool player = false, camera2D = false;
    for (const EntityId e : main->all()) {
        const std::string& tag = main->info(e).tag;
        coins += tag == "Collectible";
        enemies += tag == "Enemy";
        player |= tag == "Player" && main->has<Scripts>(e) && main->has<RigidBody2D>(e);
        const CameraComponent* cam = main->get<CameraComponent>(e);
        camera2D |= cam && cam->mode == CameraComponent::Mode::Orthographic2D;
    }
    CHECK(player);
    CHECK(camera2D);
    CHECK(coins >= 10);
    CHECK(enemies >= 2);
    const auto showcase = loadSceneFile(dir / "Showcase3D.scene", &error, &db);
    REQUIRE_MESSAGE(showcase, error);
    CHECK(showcase->size() >= 5);
}

TEST_CASE("scene components are reflected") {
    ayana::scene::registerReflection();
    const ayana::reflect::Registry& r = ayana::reflect::registry();
    CHECK(r.validate().empty());
    for (const char* name : {"EntityInfo", "Hierarchy", "Transform", "MeshRenderer", "Light", "CameraComponent",
                             "SpriteRenderer", "RigidBody2D", "Collider2D", "AudioSource", "AudioListener", "LuaScript", "Scripts", "Rotator",
                             "Tilemap"}) {
        const ayana::reflect::TypeInfo* t = r.find(name);
        REQUIRE_MESSAGE(t != nullptr, name);
        CHECK_MESSAGE(t->isComponent(), name);
    }
    CHECK(r.find("Material") != nullptr);
    CHECK(r.find("TileLayer") != nullptr);
    CHECK(r.findEnum("BodyType") != nullptr);
    CHECK(r.findEnum("Mode") != nullptr); // CameraComponent::Mode
    // Runtime-only state isn't reflected / isn't saved.
    CHECK(r.find("RigidBody2D")->field("body") == nullptr);
    CHECK(r.find("AudioSource")->field("voice")->attributes.flag("Transient"));
    CHECK(r.find("CameraComponent")->field("fovYDegrees")->displayName == "Field of View");
}

// --- Asset Guids in scene files (D-034) -----------------------------------------------------

#include "reflect/TestTypes.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/generated/reflect_test_types.h>

#include <fstream>
#include <random>

TEST_CASE("scene files refer to assets by Guid, so references survive a rename") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("ayana-scene-test-" + std::to_string(std::random_device{}()));
    fs::create_directories(dir / "Textures");
    std::ofstream(dir / "Textures/hero.png") << "png";
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));
    const Guid hero = db.guidOf("Textures/hero.png");

    Scene s;
    const EntityId a = s.create("A");
    s.set(a, SpriteRenderer{.texture = "Textures/hero.png"});
    const std::string text = writeScene(s, &db);
    CHECK(text.find("@" + hero.toString() + " \"Textures/hero.png\"") != std::string::npos);

    // Rename the file (with its .meta) behind the scene's back.
    fs::create_directories(dir / "Art");
    fs::rename(dir / "Textures/hero.png", dir / "Art/player.png");
    fs::rename(dir / "Textures/hero.png.meta", dir / "Art/player.png.meta");
    db.refresh();
    std::string error;
    std::vector<std::string> warnings;
    auto loaded = readScene(text, &error, &db, &warnings);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(warnings.empty());
    CHECK(loaded->get<SpriteRenderer>(loaded->roots().front())->texture == "Art/player.png");

    // Unknown Guid: the path hint is used, with a warning.
    fs::remove(dir / "Art/player.png");
    db.refresh();
    loaded = readScene(text, &error, &db, &warnings);
    REQUIRE(loaded);
    CHECK(warnings.size() == 1);
    CHECK(loaded->get<SpriteRenderer>(loaded->roots().front())->texture == "Textures/hero.png");
    // Without a database the hint is all there is.
    loaded = readScene(text);
    REQUIRE(loaded);
    CHECK(loaded->get<SpriteRenderer>(loaded->roots().front())->texture == "Textures/hero.png");
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("scene files save any reflected component (every field kind)") {
    // The reflection tests' component, registered globally for this test.
    reflect::generated::register_test_types(reflect::registry());
    Scene s;
    const EntityId target = s.create("Target");
    const EntityId e = s.create("Holder");
    test::TestBody body;
    body.mass = 3.25f;
    body.layer = -7;
    body.flags = 65535;
    body.sleeping = true;
    body.precise = 0.1;
    body.label = "multi\nline \"quoted\"";
    body.offset = {-1.5f, 2.0f};
    body.rotation = math::quat::fromAxisAngle({0, 1, 0}, 0.5f);
    body.shape = test::Shape::Capsule;
    body.mode = test::SignedMode::Negative;
    body.asset = Guid::generate();
    body.target = target;
    body.curve = {0.25f, 0.75f};
    body.keys = {{1, 2}, {3, 4}};
    body.ids = {};
    body.pixelsPerUnit = 99; // Transient: not saved
    s.set(e, body);

    const std::string text = writeScene(s);
    std::string error;
    const auto loaded = readScene(text, &error);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(writeScene(*loaded) == text);
    const test::TestBody& b = *loaded->get<test::TestBody>(loaded->find(s.guid(e)));
    CHECK(b.mass == 3.25f);
    CHECK(b.layer == -7);
    CHECK(b.flags == 65535);
    CHECK(b.sleeping);
    CHECK(b.precise == 0.1);
    CHECK(b.label == body.label);
    CHECK(b.offset.x == -1.5f);
    CHECK(b.rotation.y == body.rotation.y);
    CHECK((b.shape == test::Shape::Capsule));
    CHECK((b.mode == test::SignedMode::Negative));
    CHECK(b.asset == body.asset);
    CHECK(b.target == loaded->find(s.guid(target))); // entity references resolve by Guid
    CHECK(b.curve.end == 0.75f);
    REQUIRE(b.keys.size() == 2);
    CHECK(b.keys[1].start == 3.0f);
    CHECK(b.ids.empty());
    CHECK(b.pixelsPerUnit == 16); // default: not saved
}

// --- Scene deltas (undo, D-036) -----------------------------------------------------------

#include <ayana/scene/SceneDelta.h>

TEST_CASE("scene deltas: changed entities only, and they undo and redo exactly") {
    const Scene original = Scene::makeDefault();
    Scene edited = original;
    const EntityId cube = [&] {
        for (const EntityId e : edited.all())
            if (edited.name(e) == "Cube") return e;
        return kNoEntity;
    }();
    REQUIRE(cube != kNoEntity);
    edited.get<MeshRenderer>(cube)->material.roughness = 0.9f;
    SceneDelta d = diffScenes(original, edited);
    REQUIRE(d.before.size() == 1);
    CHECK(d.before[0].guid == edited.guid(cube));

    Scene undone = edited;
    applyStates(undone, d.before);
    CHECK(diffScenes(original, undone).empty());
    applyStates(undone, d.after);
    CHECK(diffScenes(edited, undone).empty());

    // Tile cells are compared too (reflection can't see them; TileLayer::operator== can).
    Scene painted = original;
    for (const EntityId e : painted.all())
        if (Tilemap* tm = painted.get<Tilemap>(e)) tm->layers[1].set(40, 40, 3);
    CHECK(diffScenes(original, painted).before.size() == 1);
}

TEST_CASE("scene deltas restore deleted subtrees with their Guids, order and parents") {
    Scene a;
    const EntityId root = a.create("Root");
    const EntityId x = a.create("X", root);
    a.create("X child", x);
    const EntityId y = a.create("Y", root);
    a.create("Z", root);
    a.set(y, Light{});
    Scene b = a;
    b.destroy(b.find(a.guid(x)));                          // delete a subtree
    b.remove<Light>(b.find(a.guid(y)));                    // remove a component
    b.setParent(b.find(a.guid(y)), kNoEntity);             // reparent
    b.create("New", b.find(a.guid(root)));                 // create
    const SceneDelta d = diffScenes(a, b);
    Scene c = b;
    applyStates(c, d.before);
    CHECK(diffScenes(a, c).empty());
    CHECK(c.name(c.children(c.find(a.guid(root)))[0]) == "X"); // back in its place
    CHECK(c.has<Light>(c.find(a.guid(y))));
    applyStates(c, d.after);
    CHECK(diffScenes(b, c).empty());
}

TEST_CASE("scene deltas: randomized edits always round-trip") {
    std::mt19937 rng(7);
    for (int round = 0; round < 30; ++round) {
        Scene a = Scene::makeDefault();
        Scene b = a;
        for (int op = 0; op < 8; ++op) {
            const std::vector<EntityId> all = b.all();
            const EntityId e = all[rng() % all.size()];
            switch (rng() % 7) {
            case 0: b.destroy(e); break;
            case 1: b.create("New", rng() % 2 ? e : kNoEntity); break;
            case 2: b.transform(e).position.x += 1.0f; break;
            case 3: b.setParent(e, all[rng() % all.size()], kNoEntity, rng() % 2 == 0); break;
            case 4: b.has<Light>(e) ? (void)b.remove<Light>(e) : (void)b.set<Light>(e); break;
            case 5: b.duplicate(e); break;
            case 6: b.setParent(e, b.parent(e), b.children(b.parent(e)).front(), false); break; // reorder
            }
        }
        const SceneDelta d = diffScenes(a, b);
        Scene undone = b;
        applyStates(undone, d.before);
        CHECK_MESSAGE(diffScenes(a, undone).empty(), "round ", round);
        applyStates(undone, d.after);
        CHECK_MESSAGE(diffScenes(b, undone).empty(), "round ", round);
    }
}

// --- Prefabs (D-037) ------------------------------------------------------------------------

#include <ayana/scene/Prefab.h>

namespace {

// A temporary project folder with an asset database.
struct PrefabProject {
    std::filesystem::path dir;
    assets::AssetDatabase db;
    PrefabProject() {
        dir = std::filesystem::temp_directory_path() / ("ayana-prefab-test-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(dir / "Prefabs");
        std::ofstream(dir / "Textures.png") << "png";
        REQUIRE(db.open(dir));
    }
    ~PrefabProject() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    void save(const Scene& prefab, const char* path) {
        std::string error;
        REQUIRE_MESSAGE(saveSceneFile(prefab, db.absolutePath(path), &error, &db), error);
        db.refresh();
    }
    PrefabProject(const PrefabProject&) = delete;
    PrefabProject& operator=(const PrefabProject&) = delete;
};

EntityId named(const Scene& s, const char* name) {
    for (const EntityId e : s.all())
        if (s.name(e) == name) return e;
    return kNoEntity;
}

} // namespace

TEST_CASE("prefabs: make, instantiate, save overrides only, reload from the prefab") {
    PrefabProject p;
    Scene s("Level");
    const EntityId coin = s.create("Coin");
    s.set(coin, SpriteRenderer{.texture = "Textures.png", .fps = 8.0f});
    s.set(coin, Collider2D{.shape = ColliderShape2D::Circle, .radius = 0.3f, .sensor = true});
    const EntityId glow = s.create("Glow", coin);
    s.set(glow, Light{});
    s.transform(coin).position = {5, 1, 0};
    p.save(makePrefab(s, coin, "Prefabs/Coin.prefab"), "Prefabs/Coin.prefab");
    CHECK(instanceRoot(s, glow) == coin); // the original objects are now an instance
    CHECK(instanceEntities(s, coin).size() == 2);

    PrefabLibrary lib(&p.db);
    const Scene* prefab = lib.get("Prefabs/Coin.prefab");
    REQUIRE(prefab);
    CHECK(prefab->transform(prefab->roots().front()).position.x == 0.0f); // the root position isn't part of it

    // A second instance, with an override.
    const EntityId second = instantiatePrefab(s, *prefab, "Prefabs/Coin.prefab", kNoEntity);
    s.transform(second).position = {9, 1, 0};
    s.get<SpriteRenderer>(second)->fps = 12.0f;
    CHECK(isOverridden(s, second, *prefab, *reflect::registry().get<SpriteRenderer>(),
                       reflect::registry().get<SpriteRenderer>()->field("fps")));
    CHECK_FALSE(isOverridden(s, second, *prefab, *reflect::registry().get<Collider2D>()));

    const std::string text = writeScene(s, &p.db, &lib);
    CHECK(text.find("prefab @") != std::string::npos);
    CHECK(text.find("fps 12") != std::string::npos);
    CHECK(text.find("radius") == std::string::npos); // not overridden: not saved
    CHECK(text.find("Glow") == std::string::npos);   // parts without overrides aren't written at all

    std::string error;
    auto loaded = readScene(text, &error, &p.db, nullptr, &lib);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(loaded->size() == 4);
    CHECK(writeScene(*loaded, &p.db, &lib) == text);
    CHECK(diffScenes(s, *loaded).empty()); // same Guids, same values

    // Change the prefab on disk: instances follow, except where they override.
    Scene changed = *prefab;
    const EntityId root = changed.roots().front();
    changed.get<SpriteRenderer>(root)->fps = 4.0f;
    changed.get<Collider2D>(root)->radius = 0.5f;
    p.save(changed, "Prefabs/Coin.prefab");
    loaded = readScene(text, &error, &p.db, nullptr, &lib);
    REQUIRE(loaded);
    const EntityId a = loaded->find(s.guid(coin));
    const EntityId b = loaded->find(s.guid(second));
    CHECK(loaded->get<SpriteRenderer>(a)->fps == 4.0f);
    CHECK(loaded->get<SpriteRenderer>(b)->fps == 12.0f); // overridden
    CHECK(loaded->get<Collider2D>(a)->radius == 0.5f);
    CHECK(loaded->get<Collider2D>(b)->radius == 0.5f);
    CHECK(loaded->transform(b).position.x == 9.0f);
}

TEST_CASE("prefabs: removed parts and components, added objects, missing prefab") {
    PrefabProject p;
    Scene s;
    const EntityId root = s.create("Enemy");
    s.set<RigidBody2D>(root);
    s.create("Eye", root);
    s.create("Hat", root);
    p.save(makePrefab(s, root, "Prefabs/Enemy.prefab"), "Prefabs/Enemy.prefab");
    PrefabLibrary lib(&p.db);

    s.destroy(named(s, "Hat"));              // a removed part
    s.remove<RigidBody2D>(root);             // a removed component
    s.set<Light>(named(s, "Eye"));           // an added component
    s.create("Sword", root);                 // an added object
    const std::string text = writeScene(s, &p.db, &lib);
    CHECK(text.find("removedParts") != std::string::npos);
    CHECK(text.find("removedComponent RigidBody2D") != std::string::npos);
    std::string error;
    const auto loaded = readScene(text, &error, &p.db, nullptr, &lib);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(diffScenes(s, *loaded).empty());
    CHECK(named(*loaded, "Hat") == kNoEntity);

    // Without the prefab the saved values are kept (with a warning) and the links survive.
    std::filesystem::remove(p.dir / "Prefabs/Enemy.prefab");
    p.db.refresh();
    PrefabLibrary empty(&p.db);
    std::vector<std::string> warnings;
    const auto orphan = readScene(text, &error, &p.db, &warnings, &empty);
    REQUIRE_MESSAGE(orphan, error);
    CHECK_FALSE(warnings.empty());
    CHECK(orphan->has<PrefabLink>(orphan->find(s.guid(root))));
}

TEST_CASE("prefabs: duplicate, revert, apply and update instances") {
    PrefabProject p;
    Scene s;
    const EntityId root = s.create("Crate");
    s.set(root, Collider2D{.density = 2.0f});
    s.create("Label", root);
    p.save(makePrefab(s, root, "Prefabs/Crate.prefab"), "Prefabs/Crate.prefab");
    PrefabLibrary lib(&p.db);
    const Scene* prefab = lib.get("Prefabs/Crate.prefab");
    REQUIRE(prefab);

    // A duplicated instance is a separate instance (its parts link to its own root).
    const EntityId copy = s.duplicate(root);
    REQUIRE(instanceEntities(s, copy).size() == 2);
    CHECK(instanceRoot(s, s.children(copy).front()) == copy);
    // ... and survives a save/load round trip (its parts don't have derived Guids).
    std::string error;
    const auto loaded = readScene(writeScene(s, &p.db, &lib), &error, &p.db, nullptr, &lib);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(diffScenes(s, *loaded).empty());

    // Revert: values back to the prefab, removed parts back; the root keeps its place.
    s.get<Collider2D>(copy)->density = 9.0f;
    s.transform(copy).position = {3, 0, 0};
    s.destroy(s.children(copy).front());
    revertInstance(s, copy, *prefab);
    CHECK(s.get<Collider2D>(copy)->density == 2.0f);
    CHECK(s.children(copy).size() == 1);
    CHECK(s.transform(copy).position.x == 3.0f);

    // Apply: the instance becomes the prefab; other instances follow where they don't override.
    s.get<Collider2D>(root)->density = 5.0f;
    s.create("Added", root);
    const Scene oldPrefab = *prefab;
    const Scene applied = prefabFromInstance(s, root);
    p.save(applied, "Prefabs/Crate.prefab");
    CHECK(updatePrefabInstances(s, "Prefabs/Crate.prefab", oldPrefab, *lib.get("Prefabs/Crate.prefab")) == 2);
    CHECK(s.get<Collider2D>(copy)->density == 5.0f);
    CHECK(s.children(copy).size() == 2); // the new part arrived
    CHECK(instanceRoot(s, named(s, "Added")) == root); // the added object is a part now

    // Applying an instance with another name doesn't rename the other instances.
    s.info(copy).name = "Crate (2)";
    s.get<Collider2D>(copy)->density = 7.0f;
    const Scene before2 = *lib.get("Prefabs/Crate.prefab");
    p.save(prefabFromInstance(s, copy), "Prefabs/Crate.prefab");
    updatePrefabInstances(s, "Prefabs/Crate.prefab", before2, *lib.get("Prefabs/Crate.prefab"));
    CHECK(s.name(root) == "Crate");
    CHECK(s.name(copy) == "Crate (2)");
    CHECK(s.get<Collider2D>(root)->density == 7.0f);
}

TEST_CASE("prefabs: a save within the same clock tick reloads the prefab (D-162)") {
    // On Windows two saves within about 15.6 ms get the same write time; the test above failed now and then on
    // that. Here the write time is set back by hand.
    PrefabProject p;
    Scene s;
    const EntityId root = s.create("Crate");
    s.set(root, Collider2D{.density = 2.0f});
    p.save(makePrefab(s, root, "Prefabs/Crate.prefab"), "Prefabs/Crate.prefab");
    PrefabLibrary lib(&p.db);
    REQUIRE(lib.get("Prefabs/Crate.prefab"));
    const auto time = std::filesystem::last_write_time(p.dir / "Prefabs/Crate.prefab");

    s.get<Collider2D>(root)->density = 5.0f;
    std::string error;
    REQUIRE_MESSAGE(saveSceneFile(prefabFromInstance(s, root), p.db.absolutePath("Prefabs/Crate.prefab"), &error, &p.db),
                    error);
    std::filesystem::last_write_time(p.dir / "Prefabs/Crate.prefab", time);
    p.db.refresh();
    const Scene* now = lib.get("Prefabs/Crate.prefab");
    REQUIRE(now);
    CHECK(now->get<Collider2D>(now->roots().front())->density == 5.0f);
}

TEST_CASE("bloom in 3D comes from the game's 3D camera") {
    scene::Scene s;
    const auto camera = [&](const char* name, scene::CameraComponent::Mode mode, float strength) {
        const scene::EntityId id = s.create(name);
        scene::CameraComponent c;
        c.mode = mode;
        c.bloomStrength = strength;
        c.bloomSpread = strength * 0.1f;
        s.set(id, c);
        return id;
    };
    camera("2D", scene::CameraComponent::Mode::Orthographic2D, 1.0f);
    camera("First", scene::CameraComponent::Mode::Perspective, 2.0f);
    const scene::EntityId second = camera("Second", scene::CameraComponent::Mode::Perspective, 3.0f);
    render::RenderWorld world;
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.bloomStrength == 1.0f);
    CHECK(world.bloomStrength3D == 2.0f);
    CHECK(world.bloomSpread3D == doctest::Approx(0.2f));
    s.cameraEffects().main = second; // a script picked it
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.bloomStrength3D == 3.0f);
    CHECK(world.bloomStrength == 1.0f);
}

TEST_CASE("3D cameras: the view follows the object's whole turn, and a ray goes through what's drawn there") {
    scene::Scene s;
    const scene::EntityId rig = s.create("Rig"), eye = s.create("Eye");
    s.setParent(eye, rig, scene::kNoEntity, false);
    s.transform(rig).position = {1, 2, 3};
    s.transform(rig).rotation = math::quat::fromEuler({0.3f, -1.1f, 0.0f});
    s.transform(rig).scale = {2, 1, 0.5f}; // skews what's under it
    s.transform(eye).position = {0.5f, 0, 1};
    s.transform(eye).rotation = math::quat::fromEuler({-0.2f, 0.4f, 0.8f});
    scene::CameraComponent lens;
    for (const auto mode : {scene::CameraComponent::Mode::Perspective, scene::CameraComponent::Mode::Orthographic3D}) {
        lens.mode = mode;
        s.set(eye, lens);
        render::Camera camera;
        REQUIRE(s.applyMainCamera(camera));
        CHECK_FALSE(s.hasCamera2D());
        const math::mat4 w = s.worldMatrix(eye);
        CHECK(math::length(camera.position - w.cols[3].xyz()) < 1e-5f);
        CHECK(math::length(camera.forward() + math::normalize(w.cols[2].xyz())) < 1e-4f);
        CHECK(std::abs(math::dot(camera.right(), camera.up())) < 1e-5f);
        CHECK(std::abs(camera.right().y) > 0.1f); // it leans: the horizon isn't level
        CHECK(camera.orthoHeight == (mode == scene::CameraComponent::Mode::Orthographic3D ? lens.viewHeight : 0.0f));
        for (const math::vec2 at : {math::vec2{0, 0}, math::vec2{-0.9f, 0.4f}, math::vec2{0.7f, -1.0f}}) {
            const render::ViewRay ray = camera.ray(at, 1.6f);
            CHECK(math::length(ray.direction) == doctest::Approx(1.0f));
            for (const float far : {0.0f, 3.0f, 60.0f}) {
                const math::vec4 clip = camera.projection(1.6f) * camera.view() * math::vec4(ray.origin + ray.direction * far, 1.0f);
                CHECK(clip.x / clip.w == doctest::Approx(at.x).epsilon(0.001));
                CHECK(clip.y / clip.w == doctest::Approx(at.y).epsilon(0.001));
                if (far == 0.0f) CHECK(clip.z / clip.w == doctest::Approx(1.0f).epsilon(0.001)); // the near plane
            }
        }
        // Leveled, as the Scene view has it: looking the same way, upright.
        const math::vec3 ahead = camera.forward();
        camera.level();
        CHECK(math::length(camera.forward() - ahead) < 1e-4f);
        CHECK(std::abs(camera.right().y) < 1e-5f);
    }
}

TEST_CASE("decals: a scene's go to the renderer, with their box, order and angle, and a mesh can refuse them") { // D-360
    scene::Scene s;
    const scene::EntityId dirt = s.create("Dirt"), off = s.create("Off"), clean = s.create("Clean"), wall = s.create("Wall");
    s.transform(dirt).position = {1, 2, 3};
    s.transform(dirt).scale = {2, 1, 1};
    s.set<scene::Decal>(dirt, {.color = {1, 0, 0, 0.5f}, .size = {1, 3, 0.5f}, .cover = 0.25f, .maxAngle = 60.0f, .order = 4, .fadeDistance = -1.0f});
    s.set<scene::Decal>(off, {.enabled = false});
    s.set<scene::MeshRenderer>(clean, {.decals = false});
    s.set<scene::MeshRenderer>(wall, {});
    render::RenderWorld world;
    s.buildRenderWorld(world, nullptr, nullptr);
    REQUIRE(world.decals.size() == 1);
    const render::DecalDraw& d = world.decals[0];
    CHECK(math::length(math::transformPoint(d.box, {0.5f, 0.5f, 0.5f}) - math::vec3{2.0f, 3.5f, 3.25f}) < 1e-4f);
    CHECK(d.opacity == 0.5f);
    CHECK(d.color.x == doctest::Approx(1.0f));
    CHECK(d.cover == 0.25f);
    CHECK(d.minCosine == doctest::Approx(0.5f));
    CHECK(d.order == 4);
    CHECK(d.fadeDistance == 0.0f);
    REQUIRE(world.draws.size() == 2);
    CHECK(world.draws[0].decals != world.draws[1].decals);
    s.set<scene::Decal>(dirt, {.enabled = false});
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.decals.empty());
}

TEST_CASE("the sky and fog of a 3D scene come from its first Sky and Fog, and go with it") {
    scene::Scene s;
    const scene::EntityId off = s.create("Off"), sky = s.create("Sky"), other = s.create("Other");
    s.set<scene::Environment3D>(off, {.enabled = false, .fogDensity = 0.9f});
    s.set<scene::Environment3D>(sky, {.skyTop = {1.0f, 0.5f, 0.0f}, .clouds = 3.0f, .ambientSky = {1, 1, 1}, .ambientStrength = 2.0f, .fogDensity = 0.02f, .fogLight = 3.0f, .fogLightRange = 0.0f, .fogPatches = 4.0f, .sunShafts = -1.0f});
    s.set<scene::Light>(s.create("Lamp"), {.kind = scene::Light::Kind::Point, .inFog = 2.5f});
    s.set<scene::Environment3D>(other, {.fogDensity = 0.5f});
    render::RenderWorld world;
    const render::RenderWorld plain;
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.environment.fogDensity == 0.02f);
    CHECK(world.environment.skyTop.x == doctest::Approx(1.0f));
    CHECK(world.environment.skyTop.y == doctest::Approx(0.2140f).epsilon(0.001)); // sRGB to linear
    CHECK(world.environment.clouds == 1.0f);
    CHECK(world.environment.sunShafts == 0.0f);
    CHECK(world.environment.fogLight == 3.0f); // D-359
    CHECK(world.environment.fogLightRange == 1.0f);
    CHECK(world.environment.fogPatches == 1.0f);
    REQUIRE(world.lights.size() == 1);
    CHECK(world.lights[0].inFog == 2.5f);
    CHECK(world.skyAmbient.x == doctest::Approx(2.0f));
    s.destroy(sky);
    s.destroy(other);
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.environment.fogDensity == 0.0f);
    CHECK(world.environment.fogLight == 0.0f);
    CHECK(world.environment.skyTop == plain.environment.skyTop);
    CHECK(world.skyAmbient == plain.skyAmbient);
}

TEST_CASE("the look of a 3D scene comes from its first Post Processing, and goes with it") {
    scene::Scene s;
    const scene::EntityId off = s.create("Off"), look = s.create("Look");
    s.set<scene::PostProcessing3D>(off, {.enabled = false, .exposure = 5.0f});
    s.set<scene::PostProcessing3D>(look, {.exposure = -20.0f, .contrast = 1.2f, .saturation = 9.0f, .filter = {1.0f, 0.5f, 1.0f}});
    render::RenderWorld world;
    CHECK(!world.post.grades());
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.post.grades());
    CHECK(world.post.exposure == -10.0f); // as far as it goes
    CHECK(world.post.contrast == 1.2f);
    CHECK(world.post.saturation == 2.0f);
    CHECK(world.post.filter.y == doctest::Approx(0.2140f).epsilon(0.001)); // sRGB to linear
    // The finish (D-353): each counts by itself, within its limits; a look that isn't there is none.
    s.set<scene::PostProcessing3D>(look, {});
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(!world.post.grades());
    s.set<scene::PostProcessing3D>(look, {.look = "Looks/none.png", .vignette = 3.0f});
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(world.post.grades());
    CHECK(world.post.vignette == 1.0f);
    CHECK(world.post.lookSize == 0);
    s.info(look).active = false;
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(!world.post.grades());
}

TEST_CASE("world matrices: kept while nothing changes, and right whatever does") {
    scene::Scene s;
    std::mt19937 rng(7);
    const auto random = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
    const auto pick = [&](const std::vector<scene::EntityId>& of) { return of[std::uniform_int_distribution<usize>(0, of.size() - 1)(rng)]; };
    const auto plain = [&](const scene::Scene& of, scene::EntityId id) { // as it's defined
        math::mat4 m = math::mat4::identity();
        for (scene::EntityId e = id; of.exists(e); e = of.parent(e)) m = of.transform(e).local() * m;
        return m;
    };
    const auto right = [&](const scene::Scene& of) {
        for (const scene::EntityId id : of.all()) {
            const math::mat4 a = of.worldMatrix(id), b = plain(of, id);
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    if (std::abs(a.cols[c][r] - b.cols[c][r]) > 1e-3f * (1.0f + std::abs(b.cols[c][r]))) return false;
        }
        return true;
    };
    for (int i = 0; i < 60; ++i) s.create("Object", i < 5 ? scene::kNoEntity : pick(s.all()));
    CHECK(right(s));
    const u64 made = s.worldMatricesMade();
    CHECK(made == 60); // one each, however deep
    CHECK(right(s));
    CHECK(s.worldMatricesMade() == made);
    for (int round = 0; round < 400; ++round) {
        const std::vector<scene::EntityId> all = s.all();
        const scene::EntityId id = pick(all);
        switch (round % 8) {
        case 0: s.transform(id).position = {random(-5, 5), random(-5, 5), random(-5, 5)}; break;
        case 1: s.transform(id).rotation = math::quat::fromEuler({random(-1, 1), random(-3, 3), random(-1, 1)}); break;
        case 2: s.transform(id).scale.x = random(0.5f, 1.5f); break;
        case 3: s.setParent(id, pick(all), scene::kNoEntity, false); break;
        case 4: if (id != all.front()) s.destroy(id); break; // its place is used again, by the next
        case 5: for (int i = 0; i < 3; ++i) s.create("New", pick(s.all())); break;
        case 6: { // written through a reference after the matrix was asked for, as the editor does
            scene::Transform& held = s.transform(id);
            if (!right(s)) FAIL("wrong before a held reference changes");
            held.position.y += 1.0f;
            break;
        }
        default: s.setWorldRotation(id, math::quat::fromEuler({0, random(-3, 3), 0})); break;
        }
        if (!right(s)) FAIL("wrong after round " << round);
        if (round == 200) { // undo and Play mode put a copy back in place
            const scene::Scene copy = s;
            CHECK(right(copy));
            s.transform(id == all.front() ? id : all.front()).position.x += 3.0f;
            CHECK(right(s));
            s = copy;
            CHECK(right(s));
            break;
        }
    }
}

TEST_CASE("world matrices: the render world checks each object once, and only works out what moved") {
    scene::Scene s;
    const scene::EntityId still = s.create("Still"), root = s.create("Root"), mid = s.create("Mid", root);
    std::vector<scene::EntityId> leaves;
    for (int i = 0; i < 50; ++i) {
        leaves.push_back(s.create("Leaf", i < 40 ? mid : still));
        s.set<scene::MeshRenderer>(leaves.back(), {});
    }
    render::RenderWorld world;
    s.buildRenderWorld(world, nullptr, nullptr);
    const u64 made = s.worldMatricesMade();
    s.transform(mid).position.x = 4.0f;
    world.clear();
    s.buildRenderWorld(world, nullptr, nullptr);
    CHECK(s.worldMatricesMade() == made + 41); // mid and its forty
    REQUIRE(world.draws.size() == 50);
    CHECK(world.draws[0].model.cols[3].x == 0.0f);
    CHECK(world.draws[49].model.cols[3].x == 4.0f);
    s.transform(leaves[0]).position.x = 1.0f; // after a pass, changes count at once again
    CHECK(s.worldMatrix(leaves[0]).cols[3].x == 5.0f);
}

// Run in Release: build/macos-release/bin/ayana_tests -tc="scene benchmark*" --no-skip
TEST_CASE("scene benchmark: 50,000 objects, ten deep" * doctest::skip()) {
    scene::Scene s;
    std::vector<scene::EntityId> all, roots;
    for (int i = 0; i < 5000; ++i) {
        scene::EntityId under = scene::kNoEntity;
        for (int d = 0; d < 10; ++d) {
            under = s.create("Part", under);
            s.transform(under).position = {static_cast<float>(i % 70), 0.5f, static_cast<float>(d)};
            s.transform(under).rotation = math::quat::fromEuler({0.1f, 0.2f * static_cast<float>(d), 0});
            s.set<scene::MeshRenderer>(under, {});
            if (d == 0) roots.push_back(under);
            all.push_back(under);
        }
    }
    const auto time = [](const std::string& what, int rounds, auto&& work) {
        const auto from = std::chrono::steady_clock::now();
        for (int i = 0; i < rounds; ++i) work(i);
        MESSAGE(what << ": " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() / rounds << " ms");
    };
    float sum = 0.0f;
    const auto every = [&] { for (const scene::EntityId id : all) sum += s.worldMatrix(id).cols[3].x; };
    render::RenderWorld world;
    time("every matrix, nothing moves", 20, [&](int) { every(); });
    time("every matrix, all of them move", 20, [&](int i) { for (const scene::EntityId r : roots) s.transform(r).position.y = static_cast<float>(i); every(); });
    time("the render world, nothing moves", 20, [&](int) { world.clear(); s.buildRenderWorld(world, nullptr, nullptr); });
    time("the render world, 1 in 50 trees moves", 20, [&](int i) { for (usize k = 0; k < roots.size(); k += 50) s.transform(roots[k]).position.y = static_cast<float>(i); world.clear(); s.buildRenderWorld(world, nullptr, nullptr); });
    CHECK(std::isfinite(sum));
}

TEST_CASE("a prefab doesn't take an object's eye and lock, but keeps a UI element's (D-390)") {
    Scene s{"Test"};
    const EntityId crate = s.create("Crate"), canvas = s.create("Menu"), title = s.create("Title", canvas);
    s.set(crate, UiEditorFlags{.hide = true, .locked = true});
    s.set<UiCanvas>(canvas);
    s.set<UiRect>(title);
    s.set(title, UiEditorFlags{.hide = true});
    const Scene prefab = makePrefab(s, crate, "Prefabs/Crate.prefab");
    CHECK_FALSE(prefab.has<UiEditorFlags>(prefab.roots().front()));
    CHECK(s.get<UiEditorFlags>(crate)->locked); // the one it was made from keeps them
    const Scene menu = makePrefab(s, canvas, "UI/Menu.ui");
    CHECK(menu.has<UiEditorFlags>(menu.children(menu.roots().front()).front()));
}

TEST_CASE("every component that can be added says what it's for (D-396)") {
    registerReflection();
    for (const reflect::TypeInfo* t : reflect::registry().components()) {
        if (t->attributes.flag("Hidden") || t->name.find("Test") == 0) continue; // the reflection tests' own
        const std::string_view help = t->attributes.text("Tooltip");
        INFO(t->displayName);
        CHECK(help.size() > 10);
        CHECK(help.size() < 200); // a tooltip, not a page
        CHECK(help.ends_with('.'));
    }
}
