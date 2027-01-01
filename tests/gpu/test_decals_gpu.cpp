// Decals (TODO 5.9, D-360), on every backend: a picture lands on what's in its box, the right way up, and nowhere else.
#include "../AnimatedModel.h"
#include "Room.h"

#include <ayana/render/ModelCache.h>
#include <ayana/scene/Animation3D.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <filesystem>

using namespace ayana;
using math::vec3;
using test::Picture;
using test::Room;

namespace {

// 64 x 64: red at the top left, green at the top right, blue at the bottom left, and see-through at the bottom right.
rhi::TextureHandle quarters(rhi::Device& d) {
    std::vector<u8> p(64 * 64 * 4);
    for (u32 y = 0; y < 64; ++y)
        for (u32 x = 0; x < 64; ++x) {
            u8* c = &p[(y * 64 + x) * 4];
            const bool right = x >= 32, low = y >= 32;
            c[0] = !right && !low ? 255 : 0;
            c[1] = right && !low ? 255 : 0;
            c[2] = !right && low ? 255 : 0;
            c[3] = right && low ? 0 : 255;
        }
    return d.createTexture({.width = 64, .height = 64, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = p.data()});
}
rhi::TextureHandle plain(rhi::Device& d, std::array<u8, 4> color, rhi::Format format = rhi::Format::RGBA8UnormSrgb) {
    return d.createTexture({.format = format, .usage = rhi::TextureUsage::Sampled, .initialData = color.data()});
}

// A gray wall at z 0 that the camera looks at from +z, evenly lit: 4 units of it in view.
void wall(Room& r) {
    r.world.skyAmbient = r.world.groundAmbient = {1, 1, 1};
    r.box({0, 0, -0.5f}, {20, 20, 1}).material.baseColor = {0.2f, 0.2f, 0.2f};
    r.camera.orthoHeight = 4.0f;
    r.camera.position = {0, 0, 5};
    r.camera.lookAt({0, 0, 0});
}
math::mat4 box(vec3 at, vec3 size, math::quat turn = {}) { return math::translation(at) * math::rotation(turn) * math::scaling(size); }
bool is(vec3 c, char what) { // the color that stands out, or gray
    const float most = std::max({c.x, c.y, c.z}), least = std::min({c.x, c.y, c.z});
    if (what == '-') return most - least < 6;
    return (what == 'r' ? c.x : what == 'g' ? c.y : c.z) == most && most - least > 80;
}

} // namespace

TEST_CASE("decals: a picture lands upright on what's in its box, and only there") {
    Room r;
    REQUIRE(r.ok);
    wall(r);
    const rhi::TextureHandle picture = quarters(*r.device);
    const Picture before = r.run(2);
    CHECK(is(before.at(0.4f, 0.4f), '-'));
    r.world.decals.push_back({.box = box({0, 0, 0}, {2, 2, 0.5f}), .picture = picture, .roughness = 1.0f}); // half the view across
    Picture p = r.run(2);
    CHECK(is(p.at(0.37f, 0.37f), 'r'));
    CHECK(is(p.at(0.63f, 0.37f), 'g'));
    CHECK(is(p.at(0.37f, 0.63f), 'b'));
    CHECK(is(p.at(0.63f, 0.63f), '-')); // see-through there
    CHECK(math::length(p.at(0.63f, 0.63f) - before.at(0.63f, 0.63f)) < 4);
    CHECK(is(p.at(0.2f, 0.37f), '-')); // outside
    CHECK(is(p.at(0.37f, 0.2f), '-'));
    r.world.shading = render::Shading::Unlit; // the Scene view's
    CHECK(is(r.run(2).at(0.37f, 0.37f), 'r'));
    r.world.shading = render::Shading::Lit;
    // In front of the wall it doesn't reach it, and turned away it isn't seen.
    r.world.decals[0].box = box({0, 0, 1}, {2, 2, 0.5f});
    CHECK(is(r.run(2).at(0.37f, 0.37f), '-'));
    r.world.decals[0].box = box({0, 0, 0}, {2, 2, 0.5f}, math::quat::fromAxisAngle({0, 1, 0}, math::kPi));
    CHECK(is(r.run(2).at(0.37f, 0.37f), '-'));
    // A quarter turn to the left.
    r.world.decals[0].box = box({0, 0, 0}, {2, 2, 0.5f}, math::quat::fromAxisAngle({0, 0, 1}, math::kPi * 0.5f));
    p = r.run(2);
    CHECK(is(p.at(0.37f, 0.63f), 'r'));
    CHECK(is(p.at(0.37f, 0.37f), 'g'));
    // What takes none, and what's posed or hidden.
    r.world.decals[0].box = box({0, 0, 0}, {2, 2, 0.5f});
    r.world.draws[0].decals = false;
    CHECK(is(r.run(2).at(0.37f, 0.37f), '-'));
    r.world.draws[0].decals = true;
    r.world.decals[0].opacity = 0.0f;
    CHECK(is(r.run(2).at(0.37f, 0.37f), '-'));
    r.device->destroy(picture);
}

