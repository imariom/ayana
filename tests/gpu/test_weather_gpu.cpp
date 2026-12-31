// Rain, snow and what they do to the ground (TODO 5.18, D-369), on every backend: only under the open sky.
#include "Room.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ayana;
using math::vec3;
using test::Picture;
using test::Room;

namespace {
// Rough ground, seen from above and before, with a roof over its left half that the camera looks under.
void yard(Room& r) {
    r.world.skyAmbient = r.world.groundAmbient = {0.5f, 0.5f, 0.5f};
    render::DrawItem& ground = r.box({0, -0.5f, 0}, {60, 1, 60});
    ground.material.baseColor = {0.35f, 0.25f, 0.15f};
    ground.material.roughness = 0.9f;
    ground.material.metallic = 0.0f;
    r.box({-6, 5, 0}, {12, 0.2f, 14});
    r.camera.position = {0, 3.5f, 9};
    r.camera.lookAt({0, 0, 0});
}
float light(vec3 c) { return (c.x + c.y + c.z) / 3.0f; }
float part(const Picture& p, float x0, float x1, float y0, float y1) { // on average
    float sum = 0.0f;
    int n = 0;
    for (float y = y0; y < y1; y += 0.01f)
        for (float x = x0; x < x1; x += 0.01f, ++n) sum += light(p.at(x, y));
    return sum / static_cast<float>(n);
}
usize differ(const Picture& a, const Picture& b, float x0, float x1) { // how many pixels, between two columns
    usize n = 0;
    for (u32 y = 0; y < a.h; ++y)
        for (u32 x = static_cast<u32>(x0 * static_cast<float>(a.w)); x < static_cast<u32>(x1 * static_cast<float>(a.w)); ++x) n += std::abs(int{a.p[y * a.w + x][1]} - int{b.p[y * b.w + x][1]}) > 5;
    return n;
}
} // namespace

TEST_CASE("weather: the ground gets wet and white under the open sky, not under a roof") {
    Room r;
    REQUIRE(r.ok);
    yard(r);
    const Picture dry = r.run(2);
    const float left = part(dry, 0.25f, 0.4f, 0.5f, 0.6f), right = part(dry, 0.6f, 0.75f, 0.5f, 0.6f);
    r.world.weather.wet = 1.0f;
    const Picture wet = r.run(2);
    CHECK(part(wet, 0.25f, 0.4f, 0.5f, 0.6f) == doctest::Approx(left).epsilon(0.02));
    CHECK(part(wet, 0.6f, 0.75f, 0.5f, 0.6f) < right * 0.9f);
    r.world.weather.wet = 0.0f;
    r.world.weather.white = 1.0f;
    const Picture white = r.run(2);
    CHECK(part(white, 0.25f, 0.4f, 0.5f, 0.6f) == doctest::Approx(left).epsilon(0.02));
    CHECK(part(white, 0.6f, 0.75f, 0.5f, 0.6f) > right * 1.4f);
    CHECK(light(white.at(0.7f, 0.55f)) > 1.01f * white.at(0.7f, 0.55f).x); // bluish white rather than brown
    // With the sun's shadows too, whose maps it shares.
    r.world.sun.intensity = 1.0f;
    r.world.sun.shadows = true;
    r.world.sun.direction = math::normalize(vec3{0.3f, -1, -0.2f});
    const Picture both = r.run(2);
    CHECK(part(both, 0.6f, 0.75f, 0.5f, 0.6f) > part(both, 0.25f, 0.4f, 0.5f, 0.6f) * 1.4f);
    r.world.weather = {};
    r.world.sun.intensity = 0.0f;
    CHECK(differ(dry, r.run(2), 0.0f, 1.0f) == 0);
}

