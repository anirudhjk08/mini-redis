#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "net.h"
#include "server.h"
#include "store.h"

// NOTE: Catch2 assertions are only used on the main thread. Worker threads just count
// problems in an atomic, and the main thread asserts on the totals after join().

TEST_CASE("many threads writing and reading at once lose nothing", "[concurrency]") {
    constexpr int kWriters = 8;
    constexpr int kKeysPerWriter = 5000;

    Store store;
    std::atomic<bool> writersDone{false};

    std::vector<std::thread> writers;
    for (int t = 0; t < kWriters; ++t) {
        writers.emplace_back([&store, t] {
            for (int i = 0; i < kKeysPerWriter; ++i) {
                store.set("t" + std::to_string(t) + ":" + std::to_string(i), "v");
            }
        });
    }

    // Readers hammer the store while the writers are inserting (this is the dangerous part).
    std::vector<std::thread> readers;
    for (int r = 0; r < 4; ++r) {
        readers.emplace_back([&store, &writersDone] {
            while (!writersDone) {
                store.get("t0:100");
                store.exists("t3:4000");
                store.size();
            }
        });
    }

    for (std::thread& w : writers) {
        w.join();
    }
    writersDone = true;
    for (std::thread& r : readers) {
        r.join();
    }

    CHECK(store.size() == static_cast<std::size_t>(kWriters) * kKeysPerWriter);
    for (int t = 0; t < kWriters; ++t) {
        CHECK(store.get("t" + std::to_string(t) + ":0").has_value());
        CHECK(store.get("t" + std::to_string(t) + ":4999").has_value());
    }
}

TEST_CASE("mixed operations on shared keys with expiry and cleanup running", "[concurrency]") {
    constexpr int kThreads = 8;
    constexpr int kOpsPerThread = 20000;
    constexpr int kKeySpace = 50;

    Store store;
    store.startCleanup(std::chrono::milliseconds(5));

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&store, t] {
            std::mt19937 rng(static_cast<unsigned>(t) + 1);
            for (int i = 0; i < kOpsPerThread; ++i) {
                const std::string key = "k" + std::to_string(rng() % kKeySpace);
                switch (rng() % 6) {
                    case 0: store.set(key, "v"); break;
                    case 1: store.get(key); break;
                    case 2: store.del(key); break;
                    case 3: store.expireMs(key, static_cast<long long>(rng() % 3)); break;
                    case 4: store.ttl(key); break;
                    default: store.exists(key); break;
                }
            }
        });
    }
    for (std::thread& th : threads) {
        th.join();
    }
    store.stopCleanup();

    // We cannot predict the final contents, but the store must still be consistent.
    CHECK(store.size() <= static_cast<std::size_t>(kKeySpace));
}

namespace {

// One TCP client: SET then GET many keys and verify every reply.
void runClient(unsigned short port, int id, int requests, std::atomic<int>& failures) {
    std::string error;
    net::Socket socket(net::connectTo("127.0.0.1", port, error));
    if (!socket.valid()) {
        ++failures;
        return;
    }

    std::string pending;
    std::string reply;
    auto roundTrip = [&](const std::string& line, const std::string& expected) {
        if (!net::sendAll(socket.get(), line + "\n") ||
            !net::readLine(socket.get(), pending, reply) || reply != expected) {
            ++failures;
        }
    };

    for (int i = 0; i < requests; ++i) {
        const std::string key = "c" + std::to_string(id) + ":" + std::to_string(i);
        const std::string value = "v" + std::to_string(id) + "_" + std::to_string(i);
        roundTrip("SET " + key + " " + value, "OK");
        roundTrip("GET " + key, value);
    }
}

}  // namespace

TEST_CASE("many TCP clients at once all get correct replies", "[concurrency][tcp]") {
    // 0 = thread per client, 4 = pool of 4 workers serving 32 clients
    const int poolThreads = GENERATE(0, 4);
    INFO("poolThreads = " << poolThreads);

    constexpr int kClients = 32;
    constexpr int kRequestsPerClient = 100;

    Store store;
    store.startCleanup(std::chrono::milliseconds(50));
    Server server(store, 0, static_cast<std::size_t>(poolThreads));  // port 0: OS picks a free port

    std::string error;
    REQUIRE(server.start(error));
    REQUIRE(server.port() != 0);

    std::atomic<int> failures{0};
    std::vector<std::thread> clients;
    for (int id = 0; id < kClients; ++id) {
        clients.emplace_back(runClient, server.port(), id, kRequestsPerClient, std::ref(failures));
    }
    for (std::thread& c : clients) {
        c.join();
    }

    CHECK(failures == 0);
    CHECK(store.size() == static_cast<std::size_t>(kClients) * kRequestsPerClient);

    server.stop();
    store.stopCleanup();
}
