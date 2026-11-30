// The generated C ABI (ayana_api.h) and the C++ module wrappers over it (ayana/module/Api.g.h), against a real
// scene (D-054). C# goes through the same table.

#include <ayana/module/Api.g.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/CApi.h>
#include <doctest/doctest.h>

#include <string>
#include <string_view>

using namespace ayana;

namespace {

std::string str(AyanaString s) { return std::string(s.data, s.size); }
AyanaString in(std::string_view s) { return {s.data(), s.size()}; }

struct Game {
    scene::Scene scene{"Test"};
    scripting::api::Context ctx;
    const AyanaApi* api = scripting::cApi();
    AyanaContext* c = nullptr;
    scene::EntityId player;
    Game() {
        scene::registerReflection();
        ctx.scene = &scene;
        c = scripting::toC(ctx);
        player = scene.create("Player");
        scene.set(player, scene::SpriteRenderer{});
        scene.info(player).tag = "Hero";
        scene.create("Sword", player);
    }
};

} // namespace

TEST_CASE("the C ABI table: version, API functions, errors") {
    Game g;
    const AyanaApi* a = g.api;
    REQUIRE(a);
    CHECK(a->version == AYANA_API_VERSION);
    CHECK(a->size == sizeof(AyanaApi));
    const AyanaEntity p = g.player.bits();

    CHECK(str(a->entity_name(g.c, p)) == "Player");
    a->entity_set_name(g.c, p, in("Hero"));
    CHECK(g.scene.name(g.player) == "Hero");
    a->entity_set_position(g.c, p, AyanaVec3{1, 2, 3});
    const AyanaVec3 pos = a->entity_position(g.c, p);
    CHECK(pos.x == 1.0f);
    CHECK(pos.z == 3.0f);

    // Optional results: bool + out.
    AyanaEntity found = AYANA_NULL_ENTITY;
    CHECK(a->scene_find(g.c, in("Hero"), &found));
    CHECK(found == p);
    CHECK_FALSE(a->scene_find(g.c, in("Nobody"), &found));
    CHECK(a->entity_find_child(g.c, p, in("Sword"), &found));
    // Lists.
    const AyanaEntityList tagged = a->scene_find_all(g.c, in("Hero"));
    REQUIRE(tagged.size == 1);
    CHECK(tagged.data[0] == p);
    // Optional parameters: pointers.
    const float fps = 24.0f;
    a->entity_play(g.c, p, 2, 4, &fps);
    CHECK(g.scene.get<scene::SpriteRenderer>(g.player)->fps == 24.0f);
    a->entity_play(g.c, p, 2, 4, nullptr); // keeps the sprite's fps
    CHECK(g.scene.get<scene::SpriteRenderer>(g.player)->fps == 24.0f);

    // Errors: recorded, returned once, defaults returned.
    CHECK(str(a->take_error(g.c)).empty());
    a->entity_set_velocity(g.c, p, AyanaVec3{1, 0, 0}); // no Rigidbody 2D
    CHECK(str(a->take_error(g.c)).find("has no Rigidbody 2D") != std::string::npos);
    CHECK(str(a->take_error(g.c)).empty());
    g.scene.destroy(g.player);
    CHECK(str(a->entity_name(g.c, p)).empty());
    CHECK(str(a->take_error(g.c)) == "the entity was destroyed");
}

TEST_CASE("the C ABI table: component field accessors") {
    Game g;
    const AyanaApi* a = g.api;
    const AyanaEntity p = g.player.bits();
    a->SpriteRenderer_set_fps(g.c, p, 12.0f);
    CHECK(a->SpriteRenderer_get_fps(g.c, p) == 12.0f);
    CHECK(g.scene.get<scene::SpriteRenderer>(g.player)->fps == 12.0f);
    a->SpriteRenderer_set_texture(g.c, p, in("Textures/hero.png"));
    CHECK(str(a->SpriteRenderer_get_texture(g.c, p)) == "Textures/hero.png");
    a->Transform_set_scale(g.c, p, AyanaVec3{2, 2, 2});
    CHECK(g.scene.transform(g.player).scale.x == 2.0f);
    // Enums are their index.
    g.scene.set(g.player, scene::Collider2D{});
    a->Collider2D_set_shape(g.c, p, 1);
    CHECK((g.scene.get<scene::Collider2D>(g.player)->shape == scene::ColliderShape2D::Circle));
    CHECK(a->Collider2D_get_shape(g.c, p) == 1);
    // A missing component is an error.
    CHECK(a->Light_get_intensity(g.c, p) == 0.0f);
    CHECK(str(a->take_error(g.c)) == "'Player' has no Light");
}

TEST_CASE("the C++ module wrappers") {
    Game g;
    module::bind(g.api, g.c);
    // Particles (D-088).
    scene::ParticleEmitter2D sparks;
    sparks.rate = 0.0f;
    g.scene.set(g.player, sparks);
    module::Entity{g.player.bits()}.emit(4);
    CHECK(module::Entity{g.player.bits()}.particle_count() == 4);
    CHECK(g.api->entity_particle_count(g.c, g.player.bits()) == 4);
    static std::string lastError;
    module::detail::onError = [](std::string_view e) { lastError = e; };
    const auto hero = module::scene::find("Player");
    REQUIRE(hero);
    CHECK(hero->bits == g.player.bits());
    hero->set_name("Knight");
    CHECK(hero->name() == "Knight");
    hero->set_position({4, 5, 0});
    CHECK(hero->position().y == 5.0f);
    const auto sword = hero->find_child("Sword");
    REQUIRE(sword);
    CHECK(sword->parent()->bits == hero->bits);
    CHECK(module::scene::find_all("Hero").size() == 1);
    const auto sprite = hero->getSpriteRenderer();
    REQUIRE(sprite);
    sprite->set_fps(30.0f);
    CHECK(sprite->fps() == 30.0f);
    CHECK_FALSE(hero->getLight());
    CHECK(hero->add("Light"));
    CHECK(hero->getLight());
    CHECK_FALSE(module::physics::raycast({0, 0, 0}, {1, 0, 0})); // no physics: no hit
    // Errors reach the module's handler; the call returns a default value.
    CHECK(hero->getLight()->intensity() > 0.0f);
    hero->set_velocity({1, 0, 0});
    CHECK(lastError.find("has no Rigidbody 2D") != std::string::npos);
    module::detail::onError = nullptr;
}
