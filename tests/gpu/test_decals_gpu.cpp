// Decals (TODO 5.9, D-360), on every backend: a picture lands on what's in its box, the right way up, and nowhere else.
#include "Room.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>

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
