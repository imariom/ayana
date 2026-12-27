// Levels made by rules (TODO 6.7, D-380): the same for a seed everywhere, rooms that can all be reached, caves, noise and rules.
#include <ayana/scene/LevelPlan.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <limits>
#include <set>

using namespace ayana;
using namespace ayana::scene;

namespace {

// How many cells aren't solid, and how many of them can be reached from the first.
std::pair<i32, i32> reach(const LevelPlan& p) {
    i32 open = 0;
    std::set<PlanCell> seen;
    std::vector<PlanCell> queue;
    for (i32 y = 0; y < p.height(); ++y)
        for (i32 x = 0; x < p.width(); ++x)
            if (!LevelPlan::solid(p.get(x, y))) {
                if (++open == 1) queue.push_back({x, y}), seen.insert({x, y});
            }
    for (usize i = 0; i < queue.size(); ++i)
        for (const auto& [dx, dy] : {PlanCell{1, 0}, PlanCell{-1, 0}, PlanCell{0, 1}, PlanCell{0, -1}})
            if (const PlanCell c{queue[i].first + dx, queue[i].second + dy}; !LevelPlan::solid(p.get(c.first, c.second)) && seen.insert(c).second) queue.push_back(c);
    return {open, static_cast<i32>(seen.size())};
}

bool border(const LevelPlan& p) {
    for (i32 x = 0; x < p.width(); ++x)
        if (p.get(x, 0) != '#' || p.get(x, p.height() - 1) != '#') return false;
    for (i32 y = 0; y < p.height(); ++y)
        if (p.get(0, y) != '#' || p.get(p.width() - 1, y) != '#') return false;
    return true;
}

u64 hashOf(const std::string& s) { // FNV-1a
    u64 h = 0xCBF29CE484222325ull;
    for (const char c : s) h = (h ^ static_cast<u8>(c)) * 0x100000001B3ull;
    return h;
}

LevelPlan everything(i32 seed) {
    LevelPlan p(48, 32, seed);
    p.makeCaves(0.55f, 4);
    p.connect(',', 12);
    p.makeRooms(5, 4, 7, 2, 0.5f);
    p.makeNoise('~', 0.58f, 7.5f, 3, '.');
    p.replace("#.#", "#+#", 0.7f, 6, true);
    return p;
}

} // namespace

TEST_CASE("level plans: a seed makes the same level, on every platform") {
    CHECK(everything(7).text() == everything(7).text());
    CHECK(everything(7).text() != everything(8).text());
    // Worked out once on a Mac. Another number elsewhere: something in it isn't the same on every platform.
    CHECK(hashOf(everything(7).text()) == 1602102256470568572ull);
    PlanRandom r(1);
    CHECK(r.next() == 6791897765849424158ull);
}

