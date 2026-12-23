// Clear coat, sheen and light that passes through (TODO 5.10, D-361), on every backend: against the formulas worked out here, and by what they do.
#include "Reference.h"
#include "Room.h"

#include <doctest/doctest.h>

using namespace ayana;
using math::vec3;
using test::Picture;
using test::Room;

namespace {

render::MaterialAsset matte(vec3 color, float roughness = 1.0f) {
    render::MaterialAsset m;
    m.baseColor = color;
    m.roughness = roughness;
    return m;
}
render::DrawItem& put(Room& r, const render::MaterialAsset& m, vec3 at, vec3 size) {
    render::GpuMaterial& g = *r.glows.emplace_back(std::make_unique<render::GpuMaterial>());
    g.asset = m;
    render::DrawItem& d = r.box(at, size);
    d.gpuMaterial = &g;
    return d;
}
// A wall that faces the camera, which looks at it from `eye`.
void wall(Room& r, const render::MaterialAsset& m, vec3 eye) {
    put(r, m, {0, 0, -0.5f}, {20, 20, 1});
    r.camera.position = eye;
    r.camera.lookAt({0, 0, 0});
}
int off(vec3 got, reference::RGB want) { return reference::apart({static_cast<int>(got.x), static_cast<int>(got.y), static_cast<int>(got.z)}, want); }

// The sheen's lobe (Charlie's distribution and Neubelt's visibility) times the cosine, and its sum over all directions.
float fibers(vec3 n, vec3 v, vec3 l, float roughness) {
    const float nl = math::dot(n, l), nv = math::dot(n, v), nh = math::dot(n, math::normalize(v + l)), inverse = 1.0f / (roughness * roughness);
    if (nl <= 0.0f) return 0.0f;
    return (2.0f + inverse) * std::pow(std::max(1.0f - nh * nh, 1e-6f), inverse * 0.5f) / (2.0f * math::kPi) / (4.0f * (nl + nv - nl * nv)) * nl;
}
float allFibers(vec3 n, vec3 v, float roughness) {
    float sum = 0.0f;
    for (int i = 0; i < 200; ++i)
        for (int j = 0; j < 200; ++j) {
            const float c = (static_cast<float>(i) + 0.5f) / 200.0f, s = std::sqrt(1.0f - c * c), a = (static_cast<float>(j) + 0.5f) / 200.0f * math::kPi * 2.0f;
            sum += fibers(n, v, {s * std::cos(a), s * std::sin(a), c}, roughness); // the wall faces +z
        }
    return sum * math::kPi * 2.0f / 40000.0f;
}

} // namespace

TEST_CASE("surfaces: hardly any coat, sheen or light through looks like none") {
    Room r;
    REQUIRE(r.ok);
    r.world.sun = {.direction = {-0.5f, -0.4f, -1}, .color = {1, 1, 1}, .intensity = 2.0f};
    r.world.skyAmbient = {0.5f, 0.6f, 0.8f};
    r.world.groundAmbient = {0.3f, 0.2f, 0.1f};
    render::MaterialAsset m = matte({0.6f, 0.3f, 0.2f}, 0.4f);
    wall(r, m, {1, 1, 3});
    const Picture plain = r.run(2);
    render::MaterialAsset& worn = r.glows[0]->asset;
    worn.clearCoat = worn.lightThrough = worn.sheen.x = 1e-5f;
    REQUIRE(worn.rich());
    const Picture rich = r.run(2);
    int most = 0;
    for (usize i = 0; i < plain.p.size(); ++i)
        for (usize c = 0; c < 3; ++c) most = std::max(most, std::abs(int{plain.p[i][c]} - int{rich.p[i][c]}));
    CHECK(most <= 1);
}

TEST_CASE("surfaces: sheen and a clear coat are as worked out") {
    const vec3 n{0, 0, 1};
    for (const vec3 eye : {vec3{0, 0, 3}, vec3{2, 0, 1.5f}, vec3{-2.6f, 1, 0.8f}})
        for (const float roughness : {0.3f, 0.6f, 0.9f}) {
            Room r;
            REQUIRE(r.ok);
            r.world.sun = {.direction = {-0.6f, -0.3f, -0.7f}, .color = {1, 1, 1}, .intensity = 1.5f};
            render::MaterialAsset m = matte({0.4f, 0.1f, 0.1f});
            m.sheen = {0.6f, 0.5f, 0.3f};
            m.sheenRoughness = roughness;
            wall(r, m, eye);
            const vec3 v = math::normalize(eye), l = math::normalize(r.world.sun.direction * -1.0f);
            const float under = 1.0f - 0.6f * std::min(allFibers(n, v, roughness), 1.0f);
            render::RenderWorld sunny;
            sunny.sun = r.world.sun;
            sunny.skyAmbient = sunny.groundAmbient = {0, 0, 0};
            const render::Material base{m.baseColor, 0.0f, 1.0f};
            vec3 want = reference::shade(sunny, base, eye, {0, 0, 0}, n) * under + m.sheen * (fibers(n, v, l, roughness) * 1.5f);
            CAPTURE(eye.z);
            CAPTURE(roughness);
            CHECK(off(r.run(2).at(0.5f, 0.5f), reference::toScreen(want)) <= 6);

            // Lacquer: a second, smoother highlight on top, and a little less from below.
            m.sheen = {};
            m.clearCoat = 0.8f;
            m.coatRoughness = roughness;
            r.glows[0]->asset = m;
            render::Material lacquer{{0, 0, 0}, 0.0f, roughness}; // black, so only its reflection
            const float share = 0.8f * reference::fresnel(reference::sat(math::dot(math::normalize(v + l), v)), {0.04f, 0.04f, 0.04f}).x;
            want = reference::shade(sunny, base, eye, {0, 0, 0}, n) * (1.0f - share) + reference::shade(sunny, lacquer, eye, {0, 0, 0}, n) * 0.8f;
            CHECK(off(r.run(2).at(0.5f, 0.5f), reference::toScreen(want)) <= 4);
        }
}