TEST_CASE("decals: their order, a tint, a glow, and how far they're seen") {
    Room r;
    REQUIRE(r.ok);
    wall(r);
    const rhi::TextureHandle white = plain(*r.device, {255, 255, 255, 255});
    r.world.decals = {{.box = box({0, 0, 0}, {2, 2, 0.5f}), .picture = white, .color = {1, 0, 0}, .roughness = 1.0f, .order = 1},
                      {.box = box({0, 0, 0}, {2, 2, 0.5f}), .color = {0, 0, 1}, .roughness = 1.0f}}; // without a picture: all of its box
    CHECK(is(r.run(2).at(0.5f, 0.5f), 'r'));
    r.world.decals[1].order = 2;
    CHECK(is(r.run(2).at(0.5f, 0.5f), 'b'));
    r.world.decals[1].fadeDistance = 4.0f; // the camera is 5 away
    CHECK(is(r.run(2).at(0.5f, 0.5f), 'r'));
    r.world.decals[0].fadeDistance = 5.5f; // half gone
    const vec3 half = r.run(2).at(0.5f, 0.5f);
    CHECK(half.x - half.y > 20);
    CHECK(half.y > 20);
    r.world.decals = {{.box = box({0, 0, 0}, {2, 2, 0.5f}), .color = {0, 0, 0}, .roughness = 1.0f, .glow = {0, 1, 0}}};
    r.world.skyAmbient = r.world.groundAmbient = {0, 0, 0};
    const Picture dark = r.run(2);
    CHECK(is(dark.at(0.5f, 0.5f), 'g'));
    CHECK(dark.at(0.1f, 0.1f).y < 5);
    r.device->destroy(white);
}

TEST_CASE("decals: a steep side stays clean, and bumps catch the light") {
    Room r;
    REQUIRE(r.ok);
    wall(r);
    // A block on the wall whose side is turned a quarter away, seen at an angle.
    r.box({0, 0, 0.5f}, {1, 1, 1}).material.baseColor = {0.2f, 0.2f, 0.2f};
    r.camera.orthoHeight = 4.0f;
    r.camera.position = {5, 0, 5};
    r.camera.lookAt({0, 0, 0.5f});
    r.world.decals.push_back({.box = box({0, 0, 0.5f}, {3, 3, 3}), .color = {1, 0, 0}, .roughness = 1.0f, .minCosine = 0.3f});
    const auto look = [&](const Picture& p, vec3 place) {
        const math::vec4 h = r.camera.projection(1.0f) * r.camera.view() * math::vec4(place, 1.0f);
        return p.at(h.x / h.w * 0.5f + 0.5f, 0.5f - h.y / h.w * 0.5f);
    };
    const Picture p = r.run(2);
    CHECK(is(look(p, {0, 0, 1}), 'r'));       // its front
    CHECK(is(look(p, {0.5f, 0, 0.5f}), '-')); // its side
    CHECK(is(look(p, {1.3f, 0, 0}), 'r'));    // the wall behind

    // A normal map that leans to the right turns the surface towards a sun from the right.
    const rhi::TextureHandle leaning = plain(*r.device, {230, 128, 200, 255}, rhi::Format::RGBA8Unorm);
    Room s;
    REQUIRE(s.ok);
    wall(s);
    s.world.skyAmbient = s.world.groundAmbient = {0, 0, 0};
    s.world.sun = {.direction = {-1, 0, -0.5f}, .color = {1, 1, 1}, .intensity = 3.0f};
    const rhi::TextureHandle bumps = plain(*s.device, {230, 128, 200, 255}, rhi::Format::RGBA8Unorm);
    s.world.decals.push_back({.box = box({0, 0, 0}, {2, 2, 0.5f}), .normal = bumps, .color = {0.2f, 0.2f, 0.2f}, .roughness = 0.9f, .cover = 0.0f});
    const Picture lit = s.run(2);
    CHECK(lit.at(0.5f, 0.5f).x > lit.at(0.1f, 0.5f).x + 15);
    s.device->destroy(bumps);
    r.device->destroy(leaning);
}

