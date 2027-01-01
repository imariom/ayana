// The time of day and the weather (TODO 5.18, D-369): where the sun is, how one kind goes into another, and what it makes of the scene's sky.
#include <ayana/scene/Scene.h>
#include <ayana/scene/Weather.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace ayana;
using math::vec3;
using scene::Weather;
using scene::WeatherKind;

namespace {
void run(Weather& w, float seconds, float step = 1.0f / 30.0f) {
    for (float t = 0.0f; t < seconds; t += step) scene::updateWeather(w, step, true, true);
}
render::RenderWorld worldOf(const Weather& w) {
    render::RenderWorld out;
    out.sun.color = {1, 1, 1};
    out.sun.intensity = 2.0f;
    out.environment.fogDensity = 0.004f;
    out.skyAmbient = out.groundAmbient = {0.5f, 0.5f, 0.5f};
    scene::applyWeather(w, out);
    return out;
}
render::RenderWorld at(float hour, WeatherKind kind = WeatherKind::Clear) {
    Weather w{.hour = hour, .kind = kind};
    scene::updateWeather(w, 0.0f, false, false);
    return worldOf(w);
}
float light(vec3 c) { return c.x + c.y + c.z; }
} // namespace

TEST_CASE("weather: the sun rises, stands highest at noon, and sets") {
    Weather w{.noonHeight = 40.0f};
    const auto way = [&](float hour) {
        w.hour = hour;
        return scene::wayToSun(w);
    };
    CHECK(way(6).y == doctest::Approx(0.0f).epsilon(0.001));
    CHECK(way(6).x == doctest::Approx(1.0f));
    CHECK(std::asin(way(12).y) == doctest::Approx(math::radians(40.0f)));
    CHECK(way(18).x == doctest::Approx(-1.0f));
    CHECK(way(0).y < -0.6f);
    for (float hour = 0; hour < 24; hour += 0.5f) CHECK(math::length(way(hour)) == doctest::Approx(1.0f));
    w.sunTurn = 90.0f; // turned about the vertical, it's as high as before
    CHECK(way(12).y == doctest::Approx(std::sin(math::radians(40.0f))));
    CHECK(std::abs(way(6).z) == doctest::Approx(1.0f));
}

TEST_CASE("weather: at noon, when it's clear, the scene is as it was set") {
    const render::RenderWorld plain, noon = at(12);
    CHECK(math::length(noon.environment.skyTop - plain.environment.skyTop) < 0.01f);
    CHECK(math::length(noon.environment.skyHorizon - plain.environment.skyHorizon) < 0.02f);
    CHECK(noon.environment.fogDensity == doctest::Approx(0.004f));
    CHECK(math::length(noon.sun.color - vec3{1, 1, 1}) < 0.01f);
    CHECK(noon.sun.direction.y < -0.7f);
    CHECK(light(noon.skyAmbient) == doctest::Approx(1.5f).epsilon(0.03));
    CHECK_FALSE(noon.weather.any());
    CHECK(noon.weather.stars == 0.0f);
}

TEST_CASE("weather: evenings are warm, nights dark with stars and the moon, and nothing jumps in a day") {
    const render::RenderWorld evening = at(17.3f), night = at(0);
    CHECK(evening.sun.color.x > evening.sun.color.z * 2.0f);
    CHECK(light(night.skyAmbient) < 0.2f);
    CHECK(light(night.environment.skyTop) < 0.05f);
    CHECK(night.weather.stars == doctest::Approx(1.0f));
    CHECK(night.sun.direction.y < 0.0f); // the moon's light comes from above too
    CHECK(night.sun.color.z > night.sun.color.x);
    CHECK(light(night.sun.color) < 0.3f);
    render::RenderWorld before = at(0);
    for (float hour = 0.05f; hour <= 24.0f; hour += 0.05f) {
        const render::RenderWorld now = at(hour);
        INFO("at ", hour);
        CHECK(math::length(now.sun.color - before.sun.color) < 0.12f);
        CHECK(math::length(now.environment.skyHorizon - before.environment.skyHorizon) < 0.06f);
        CHECK(math::length(now.skyAmbient - before.skyAmbient) < 0.06f);
        if (math::length(now.sun.direction - before.sun.direction) > 0.1f) CHECK(light(now.sun.color) + light(before.sun.color) < 0.03f); // from sun to moon, when neither shines
        before = now;
    }
}