TEST_CASE("level plans: chance is even, and within what was asked for") {
    PlanRandom r(3);
    std::array<int, 6> dice{};
    for (int i = 0; i < 60000; ++i) ++dice[static_cast<usize>(r.whole(6, 1) - 1)];
    for (const int n : dice) CHECK(std::abs(n - 10000) < 400);
    i32 lowest = 0, highest = 0;
    for (int i = 0; i < 1000; ++i) {
        const i32 v = r.whole(std::numeric_limits<i32>::min(), std::numeric_limits<i32>::max());
        lowest = std::min(lowest, v), highest = std::max(highest, v);
        CHECK(r.chance(1.0f));
        CHECK_FALSE(r.chance(0.0f));
    }
    CHECK(lowest < -2'000'000'000);
    CHECK(highest > 2'000'000'000);
}

TEST_CASE("level plans: rooms are as large as asked, don't touch, and can all be reached") {
    for (i32 seed = 0; seed < 60; ++seed) {
        CAPTURE(seed);
        LevelPlan p(60, 40, seed);
        const i32 n = p.makeRooms(12, 4, 9, 1 + seed % 3, 0.2f);
        CHECK(n >= 6);
        CHECK(n == static_cast<i32>(p.rooms().size()));
        for (const PlanRoom& r : p.rooms()) {
            CHECK((r.width >= 4 && r.width <= 9 && r.height >= 4 && r.height <= 9));
            for (i32 y = 0; y < r.height; ++y)
                for (i32 x = 0; x < r.width; ++x) CHECK(p.get(r.x + x, r.y + y) == '.');
            for (const PlanRoom& o : p.rooms())
                if (&o != &r) CHECK((r.x > o.x + o.width || o.x > r.x + r.width || r.y > o.y + o.height || o.y > r.y + r.height));
        }
        const auto [open, reached] = reach(p);
        CHECK(open == reached);
        CHECK(border(p));
    }
}

TEST_CASE("level plans: caves joined by connect can be walked through") {
    for (i32 seed = 0; seed < 40; ++seed) {
        CAPTURE(seed);
        LevelPlan p(70, 50, seed);
        p.makeCaves(0.52f, 5);
        const auto [open, reached] = reach(p);
        CHECK(open > 500);
        p.connect(',', 20);
        const auto [open2, reached2] = reach(p);
        CHECK(open2 == reached2);
        CHECK(border(p));
        CHECK(p.connect(',', 20) == 0); // nothing left to join
    }
    // Two parts, one cell apart: one cell is dug. A small part is filled up.
    LevelPlan p(9, 5, 0);
    p.write(1, 1, "..#..##/..#..#./..#..##");
    CHECK(p.connect('=', 3) == 1);
    CHECK(p.count('=') == 1);
    CHECK(p.get(7, 2) == '#');
}

TEST_CASE("level plans: noise is smooth, between 0 and 1, and about half above a half") {
    double sum = 0.0;
    float lowest = 1.0f, highest = 0.0f, step = 0.0f;
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 100; ++x) {
            const float v = planNoise(x * 0.5 - 20.0, y * 0.5 - 20.0, 5, 8.0f, 3);
            sum += static_cast<double>(v);
            lowest = std::min(lowest, v), highest = std::max(highest, v);
            step = std::max(step, std::abs(v - planNoise(x * 0.5 - 19.99, y * 0.5 - 20.0, 5, 8.0f, 3)));
        }
    CHECK(sum / 10000.0 == doctest::Approx(0.5).epsilon(0.08));
    CHECK(lowest < 0.3f);
    CHECK(highest > 0.7f);
    CHECK(lowest >= 0.0f);
    CHECK(highest <= 1.0f);
    CHECK(step < 0.01f);
    CHECK(planNoise(3.3, 1.7, 5, 8.0f, 3) != planNoise(3.3, 1.7, 6, 8.0f, 3));
    LevelPlan p(40, 40, 1, '.');
    p.write(0, 0, "####");
    p.makeNoise('t', 0.5f, 6.0f, 2, '.');
    CHECK(p.count('t') > 400);
    CHECK(p.count('t') < 1200);
    CHECK(p.count('#') == 4); // only over the floor
}

TEST_CASE("level plans: rules fit turned and mirrored, once for each cell") {
    LevelPlan p(5, 4, 0);
    p.write(0, 0, "#####/#..##/##.##/#####");
    CHECK(p.text() == "#####\n#..##\n##.##\n#####");
    // A bend, from any side.
    CHECK(p.replace("../#.", "ab/?c", 1.0f, 0, false) == 1);
    CHECK(p.text() == "#####\n#ab##\n##c##\n#####");
    LevelPlan q(6, 3, 0);
    q.write(1, 1, ".##");
    CHECK(q.replace(".#", ".x", 1.0f, 0, false) == 1); // to the right
    CHECK(q.get(2, 1) == 'x');
    CHECK(q.replace(".#", "??", 1.0f, 0, true) == 3); // the other three sides
    LevelPlan full(10, 10, 4, '.');
    CHECK(full.replace(".", "t", 1.0f, 7, true) == 7); // no more than 7
    CHECK(full.count('t') == 7);
    CHECK(full.replace("..", "ab", 1.0f, 0, true) <= 46); // no cell twice
    CHECK(full.count('a') == full.count('b'));
    LevelPlan some(100, 100, 4, '.');
    CHECK(std::abs(some.replace(".", "t", 0.25f, 0, true) - 2500) < 200);
    std::string error;
    CHECK(some.replace("..", ".", 1.0f, 0, true, &error) == 0);
    CHECK_FALSE(error.empty());
    CHECK(some.replace("", "", 1.0f, 0, true, &error) == 0);
}

TEST_CASE("level plans: a cell by chance, the farthest one, and drawn rooms") {
    LevelPlan p(9, 5, 2);
    p.write(1, 1, ".....#./#####/>......");
    p.write(3, 2, "."); // a way through
    const auto far = p.farthest(1, 1, '.');
    REQUIRE(far);
    CHECK((*far == PlanCell{1, 3} || *far == PlanCell{7, 1}));
    CHECK_FALSE(p.farthest(1, 1, 'x'));
    CHECK_FALSE(p.farthest(0, 0, '.')); // from inside a wall
    std::set<PlanCell> picked;
    for (int i = 0; i < 400; ++i) picked.insert(*p.pick('.'));
    CHECK(static_cast<i32>(picked.size()) == p.count('.'));
    CHECK_FALSE(p.pick('x'));
    p.write(-1, 4, "ab\r\ncd\n"); // over the edge, with Windows' line ends
    CHECK(p.get(0, 4) == 'd');
}

TEST_CASE("level plans: sizes and numbers that make no sense do no harm") {
    LevelPlan tiny(1, 1, 0);
    CHECK(tiny.makeRooms(10, 4, 9, 1, 1.0f) == 0);
    tiny.makeCaves(0.5f, 5);
    CHECK(tiny.connect('.', 1) == 0);
    LevelPlan p(30, 20, 0);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(p.makeRooms(-5, 9, 2, 0, nan) == 0);
    CHECK(p.makeRooms(1 << 30, 1 << 30, -1, 1 << 30, 1e30f) == 0);
    p.makeCaves(nan, 1 << 30);
    p.makeNoise('x', nan, nan, 1 << 30, std::nullopt);
    p.makeNoise('x', 0.5f, 0.0f, -4, std::nullopt);
    CHECK(planNoise(1e300, -std::numeric_limits<double>::infinity(), 1, 1e-30f, 8) >= 0.0f);
    p.write(2'000'000'000, -2'000'000'000, "abc/def");
    CHECK(LevelPlan(1 << 20, 1 << 20, 0).width() == 1);
}

TEST_CASE("level plans: a large one is quick") {
    LevelPlan p(1024, 1024, 9);
    p.makeCaves(0.5f, 5);
    p.connect(',', 12);
    const auto [open, reached] = reach(p);
    CHECK(open == reached);
}