TEST_CASE("decals: more pictures than there's room for at first, seen from afar, in perspective") {
    Room r;
    REQUIRE(r.ok);
    wall(r);
    std::vector<rhi::TextureHandle> all;
    for (u32 i = 0; i < 20; ++i) all.push_back(plain(*r.device, {static_cast<u8>(i % 3 == 0 ? 255 : 0), static_cast<u8>(i % 3 == 1 ? 255 : 0), static_cast<u8>(i % 3 == 2 ? 255 : 0), 255}));
    r.camera.orthoHeight = 0.0f;
    r.camera.position = {0, 0, 12};
    const auto column = [&](u32 i) { return (static_cast<float>(i % 5) - 2.0f) * 1.5f; };
    const auto row = [&](u32 i) { return (static_cast<float>(i / 5) - 1.5f) * 1.5f; };
    const auto right = [&](const Picture& p, u32 n) {
        u32 good = 0;
        for (u32 i = 0; i < n; ++i) {
            const math::vec4 h = r.camera.projection(1.0f) * r.camera.view() * math::vec4(column(i), row(i), 0, 1.0f);
            good += is(p.at(h.x / h.w * 0.5f + 0.5f, 0.5f - h.y / h.w * 0.5f), "rgb"[i % 3]);
        }
        return good;
    };
    for (u32 i = 0; i < 3; ++i) r.world.decals.push_back({.box = box({column(i), row(i), 0}, {1, 1, 0.5f}), .picture = all[i], .roughness = 1.0f});
    CHECK(right(r.run(2), 3) == 3);
    for (u32 i = 3; i < 20; ++i) r.world.decals.push_back({.box = box({column(i), row(i), 0}, {1, 1, 0.5f}), .picture = all[i], .roughness = 1.0f});
    CHECK(right(r.run(2), 20) == 20); // the first ones too, in the larger array
    for (const rhi::TextureHandle t : all) r.device->destroy(t);
}

TEST_CASE("decals: cost" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    r.world.skyAmbient = {1, 1, 1};
    r.box({0, -0.5f, 0}, {100, 1, 100}).material.baseColor = {0.4f, 0.4f, 0.4f};
    r.camera.position = {0, 3, 20};
    r.camera.lookAt({0, 0, 0});
    const rhi::TextureHandle picture = quarters(*r.device);
    const auto took = [&](const char* what) {
        double ms = 0.0;
        const auto start = std::chrono::steady_clock::now();
        r.run(60, 1920, 1080, &ms);
        std::printf("%s: %.2f ms (each frame %.2f ms in all):%s\n", what, ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 60, r.parts.c_str());
    };
    took("none");
    const math::quat down = math::quat::fromAxisAngle({1, 0, 0}, -math::kPi * 0.5f);
    for (int i = 0; i < 1000; ++i) {
        r.world.decals.push_back({.box = box({static_cast<float>(i % 40) - 20.0f, 0, static_cast<float>(i / 40) * 1.4f - 18.0f}, {1.2f, 1.2f, 0.4f}, down), .picture = picture});
        if (i == 99) took("100");
    }
    took("1000");
    r.device->destroy(picture);
}