TEST_CASE("weather: kinds bring clouds, fog, rain and snow, by their strength") {
    const render::RenderWorld clear = at(12), rain = at(12, WeatherKind::Rain), storm = at(12, WeatherKind::Storm), snow = at(12, WeatherKind::Snow), fog = at(12, WeatherKind::Fog);
    CHECK(rain.weather.rain > 0.3f);
    CHECK(storm.weather.rain > rain.weather.rain);
    CHECK(snow.weather.snow > 0.3f);
    CHECK(snow.weather.rain == 0.0f);
    CHECK(rain.weather.wet == 1.0f); // as set, all of it at once
    CHECK(snow.weather.white == 1.0f);
    CHECK(rain.environment.clouds == 1.0f);
    CHECK(light(storm.sun.color) < light(clear.sun.color) * 0.1f);
    CHECK(fog.environment.fogDensity > 0.03f);
    CHECK(math::length(storm.weather.rainWay) > math::length(rain.weather.rainWay));
    Weather w{.kind = WeatherKind::Storm, .strength = 0.0f};
    scene::updateWeather(w, 0.0f, false, false);
    CHECK_FALSE(worldOf(w).weather.any());
}

TEST_CASE("weather: in a game new weather comes slowly, soaks the ground, and dries") {
    Weather w{.hour = 23.0f, .dayLength = 24.0f, .changeTime = 4.0f, .soakTime = 5.0f, .dryTime = 6.0f}; // an hour a minute
    run(w, 1.0f);
    CHECK(w.raining == 0.0f);
    w.kind = WeatherKind::Rain;
    run(w, 1.0f);
    CHECK(w.raining > 0.05f);
    CHECK(w.raining < 0.3f);
    CHECK(w.wetness < 0.2f);
    run(w, 14.0f);
    CHECK(w.raining == doctest::Approx(0.6f));
    CHECK(w.wetness == doctest::Approx(1.0f));
    w.kind = WeatherKind::Snow; // from the rain, not from a clear sky
    run(w, 0.5f);
    CHECK(w.raining > 0.4f);
    run(w, 14.0f);
    CHECK(w.whiteness == doctest::Approx(1.0f));
    w.kind = WeatherKind::Clear;
    run(w, 7.0f);
    CHECK(w.whiteness < 0.6f);
    CHECK(w.wetness > 0.2f); // it melts to water
    run(w, 14.0f);
    CHECK(w.whiteness == 0.0f);
    CHECK(w.wetness == 0.0f);
    CHECK(w.hour == doctest::Approx(23.0f + 51.5f / 60.0f).epsilon(0.002));
    run(w, 10.0f);
    CHECK(w.hour < 1.0f); // past midnight
    w.wetGround = 0.5f;
    run(w, 0.1f);
    CHECK(w.wetness == 0.5f);
    // What falls stays within its box, however long it goes on.
    w.kind = WeatherKind::Storm;
    run(w, 60.0f);
    const vec3 come = w.state.rainCome, box = render::kWeatherBox;
    CHECK((come.x >= 0 && come.y >= 0 && come.z >= 0 && come.x <= box.x && come.y <= box.y && come.z <= box.z));
}

TEST_CASE("weather: a storm flashes now and then, unless it's told not to") {
    const auto flashes = [](bool lightning) {
        Weather w{.kind = WeatherKind::Storm, .lightning = lightning};
        int n = 0;
        float before = 0.0f;
        for (int i = 0; i < 60 * 120; ++i) {
            scene::updateWeather(w, 1.0f / 60.0f, true, true);
            n += w.flash > before;
            before = w.flash;
        }
        return n;
    };
    CHECK(flashes(true) > 10);
    CHECK(flashes(true) < 80);
    CHECK(flashes(false) == 0);
}

