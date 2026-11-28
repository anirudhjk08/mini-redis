#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "net.h"
#include "store.h"
#include "thread_pool.h"

// TCP server. Two ways of serving clients, chosen by `poolThreads`:
//   poolThreads == 0 : one new thread per connection ("thread per client")
//   poolThreads  > 0 : a fixed pool of that many worker threads
// In both modes one thread serves one connection from start to finish.
class Server {
public:
    Server(Store& store, unsigned short port, std::size_t poolThreads);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    bool start(std::string& error);  // bind + listen + start the accept thread
    void stop();                     // stop accepting, finish clients, join every thread
    unsigned short port() const { return port_; }  // the real port (useful when you asked for 0)

private:
    void acceptLoop();
    void dispatch(std::shared_ptr<net::Socket> client);
    void handleClient(net::Socket& client);
    void reapFinishedClients();

    Store& store_;
    unsigned short port_;
    std::size_t poolThreads_;

    net::Socket listener_;
    std::atomic<bool> stopRequested_{false};
    std::thread acceptThread_;
    std::unique_ptr<ThreadPool> pool_;  // only used when poolThreads_ > 0

    // Thread-per-client bookkeeping, protected by clientsMutex_.
    std::mutex clientsMutex_;
    std::unordered_map<std::thread::id, std::thread> clientThreads_;
    std::vector<std::thread::id> finishedThreads_;
};
