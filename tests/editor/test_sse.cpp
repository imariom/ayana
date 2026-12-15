// Server-sent events (M3-B1): the parser both cloud providers' streams go through. Bytes arrive in pieces of any
// size, so every case is also fed one byte at a time and split at every position.

#include "assist/Sse.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using ayana::editor::assist::SseEvent;
using ayana::editor::assist::SseParser;

namespace {

std::vector<SseEvent> parseWhole(const std::string& s) {
    SseParser p;
    return p.feed(s);
}

bool same(const std::vector<SseEvent>& a, const std::vector<SseEvent>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].event != b[i].event || a[i].data != b[i].data || a[i].id != b[i].id) return false;
    return true;
}

// The same events whether the stream comes whole, a byte at a time, or in two pieces split anywhere.
void checkSplits(const std::string& stream) {
    const std::vector<SseEvent> whole = parseWhole(stream);
    SseParser bytes;
    std::vector<SseEvent> one;
    for (const char c : stream)
        for (SseEvent& e : bytes.feed(std::string(1, c))) one.push_back(std::move(e));
    CHECK(same(whole, one));
    for (size_t cut = 0; cut <= stream.size(); ++cut) {
        SseParser p;
        std::vector<SseEvent> two = p.feed(stream.substr(0, cut));
        for (SseEvent& e : p.feed(stream.substr(cut))) two.push_back(std::move(e));
        CAPTURE(cut);
        CHECK(same(whole, two));
    }
}

} // namespace

TEST_CASE("sse: events, fields and line ends") {
    const std::string stream = ": ping\n\n"
                               "event: message_start\ndata: {\"a\":1}\r\n\r\n"
                               "data: line one\rdata:line two\r\r"
                               "id: 7\nevent: done\ndata: [DONE]\n\n";
    const std::vector<SseEvent> events = parseWhole(stream);
    REQUIRE(events.size() == 3);
    CHECK(events[0].event == "message_start");
    CHECK(events[0].data == "{\"a\":1}");
    CHECK(events[1].event == "message"); // the default
    CHECK(events[1].data == "line one\nline two");
    CHECK(events[2].event == "done");
    CHECK(events[2].data == "[DONE]");
    CHECK(events[2].id == "7");
    checkSplits(stream);
}

TEST_CASE("sse: what isn't an event") {
    // Comments, an event with no data, unknown fields and "retry" dispatch nothing.
    CHECK(parseWhole(": keep-alive\n\nevent: ping\n\nretry: 3000\nfoo: bar\n\n").empty());
    // A field with no colon is a field with an empty value: "data" alone is an empty data line.
    const std::vector<SseEvent> empty = parseWhole("data\n\n");
    REQUIRE(empty.size() == 1);
    CHECK(empty[0].data.empty());
    // Only one space after the colon is dropped.
    CHECK(parseWhole("data:  two spaces\n\n").at(0).data == " two spaces");
    // The byte order mark at the start is skipped.
    CHECK(parseWhole("\xEF\xBB\xBF" "data: x\n\n").at(0).data == "x");
}

TEST_CASE("sse: a stream cut off mid-event says so") {
    SseParser p;
    CHECK(p.feed("data: {\"partial\"").empty());
    CHECK(p.partial());
    CHECK(p.feed("}\n").empty());
    CHECK(p.partial()); // no blank line yet
    CHECK(p.feed("\n").size() == 1);
    CHECK_FALSE(p.partial());
    checkSplits("event: a\ndata: 1\n\nevent: b\ndata: 2\ndata: 3\n\n");
}
