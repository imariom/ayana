#include <ayana/core/EventBus.h>
#include <doctest/doctest.h>

#include <string>
#include <thread>
#include <vector>

using namespace ayana;

namespace {
struct Ping {
    int value = 0;
};
struct Named {
    std::string name;
};
} // namespace

TEST_CASE("events reach the subscribers of their type, in order") {
    EventBus bus;
    std::vector<std::string> got;
    auto a = bus.subscribe<Ping>([&](const Ping& p) { got.push_back("a" + std::to_string(p.value)); });
    auto b = bus.subscribe<Ping>([&](const Ping& p) { got.push_back("b" + std::to_string(p.value)); });
    auto n = bus.subscribe<Named>([&](const Named& e) { got.push_back(e.name); });
    bus.publish(Ping{1});
    bus.publish(Named{"x"});
    CHECK(got == std::vector<std::string>{"a1", "b1", "x"});
    CHECK(bus.subscriberCount<Ping>() == 2);
}

TEST_CASE("a subscription ends when it is destroyed or reset") {
    EventBus bus;
    int count = 0;
    {
        auto s = bus.subscribe<Ping>([&](const Ping&) { ++count; });
        bus.publish(Ping{});
        auto moved = std::move(s);
        CHECK_FALSE(s.active());
        CHECK(moved.active());
        bus.publish(Ping{});
    }
    bus.publish(Ping{});
    CHECK(count == 2);
    CHECK(bus.subscriberCount<Ping>() == 0);

    auto r = bus.subscribe<Ping>([&](const Ping&) { ++count; });
    r.reset();
    bus.publish(Ping{});
    CHECK(count == 2);
}

TEST_CASE("a subscription may outlive its bus") {
    EventBus::Subscription s;
    {
        EventBus bus;
        s = bus.subscribe<Ping>([](const Ping&) {});
    }
    CHECK_FALSE(s.active());
    s.reset(); // no crash
}

TEST_CASE("handlers may unsubscribe while an event is delivered") {
    EventBus bus;
    int first = 0, second = 0;
    EventBus::Subscription b;
    auto a = bus.subscribe<Ping>([&](const Ping&) {
        ++first;
        b.reset(); // takes effect from the next publish
    });
    b = bus.subscribe<Ping>([&](const Ping&) { ++second; });
    bus.publish(Ping{});
    bus.publish(Ping{});
    CHECK(first == 2);
    CHECK(second == 1);
}

TEST_CASE("events posted from other threads are delivered by dispatchQueued, in order") {
    EventBus bus;
    std::vector<int> got;
    auto s = bus.subscribe<Ping>([&](const Ping& p) { got.push_back(p.value); });
    std::thread worker([&] {
        for (int i = 0; i < 100; ++i) bus.post(Ping{i});
    });
    worker.join();
    CHECK(got.empty());
    CHECK(bus.dispatchQueued() == 100);
    REQUIRE(got.size() == 100);
    for (int i = 0; i < 100; ++i) CHECK(got[static_cast<usize>(i)] == i);
    CHECK(bus.dispatchQueued() == 0);
}