TEST_CASE("weather: a scene has it, its plants have its wind, and scripts change it") {
    scene::Scene s;
    s.set<scene::Light>(s.create("Sun"));
    const scene::EntityId id = s.create("Weather");
    s.set(id, Weather{.hour = 12.0f, .kind = WeatherKind::Rain});
    s.update(0.1f, false);
    render::RenderWorld out;
    s.buildRenderWorld(out);
    CHECK(out.weather.rain > 0.3f);
    CHECK(s.get<scene::Light>(s.all().front())->intensity == scene::Light{}.intensity); // the scene itself isn't changed
    s.get<Weather>(id)->enabled = false;
    s.buildRenderWorld(out);
    CHECK_FALSE(out.weather.any());
    s.get<Weather>(id)->enabled = true;

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    REQUIRE(lua.execute("scene.find('Weather').Weather.kind = 'Snow'").ok);
    REQUIRE(lua.execute("scene.find('Weather').Weather.hour = 22").ok);
    REQUIRE(lua.execute("scene.find('Weather').Weather.changeTime = 0").ok);
    s.update(0.1f, true);
    s.update(0.1f, true);
    CHECK(s.get<Weather>(id)->kind == WeatherKind::Snow);
    CHECK(std::stof(lua.execute("scene.find('Weather').Weather.snowing").text) > 0.3f);
    CHECK(std::stof(lua.execute("scene.find('Weather').Weather.daylight").text) == 0.0f);

    render::FoliageDraw f;
    out.foliage = {f};
    scene::applyWeather(*s.get<Weather>(id), out);
    CHECK(math::length(out.foliage[0].wind) > 1.0f);
}

