#include <ayana/core/Guid.h>
#include <ayana/ecs/World.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <random>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

using namespace ayana;
using namespace ayana::ecs;

namespace {

struct Position {
    float x = 0, y = 0;
};
struct Velocity {
    float dx = 0, dy = 0;
};
struct Name {
    std::string value;
};
struct Tag {};

} // namespace

// ---- Guid ----

TEST_CASE("guid: generate is unique and version 4") {
    std::unordered_set<Guid> seen;
    for (int i = 0; i < 10000; ++i) {
        const Guid g = Guid::generate();
        CHECK_FALSE(g.isNull());
        CHECK(((g.hi >> 12) & 0xF) == 4);  // version
        CHECK(((g.lo >> 62) & 0x3) == 2);  // variant 10xx
        CHECK(seen.insert(g).second);
    }
}

TEST_CASE("guid: text round trip") {
    const Guid g = Guid::generate();
    const std::string s = g.toString();
    CHECK(s.size() == 32);
    CHECK(Guid::parse(s) == g);

    const Guid known{0x0123456789abcdefull, 0xfedcba9876543210ull};
    CHECK(known.toString() == "0123456789abcdeffedcba9876543210");
    CHECK(Guid::parse("01234567-89ab-cdef-fedc-ba9876543210") == known);
    CHECK(Guid::parse("0123456789ABCDEFFEDCBA9876543210") == known);

    CHECK_FALSE(Guid::parse(""));
    CHECK_FALSE(Guid::parse("0123456789abcdeffedcba987654321"));    // 31 digits
    CHECK_FALSE(Guid::parse("0123456789abcdeffedcba987654321g"));   // not hex
    CHECK_FALSE(Guid::parse("01234567-89ab-cdef-fedc_ba9876543210")); // bad separator
}

// ---- Entities ----

TEST_CASE("ecs: create, destroy, stale handles") {
    World w;
    const Entity a = w.create();
    const Entity b = w.create();
    CHECK(w.alive(a));
    CHECK(w.alive(b));
    CHECK(a != b);
    CHECK(w.size() == 2);

    w.destroy(a);
    CHECK_FALSE(w.alive(a));
    CHECK(w.size() == 1);
    w.destroy(a); // stale: ignored
    w.destroy(kNullEntity);
    CHECK(w.size() == 1);

    // The slot is reused with a new generation; the old handle stays dead.
    const Entity c = w.create();
    CHECK(c.index == a.index);
    CHECK(c.generation != a.generation);
    CHECK(w.alive(c));
    CHECK_FALSE(w.alive(a));
    CHECK_FALSE(w.alive(kNullEntity));
    CHECK_FALSE(w.alive(Entity{}));
    CHECK_FALSE(w.alive(Entity{0, 0}));
}

TEST_CASE("ecs: guids identify entities") {
    World w;
    const Entity a = w.create();
    const Guid ga = w.guid(a);
    CHECK_FALSE(ga.isNull());
    CHECK(w.find(ga) == a);

    const Guid fixed = Guid::generate();
    const Entity b = w.create(fixed);
    CHECK(w.guid(b) == fixed);
    CHECK(w.find(fixed) == b);

    // Duplicate or null Guids are refused.
    CHECK(w.create(fixed).isNull());
    CHECK(w.create(Guid{}).isNull());
    CHECK(w.size() == 2);

    w.destroy(b);
    CHECK(w.find(fixed).isNull());
    CHECK(w.guid(b).isNull());
    // Its Guid can be used again (undo re-creates entities this way).
    const Entity b2 = w.create(fixed);
    CHECK(w.alive(b2));
    CHECK(w.find(fixed) == b2);
}

TEST_CASE("ecs: clear") {
    World w;
    const Entity a = w.create();
    w.add<Position>(a);
    w.clear();
    CHECK(w.size() == 0);
    CHECK_FALSE(w.alive(a));
    CHECK(w.count<Position>() == 0);
    const Entity b = w.create();
    CHECK(w.alive(b));
    CHECK_FALSE(w.has<Position>(b));
}

// ---- Components ----

TEST_CASE("ecs: add, get, has, remove") {
    World w;
    const Entity e = w.create();
    CHECK_FALSE(w.has<Position>(e));
    CHECK(w.tryGet<Position>(e) == nullptr);

    Position& p = w.add<Position>(e, 1.0f, 2.0f);
    CHECK(p.x == 1.0f);
    CHECK(p.y == 2.0f);
    CHECK(w.has<Position>(e));
    CHECK(w.get<Position>(e).y == 2.0f);
    w.get<Position>(e).x = 5.0f;
    CHECK(w.tryGet<Position>(e)->x == 5.0f);

    w.add<Name>(e, "hero");
    CHECK(w.get<Name>(e).value == "hero");
    CHECK(w.getOrAdd<Name>(e, "other").value == "hero");
    CHECK(w.getOrAdd<Velocity>(e, 3.0f, 4.0f).dy == 4.0f);
    w.add<Tag>(e);
    CHECK(w.has<Tag>(e));

    CHECK(w.remove<Position>(e));
    CHECK_FALSE(w.remove<Position>(e));
    CHECK_FALSE(w.has<Position>(e));
    CHECK(w.has<Name>(e));

    const World& cw = w;
    CHECK(cw.get<Name>(e).value == "hero");
    CHECK(cw.tryGet<Position>(e) == nullptr);
}

