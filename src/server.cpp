#include "server.h"

#include <utility>

#include "executor.h"

namespace {

constexpr int kPollMs = 200;                       // how often idle loops check for shutdown
constexpr std::size_t kMaxLineLength = 64 * 1024;  // protects us from a client that never sends '\n'

}  // namespace

Server::Server(Store& store, unsigned short port, std::size_t poolThreads)
    : store_(store), port_(port), poolThreads_(poolThreads) {}

Server::~Server() { stop(); }

bool Server::start(std::string& error) {
    if (acceptThread_.joinable()) {
        return true;  // already started
    }
    const net::SocketHandle handle = net::listenOn(port_, error);
    if (handle == net::kInvalidSocket) {
        return false;
    }
    listener_ = net::Socket(handle);
    port_ = net::localPort(handle);

    if (poolThreads_ > 0) {
        pool_ = std::make_unique<ThreadPool>(poolThreads_);
    }
    acceptThread_ = std::thread(&Server::acceptLoop, this);
    return true;
}

void Server::stop() {
    stopRequested_ = true;  // every loop below checks this flag

    if (acceptThread_.joinable()) {
        acceptThread_.join();
    }
    listener_.reset();

    // Thread-per-client mode: join every client thread that is left.
    // We join OUTSIDE the lock because a finishing thread needs the lock.
    std::unordered_map<std::thread::id, std::thread> remaining;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        remaining.swap(clientThreads_);
    }
    for (auto& entry : remaining) {
        entry.second.join();
    }

    // Pool mode: the destructor finishes queued tasks (they exit at once) and joins workers.
    pool_.reset();
}

void Server::acceptLoop() {
    while (!stopRequested_) {
        reapFinishedClients();

        // accept() would block forever, so wait for a connection with a timeout.
        // That lets this loop notice stopRequested_ every 200 ms.
        const int ready = net::waitReadable(listener_.get(), kPollMs);
        if (ready < 0) {
            break;
        }
        if (ready == 0) {
            continue;
        }

        const net::SocketHandle handle = net::acceptClient(listener_.get());
        if (handle == net::kInvalidSocket) {
            continue;
        }
        dispatch(std::make_shared<net::Socket>(handle));
    }
}

// std::function needs a copyable callable, but net::Socket is move-only.
// shared_ptr<Socket> is copyable, and the socket closes when the last copy dies.
void Server::dispatch(std::shared_ptr<net::Socket> client) {
    if (pool_) {
        pool_->submit([this, client] {
            handleClient(*client);
            client->reset();
        });
        return;
    }

    std::lock_guard<std::mutex> lock(clientsMutex_);
    std::thread worker([this, client] {
        handleClient(*client);
        client->reset();
        std::lock_guard<std::mutex> guard(clientsMutex_);  // waits until we are registered below
        finishedThreads_.push_back(std::this_thread::get_id());
    });
    const std::thread::id id = worker.get_id();
    clientThreads_.emplace(id, std::move(worker));
}

// Joins client threads that announced they are done, so they do not pile up forever.
void Server::reapFinishedClients() {
    std::vector<std::thread> toJoin;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (const std::thread::id& id : finishedThreads_) {
            auto it = clientThreads_.find(id);
            if (it != clientThreads_.end()) {
                toJoin.push_back(std::move(it->second));
                clientThreads_.erase(it);
            }
        }
        finishedThreads_.clear();
    }
    for (std::thread& t : toJoin) {
        t.join();
    }
}

// Serves one connection: read bytes, cut them into lines, answer each line.
void Server::handleClient(net::Socket& client) {
    std::string pending;  // bytes received but not yet forming a full line
    char buffer[4096];

    while (!stopRequested_) {
        const int ready = net::waitReadable(client.get(), kPollMs);
        if (ready < 0) {
            return;
        }
        if (ready == 0) {
            continue;  // nothing arrived yet: loop around and re-check stopRequested_
        }

        const int n = net::receiveSome(client.get(), buffer, static_cast<int>(sizeof(buffer)));
        if (n <= 0) {
            return;  // 0 = client closed the connection, <0 = error
        }
        pending.append(buffer, static_cast<std::size_t>(n));

        // TCP is a byte stream: one recv() may hold half a line or several lines.
        std::size_t newline;
        while ((newline = pending.find('\n')) != std::string::npos) {
            std::string line = pending.substr(0, newline);
            pending.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty()) {
                continue;  // ignore blank lines
            }
            const std::string reply = handleLine(store_, line) + "\r\n";
            if (!net::sendAll(client.get(), reply)) {
                return;
            }
        }

        if (pending.size() > kMaxLineLength) {
            net::sendAll(client.get(), "ERR line too long\r\n");
            return;
        }
    }
}