TEST_CASE("surfaces: in even light none gives back more than it gets") {
    for (const vec3 eye : {vec3{0, 0, 3}, vec3{2.9f, 0, 0.6f}}) {
        Room r;
        REQUIRE(r.ok);
        r.world.skyAmbient = r.world.groundAmbient = {0.3f, 0.3f, 0.3f};
        render::MaterialAsset m = matte({1, 1, 1});
        m.clearCoat = 1.0f;
        m.sheen = {1, 1, 1};
        m.lightThrough = 0.5f;
        wall(r, m, eye);
        const vec3 got = r.run(2).at(0.5f, 0.5f);
        const reference::RGB all = reference::toScreen({0.3f, 0.3f, 0.3f});
        CHECK(got.x <= static_cast<float>(all[0]) + 2.0f);
        CHECK(got.x > static_cast<float>(all[0]) * 0.75f);
    }
}

TEST_CASE("surfaces: light passes through thin things, less through thick ones, and not through what's before them") {
    Room r;
    REQUIRE(r.ok);
    r.camera.orthoHeight = 4.0f; // 4 units of the world in the picture
    r.camera.position = {0, 0, 5};
    r.camera.lookAt({0, 0, 0});
    r.world.sun = {.direction = {0, 0, 1}, .color = {1, 1, 1}, .intensity = 4.0f, .shadows = true}; // from behind, towards the camera
    render::MaterialAsset m = matte({0.8f, 0.8f, 0.8f});
    m.lightThrough = 0.8f;
    m.throughColor = {1, 0.4f, 0.2f};
    m.throughDepth = 0.2f;
    put(r, m, {-1.3f, 0, 0}, {0.8f, 0.8f, 0.02f});
    put(r, m, {0, 0, 0}, {0.8f, 0.8f, 0.3f});
    put(r, m, {1.3f, 0, 0}, {0.8f, 0.8f, 1.5f});
    put(r, matte({0.8f, 0.8f, 0.8f}), {0, 1.3f, 0}, {0.8f, 0.8f, 0.02f});
    put(r, m, {-1.3f, -1.3f, 0}, {0.8f, 0.8f, 0.02f});
    put(r, matte({0.8f, 0.8f, 0.8f}), {-1.3f, -1.3f, -2}, {0.8f, 0.8f, 0.02f}); // in the light's way
    const Picture p = r.run(3);
    const vec3 thin = p.at(0.175f, 0.5f), middle = p.at(0.5f, 0.5f), thick = p.at(0.825f, 0.5f);
    CHECK(thin.x > middle.x + 20);
    CHECK(middle.x > thick.x + 20);
    CHECK(thick.x < 25);
    CHECK(thin.x > thin.y + 30); // in its color
    CHECK(thin.y > thin.z);
    CHECK(p.at(0.5f, 0.175f).x < 3);    // not through a plain one
    CHECK(p.at(0.175f, 0.825f).x < 15); // nor past the one behind
    // A half as thick as the depth: what's left of it is as worked out.
    const float share = 0.8f * 0.8f / math::kPi * 4.0f / 1.5f * std::exp(-0.3f / 0.2f); // color, part, sun, the lobe's peak, the way
    CHECK(std::abs(middle.x - static_cast<float>(reference::toScreen({share, share, share})[0])) < 14);
    CHECK(math::length(p.at(0.42f, 0.42f) - p.at(0.58f, 0.58f)) < 6); // evenly

    // The same from a lamp with shadows.
    r.world.sun.intensity = 0.0f;
    put(r, matte({0.8f, 0.8f, 0.8f}), {-0.87f, -0.87f, -1}, {0.6f, 0.6f, 0.02f}); // in its way to the lower one
    r.world.lights = {{.position = {0, 0, -3}, .range = 20.0f, .color = {60, 60, 60}, .shadows = true, .id = 7}};
    const Picture q = r.run(3);
    CHECK(q.at(0.175f, 0.5f).x > q.at(0.5f, 0.5f).x + 10);
    CHECK(q.at(0.5f, 0.5f).x > q.at(0.825f, 0.5f).x + 15);
    CHECK(q.at(0.825f, 0.5f).x < 40);
    CHECK(q.at(0.175f, 0.5f).x > q.at(0.175f, 0.825f).x + 40);
}

TEST_CASE("surfaces: cost" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    r.world.sun = {.direction = {-0.5f, -0.4f, -1}, .color = {1, 1, 1}, .intensity = 2.0f, .shadows = true};
    r.world.skyAmbient = {0.5f, 0.5f, 0.5f};
    wall(r, matte({0.5f, 0.3f, 0.2f}, 0.4f), {0, 0, 4});
    const auto took = [&](const char* what) {
        double ms = 0.0;
        r.run(60, 1920, 1080, &ms);
        std::printf("%s: %.2f ms:%s\n", what, ms, r.parts.c_str());
    };
    render::MaterialAsset& m = r.glows[0]->asset;
    took("plain");
    m.clearCoat = 1.0f;
    took("coat");
    m.clearCoat = 0.0f;
    m.sheen = {1, 1, 1};
    took("sheen");
    m.sheen = {};
    m.lightThrough = 0.5f;
    took("through");
}