TEST_CASE("weather: rain and snow fall outside, more of them the harder it does, and move") {
    Room r;
    REQUIRE(r.ok);
    yard(r);
    for (const bool snow : {false, true}) {
        INFO((snow ? "snow" : "rain"));
        r.world.weather = {};
        const Picture none = r.run(2);
        float& falls = snow ? r.world.weather.snow : r.world.weather.rain;
        falls = 0.3f;
        const usize some = differ(none, r.run(2), 0.0f, 1.0f);
        falls = 1.0f;
        const Picture first = r.run(2);
        const usize many = differ(none, first, 0.0f, 1.0f);
        INFO(some, " then ", many, " pixels");
        CHECK(some > 40);
        CHECK(many > some * 3 / 2);
        CHECK(differ(first, r.run(2), 0.0f, 1.0f) == 0); // the same at the same time
        (snow ? r.world.weather.snowCome : r.world.weather.rainCome) = {0, 17.0f, 0};
        CHECK(differ(first, r.run(2), 0.0f, 1.0f) > many / 2);
        r.box({0, 9, 0}, {90, 0.2f, 90});
        const Picture under = r.run(2);
        falls = 0.0f;
        CHECK(differ(under, r.run(2), 0.0f, 1.0f) == 0);
        r.world.draws.pop_back();
    }
}

TEST_CASE("weather: stars at night, where there are no clouds") {
    Room r;
    REQUIRE(r.ok);
    r.world.drawSky = true;
    r.world.environment.skyTop = r.world.environment.skyHorizon = {0, 0, 0};
    r.camera.position = {0, 1, 0};
    r.camera.lookAt({0, 6, -5});
    const Picture none = r.run(2);
    r.world.weather.stars = 1.0f;
    const usize seen = differ(none, r.run(2), 0.0f, 1.0f);
    CHECK(seen > 10);
    CHECK(seen < 2500);
}

TEST_CASE("weather: what it costs" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    yard(r);
    for (int i = 0; i < 200; ++i) r.box({static_cast<float>(i % 20) * 2.5f - 25.0f, 0.5f, -static_cast<float>(i / 20) * 2.5f}, {1, 1, 1}).material.baseColor = {0.5f, 0.5f, 0.6f};
    r.world.sun = {.direction = {-0.3f, -1, -0.2f}, .intensity = 3.0f, .shadows = true};
    const auto took = [&](const char* what) {
        double ms = 0.0;
        r.run(60, 1920, 1080, &ms);
        std::printf("%s: %.2f ms:%s\n", what, ms, r.parts.c_str());
    };
    took("none");
    r.world.weather.wet = 1.0f;
    took("wet");
    r.world.weather.rain = 1.0f;
    took("a storm");
    r.world.weather = {.white = 1.0f, .snow = 0.8f};
    took("snow");
}

TEST_CASE("weather: tracks in the snow are darker than what's beside them, at their own height only, and fade (D-445)") {
    Room r;
    REQUIRE(r.ok);
    yard(r);
    r.world.weather.white = 1.0f;
    const Picture fresh = r.run(2);
    std::vector<u32> points(2048 * 2048, 0u), changed(32 * 32, 1u);
    // A broad one across the open half, at the ground's height, made at time 100.
    for (u32 z = 0; z < 48; ++z)
        for (u32 x = 64; x < 160; ++x) points[z * 2048 + x] = 100u << 16;
    render::WeatherDraw& w = r.world.weather;
    w.tracks.id = 1;
    w.tracks.width = w.tracks.height = 2048;
    w.tracks.pixels = points.data();
    w.tracks.chunkCounts = changed.data();
    w.trackDepth = 0.1f;
    w.trackTime = 100.0f;
    const auto across = [&](const Picture& p, float x) { // the ground there, where it's seen
        const math::vec4 at = r.camera.projection(1.0f) * r.camera.view() * math::vec4(x, 0, 0.75f, 1);
        return light(p.at(at.x / at.w * 0.5f + 0.5f, 0.5f - at.y / at.w * 0.5f));
    };
    const Picture made = r.run(2);
    CHECK(across(made, 3.5f) < across(fresh, 3.5f) - 10.0f);
    CHECK(across(made, 6.5f) == doctest::Approx(across(fresh, 6.5f)).epsilon(0.02));
    w.trackTime = 100.0f + 256.0f; // filled
    CHECK(across(r.run(2), 3.5f) == doctest::Approx(across(fresh, 3.5f)).epsilon(0.02));
    // Only the points that changed are copied: a chunk that says so, not one that doesn't.
    w.trackTime = 100.0f;
    for (u32& p : points)
        if (p) p = 0;
    CHECK(across(r.run(2), 3.5f) < across(fresh, 3.5f) - 10.0f);
    for (u32& c : changed) ++c;
    CHECK(across(r.run(2), 3.5f) == doctest::Approx(across(fresh, 3.5f)).epsilon(0.02));
}