namespace {
// Columns that bend to the left at their middle (AnimatedModel.h), seen from the front, 6 units in view.
struct Columns {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "ayana_decals_on_characters";
    assets::AssetDatabase db;
    render::ModelCache models;
    scene::Scene scene;
    scene::AnimatorSystem3D animators;
    Room r;
    Columns() {
        if (!r.ok) return;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        writeAnimatedModel(dir / "column.gltf");
        db.open(dir);
        models.init(*r.device, db);
        animators.setAssets(&db);
        r.camera.orthoHeight = 6.0f;
        r.camera.position = {0, 1.5f, 9};
        r.camera.lookAt({0, 1.5f, 0});
    }
    ~Columns() {
        if (!r.ok) return;
        r.device->waitIdle();
        models.shutdown();
        std::filesystem::remove_all(dir);
    }
    scene::EntityId column(vec3 at) {
        const scene::EntityId e = scene.create("Column");
        scene::MeshRenderer m;
        m.model = "column.gltf";
        m.material.baseColor = {0.3f, 0.3f, 0.3f};
        scene.set(e, m);
        scene.set<scene::Animator3D>(e, {.clip = "Bend", .loop = false});
        scene.transform(e).position = at;
        return e;
    }
    scene::EntityId decal(scene::EntityId on, vec3 at, math::vec4 color = {0, 1, 0, 1}) {
        const scene::EntityId e = scene.create("Decal", on);
        scene.set<scene::Decal>(e, {.color = color, .size = {0.4f, 0.6f, 0.6f}, .onCharacter = true});
        scene.transform(e).position = at;
        return e;
    }
    vec3 sun{}; // which way it shines; zero: light from all around alone
    void gather() {
        scene.buildRenderWorld(r.world, nullptr, &models);
        const bool on = math::length(sun) > 0.0f;
        r.world.drawSky = r.world.drawGrid = false;
        r.world.environment.fogDensity = 0.0f;
        r.world.skyAmbient = r.world.groundAmbient = on ? vec3{} : vec3{1, 1, 1};
        r.world.sun.intensity = on ? 3.0f : 0.0f;
        if (on) r.world.sun.direction = sun;
        r.world.sun.shadows = false;
    }
    Picture draw() {
        gather();
        return r.run(2);
    }
    static vec3 at(const Picture& p, float x, float y) { return p.at(0.5f + x / 6.0f, 0.5f - (y - 1.5f) / 6.0f); }
};
} // namespace

TEST_CASE("decals on characters: they bend with the skin, and land on nothing else") {
    Columns c;
    REQUIRE(c.r.ok);
    const scene::EntityId e = c.column({0, 0, 0});
    c.scene.get<scene::Animator3D>(c.column({0.7f, 0, 0}))->clip = "Step"; // beside it, in the decal's reach; this one stays upright
    const scene::EntityId d = c.decal(e, {0, 2.5f, 0.3f});
    c.scene.get<scene::Decal>(d)->size.x = 1.6f;
    const auto green = [&](const Picture& p, float x, float y) {
        const vec3 v = Columns::at(p, x, y);
        return v.y > v.x + 60 && v.y > v.z + 60;
    };
    Picture p = c.draw(); // in the editor: at rest
    CHECK(green(p, 0, 2.5f));
    CHECK_FALSE(green(p, 0, 1.5f));
    CHECK_FALSE(green(p, 0.7f, 2.5f));
    c.scene.get<scene::Decal>(d)->size.x = 0.4f;
    for (int i = 0; i < 70; ++i) c.animators.update(c.scene, 1.0f / 60.0f);
    p = c.draw();
    CHECK(green(p, -1.5f, 1.0f));
    CHECK_FALSE(green(p, 0, 2.5f));
    CHECK_FALSE(green(p, -0.6f, 1.0f));
    CHECK_FALSE(green(p, 0.7f, 1.5f));
    c.scene.transform(e).position = {1.0f, 0.5f, 0}; // it goes along
    p = c.draw();
    CHECK(green(p, -0.5f, 1.5f));
    // Mirrored, it's still on the same side of it.
    c.scene.transform(e) = {.position = {0, 0, 0}, .scale = {-1, 1, 1}};
    p = c.draw();
    CHECK(green(p, 1.5f, 1.0f));
    c.scene.transform(e) = {};
    c.r.camera.position = {0, 1.5f, -9};
    c.r.camera.lookAt({0, 1.5f, 0});
    p = c.draw();
    CHECK_FALSE(green(p, 1.5f, 1.0f)); // its back, seen from behind
    c.r.camera.position = {0, 1.5f, 9};
    c.r.camera.lookAt({0, 1.5f, 0});

    // One that hits it where it is now, and stays there as it straightens up again.
    c.scene.get<scene::Decal>(d)->enabled = false;
    c.decal(e, {-1.0f, 1.0f, 0.3f});
    c.animators.update(c.scene, 0.0f);
    CHECK(green(c.draw(), -1.0f, 1.0f));
    c.scene.get<scene::Animator3D>(e)->clip = "Step";
    for (int i = 0; i < 90; ++i) c.animators.update(c.scene, 1.0f / 60.0f);
    p = c.draw();
    CHECK(green(p, 0, 2.0f));
    CHECK_FALSE(green(p, -1.0f, 1.0f));
    c.scene.get<scene::MeshRenderer>(e)->decals = false;
    CHECK_FALSE(green(c.draw(), 0, 2.0f));
}

