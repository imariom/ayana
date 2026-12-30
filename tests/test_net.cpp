#include <ayana/net/Bytes.h>
#include <ayana/net/Session.h>
#include <doctest/doctest.h>

#include <chrono>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

// Multiplayer's connection (TODO 7.1, D-398): sessions of one program that talk over this computer's own network.

using namespace ayana;
using namespace ayana::net;

namespace {

const Game kGameOfTest{"Test", "1.0"};

struct Party { // several sessions, polled together
    std::vector<Session*> sessions;
    bool until(const std::function<bool()>& done, double seconds = 15.0) {
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < seconds) {
            for (Session* s : sessions) s->poll();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    }
};

std::vector<u8> bytesOf(std::string_view s) { return {s.begin(), s.end()}; }

// Joins, and what came of it: "" for in, else why not.
std::string joining(Session& host, JoinOptions options) {
    Session s;
    std::string error;
    options.address = "127.0.0.1:" + std::to_string(host.port());
    if (!s.join(options, error)) return error;
    Party party{{&host, &s}};
    std::string why = "nothing happened";
    party.until([&] {
        Event e;
        if (!s.nextEvent(e)) return false;
        why = e.kind == Event::Kind::Ready ? "" : e.text;
        return true;
    });
    return why;
}

} // namespace

TEST_CASE("messages: what's written is read, and broken ones are only refused") {
    Writer w;
    w.number<u8>(200);
    w.number<u32>(0xdeadbeef);
    w.number<u64>(1ull << 60);
    w.count(0);
    w.count(127);
    w.count(300);
    w.count(~0ull);
    w.real(-1.5f);
    w.text("São Tomé");
    CHECK(w.data()[1] == 0xef); // the low byte first, on every computer
    Reader r(w.data());
    CHECK(r.number<u8>() == 200);
    CHECK(r.number<u32>() == 0xdeadbeef);
    CHECK(r.number<u64>() == 1ull << 60);
    CHECK(r.count() == 0);
    CHECK(r.count() == 127);
    CHECK(r.count() == 300);
    CHECK(r.count() == ~0ull);
    CHECK(r.real() == -1.5f);
    CHECK(r.text(64) == "São Tomé");
    CHECK(r.done());

    CHECK(r.number<u32>() == 0); // past the end
    CHECK_FALSE(r.ok());
    const std::vector<u8> endless(20, 0xff), liar{0xff, 0xff, 0xff, 0xff, 0x0f, 'a'};
    Reader a(endless);
    CHECK(a.count() == 0);
    CHECK_FALSE(a.ok());
    Reader b(liar); // says it's four billion letters long
    CHECK(b.text(1u << 30).empty());
    CHECK_FALSE(b.ok());
    Reader c(liar);
    CHECK(c.text(10).empty());
    CHECK_FALSE(c.ok());

    std::mt19937 random(7); // noise: whatever it is, reading stays inside
    for (int i = 0; i < 2000; ++i) {
        std::vector<u8> noise(random() % 40);
        for (u8& x : noise) x = static_cast<u8>(random());
        Reader n(noise);
        for (int k = 0; k < 12; ++k) {
            switch (random() % 4) {
            case 0: n.count(); break;
            case 1: CHECK(n.text(16).size() <= 16); break;
            case 2: n.number<u64>(); break;
            default: CHECK(n.bytes(random() % 8).size() < 8); break;
            }
        }
        CHECK(n.left() <= noise.size());
    }
}

TEST_CASE("addresses: numbers, names and ports") {
    Address a;
    CHECK((parseAddress("192.168.1.20", a) && a.name == "192.168.1.20" && a.port == kDefaultPort));
    CHECK((parseAddress(" 10.0.0.2:9000 ", a) && a.name == "10.0.0.2" && a.port == 9000));
    CHECK((parseAddress("play.example.com:80", a) && a.name == "play.example.com" && a.port == 80));
    CHECK((parseAddress("::1", a) && a.name == "::1" && a.port == kDefaultPort));
    CHECK((parseAddress("[fe80::1]:7000", a) && a.name == "fe80::1" && a.port == 7000));
    for (const char* wrong : {"", " ", ":7777", "host:", "host:0", "host:70000", "host:12x", "[::1", "[::1]x", "[::1]:", "a b", "http://x"}) {
        INFO(wrong);
        CHECK_FALSE(parseAddress(wrong, a));
    }
}

