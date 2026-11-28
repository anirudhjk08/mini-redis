#include "store.h"

#include <algorithm>

namespace {

#ifdef MINI_REDIS_NO_LOCKING
// UNSAFE demo build: "locks" that do nothing.
struct NoLock {
    template <typename Mutex>
    explicit NoLock(Mutex&) {}
};
using WriteLock = NoLock;
using ReadLock = NoLock;
#else
using WriteLock = std::unique_lock<std::shared_mutex>;  // exclusive: one writer, no readers
using ReadLock = std::shared_lock<std::shared_mutex>;   // shared: many readers at once
#endif

constexpr long long kMaxExpireMs = kMaxExpireSeconds * 1000;

}  // namespace

Store::~Store() { stopCleanup(); }

bool Store::isExpired(const Entry& entry, Clock::time_point now) {
    return entry.expiresAt.has_value() && now >= *entry.expiresAt;
}

void Store::set(const std::string& key, const std::string& value) {
    WriteLock lock(mutex_);
    map_.insert_or_assign(key, Entry{value, std::nullopt});
}

std::optional<std::string> Store::get(const std::string& key) {
    {
        ReadLock lock(mutex_);
        auto it = map_.find(key);
        if (it == map_.end()) {
            return std::nullopt;
        }
        if (!isExpired(it->second, Clock::now())) {
            return it->second.value;  // copied out while the lock is still held
        }
    }  // read lock released here
    eraseIfExpired(key);  // lazy deletion
    return std::nullopt;
}

bool Store::exists(const std::string& key) {
    {
        ReadLock lock(mutex_);
        auto it = map_.find(key);
        if (it == map_.end()) {
            return false;
        }
        if (!isExpired(it->second, Clock::now())) {
            return true;
        }
    }
    eraseIfExpired(key);
    return false;
}

bool Store::del(const std::string& key) {
    WriteLock lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) {
        return false;
    }
    const bool wasLive = !isExpired(it->second, Clock::now());
    map_.erase(it);
    return wasLive;  // deleting an already-expired key counts as "nothing deleted"
}

bool Store::expire(const std::string& key, long long seconds) {
    seconds = std::clamp(seconds, 0LL, kMaxExpireSeconds);
    return expireMs(key, seconds * 1000);
}

bool Store::expireMs(const std::string& key, long long milliseconds) {
    milliseconds = std::clamp(milliseconds, 0LL, kMaxExpireMs);
    WriteLock lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) {
        return false;
    }
    const Clock::time_point now = Clock::now();
    if (isExpired(it->second, now)) {
        map_.erase(it);
        return false;
    }
    it->second.expiresAt = now + std::chrono::milliseconds(milliseconds);
    return true;
}

long long Store::ttl(const std::string& key) {
    {
        ReadLock lock(mutex_);
        auto it = map_.find(key);
        if (it == map_.end()) {
            return -2;
        }
        const Clock::time_point now = Clock::now();
        if (!isExpired(it->second, now)) {
            if (!it->second.expiresAt.has_value()) {
                return -1;
            }
            const long long remainingMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(*it->second.expiresAt - now).count();
            return (remainingMs + 999) / 1000;  // round up to whole seconds
        }
    }
    eraseIfExpired(key);
    return -2;
}

std::size_t Store::size() const {
    ReadLock lock(mutex_);
    return map_.size();
}

// Called after we saw an expired key under a read lock. We now need a write lock to
// erase it. In the gap between the two locks another thread may have replaced the key
// with a fresh SET, so we must check again before erasing.
void Store::eraseIfExpired(const std::string& key) {
    WriteLock lock(mutex_);
    auto it = map_.find(key);
    if (it != map_.end() && isExpired(it->second, Clock::now())) {
        map_.erase(it);
    }
}

std::size_t Store::removeExpired() {
    WriteLock lock(mutex_);
    const Clock::time_point now = Clock::now();
    std::size_t removed = 0;
    for (auto it = map_.begin(); it != map_.end();) {
        if (isExpired(it->second, now)) {
            it = map_.erase(it);  // erase returns the next valid iterator
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

void Store::startCleanup(std::chrono::milliseconds interval) {
    if (cleanupThread_.joinable()) {
        return;  // already running
    }
    {
        std::lock_guard<std::mutex> lock(cleanupMutex_);
        stopRequested_ = false;
    }
    cleanupThread_ = std::thread(&Store::cleanupLoop, this, interval);
}

void Store::stopCleanup() {
    {
        std::lock_guard<std::mutex> lock(cleanupMutex_);
        stopRequested_ = true;
    }
    cleanupCv_.notify_all();  // wake the thread now instead of waiting out its sleep
    if (cleanupThread_.joinable()) {
        cleanupThread_.join();
    }
}

void Store::cleanupLoop(std::chrono::milliseconds interval) {
    std::unique_lock<std::mutex> lock(cleanupMutex_);
    while (!stopRequested_) {
        // Sleep for `interval`, but wake early if stopRequested_ becomes true.
        cleanupCv_.wait_for(lock, interval, [this] { return stopRequested_; });
        if (stopRequested_) {
            break;
        }
        lock.unlock();   // do not hold cleanupMutex_ while doing the real work
        removeExpired();
        lock.lock();
    }
}