TEST_CASE("decals on characters: the picture and its bumps turn with the skin, and the world's decals leave it out") {
    Columns c;
    REQUIRE(c.r.ok);
    const scene::EntityId e = c.column({0, 0, 0});
    const scene::EntityId d = c.decal(e, {0, 2.5f, 0.3f}, {1, 1, 1, 1});
    const rhi::TextureHandle picture = quarters(*c.r.device), right = plain(*c.r.device, {230, 128, 200, 255}, rhi::Format::RGBA8Unorm);
    const auto draw = [&](bool bumps) {
        c.gather();
        REQUIRE(c.r.world.ownDecals.size() == 1);
        (bumps ? c.r.world.ownDecals[0].normal : c.r.world.ownDecals[0].picture) = bumps ? right : picture;
        return c.r.run(2);
    };
    Picture p = draw(false);
    CHECK(is(Columns::at(p, -0.1f, 2.65f), 'r'));
    CHECK(is(Columns::at(p, 0.1f, 2.65f), 'g'));
    CHECK(is(Columns::at(p, -0.1f, 2.35f), 'b'));
    c.sun = {-1, 0, 0};
    const auto lit = [&](float x, float y) {
        float most = 0;
        const Picture q = draw(true);
        for (const float by : {-0.06f, 0.0f, 0.06f}) most = std::max(most, Columns::at(q, x + by, y + by).y);
        return most;
    };
    const float beside = lit(-0.1f, 2.5f);
    c.sun = {0, -1, 0};
    CHECK(lit(0, 2.5f) < 30);
    CHECK(beside > 60);
    for (int i = 0; i < 70; ++i) c.animators.update(c.scene, 1.0f / 60.0f);
    CHECK(lit(-1.5f, 0.95f) > 60); // what leaned right leans up now
    c.sun = {};
    p = draw(false);
    CHECK(is(Columns::at(p, -1.65f, 0.9f), 'r')); // a quarter turn to the left
    CHECK(is(Columns::at(p, -1.65f, 1.1f), 'g'));
    CHECK(is(Columns::at(p, -1.35f, 0.9f), 'b'));
    c.scene.get<scene::Decal>(d)->onCharacter = false;
    c.scene.transform(d).position = {-1.5f, 1.0f, 0.3f};
    c.gather();
    CHECK(c.r.world.ownDecals.empty());
    REQUIRE(c.r.world.decals.size() == 1);
    c.r.world.decals[0].picture = picture;
    const vec3 bare = Columns::at(c.r.run(2), -1.65f, 0.9f);
    c.r.world.decals.clear();
    CHECK(math::length(bare - Columns::at(c.r.run(2), -1.65f, 0.9f)) < 2.0f); // as if it weren't there
    c.r.device->waitIdle();
    c.r.device->destroy(picture);
    c.r.device->destroy(right);
}

TEST_CASE("decals on characters: what they cost" * doctest::skip()) {
    Columns c;
    REQUIRE(c.r.ok);
    for (int i = 0; i < 20; ++i) c.column({static_cast<float>(i % 5) - 2.0f, 0, -static_cast<float>(i / 5)});
    c.column({0, 0, 1});
    const scene::EntityId e = c.column({0, 0, 2});
    c.scene.transform(e).scale = {6, 1, 1};
    c.gather();
    double none = 0, own = 0;
    c.r.run(60, 1920, 1080, &none);
    for (int i = 0; i < 16; ++i) c.decal(e, {static_cast<float>(i % 4) * 0.1f - 0.15f, static_cast<float>(i / 4) * 0.6f + 0.5f, 0.3f});
    c.gather();
    c.r.run(60, 1920, 1080, &own);
    MESSAGE("1920 x 1080, GPU: " << none << " ms without, " << own << " ms with 16 on the character in front");
}