TEST_CASE("ecs: components of destroyed entities are gone, also for a reused slot") {
    World w;
    const Entity a = w.create();
    w.add<Position>(a, 1.0f, 1.0f);
    w.add<Name>(a, "a");
    w.destroy(a);
    CHECK(w.count<Position>() == 0);
    CHECK(w.count<Name>() == 0);

    const Entity b = w.create(); // same slot
    CHECK(b.index == a.index);
    CHECK_FALSE(w.has<Position>(b));
    CHECK_FALSE(w.has<Position>(a));
    w.add<Position>(b, 2.0f, 2.0f);
    CHECK(w.tryGet<Position>(a) == nullptr); // stale handle doesn't see b's component
    CHECK(w.get<Position>(b).x == 2.0f);
}

TEST_CASE("ecs: swap-remove keeps the other components intact") {
    World w;
    std::vector<Entity> es;
    for (int i = 0; i < 10; ++i) {
        es.push_back(w.create());
        w.add<Name>(es.back(), std::to_string(i));
    }
    w.remove<Name>(es[0]);
    w.remove<Name>(es[5]);
    w.destroy(es[9]);
    for (int i = 0; i < 10; ++i) {
        if (i == 0 || i == 5 || i == 9) {
            CHECK_FALSE(w.has<Name>(es[static_cast<size_t>(i)]));
        } else {
            CHECK(w.get<Name>(es[static_cast<size_t>(i)]).value == std::to_string(i));
        }
    }
    CHECK(w.count<Name>() == 7);
}

// ---- Views ----

TEST_CASE("ecs: views match entities with all components") {
    World w;
    const Entity a = w.create();
    const Entity b = w.create();
    const Entity c = w.create();
    w.add<Position>(a);
    w.add<Position>(b);
    w.add<Position>(c);
    w.add<Velocity>(a, 1.0f, 0.0f);
    w.add<Velocity>(c, 0.0f, 1.0f);

    std::set<u32> seen;
    w.view<Position, Velocity>().each([&](Entity e, Position& p, Velocity& v) {
        seen.insert(e.index);
        p.x += v.dx;
        p.y += v.dy;
    });
    CHECK(seen == std::set<u32>{a.index, c.index});
    CHECK(w.get<Position>(a).x == 1.0f);
    CHECK(w.get<Position>(b).x == 0.0f);
    CHECK(w.get<Position>(c).y == 1.0f);

    // Callback without the entity parameter.
    int n = 0;
    w.view<Position>().each([&](Position&) { ++n; });
    CHECK(n == 3);
    CHECK(w.view<Position, Velocity>().count() == 2);

    // A component type no entity ever had: nothing matches.
    CHECK(w.view<Position, Tag>().count() == 0);
}

TEST_CASE("ecs: removing or destroying the current entity during each() is safe") {
    World w;
    for (int i = 0; i < 100; ++i) {
        const Entity e = w.create();
        w.add<Position>(e, static_cast<float>(i), 0.0f);
    }
    // Destroy every entity with an odd x, while iterating.
    w.view<Position>().each([&](Entity e, Position& p) {
        if (static_cast<int>(p.x) % 2 == 1) w.destroy(e);
    });
    CHECK(w.size() == 50);
    CHECK(w.count<Position>() == 50);
    w.view<Position>().each([&](Position& p) { CHECK(static_cast<int>(p.x) % 2 == 0); });

    // Removing the driving component of the current entity.
    int visited = 0;
    w.view<Position>().each([&](Entity e, Position&) {
        ++visited;
        w.remove<Position>(e);
    });
    CHECK(visited == 50);
    CHECK(w.count<Position>() == 0);
}

TEST_CASE("ecs: adding during each() doesn't visit the new entities") {
    World w;
    for (int i = 0; i < 10; ++i) w.add<Position>(w.create());
    int visited = 0;
    w.view<Position>().each([&](Position&) {
        ++visited;
        w.add<Position>(w.create()); // grows the pool being iterated
    });
    CHECK(visited == 10);
    CHECK(w.count<Position>() == 20);
}

// ---- Copies and determinism ----

