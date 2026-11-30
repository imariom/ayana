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

TEST_CASE("a collapsing ring counts a message repeated in a row on one entry") {
    LogRingBuffer ring(4, true);
    ring.write(makeEntry(1, LogLevel::Info, "started"));
    for (u64 i = 2; i <= 5001; ++i) ring.write(makeEntry(i, LogLevel::Info, "tick"));
    std::vector<LogEntry> out;
    CHECK(ring.copySince(0, out) == 5001);
    REQUIRE(out.size() == 2); // 5000 repeats took one place: nothing was pushed out
    CHECK(out[0].message == "started");
    CHECK(out[0].repeats == 1);
    CHECK(out[1].repeats == 5000);
    CHECK(out[1].first == 2);
    CHECK(out[1].sequence == 5001);

    // A reader that had seen it gets the same entry again, counted further.
    out.clear();
    ring.write(makeEntry(5002, LogLevel::Info, "tick"));
    ring.copySince(5001, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].first == 2);
    CHECK(out[0].repeats == 5001);

    // Only back to back, and only the same level and place.
    ring.write(makeEntry(5003, LogLevel::Warn, "tick"));
    LogEntry located = makeEntry(5004, LogLevel::Warn, "tick");
    located.diagnostic = Diagnostic{"a.lua", 3, 0, DiagnosticSeverity::Warning, {}, "tick"};
    ring.write(located);
    ring.write(makeEntry(5005, LogLevel::Info, "tick"));
    out.clear();
    ring.copySince(0, out);
    REQUIRE(out.size() == 4);
    CHECK(out.back().repeats == 1);
    // After endRepeats (the Console was cleared) the count starts again.
    ring.endRepeats();
    ring.write(makeEntry(5006, LogLevel::Info, "tick"));
    out.clear();
    ring.copySince(5005, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].repeats == 1);
    CHECK(out[0].first == 5006);

    LogRingBuffer plain(8);
    plain.write(makeEntry(1, LogLevel::Info, "same"));
    plain.write(makeEntry(2, LogLevel::Info, "same"));
    CHECK(plain.size() == 2);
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

TEST_CASE("Lua errors become diagnostics when they name a script") {
    const auto d = parseLuaError("Scripts/player.lua:12: attempt to index nil with 'x'\nstack traceback: ...");
    REQUIRE(d);
    CHECK(d->file == "Scripts/player.lua");
    CHECK(d->line == 12);
    CHECK(d->column == 0);
    CHECK((d->severity == DiagnosticSeverity::Error));
    CHECK(d->message == "attempt to index nil with 'x'");
    CHECK(parseLuaError("Flow/coin.luau:3: Expected identifier")->file == "Flow/coin.luau");
    CHECK_FALSE(parseLuaError("console:1: syntax error"));
    CHECK_FALSE(parseLuaError("unknown error"));
}

TEST_CASE("compiler output lines become diagnostics") {
    SUBCASE("MSBuild / C#") {
        const auto d = parseCompilerLine(
            "/p/Assets/Scripts/PlayerController.cs(14,9): error CS0103: The name 'jumpForse' does not exist in the "
            "current context [/p/Library/Build/Game.csproj]");
        REQUIRE(d);
        CHECK(d->file == "/p/Assets/Scripts/PlayerController.cs");
        CHECK(d->line == 14);
        CHECK(d->column == 9);
        CHECK(d->code == "CS0103");
        CHECK(d->message == "The name 'jumpForse' does not exist in the current context");
        const auto w = parseCompilerLine(R"(C:\p\A.cs(3,1,3,8): warning CS0168: The variable 'e' is declared but never used)");
        REQUIRE(w);
        CHECK(w->file == R"(C:\p\A.cs)");
        CHECK((w->severity == DiagnosticSeverity::Warning));
    }
    SUBCASE("MSVC") {
        const auto d = parseCompilerLine(R"(C:\proj\Source\Player.cpp(27): error C2065: 'speed': undeclared identifier)");
        REQUIRE(d);
        CHECK(d->file == R"(C:\proj\Source\Player.cpp)");
        CHECK(d->line == 27);
        CHECK(d->column == 0);
        CHECK(d->code == "C2065");
    }
    SUBCASE("clang / gcc") {
        const auto d = parseCompilerLine("/proj/Source/Player.cpp:27:5: error: use of undeclared identifier 'speed'");
        REQUIRE(d);
        CHECK(d->file == "/proj/Source/Player.cpp");
        CHECK(d->line == 27);
        CHECK(d->column == 5);
        CHECK(d->code.empty());
        const auto w = parseCompilerLine(R"(C:\proj\a.cpp:3:10: warning: unused variable 'x' [-Wunused-variable])");
        REQUIRE(w);
        CHECK(w->file == R"(C:\proj\a.cpp)");
        CHECK((w->severity == DiagnosticSeverity::Warning));
        CHECK(w->code == "-Wunused-variable");
        CHECK(w->message == "unused variable 'x'");
        CHECK((parseCompilerLine("/p/a.h:1:2: note: declared here")->severity == DiagnosticSeverity::Info));
    }
    SUBCASE("other lines are ignored and summaries don't duplicate") {
        CHECK_FALSE(parseCompilerLine("Build succeeded."));
        CHECK_FALSE(parseCompilerLine("[ 50%] Building CXX object Player.cpp.o"));
        const std::string out = "/p/A.cs(1,2): error CS1002: ; expected [/p/G.csproj]\n"
                                "Build FAILED.\n"
                                "/p/A.cs(1,2): error CS1002: ; expected [/p/G.csproj]\n"
                                "    0 Warning(s)\n";
        CHECK(parseCompilerOutput(out).size() == 1);
    }
}

TEST_CASE("log entries carry their diagnostic") {
    auto ring = std::make_shared<LogRingBuffer>(8);
    Logger::get().addSink(ring);
    log::scriptError("Scripts/coin.lua:4: boom");
    log::diagnostic("A.cs(1,2): warning CS0168: unused", Diagnostic{"A.cs", 1, 2, DiagnosticSeverity::Warning, "CS0168", "unused"});
    log::scriptError("not located");
    std::vector<LogEntry> got;
    ring->copySince(0, got);
    Logger::get().removeSink(ring.get());
    REQUIRE(got.size() == 3);
    REQUIRE(got[0].diagnostic);
    CHECK(got[0].diagnostic->line == 4);
    CHECK((got[0].level == LogLevel::Error));
    CHECK(got[0].message == "Scripts/coin.lua:4: boom");
    REQUIRE(got[1].diagnostic);
    CHECK((got[1].level == LogLevel::Warn));
    CHECK(got[1].diagnostic->code == "CS0168");
    CHECK_FALSE(got[2].diagnostic);
}
