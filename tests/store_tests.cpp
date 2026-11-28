#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>
#include <thread>

#include "store.h"

namespace {

using namespace std::chrono_literals;

// Polls until pred() is true or the timeout passes. Avoids fragile fixed sleeps.
template <typename Pred>
bool waitUntil(Pred pred, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!pred()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(5ms);
    }
    return true;
}

}  // namespace

TEST_CASE("set then get returns the value", "[store]") {
    Store store;
    store.set("a", "1");
    REQUIRE(store.get("a").has_value());
    CHECK(*store.get("a") == "1");
}

TEST_CASE("set overwrites an existing value", "[store]") {
    Store store;
    store.set("a", "1");
    store.set("a", "2");
    CHECK(*store.get("a") == "2");
    CHECK(store.size() == 1);
}

TEST_CASE("get on a missing key is empty", "[store]") {
    Store store;
    CHECK_FALSE(store.get("nope").has_value());
}

TEST_CASE("del removes a key and reports whether it existed", "[store]") {
    Store store;
    store.set("a", "1");
    CHECK(store.del("a"));
    CHECK_FALSE(store.del("a"));
    CHECK_FALSE(store.exists("a"));
}

TEST_CASE("exists reflects presence", "[store]") {
    Store store;
    CHECK_FALSE(store.exists("a"));
    store.set("a", "1");
    CHECK(store.exists("a"));
}

TEST_CASE("ttl is -2 for missing keys and -1 for keys without expiry", "[store][expiry]") {
    Store store;
    CHECK(store.ttl("nope") == -2);
    store.set("a", "1");
    CHECK(store.ttl("a") == -1);
}

TEST_CASE("expire on a missing key returns false", "[store][expiry]") {
    Store store;
    CHECK_FALSE(store.expire("nope", 10));
}

TEST_CASE("expire sets a ttl close to the requested seconds", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    REQUIRE(store.expire("a", 10));
    const long long ttl = store.ttl("a");
    CHECK(ttl >= 9);
    CHECK(ttl <= 10);
}

TEST_CASE("set clears an existing expiry", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    store.expire("a", 10);
    store.set("a", "2");
    CHECK(store.ttl("a") == -1);
}

TEST_CASE("an enormous expire value is clamped, not overflowed", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    REQUIRE(store.expire("a", 999999999999999999LL));
    CHECK(store.ttl("a") > 0);
    CHECK(store.exists("a"));
}

TEST_CASE("lazy deletion: an expired key is removed when it is touched", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    REQUIRE(store.expireMs("a", 20));
    std::this_thread::sleep_for(60ms);

    CHECK(store.size() == 1);                // nobody touched it, so it is still physically there
    CHECK_FALSE(store.get("a").has_value()); // reading it notices it is expired...
    CHECK(store.size() == 0);                // ...and deletes it
}

TEST_CASE("expired keys look missing to exists, ttl, del and expire", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    store.expireMs("a", 10);
    std::this_thread::sleep_for(40ms);
    CHECK_FALSE(store.exists("a"));

    store.set("b", "1");
    store.expireMs("b", 10);
    std::this_thread::sleep_for(40ms);
    CHECK(store.ttl("b") == -2);

    store.set("c", "1");
    store.expireMs("c", 10);
    std::this_thread::sleep_for(40ms);
    CHECK_FALSE(store.del("c"));

    store.set("d", "1");
    store.expireMs("d", 10);
    std::this_thread::sleep_for(40ms);
    CHECK_FALSE(store.expire("d", 10));
}

TEST_CASE("expire with 0 seconds makes the key disappear", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    REQUIRE(store.expire("a", 0));
    CHECK_FALSE(store.exists("a"));
}

TEST_CASE("the background thread removes expired keys nobody reads", "[store][expiry]") {
    Store store;
    store.startCleanup(10ms);
    for (int i = 0; i < 50; ++i) {
        const std::string key = "k" + std::to_string(i);
        store.set(key, "v");
        store.expireMs(key, 20);
    }
    store.set("keeper", "v");

    // We never call get() on the expiring keys, so only the cleanup thread can remove them.
    CHECK(waitUntil([&] { return store.size() == 1; }, 3000ms));
    CHECK(store.exists("keeper"));
    store.stopCleanup();
}

TEST_CASE("removeExpired reports how many keys it removed", "[store][expiry]") {
    Store store;
    store.set("a", "1");
    store.set("b", "1");
    store.set("c", "1");
    store.expireMs("a", 10);
    store.expireMs("b", 10);
    std::this_thread::sleep_for(40ms);
    CHECK(store.removeExpired() == 2);
    CHECK(store.size() == 1);
}

TEST_CASE("startCleanup and stopCleanup can be repeated and stop is prompt", "[store][expiry]") {
    Store store;
    store.startCleanup(10s);  // a very long interval...
    const auto begin = std::chrono::steady_clock::now();
    store.stopCleanup();      // ...must not make stop wait 10 seconds
    CHECK(std::chrono::steady_clock::now() - begin < 2s);

    store.startCleanup(10ms);
    store.stopCleanup();
    store.stopCleanup();  // stopping twice is harmless
}
