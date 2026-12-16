// The CPU profiler behind the editor's Profiler panel (D-208).
#include <ayana/core/Profile.h>
#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <thread>

using namespace ayana;

namespace {

void spend(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

void physicsStep() {
    AYANA_PROFILE_SCOPE_IN(Physics, "Step");
    spend(2);
    AYANA_PROFILE_SCOPE_IN(Game, "Scripts");
    spend(4);
}

f64 group(const ProfileFrame& f, ProfileGroup g) { return f.groupMs[static_cast<usize>(g)]; }

} // namespace

TEST_CASE("profiler: scopes nest, repeats add up, and each group gets its own time") {
    Profiler p;
    p.beginFrame(7);
    physicsStep();
    physicsStep();
    {
        AYANA_PROFILE_SCOPE_IN(Render, "Draw");
        AYANA_PROFILE_SCOPE("Sprites"); // counts as rendering too
        spend(3);
    }
    {
        AYANA_PROFILE_SCOPE_IN(Wait, "Display");
        spend(5);
    }
    p.endFrame();

    const ProfileFrame& f = p.frame();
    CHECK(f.number == 7);
    REQUIRE(f.entries.size() == 5);
    const char* names[] = {"Step", "Scripts", "Draw", "Sprites", "Display"};
    const u32 depths[] = {0, 1, 0, 1, 0};
    for (usize i = 0; i < 5; ++i) {
        CHECK(f.entries[i].name == names[i]);
        CHECK(f.entries[i].depth == depths[i]);
    }
    CHECK(f.entries[0].calls == 2);
    CHECK(f.entries[0].ms >= 12.0);          // with the scripts inside it
    CHECK(f.entries[1].ms >= 8.0);
    CHECK(group(f, ProfileGroup::Game) >= 8.0);
    CHECK(group(f, ProfileGroup::Physics) == doctest::Approx(f.entries[0].ms - f.entries[1].ms));
    CHECK(group(f, ProfileGroup::Render) == doctest::Approx(f.entries[2].ms));
    CHECK(f.busyMs() == doctest::Approx(f.ms - f.entries[4].ms));
    f64 sum = 0.0;
    for (const f64 ms : f.groupMs) sum += ms;
    CHECK(sum == doctest::Approx(f.ms));
}

TEST_CASE("profiler: nothing is recorded outside a frame or from another thread") {
    Profiler p;
    physicsStep();
    CHECK(Profiler::current() == nullptr);
    p.beginFrame(1);
    CHECK(Profiler::current() == &p);
    std::thread([] {
        CHECK(Profiler::current() == nullptr);
        physicsStep();
    }).join();
    p.endFrame();
    CHECK(p.frame().entries.empty());
    p.beginFrame(2);
    p.endFrame();
    CHECK(p.frame().number == 2);
}