TEST_CASE("weather: what goes through the snow leaves tracks, which new snow fills again (D-445)") {
    scene::Scene s;
    const auto sky = s.create("Weather");
    s.set(sky, Weather{.kind = WeatherKind::Snow, .snowOnGround = 1.0f, .trackDepth = 0.1f, .trackTime = 10.0f});
    const auto camera = s.create("Camera");
    s.transform(camera).position = {0, 5, 12};
    s.set(camera, scene::CameraComponent{.mode = scene::CameraComponent::Mode::Perspective});
    const auto walker = s.create("Walker"); // its feet at height 2: nothing here says where the ground is
    s.transform(walker).position = {0, 2.9f, 0};
    s.set(walker, scene::Collider3D{.shape = scene::ColliderShape3D::Capsule, .radius = 0.3f, .height = 1.8f});
    s.set(walker, scene::CharacterController3D{.onGround = true});
    const auto ball = s.create("Ball");
    s.transform(ball).position = {0, 2.5f, 3};
    s.set(ball, scene::Collider3D{.shape = scene::ColliderShape3D::Sphere, .radius = 0.5f});
    s.set(ball, scene::RigidBody3D{});
    const auto post = s.create("Post"); // it only stands there
    s.transform(post).position = {0, 2.5f, -3};
    s.set(post, scene::Collider3D{});
    s.set(post, scene::RigidBody3D{});

    render::RenderWorld world;
    const auto draw = [&] {
        world.clear();
        s.buildRenderWorld(world);
        return world.weather.tracks.pixels != nullptr;
    };
    // How much of a strip is pressed at a height, as the shader reads it: from x0 to x1, a little to both sides of z.
    const auto share = [&](float x0, float x1, float z, float wide, float height) {
        const render::WeatherDraw& w = world.weather;
        int n = 0, down = 0;
        for (float x = x0; x < x1; x += 1.0f / 32.0f)
            for (float d = -wide; d <= wide; d += 1.0f / 32.0f, ++n) {
                const auto px = static_cast<u32>(static_cast<i32>(std::floor(x * 32.0f))) & 2047u, pz = static_cast<u32>(static_cast<i32>(std::floor((z + d) * 32.0f))) & 2047u;
                const u32 p = w.tracks.pixels[pz * w.tracks.width + px];
                if (p == 0) continue;
                const float above = static_cast<float>(p & 0xffffu) / 1024.0f - height, age = (w.trackTime - static_cast<float>(p >> 16)) / 256.0f;
                down += above > -0.5f && above < w.trackDepth * 0.5f && age < 0.5f;
            }
        return static_cast<float>(down) / static_cast<float>(n);
    };
    const auto walk = [&](float seconds, float speed) {
        for (float t = 0; t < seconds; t += 1.0f / 60.0f) {
            s.transform(walker).position.x += speed / 60.0f;
            s.transform(ball).position.x += speed / 60.0f;
            s.update(1.0f / 60.0f);
        }
    };
    s.update(0.0f, false); // the editor shows none
    CHECK_FALSE(draw());
    walk(3.0f, 2.0f);
    REQUIRE(draw());
    CHECK(world.weather.trackDepth == doctest::Approx(0.1f));
    const float feet = share(1, 5, 0, 0.2f, 2.0f);
    CHECK(feet > 0.05f); // prints,
    CHECK(feet < 0.6f);  // with snow between them
    CHECK(share(1, 5, 3, 0.1f, 2.0f) > 0.95f);  // the ball's furrow has no gaps
    CHECK(share(1, 5, 3.9f, 0.1f, 2.0f) == 0.0f); // and ends beside it
    CHECK(share(-1, 1, -3, 0.4f, 2.0f) == 0.0f);
    CHECK(share(1, 5, 3, 0.1f, 1.0f) == 0.0f); // ground further below isn't touched
    CHECK(share(1, 5, 3, 0.1f, 4.0f) == 0.0f); // nor a bridge above
    // In the air it leaves none.
    s.get<scene::CharacterController3D>(walker)->onGround = false;
    s.transform(walker).position.z = 6;
    walk(1.0f, 2.0f);
    draw();
    CHECK(share(5, 9, 6, 0.3f, 2.0f) == 0.0f);
    // It snows on: ten seconds of the heaviest snow fill them; this one is four fifths of it.
    walk(14.0f, 0.0f);
    draw();
    CHECK(share(1, 5, 3, 0.1f, 2.0f) == 0.0f);
    // Off, and there's no map.
    s.get<Weather>(sky)->trackDepth = 0.0f;
    walk(0.1f, 2.0f);
    CHECK_FALSE(draw());
}

TEST_CASE("weather: the map of the tracks goes along with the camera, and keeps what's still on it (D-445)") {
    scene::Scene s;
    s.set(s.create("Weather"), Weather{.snowOnGround = 1.0f, .trackDepth = 0.1f}); // it lies, none falls
    const auto camera = s.create("Camera");
    s.set(camera, scene::CameraComponent{.mode = scene::CameraComponent::Mode::Perspective});
    const auto ball = s.create("Ball");
    s.transform(ball).position = {0, 0.5f, -12};
    s.set(ball, scene::Collider3D{.shape = scene::ColliderShape3D::Sphere, .radius = 0.5f});
    s.set(ball, scene::RigidBody3D{});
    s.update(1.0f / 60.0f);
    s.transform(ball).position.x = 1;
    s.update(1.0f / 60.0f);
    render::RenderWorld world;
    const auto there = [&] {
        world.clear();
        s.buildRenderWorld(world);
        const u32 x = 16, z = static_cast<u32>(-12 * 32) & 2047u; // half a unit along its way
        return world.weather.tracks.pixels[z * 2048 + x] != 0;
    };
    CHECK(there());
    s.transform(camera).position.x = 20;
    s.update(1.0f / 60.0f);
    CHECK(there());
    CHECK(world.weather.tracksMiddle.x == doctest::Approx(20.0f).epsilon(0.1));
    s.transform(camera).position.x = 64; // the same points are another place's now
    s.update(1.0f / 60.0f);
    CHECK_FALSE(there());
}

// --- In 2D (D-447) ---

