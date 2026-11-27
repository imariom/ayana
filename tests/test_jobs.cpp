#include <ayana/core/JobSystem.h>
#include <doctest/doctest.h>

#include <atomic>
#include <numeric>
#include <vector>

using namespace ayana;

TEST_CASE("job system runs independent jobs") {
    JobSystem jobs(4);
    CHECK(jobs.workerCount() == 4);
    std::atomic<int> sum{0};
    JobCounter counter;
    for (int i = 1; i <= 100; ++i) jobs.run(counter, [&sum, i] { sum += i; });
    jobs.wait(counter);
    CHECK(counter.done());
    CHECK(sum.load() == 5050);
}

TEST_CASE("default worker count is at least one") {
    JobSystem jobs;
    CHECK(jobs.workerCount() >= 1);
}

TEST_CASE("parallelFor covers every index exactly once") {
    JobSystem jobs(3);
    for (u32 count : {0u, 1u, 7u, 64u, 1000u, 4097u}) {
        for (u32 grain : {1u, 16u, 100u, 5000u}) {
            std::vector<std::atomic<int>> hits(count);
            jobs.parallelFor(count, grain, [&](u32 b, u32 e) {
                CHECK(e - b <= grain);
                for (u32 i = b; i < e; ++i) hits[i].fetch_add(1);
            });
            int bad = 0;
            for (auto& h : hits) bad += (h.load() != 1);
            CHECK_MESSAGE(bad == 0, "count=" << count << " grain=" << grain);
        }
    }
}

TEST_CASE("parallelFor computes the same result as a serial loop") {
    JobSystem jobs(4);
    std::vector<u64> data(100000);
    std::iota(data.begin(), data.end(), 0ull);
    std::vector<u64> out(data.size());
    jobs.parallelFor(static_cast<u32>(data.size()), 1024, [&](u32 b, u32 e) {
        for (u32 i = b; i < e; ++i) out[i] = data[i] * data[i];
    });
    for (usize i = 0; i < data.size(); i += 997) CHECK(out[i] == data[i] * data[i]);
}

TEST_CASE("nested parallelFor does not deadlock") {
    JobSystem jobs(2);
    std::atomic<int> total{0};
    jobs.parallelFor(8, 1, [&](u32, u32) {
        jobs.parallelFor(100, 10, [&](u32 b, u32 e) { total += static_cast<int>(e - b); });
    });
    CHECK(total.load() == 800);
}

TEST_CASE("stress: many small job batches") {
    JobSystem jobs(4);
    std::atomic<u64> sum{0};
    for (int round = 0; round < 200; ++round) {
        JobCounter counter;
        for (int i = 0; i < 50; ++i) jobs.run(counter, [&sum] { sum.fetch_add(1, std::memory_order_relaxed); });
        jobs.wait(counter);
    }
    CHECK(sum.load() == 200 * 50);
}