TEST_CASE("a session: host, join, talk and leave" * doctest::skip(!available())) {
    Session host, ann, ben;
    std::string error;
    REQUIRE(host.host({.game = kGameOfTest, .port = 0, .players = 3, .playerName = "Host"}, error));
    REQUIRE(host.port() != 0);
    Event e;
    REQUIRE(host.nextEvent(e));
    CHECK((e.kind == Event::Kind::Ready && e.player == kHost && host.hosting()));
    const std::string address = "127.0.0.1:" + std::to_string(host.port());
    REQUIRE(ann.join({.game = kGameOfTest, .address = address, .playerName = "  Ann\n "}, error));
    CHECK(ann.state() == State::Joining);
    CHECK_FALSE(ann.send(kHost, bytesOf("too early"), Delivery::Sure));
    Party party{{&host, &ann, &ben}};
    REQUIRE(party.until([&] { return ann.online(); }));
    REQUIRE(ben.join({.game = kGameOfTest, .address = address}, error));
    REQUIRE(party.until([&] { return ben.online() && ann.players().size() == 3; }));

    // Everyone knows who's there.
    CHECK(ann.self() == 2);
    CHECK(ben.self() == 3);
    for (const Session* s : {&host, &ann, &ben}) {
        REQUIRE(s->players().size() == 3);
        CHECK(s->player(kHost)->name == "Host");
        CHECK(s->player(2)->name == "Ann");
        CHECK(s->player(3)->name == "Player 3");
    }
    CHECK(joining(host, {.game = kGameOfTest}) == "The game is full");

    // Messages: to the host, to one, to all but one; long ones too.
    CHECK_FALSE(ann.send(3, bytesOf("x"), Delivery::Sure)); // only through the host
    CHECK(ann.send(kHost, bytesOf("hello"), Delivery::Sure));
    Message m;
    REQUIRE(party.until([&] { return host.nextMessage(m); }));
    CHECK((m.from == 2 && m.bytes == bytesOf("hello")));
    const std::vector<u8> large(200 * 1024, 7);
    CHECK(host.send(3, large, Delivery::Sure));
    CHECK_FALSE(host.send(3, std::vector<u8>(kMostBytes, 7), Delivery::Sure));
    REQUIRE(party.until([&] { return ben.nextMessage(m); }));
    CHECK((m.from == kHost && m.bytes == large));
    host.sendAll(bytesOf("news"), Delivery::Sure, 3);
    REQUIRE(party.until([&] { return ann.nextMessage(m); }));
    CHECK(m.bytes == bytesOf("news"));
    CHECK_FALSE(ben.nextMessage(m));

    // One leaves, and the others hear of it; one is shown the door, and reads why.
    while (host.nextEvent(e) || ben.nextEvent(e)) {}
    ann.leave();
    CHECK(ann.state() == State::Offline);
    REQUIRE(party.until([&] { return ben.nextEvent(e); }));
    CHECK((e.kind == Event::Kind::PlayerLeft && e.player == 2 && !ben.player(2)));
    REQUIRE(host.nextEvent(e));
    CHECK((e.kind == Event::Kind::PlayerLeft && e.player == 2));
    host.kick(3, "Too good");
    REQUIRE(party.until([&] { return ben.nextEvent(e); }));
    CHECK((e.kind == Event::Kind::Ended && e.text == "Too good" && !ben.online()));
    CHECK(host.players().size() == 1);

    // Someone new gets a new number; the host ends it for them.
    REQUIRE(ann.join({.game = kGameOfTest, .address = address}, error));
    REQUIRE(party.until([&] { return ann.online(); }));
    CHECK(ann.self() == 4); // nobody gets a number that someone had
    while (ann.nextEvent(e)) {}
    host.leave();
    REQUIRE(party.until([&] { return ann.nextEvent(e); }));
    CHECK((e.kind == Event::Kind::Ended && e.text == "The host ended the game"));
}

