#include <ayana/scene/Scene.h>
#include <ayana/reflect/Registry.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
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
    CHECK(loaded->get<LuaScript>(player)->path == "Scripts/player.lua");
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
    std::string error;
    const auto main = loadSceneFile(dir / "Main.scene", &error);
    REQUIRE_MESSAGE(main, error);
    usize coins = 0, enemies = 0;
    bool player = false, camera2D = false;
    for (const EntityId e : main->all()) {
        const std::string& tag = main->info(e).tag;
        coins += tag == "Collectible";
        enemies += tag == "Enemy";
        player |= tag == "Player" && main->has<LuaScript>(e) && main->has<RigidBody2D>(e);
        const CameraComponent* cam = main->get<CameraComponent>(e);
        camera2D |= cam && cam->mode == CameraComponent::Mode::Orthographic2D;
    }
    CHECK(player);
    CHECK(camera2D);
    CHECK(coins >= 10);
    CHECK(enemies >= 2);
    const auto showcase = loadSceneFile(dir / "Showcase3D.scene", &error);
    REQUIRE_MESSAGE(showcase, error);
    CHECK(showcase->size() >= 5);
}

TEST_CASE("scene components are reflected") {
    ayana::scene::registerReflection();
    const ayana::reflect::Registry& r = ayana::reflect::registry();
    CHECK(r.validate().empty());
    for (const char* name : {"EntityInfo", "Hierarchy", "Transform", "MeshRenderer", "Light", "CameraComponent",
                             "SpriteRenderer", "RigidBody2D", "Collider2D", "AudioSource", "LuaScript", "Rotator",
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
