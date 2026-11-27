#include <ayana/core/Memory.h>
#include <ayana/core/Time.h>
#include <doctest/doctest.h>

#include <cstdint>

using namespace ayana;

TEST_CASE("alignUp") {
    CHECK(alignUp(0, 16) == 0);
    CHECK(alignUp(1, 16) == 16);
    CHECK(alignUp(16, 16) == 16);
    CHECK(alignUp(17, 8) == 24);
    CHECK(isPowerOfTwo(64));
    CHECK_FALSE(isPowerOfTwo(48));
}

TEST_CASE("linear arena allocates aligned memory and resets") {
    LinearArena arena(256);
    void* a = arena.allocate(3, 1);
    void* b = arena.allocate(16, 16);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    CHECK(reinterpret_cast<std::uintptr_t>(b) % 16 == 0);
    const usize mark = arena.marker();
    CHECK(arena.allocate(64, 8) != nullptr);
    arena.rewind(mark);
    CHECK(arena.used() == mark);
    CHECK(arena.allocate(1024) == nullptr); // too big
    arena.reset();
    CHECK(arena.used() == 0);
    struct Pod { int x; double y; };
    Pod* p = arena.create<Pod>(Pod{7, 2.5});
    REQUIRE(p != nullptr);
    CHECK(p->x == 7);
}

TEST_CASE("frame timer produces deltas") {
    FrameTimer timer;
    timer.tick();
    Stopwatch sw;
    while (sw.elapsedMilliseconds() < 2.0) {
    }
    const f32 dt = timer.tick();
    CHECK(dt > 0.001f);
    CHECK(dt <= 0.25f);
    CHECK(timer.frameIndex() == 2);
}
