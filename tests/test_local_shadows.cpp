// Which lights get the shadow maps there are (TODO 3.2, D-260). No GPU.
#include <ayana/render/LocalShadows.h>
#include <doctest/doctest.h>

#include <set>

using namespace ayana;
using render::LocalLight;
using render::LocalShadows;

namespace {
LocalLight point(float x, u64 id) { return {.position = {x, 0, 0}, .range = 5.0f, .shadows = true, .id = id}; }
LocalLight spot(float x, u64 id) {
    LocalLight l = point(x, id);
    l.cosOuter = 0.8f;
    return l;
}
// No map belongs to two lights.
bool apart(const LocalShadows& s) {
    std::set<u32> used;
    for (const LocalShadows::Lit& l : s.lights())
        for (u32 i = 0; i < l.maps; ++i)
            if (l.first + i >= LocalShadows::kMaps || !used.insert(l.first + i).second) return false;
    return true;
}
} // namespace

TEST_CASE("local shadows: a light keeps its maps, whatever order they come in, and the nearest come first") {
    LocalShadows s;
    std::vector<LocalLight> lights;
    for (u64 i = 1; i <= 4; ++i) lights.push_back(point(static_cast<float>(i) * 10, i));
    for (u64 i = 5; i <= 12; ++i) lights.push_back(spot(static_cast<float>(i) * 10, i));
    s.share(lights, {});
    CHECK(apart(s));
    for (usize i = 0; i < 12; ++i) CHECK(s.lights()[i].maps == (i < 4 ? 6u : 1u)); // 24 + 8: exactly all
    const u32 second = s.lights()[1].first, last = s.lights()[11].first;
    std::swap(lights[1], lights[11]);
    s.share(lights, {});
    CHECK(s.lights()[11].first == second);
    CHECK(s.lights()[1].first == last);

    // Another one close by takes the place of the furthest; one a little nearer than the furthest doesn't.
    lights.push_back(spot(0, 99));
    s.share(lights, {});
    CHECK(apart(s));
    CHECK(s.lights()[12].maps == 1);
    CHECK(s.lights()[1].maps == 0); // at 120
    lights.back().position.x = 119.8f;
    lights.back().id = 100;
    LocalShadows t;
    t.share(std::span(lights).first(12), {});
    t.share(lights, {});
    CHECK(t.lights()[1].maps == 1);
    CHECK(t.lights()[12].maps == 0);
}

TEST_CASE("local shadows: random lights come and go, and what's asked for fits") {
    LocalShadows s;
    u32 seed = 5;
    const auto random = [&](u32 n) { return (seed = seed * 1664525u + 1013904223u) / 65536u % n; };
    for (int round = 0; round < 500; ++round) {
        std::vector<LocalLight> lights;
        for (u64 id = 1; id <= 20; ++id) {
            if (random(3) == 0) continue;
            lights.push_back(random(4) == 0 ? point(static_cast<float>(random(50)), id) : spot(static_cast<float>(random(50)), id));
            lights.back().shadows = random(8) != 0;
        }
        s.share(lights, {});
        REQUIRE(apart(s));
        for (usize i = 0; i < lights.size(); ++i)
            if (const LocalShadows::Lit& l = s.lights()[i]; l.maps) REQUIRE((lights[i].shadows && l.maps == LocalShadows::mapsFor(lights[i])));
    }
}

TEST_CASE("local shadows: a map is drawn again when its light or what it sees changes") {
    LocalShadows s;
    std::vector<LocalLight> lights{spot(1, 1)};
    s.share(lights, {});
    const u32 map = s.lights()[0].first;
    CHECK(s.stale(map, 5));
    CHECK_FALSE(s.stale(map, 5));
    CHECK(s.stale(map, 6));
    s.share(lights, {3, 0, 0}); // the camera doesn't count
    CHECK_FALSE(s.stale(map, 6));
    lights[0].position.y = 0.01f;
    s.share(lights, {});
    CHECK(s.stale(map, 6));
    s.forget();
    CHECK(s.stale(map, 6));
    CHECK(render::mixHash(1, "12345678", 8) != render::mixHash(1, "12345679", 8));
}