namespace {
struct Side { // a 2D scene seen from the side: ground, a roof over its left half, and a wall that nobody sees
    scene::Scene s;
    scene::EntityId weather, roof, wall, camera;
    math::vec4 seen{-8, -2, 8, 8};
    Side() {
        camera = s.create("Camera");
        s.set<scene::CameraComponent>(camera, {.mode = scene::CameraComponent::Mode::Orthographic2D});
        weather = s.create("Weather");
        s.set<Weather>(weather, {.hour = 12, .kind = WeatherKind::Rain, .wind = {0, 0, 0}});
        solid("Ground", {0, -0.5f}, {40, 1});
        roof = solid("Roof", {-4, 3}, {4, 0.5f});
        wall = s.create("Wall");
        s.transform(wall).position = {6, 50, 0};
        s.set<scene::Collider2D>(wall, {.size = {2, 4}});
    }
    scene::EntityId solid(const char* name, math::vec2 at, math::vec2 size) {
        const scene::EntityId id = s.create(name);
        s.transform(id).position = {at.x, at.y, 0};
        s.set<scene::Collider2D>(id, {.size = size});
        s.set<scene::SpriteRenderer>(id, {});
        return id;
    }
    render::RenderWorld draw() {
        s.update(0.3f, false, true); // tiles are looked at every quarter of a second
        render::RenderWorld out;
        s.buildRenderWorld(out, nullptr, nullptr, &seen);
        return out;
    }
};
float heightAt(const render::Weather2DDraw& w, int line, float along) { return w.heights[static_cast<usize>((along - w.from[line]) * w.columnsPerUnit[line])][line]; }
} // namespace

TEST_CASE("weather in 2D: what's solid and seen keeps dry what's below it (D-447)") {
    Side t;
    render::RenderWorld out = t.draw();
    const render::Weather2DDraw& w = out.weather2D;
    REQUIRE(w.heights.size() > 100);
    CHECK(w.rain > 0.5f);
    for (const int line : {0, 2}) {
        CHECK(heightAt(w, line, -4.0f) == doctest::Approx(3.25f));
        CHECK(heightAt(w, line, -1.9f) == doctest::Approx(0.0f));
        CHECK(heightAt(w, line, 6.0f) == doctest::Approx(0.0f)); // the wall isn't seen
    }
    t.s.set<scene::SpriteRenderer>(t.wall, {});
    out = t.draw();
    CHECK(heightAt(w, 0, 6.0f) == doctest::Approx(52.0f)); // however high above the view
    t.s.get<scene::Collider2D>(t.wall)->sensor = true;
    out = t.draw();
    CHECK(heightAt(w, 0, 6.0f) == doctest::Approx(0.0f));
    // What moves stops the rain, but no snow lies on it.
    t.s.set<scene::RigidBody2D>(t.roof, {});
    out = t.draw();
    CHECK(heightAt(w, 0, -4.0f) == doctest::Approx(3.25f));
    CHECK(heightAt(w, 2, -4.0f) == doctest::Approx(0.0f));
    // In the wind the dry place lies to the side: a drop keeps x + lean * y.
    t.s.get<Weather>(t.weather)->wind = {6, 0, 0};
    out = t.draw();
    CHECK(w.rainLean > 0.2f);
    CHECK(heightAt(w, 0, -4.0f + w.rainLean * 3.25f) == doctest::Approx(3.25f));
    CHECK(heightAt(w, 0, -5.9f) == doctest::Approx(0.0f));
}

