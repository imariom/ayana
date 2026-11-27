#include <ayana/core/Assert.h>
#include <ayana/core/Log.h>
#include <doctest/doctest.h>

#include <thread>
#include <vector>

using namespace ayana;

namespace {
LogEntry makeEntry(u64 seq, LogLevel level, std::string msg) {
    LogEntry e;
    e.sequence = seq;
    e.level = level;
    e.message = std::move(msg);
    return e;
}
} // namespace

TEST_CASE("ring buffer keeps entries in order") {
    LogRingBuffer ring(4);
    for (u64 i = 1; i <= 3; ++i) ring.write(makeEntry(i, LogLevel::Info, std::to_string(i)));
    std::vector<LogEntry> out;
    CHECK(ring.copySince(0, out) == 3);
    REQUIRE(out.size() == 3);
    CHECK(out[0].message == "1");
    CHECK(out[2].message == "3");
}

TEST_CASE("ring buffer overwrites the oldest entries") {
    LogRingBuffer ring(4);
    for (u64 i = 1; i <= 10; ++i) ring.write(makeEntry(i, LogLevel::Info, std::to_string(i)));
    CHECK(ring.size() == 4);
    std::vector<LogEntry> out;
    CHECK(ring.copySince(0, out) == 10);
    REQUIRE(out.size() == 4);
    CHECK(out.front().message == "7");
    CHECK(out.back().message == "10");
}

TEST_CASE("copySince returns only new entries") {
    LogRingBuffer ring(8);
    for (u64 i = 1; i <= 5; ++i) ring.write(makeEntry(i, LogLevel::Warn, "w"));
    std::vector<LogEntry> out;
    u64 last = ring.copySince(3, out);
    CHECK(out.size() == 2);
    CHECK(last == 5);
    out.clear();
    CHECK(ring.copySince(last, out) == last);
    CHECK(out.empty());
    ring.clear();
    CHECK(ring.size() == 0);
}

TEST_CASE("logger formats messages and feeds the ring buffer") {
    Logger& logger = Logger::get();
    std::vector<LogEntry> before;
    const u64 start = logger.ring().copySince(0, before);

    log::info("hello {} #{}", "world", 42);
    log::warn("careful");
    log::error("broken: {:.2f}", 1.5);

    std::vector<LogEntry> out;
    logger.ring().copySince(start, out);
    REQUIRE(out.size() == 3);
    CHECK((out[0].level == LogLevel::Info));
    CHECK(out[0].message == "hello world #42");
    CHECK((out[1].level == LogLevel::Warn));
    CHECK(out[2].message == "broken: 1.50");
    CHECK(out[1].sequence == out[0].sequence + 1);
}

TEST_CASE("logger respects the minimum level") {
    Logger& logger = Logger::get();
    std::vector<LogEntry> tmp;
    const u64 start = logger.ring().copySince(0, tmp);
    logger.setMinLevel(LogLevel::Warn);
    log::info("dropped");
    log::warn("kept");
    logger.setMinLevel(LogLevel::Debug);
    std::vector<LogEntry> out;
    logger.ring().copySince(start, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].message == "kept");
}

TEST_CASE("logger is thread-safe and sequence numbers are unique") {
    LogRingBuffer& ring = Logger::get().ring();
    std::vector<LogEntry> tmp;
    const u64 start = ring.copySince(0, tmp);
    constexpr int kThreads = 4, kPerThread = 100;
    {
        std::vector<std::jthread> threads;
        for (int t = 0; t < kThreads; ++t)
            threads.emplace_back([t] {
                for (int i = 0; i < kPerThread; ++i) log::debug("t{} i{}", t, i);
            });
    }
    std::vector<LogEntry> out;
    ring.copySince(start, out);
    REQUIRE(out.size() == kThreads * kPerThread);
    for (usize i = 1; i < out.size(); ++i) CHECK(out[i].sequence == out[i - 1].sequence + 1);
}

namespace {
int g_assertCount = 0;
void countingHandler(const char*, const char*, const std::source_location&) { ++g_assertCount; }
} // namespace

TEST_CASE("assert handler is invoked on failure") {
    AssertHandler prev = setAssertHandler(&countingHandler);
    g_assertCount = 0;
    AYANA_VERIFY(1 + 1 == 2, "math works");
    CHECK(g_assertCount == 0);
    AYANA_VERIFY(false, "expected failure (test)");
    CHECK(g_assertCount == 1);
    setAssertHandler(prev);
}
