// The platform HTTP client (M3-B1, D-197) against tests/assist/test_http.py's local server: a request and its
// headers, a streamed reply through the SSE parser, an error status, cancelling, an idle time-out, a reply cut off
// and a refused connection. Run through test_http.py, which starts the server and sets AYANA_HTTP_TEST_URL.

#include "assist/Http.h"
#include "assist/Anthropic.h"
#include "assist/OpenAI.h"
#include "assist/Sse.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace ayana::editor::assist;
using Clock = std::chrono::steady_clock;

namespace {

std::string base() {
    const char* url = std::getenv("AYANA_HTTP_TEST_URL");
    REQUIRE_MESSAGE(url, "run through tests/assist/test_http.py, which starts the server");
    return url;
}

HttpRequest get(const std::string& path) {
    HttpRequest r;
    r.method = "GET";
    r.url = base() + path;
    return r;
}

// Every event until the request ends (at most `seconds`).
std::vector<HttpEvent> drain(HttpStream& s, double seconds = 10.0) {
    std::vector<HttpEvent> out;
    const auto until = Clock::now() + std::chrono::duration<double>(seconds);
    while (Clock::now() < until) {
        for (HttpEvent& e : s.poll()) out.push_back(std::move(e));
        if (!out.empty() && (out.back().kind == HttpEvent::Kind::Done || out.back().kind == HttpEvent::Kind::Error))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return out;
}

std::string bodyOf(const std::vector<HttpEvent>& events) {
    std::string body;
    for (const HttpEvent& e : events)
        if (e.kind == HttpEvent::Kind::Data) body += e.data;
    return body;
}

} // namespace

TEST_CASE("http: a POST with headers and a body") {
    MESSAGE("backend: " << std::string(HttpStream::backend()));
    HttpRequest r;
    r.url = base() + "/echo";
    r.headers = {{"Content-Type", "application/json"}, {"x-api-key", "test-key"}};
    r.body = R"({"hello":"wörld"})";
    HttpStream s(r);
    const std::vector<HttpEvent> events = drain(s);
    REQUIRE(events.size() >= 3);
    CHECK(events.front().kind == HttpEvent::Kind::Head);
    CHECK(events.front().status == 200);
    CHECK(findHeader(events.front().headers, "Content-Type") == "application/json");
    CHECK(events.back().kind == HttpEvent::Kind::Done);
    CHECK(s.finished());
    const nlohmann::json echo = nlohmann::json::parse(bodyOf(events));
    CHECK(echo["method"] == "POST");
    CHECK(echo["headers"]["x-api-key"] == "test-key");
    CHECK(echo["body"] == r.body);
}

TEST_CASE("http: a streamed reply, through the SSE parser") {
    HttpRequest r;
    r.url = base() + "/sse";
    r.body = "{}";
    HttpStream s(r);
    SseParser parser;
    std::vector<SseEvent> events;
    bool done = false;
    for (const HttpEvent& e : drain(s)) {
        if (e.kind == HttpEvent::Kind::Head) {
            CHECK(e.status == 200);
            CHECK(findHeader(e.headers, "content-type") == "text/event-stream");
        }
        if (e.kind == HttpEvent::Kind::Data)
            for (SseEvent& ev : parser.feed(e.data)) events.push_back(std::move(ev));
        done = e.kind == HttpEvent::Kind::Done;
    }
    CHECK(done);
    CHECK_FALSE(parser.partial());
    REQUIRE(events.size() == 3);
    CHECK(events[0].event == "message_start");
    CHECK(events[0].data == R"({"a":1})");
    CHECK(events[1].data == "line one\nline two");
    CHECK(events[2].event == "done");
}

TEST_CASE("http: an error status is a reply, with its headers and body") {
    HttpStream s(get("/status/429"));
    const std::vector<HttpEvent> events = drain(s);
    REQUIRE_FALSE(events.empty());
    CHECK(events.front().status == 429);
    CHECK(findHeader(events.front().headers, "retry-after") == "7");
    CHECK(bodyOf(events).find("rate_limit_error") != std::string::npos);
    CHECK(events.back().kind == HttpEvent::Kind::Done);
}

TEST_CASE("http: cancel ends a request at once") {
    auto s = std::make_unique<HttpStream>(get("/hang"));
    // Wait for the reply to start, so the cancel lands mid-stream.
    std::vector<HttpEvent> events;
    const auto until = Clock::now() + std::chrono::seconds(10);
    while (Clock::now() < until && events.empty()) {
        events = s->poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE_FALSE(events.empty());
    CHECK(events.front().kind == HttpEvent::Kind::Head);
    const auto start = Clock::now();
    s->cancel();
    CHECK(s->finished());
    CHECK(s->poll().empty()); // nothing after a cancel, not even Done
    s.reset();                // joins the thread
    CHECK(Clock::now() - start < std::chrono::seconds(3));
}

TEST_CASE("http: no data for the idle time-out is an error") {
    HttpRequest r = get("/hang");
    r.idleTimeoutSeconds = 1;
    HttpStream s(r);
    const std::vector<HttpEvent> events = drain(s, 15.0);
    REQUIRE_FALSE(events.empty());
    CHECK(events.back().kind == HttpEvent::Kind::Error);
    CHECK(events.back().data.find("timed out") != std::string::npos);
}

TEST_CASE("http: a reply cut off, and a refused connection, are errors") {
    {
        HttpStream s(get("/cut"));
        const std::vector<HttpEvent> events = drain(s);
        REQUIRE_FALSE(events.empty());
        CHECK(events.back().kind == HttpEvent::Kind::Error);
        CHECK_FALSE(events.back().data.empty());
    }
    {
        HttpRequest r;
        r.method = "GET";
        r.url = "http://127.0.0.1:1/";
        r.connectTimeoutSeconds = 5;
        HttpStream s(r);
        const std::vector<HttpEvent> events = drain(s);
        REQUIRE(events.size() == 1);
        CHECK(events.back().kind == HttpEvent::Kind::Error);
        MESSAGE("refused: " << events.back().data);
    }
}

TEST_CASE("http: the OpenAI provider over HTTP, against the local stand-in") {
    const auto run = [](const std::string& key) {
        OpenAIConfig config;
        config.apiKey = key;
        config.baseUrl = base() + "/v1";
        OpenAIProvider provider(config);
        ProviderRequest request;
        request.system = "test";
        request.turns = {{Turn::Role::User, {Block::textBlock("hello")}, {}, {}}};
        for (const Tool& t : tools()) request.tools.push_back(&t);
        provider.start(request);
        std::vector<ProviderEvent> events;
        const auto until = Clock::now() + std::chrono::seconds(10);
        while (provider.busy() && Clock::now() < until) {
            for (ProviderEvent& e : provider.poll()) events.push_back(std::move(e));
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK_FALSE(provider.busy());
        return events;
    };
    std::vector<ProviderEvent> events = run("test-key");
    REQUIRE_FALSE(events.empty());
    CHECK(events.back().kind == ProviderEvent::Kind::Done);
    CHECK(events.back().stop == ProviderEvent::Stop::ToolUse);
    bool called = false;
    for (const ProviderEvent& e : events)
        if (e.kind == ProviderEvent::Kind::ToolCall) called = e.call.tool == "get_scene";
    CHECK(called);

    events = run("wrong-key");
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == ProviderEvent::Kind::Error);
    CHECK(events[0].text.find("didn't accept the API key") != std::string::npos);
}

TEST_CASE("http: the Anthropic provider over HTTP, against the local stand-in") {
    const auto run = [](const std::string& key) {
        AnthropicConfig config;
        config.apiKey = key;
        config.baseUrl = base() + "/v1";
        AnthropicProvider provider(config);
        ProviderRequest request;
        request.system = "test";
        request.turns = {{Turn::Role::User, {Block::textBlock("hello")}, {}, {}}};
        for (const Tool& t : tools()) request.tools.push_back(&t);
        provider.start(request);
        std::vector<ProviderEvent> events;
        const auto until = Clock::now() + std::chrono::seconds(10);
        while (provider.busy() && Clock::now() < until) {
            for (ProviderEvent& e : provider.poll()) events.push_back(std::move(e));
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK_FALSE(provider.busy());
        return events;
    };
    std::vector<ProviderEvent> events = run("test-key");
    REQUIRE_FALSE(events.empty());
    CHECK(events.back().kind == ProviderEvent::Kind::Done);
    CHECK(events.back().stop == ProviderEvent::Stop::ToolUse);
    int calls = 0;
    for (const ProviderEvent& e : events) calls += e.kind == ProviderEvent::Kind::ToolCall;
    CHECK(calls == 2);

    events = run("wrong-key");
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == ProviderEvent::Kind::Error);
    CHECK(events[0].text.find("didn't accept the API key") != std::string::npos);
}
