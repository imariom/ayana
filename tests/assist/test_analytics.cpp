// Analytics (TODO 6.9, D-383) against test_http.py's local server: nothing without consent, batches, what's kept when a server can't be reached,
// and what a no forgets.
#include <ayana/http/Http.h>
#include <ayana/scripting/Analytics.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>

using ayana::scripting::Analytics;
using Json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
struct Folder {
    fs::path path = fs::temp_directory_path() / ("ayana-analytics-" + std::to_string(std::random_device{}()));
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    Json file() const {
        std::ifstream f(path / "analytics.json");
        return f ? Json::parse(f) : Json();
    }
};
std::string address(const std::string& path) {
    const char* url = std::getenv("AYANA_HTTP_TEST_URL");
    REQUIRE_MESSAGE(url, "run through tests/assist/test_http.py, which starts the server");
    return url + path;
}
Analytics::Settings settings(const Folder& f, int status) { return {address("/collect/" + std::to_string(status)), "Coin Hop", "1.2", f.path, true}; }
void say(Analytics& a, const char* name, const char* label = "", double value = 0.0) {
    std::string error;
    CHECK_MESSAGE(a.event(name, label, value, error), error);
}
void run(Analytics& a, float seconds) { // lets time pass, then waits for the reply there may be
    a.update(seconds);
    for (int i = 0; i < 40; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        a.update(0.0f);
    }
}
Json collected() {
    ayana::http::HttpRequest r;
    r.method = "GET";
    r.url = address("/collected");
    ayana::http::HttpStream s(r);
    std::string body;
    for (int i = 0; i < 1000; ++i) {
        for (const auto& e : s.poll()) {
            if (e.kind == ayana::http::HttpEvent::Kind::Data) body += e.data;
            if (e.kind == ayana::http::HttpEvent::Kind::Done) return Json::parse(body);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    FAIL("no reply");
    return {};
}
} // namespace

TEST_CASE("analytics: nothing without a yes, then batches with a number for the player") {
    collected();
    const Folder folder;
    std::string player;
    {
        Analytics a;
        a.open(settings(folder, 200));
        CHECK(a.available());
        CHECK((a.consent() == Analytics::Consent::Unknown));
        say(a, "before");
        run(a, 100.0f);
        CHECK(collected().empty());
        CHECK_FALSE(fs::exists(folder.path)); // not even a file
        a.setConsent(true);
        say(a, "level_done", "Cave \"2\"", 42.5);
        say(a, "died");
        run(a, 1.0f);
        CHECK(collected().empty()); // not at once
        run(a, 100.0f);
        const Json got = collected();
        REQUIRE(got.size() == 1);
        CHECK(got[0][0] == "application/json");
        const Json body = got[0][1];
        CHECK(body["format"] == 1);
        CHECK(body["game"] == "Coin Hop");
        player = body["player"];
        CHECK(player.size() == 32);
        REQUIRE(body["events"].size() == 2);
        const Json e = body["events"][0];
        CHECK(e["name"] == "level_done");
        CHECK(e["label"] == "Cave \"2\"");
        CHECK(e["value"] == 42.5);
        CHECK(e["version"] == "1.2");
        CHECK(e["time"] > 1700000000);
        CHECK(body["events"][1]["number"] == e["number"].get<int>() + 1);
        CHECK_FALSE(body["events"][1].contains("label"));
        CHECK(a.waiting().empty());
        for (ayana::usize i = 0; i < Analytics::kEnough; ++i) say(a, "many"); // many go sooner
        run(a, 0.1f);
        CHECK(collected()[0][1]["events"].size() == Analytics::kEnough);
        say(a, "last");
    }
    CHECK(folder.file()["waiting"].size() == 1); // the game ended first
    Analytics b;
    b.open(settings(folder, 200));
    CHECK((b.consent() == Analytics::Consent::Yes));
    run(b, 100.0f);
    const Json got = collected();
    REQUIRE(got.size() == 1);
    CHECK(got[0][1]["player"] == player);
    CHECK(got[0][1]["events"][0]["name"] == "last");
}

TEST_CASE("analytics: a server that can't take them now, one that refuses, and a no") {
    collected();
    const Folder folder;
    {
        Analytics a;
        a.open(settings(folder, 503));
        a.setConsent(true);
        say(a, "one");
        run(a, 100.0f);
        CHECK(collected().size() == 1);
        CHECK(a.waiting().size() == 1); // kept
        for (ayana::usize i = 0; i < Analytics::kEnough; ++i) say(a, "more");
        run(a, 59.0f); // not again yet, however many there are
        CHECK(collected().empty());
        run(a, 2.0f);
        CHECK(collected().size() == 1);
        for (ayana::usize i = 0; i < Analytics::kMostWaiting; ++i) say(a, "too many");
        CHECK(a.waiting().size() == Analytics::kMostWaiting);
        CHECK(a.waiting().front().name == "too many");
    }
    {
        Analytics a;
        a.open(settings(folder, 400));
        CHECK(a.waiting().size() == Analytics::kMostWaiting);
        run(a, 100.0f);
        CHECK(a.waiting().size() == Analytics::kMostWaiting - Analytics::kBatch); // it would refuse them again
        const std::string player = folder.file()["player"];
        a.setConsent(false);
        CHECK(a.waiting().empty());
        CHECK(folder.file() == Json{{"consent", "no"}});
        say(a, "after");
        CHECK(a.waiting().empty());
        a.setConsent(true);
        CHECK(folder.file()["player"] != player); // someone new
    }
    collected();
}

TEST_CASE("analytics: where events may go, what isn't an event, and a damaged file") {
    CHECK(Analytics::allowedAddress("https://example.org/events"));
    CHECK(Analytics::allowedAddress("http://localhost:8000/x"));
    CHECK(Analytics::allowedAddress("http://127.0.0.1/x"));
    for (const char* bad : {"", "https://", "http://example.org", "http://localhost.example.org", "ftp://localhost", "example.org"}) CHECK_FALSE(Analytics::allowedAddress(bad));
    const Folder folder;
    fs::create_directories(folder.path);
    std::ofstream(folder.path / "analytics.json") << "{\"consent\": \"yes\", ";
    Analytics a;
    a.open({"http://example.org/plain", "Game", "1", folder.path, true});
    CHECK_FALSE(a.available());
    CHECK((a.consent() == Analytics::Consent::Unknown));
    for (const std::string& name : {std::string(), std::string(65, 'n')}) {
        std::string error;
        CHECK_FALSE(a.event(name, "", 0.0, error));
        CHECK_FALSE(error.empty());
    }
    Analytics editor; // shown, never kept or sent
    Analytics::Settings s = settings(folder, 200);
    s.send = false;
    editor.open(s);
    editor.setConsent(true);
    say(editor, "seen");
    run(editor, 100.0f);
    CHECK(editor.waiting().empty());
    CHECK(collected().empty());
}