TEST_CASE("weather: what tracks in the snow cost (D-445)" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    yard(r);
    r.world.weather.white = 1.0f;
    double without = 0, with = 0;
    r.run(60, 1920, 1080, &without);
    const std::vector<u32> points(2048 * 2048, 100u << 16), changed(32 * 32, 1u);
    render::WeatherDraw& w = r.world.weather;
    w.tracks.id = 1;
    w.tracks.width = w.tracks.height = 2048;
    w.tracks.pixels = points.data();
    w.tracks.chunkCounts = changed.data();
    w.trackDepth = 0.1f;
    w.trackTime = 100.0f;
    r.run(60, 1920, 1080, &with);
    MESSAGE("without " << without << " ms, with tracks all over " << with << " ms");
}

namespace {
// A dark pane in the open, seen from before it.
render::GpuMaterial& pane(Room& r, float drops, vec3 size = {4, 4, 0.05f}) {
    render::GpuMaterial& m = *r.glows.emplace_back(std::make_unique<render::GpuMaterial>());
    m.asset.baseColor = {0.02f, 0.02f, 0.02f};
    m.asset.roughness = 0.5f;
    m.asset.rainDrops = drops;
    r.world.skyAmbient = r.world.groundAmbient = {0.5f, 0.5f, 0.5f};
    r.box({0, 2, 0}, size).gpuMaterial = &m;
    r.camera.position = {0, 2, 1.2f};
    r.camera.lookAt({0, 2, 0});
    return m;
}
} // namespace

TEST_CASE("weather: drops on a window when it rains, that move, and none where a roof keeps it dry (D-446)") {
    Room r;
    REQUIRE(r.ok);
    render::GpuMaterial& glass = pane(r, 1.0f);
    const Picture dry = r.run(2, 512, 512);
    r.world.weather.wet = 1.0f; // after the rain: they hang there
    const Picture wet = r.run(2, 512, 512);
    const usize hang = differ(dry, wet, 0.0f, 1.0f);
    CHECK(hang > 5000);
    CHECK(hang < 512 * 512 / 2); // drops, not a coat
    CHECK(differ(wet, r.run(2, 512, 512), 0.0f, 1.0f) == 0); // the same at the same time
    r.world.time += 7.0f;
    CHECK(differ(wet, r.run(2, 512, 512), 0.0f, 1.0f) > hang / 4); // some have gone and others have come
    r.world.time -= 7.0f;
    glass.asset.rainDrops = 0.3f;
    CHECK(differ(dry, r.run(2, 512, 512), 0.0f, 1.0f) < hang * 2 / 3);
    glass.asset.rainDrops = 1.0f;
    // A slab wide enough for no rain to come in beside it.
    r.box({0, 5, 0}, {30, 0.2f, 30});
    const Picture under = r.run(2, 512, 512);
    r.world.weather.wet = 0.0f;
    CHECK(differ(under, r.run(2, 512, 512), 0.0f, 1.0f) == 0);
}

TEST_CASE("weather: what drops on a window cost (D-446)" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    render::GpuMaterial& glass = pane(r, 0.0f);
    r.world.weather.wet = r.world.weather.rain = 1.0f;
    double without = 0, with = 0;
    r.run(60, 1920, 1080, &without);
    glass.asset.rainDrops = 1.0f;
    r.run(60, 1920, 1080, &with);
    MESSAGE("a whole picture of glass: without " << without << " ms, with drops " << with << " ms");
}