TEST_CASE("ecs: a copied world is independent and keeps handles and guids") {
    World a;
    const Entity e = a.create();
    a.add<Name>(e, "original");
    a.add<Position>(e, 1.0f, 2.0f);
    const Entity gone = a.create();
    a.destroy(gone);

    World b = a;
    CHECK(b.alive(e));
    CHECK(b.guid(e) == a.guid(e));
    CHECK(b.find(a.guid(e)) == e);
    CHECK(b.get<Name>(e).value == "original");
    CHECK_FALSE(b.alive(gone));

    b.get<Name>(e).value = "copy";
    b.remove<Position>(e);
    const Entity onlyInB = b.create();
    CHECK(a.get<Name>(e).value == "original");
    CHECK(a.has<Position>(e));
    CHECK(a.size() == 1);
    CHECK(b.size() == 2);
    CHECK_FALSE(a.alive(onlyInB));

    // Copy-assignment replaces the contents.
    a = b;
    CHECK(a.get<Name>(e).value == "copy");
    CHECK(a.size() == 2);

    // Moving.
    World c = std::move(b);
    CHECK(c.get<Name>(e).value == "copy");
}

namespace {

// Applies the same pseudo-random operation sequence to a World and returns the
// order in which a view visits the entities (as creation numbers).
std::vector<int> scriptedRun(u32 seed) {
    World w;
    std::mt19937 rng(seed);
    std::vector<Entity> live;
    int created = 0;
    for (int step = 0; step < 2000; ++step) {
        const u32 op = rng() % 10;
        if (op < 5 || live.empty()) {
            const Entity e = w.create();
            w.add<Position>(e, static_cast<float>(created++), 0.0f);
            if (rng() % 2) w.add<Velocity>(e);
            live.push_back(e);
        } else if (op < 8) {
            const size_t i = rng() % live.size();
            w.destroy(live[i]);
            live.erase(live.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            const Entity e = live[rng() % live.size()];
            if (!w.remove<Velocity>(e)) w.add<Velocity>(e);
        }
    }
    std::vector<int> order;
    w.view<Position, Velocity>().each([&](Position& p, Velocity&) { order.push_back(static_cast<int>(p.x)); });
    return order;
}

} // namespace

TEST_CASE("ecs: iteration order is deterministic") {
    const std::vector<int> first = scriptedRun(1234);
    CHECK_FALSE(first.empty());
    CHECK(scriptedRun(1234) == first);
    CHECK(scriptedRun(99) != first);
}

TEST_CASE("ecs: randomized operations match a reference model") {
    World w;
    std::map<u64, std::string> names;   // entity bits -> Name
    std::map<u64, float> positions;     // entity bits -> Position.x
    std::vector<Entity> live, dead;
    std::mt19937 rng(42);

    for (int step = 0; step < 20000; ++step) {
        const u32 op = rng() % 100;
        if (op < 30 || live.empty()) {
            const Entity e = w.create();
            live.push_back(e);
        } else if (op < 45) {
            const size_t i = rng() % live.size();
            const Entity e = live[i];
            w.destroy(e);
            names.erase(e.bits());
            positions.erase(e.bits());
            live.erase(live.begin() + static_cast<std::ptrdiff_t>(i));
            dead.push_back(e);
        } else if (op < 65) {
            const Entity e = live[rng() % live.size()];
            const std::string v = std::to_string(rng() % 1000);
            if (w.has<Name>(e)) w.get<Name>(e).value = v;
            else w.add<Name>(e, v);
            names[e.bits()] = v;
        } else if (op < 80) {
            const Entity e = live[rng() % live.size()];
            const float v = static_cast<float>(rng() % 1000);
            w.getOrAdd<Position>(e).x = v;
            positions[e.bits()] = v;
        } else if (op < 90) {
            const Entity e = live[rng() % live.size()];
            CHECK(w.remove<Name>(e) == (names.erase(e.bits()) == 1));
        } else {
            const Entity e = live[rng() % live.size()];
            CHECK(w.remove<Position>(e) == (positions.erase(e.bits()) == 1));
        }
    }

    CHECK(w.size() == live.size());
    CHECK(w.count<Name>() == names.size());
    CHECK(w.count<Position>() == positions.size());
    for (const Entity e : live) {
        REQUIRE(w.alive(e));
        CHECK(w.find(w.guid(e)) == e);
        const auto n = names.find(e.bits());
        CHECK(w.has<Name>(e) == (n != names.end()));
        if (n != names.end()) CHECK(w.get<Name>(e).value == n->second);
        const auto p = positions.find(e.bits());
        CHECK(w.has<Position>(e) == (p != positions.end()));
        if (p != positions.end()) CHECK(w.get<Position>(e).x == p->second);
    }
    for (const Entity e : dead) {
        CHECK_FALSE(w.alive(e));
        CHECK_FALSE(w.has<Name>(e));
    }

    // Every view result is a live entity with both components, and none is missed.
    usize both = 0;
    for (const auto& [bits, _] : names) both += positions.contains(bits) ? 1 : 0;
    std::set<u64> visited;
    w.view<Name, Position>().each([&](Entity e, Name& n, Position& p) {
        CHECK(visited.insert(e.bits()).second);
        CHECK(n.value == names.at(e.bits()));
        CHECK(p.x == positions.at(e.bits()));
    });
    CHECK(visited.size() == both);
}
