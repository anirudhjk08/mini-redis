#include <chrono>
#include <csignal>
#include <cstddef>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

#include "server.h"
#include "store.h"

namespace {

volatile std::sig_atomic_t g_stopRequested = 0;

void onSignal(int) { g_stopRequested = 1; }  // a signal handler may only do very simple things

void printUsage() {
    std::cout << "Usage: mini_redis_server [--port N] [--pool N]\n"
                 "  --port N  TCP port on 127.0.0.1 (default 6380)\n"
                 "  --pool N  worker threads in the pool (default 8); 0 = one thread per client\n";
}

}  // namespace

int main(int argc, char** argv) {
    unsigned short port = 6380;
    std::size_t poolThreads = 8;

    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--port" && i + 1 < argc) {
                port = static_cast<unsigned short>(std::stoi(argv[++i]));
            } else if (arg == "--pool" && i + 1 < argc) {
                poolThreads = static_cast<std::size_t>(std::stoul(argv[++i]));
            } else {
                printUsage();
                return 1;
            }
        }
    } catch (const std::exception&) {
        printUsage();
        return 1;
    }

    // Declaration order matters: `store` is destroyed AFTER `server`, which uses it.
    Store store;
    Server server(store, port, poolThreads);

    std::string error;
    if (!server.start(error)) {
        std::cerr << "Could not start server: " << error << "\n";
        return 1;
    }
    store.startCleanup(std::chrono::milliseconds(100));

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    std::cout << "mini-redis listening on 127.0.0.1:" << server.port();
    if (poolThreads == 0) {
        std::cout << " (thread per client)";
    } else {
        std::cout << " (pool of " << poolThreads << " threads)";
    }
    std::cout << "\nPress Ctrl+C to stop.\n";

    while (!g_stopRequested) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "\nShutting down...\n";
    server.stop();
    store.stopCleanup();
    return 0;
}
