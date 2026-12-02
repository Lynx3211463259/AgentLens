#include <catch.hpp>
#include "agentlens/events/EventBus.h"

#include <atomic>
#include <thread>
#include <chrono>

using namespace agentlens;

TEST_CASE("EventBus gives each subscriber an independent queue", "[eventbus]") {
    auto& bus = EventBus::instance();
    auto s1 = bus.subscribe();
    auto s2 = bus.subscribe();
    REQUIRE(s1 != s2);

    bus.publish("test.a", Json{{"n", 1}});

    uint64_t l1 = 0, l2 = 0;
    auto e1 = bus.drain(s1, l1, 0);
    auto e2 = bus.drain(s2, l2, 0);
    // Both subscribers see the event; one draining does not starve the other.
    REQUIRE(e1.size() == 1);
    REQUIRE(e2.size() == 1);
    REQUIRE(e1[0].kind == "test.a");

    // Draining again yields nothing new.
    auto e1b = bus.drain(s1, l1, 0);
    REQUIRE(e1b.empty());

    bus.unsubscribe(s1);
    bus.unsubscribe(s2);
}

TEST_CASE("EventBus unsubscribe only removes the target subscriber", "[eventbus]") {
    auto& bus = EventBus::instance();
    auto keep = bus.subscribe();
    auto drop = bus.subscribe();
    bus.unsubscribe(drop);

    bus.publish("test.b", Json{{"n", 2}});

    uint64_t lk = 0;
    auto ek = bus.drain(keep, lk, 0);
    REQUIRE(ek.size() == 1);

    uint64_t ld = 0;
    auto ed = bus.drain(drop, ld, 0); // unsubscribed -> empty, no crash
    REQUIRE(ed.empty());

    bus.unsubscribe(keep);
}

TEST_CASE("EventBus async listener receives events off the publish thread", "[eventbus]") {
    auto& bus = EventBus::instance();
    std::atomic<int> count{0};
    std::atomic<std::thread::id> publishThread{std::this_thread::get_id()};
    std::atomic<bool> ranOnDifferentThread{false};

    bus.addAsyncListener([&](const std::string& kind, const Json&) {
        if (kind == "test.async") {
            if (std::this_thread::get_id() != publishThread.load())
                ranOnDifferentThread.store(true);
            count++;
        }
    });

    bus.publish("test.async", Json{{"x", 1}});
    for (int i = 0; i < 100 && count.load() == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

    REQUIRE(count.load() >= 1);
    REQUIRE(ranOnDifferentThread.load());
}

TEST_CASE("EventBus sync listener runs inline", "[eventbus]") {
    auto& bus = EventBus::instance();
    std::atomic<int> hits{0};
    bus.addListener([&](const std::string& kind, const Json&) {
        if (kind == "test.sync") hits++;
    });
    bus.publish("test.sync", Json::object());
    REQUIRE(hits.load() == 1);
}