TEST_CASE("weather in 2D: slopes, turned boxes and tiles") {
    Side t;
    t.s.destroy(t.roof);
    const scene::EntityId ramp = t.s.create("Ramp");
    t.s.set<scene::SpriteRenderer>(ramp, {});
    t.s.set<scene::Collider2D>(ramp, {.shape = scene::ColliderShape2D::Polygon, .points = {{-6, 0}, {-2, 0}, {-2, 2}}});
    const scene::EntityId map = t.s.create("Map");
    scene::Tilemap tiles;
    if (tiles.layers.empty()) tiles.layers.emplace_back();
    tiles.layers[0].collision = true;
    for (i32 x = 2; x < 5; ++x) tiles.layers[0].set(x, 4, 0);
    t.s.set<scene::Tilemap>(map, tiles);
    render::RenderWorld out = t.draw();
    const render::Weather2DDraw& w = out.weather2D;
    CHECK(heightAt(w, 2, -4.0f) == doctest::Approx(1.0f).epsilon(0.03));
    CHECK(heightAt(w, 2, -2.5f) == doctest::Approx(1.75f).epsilon(0.03));
    CHECK(heightAt(w, 2, 3.5f) == doctest::Approx(5.0f));
    CHECK(heightAt(w, 2, 5.2f) == doctest::Approx(0.0f));
    t.s.get<scene::Tilemap>(map)->layers[0].collision = false;
    out = t.draw();
    CHECK(heightAt(w, 2, 3.5f) == doctest::Approx(0.0f));
}

TEST_CASE("weather in 2D: the hour and the clouds change the ambient light, and only when there's a Weather") {
    Side t;
    const auto ambient = [&](float hour, WeatherKind kind) {
        Weather& w = *t.s.get<Weather>(t.weather);
        w.hour = hour;
        w.kind = kind;
        return t.draw().ambient2D;
    };
    const vec3 noon = ambient(12, WeatherKind::Clear), rain = ambient(12, WeatherKind::Rain), night = ambient(0, WeatherKind::Clear), dusk = ambient(18, WeatherKind::Clear);
    CHECK(light(noon) == doctest::Approx(3.0f).epsilon(0.01));
    CHECK(light(rain) < light(noon) * 0.8f);
    CHECK(light(night) < light(noon) * 0.4f);
    CHECK(night.z > night.x * 1.5f); // blue
    CHECK(dusk.x > dusk.z * 1.3f);   // and orange
    CHECK(t.draw().haze2D.empty());
    ambient(12, WeatherKind::Fog);
    REQUIRE(t.draw().haze2D.size() == 1);
    CHECK(t.draw().haze2D[0].color.w > 0.3f);
    // From above, nothing is a roof.
    t.s.get<Weather>(t.weather)->view2D = scene::WeatherView::Above;
    ambient(12, WeatherKind::Rain);
    CHECK(t.draw().weather2D.above);
    CHECK(t.draw().weather2D.heights.empty());
    t.s.get<Weather>(t.weather)->enabled = false;
    const render::RenderWorld none = t.draw();
    CHECK(none.ambient2D == vec3{1, 1, 1});
    CHECK_FALSE(none.weather2D.falls());
    CHECK_FALSE(none.lit2D());
}

TEST_CASE("weather in 2D: what the dry places cost" * doctest::skip()) {
    Side t;
    for (int i = 0; i < 2000; ++i) t.solid("Stone", {static_cast<float>(i % 200) - 100.0f, static_cast<float>(i / 200) * 3.0f}, {0.8f, 0.8f});
    scene::Tilemap tiles;
    if (tiles.layers.empty()) tiles.layers.emplace_back();
    tiles.layers[0].collision = true;
    for (i32 y = 0; y < 100; ++y)
        for (i32 x = 0; x < 400; ++x)
            if ((x * 7 + y * 13) % 5) tiles.layers[0].set(x - 200, y - 100, 0);
    t.s.set<scene::Tilemap>(t.s.create("Map"), tiles);
    const auto took = [&](const char* what) {
        double all = 0.0, most = 0.0;
        for (int i = 0; i < 60; ++i) {
            render::RenderWorld out;
            const auto from = std::chrono::steady_clock::now();
            t.s.update(1.0f / 60.0f, false, true);
            t.s.buildRenderWorld(out, nullptr, nullptr, &t.seen);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
            all += ms;
            most = std::max(most, ms);
        }
        MESSAGE(what << ": " << all / 60.0 << " ms a frame, at most " << most);
    };
    took("raining");
    t.s.get<Weather>(t.weather)->enabled = false;
    took("without");
}