TEST_CASE("a session: too slow for what's sent is told so, not skipped" * doctest::skip(!available())) {
    Session host, ann;
    std::string error;
    REQUIRE(host.host({.game = kGameOfTest, .port = 0}, error));
    REQUIRE(ann.join({.game = kGameOfTest, .address = "127.0.0.1:" + std::to_string(host.port())}, error));
    Party party{{&host, &ann}};
    REQUIRE(party.until([&] { return ann.online(); }));
    Event e;
    while (host.nextEvent(e)) {}
    const std::vector<u8> large(200 * 1024, 1);
    int sent = 0; // in one moment, far more than the line takes
    while (sent < 100 && host.send(2, large, Delivery::Sure)) ++sent;
    CHECK((sent > 5 && sent < 100));
    REQUIRE(party.until([&] { return host.nextEvent(e); }));
    CHECK((e.kind == Event::Kind::PlayerLeft && e.text == "The connection is too slow"));
}

TEST_CASE("a session refuses who doesn't belong" * doctest::skip(!available())) {
    Session host;
    std::string error;
    REQUIRE(host.host({.game = kGameOfTest, .port = 0, .password = "sesame", .server = true}, error));
    CHECK((host.self() == kNobody && host.players().empty())); // a server: nobody plays there
    CHECK(joining(host, {.game = kGameOfTest}) == "The game needs a password");
    CHECK(joining(host, {.game = kGameOfTest, .password = "wrong"}) == "The password is wrong");
    CHECK(joining(host, {.game = {"Other", "1.0"}, .password = "sesame"}) == "The host plays another game");
    CHECK(joining(host, {.game = {"Test", "1.1"}, .password = "sesame"}) == "The host has another version of the game, or other mods");
    CHECK(joining(host, {.game = kGameOfTest, .password = "sesame"}).empty());

    Session second; // the port is taken
    CHECK_FALSE(second.host({.game = kGameOfTest, .port = host.port()}, error));
    CHECK(error.find("can't be used") != std::string::npos);
    CHECK_FALSE(second.join({.game = kGameOfTest, .address = "not an address"}, error));
    // A name nobody has. It's looked up while the game goes on.
    REQUIRE(second.join({.game = kGameOfTest, .address = "nobody.invalid"}, error));
    CHECK(second.state() == State::Joining);
    Event e;
    Party party{{&second}};
    REQUIRE(party.until([&] { return second.nextEvent(e); }, 30.0));
    CHECK((e.kind == Event::Kind::Ended && e.text == "There's no computer named nobody.invalid"));
}

TEST_CASE("a bad connection: what's sure arrives, in order" * doctest::skip(!available())) {
    simulate({.lagMs = 50, .jitterMs = 5.0f, .lossPercent = 5.0f});
    Session host, ann;
    std::string error;
    REQUIRE(host.host({.game = kGameOfTest, .port = 0}, error));
    REQUIRE(ann.join({.game = kGameOfTest, .address = "localhost:" + std::to_string(host.port())}, error));
    Party party{{&host, &ann}};
    REQUIRE(party.until([&] { return ann.online(); }));
    constexpr u32 kMany = 400;
    for (u32 i = 0; i < kMany; ++i) {
        Writer sure, latest;
        sure.number(i);
        latest.number(i + 100000);
        CHECK(ann.send(kHost, sure.data(), Delivery::Sure));
        CHECK(ann.send(kHost, latest.data(), Delivery::Latest));
    }
    u32 next = 0, loose = 0;
    bool order = true;
    CHECK(party.until([&] {
        Message m;
        while (host.nextMessage(m)) {
            const u32 v = Reader(m.bytes).number<u32>();
            if (v >= 100000) ++loose;
            else order = order && v == next++;
        }
        return next == kMany && loose > kMany / 2; // those may still be on their way when the last sure one is here
    }));
    CHECK(order);
    CHECK_MESSAGE((loose > kMany / 2 && loose <= kMany), loose);
    party.until([&] { return ann.quality(kHost).pingMs > 0; });
    CHECK(ann.quality(kHost).pingMs >= 95);
    simulate({});
}
