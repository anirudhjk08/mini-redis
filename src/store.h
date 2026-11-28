#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <unordered_map>

// Longest expiry we accept (about 100 years). Keeps "now + seconds" from overflowing.
constexpr long long kMaxExpireSeconds = 100LL * 365 * 24 * 3600;

// Thread-safe in-memory key-value store with optional per-key expiry.
class Store {
public:
    Store() = default;
    ~Store();  // stops the cleanup thread if it is running

    // A Store owns a mutex and a thread, so copying it makes no sense.
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    void set(const std::string& key, const std::string& value);   // also clears any expiry
    std::optional<std::string> get(const std::string& key);
    bool del(const std::string& key);                             // true if a live key was removed
    bool exists(const std::string& key);

    bool expire(const std::string& key, long long seconds);       // false if key missing
    bool expireMs(const std::string& key, long long milliseconds);
    long long ttl(const std::string& key);                        // -2 missing, -1 no expiry, else seconds left

    std::size_t size() const;  // physical entries, including expired ones not yet removed

    // Background cleanup of expired keys.
    void startCleanup(std::chrono::milliseconds interval);
    void stopCleanup();
    std::size_t removeExpired();  // one cleanup pass; returns how many keys it removed

private:
    using Clock = std::chrono::steady_clock;

    struct Entry {
        std::string value;
        std::optional<Clock::time_point> expiresAt;  // empty = never expires
    };

    static bool isExpired(const Entry& entry, Clock::time_point now);
    void eraseIfExpired(const std::string& key);
    void cleanupLoop(std::chrono::milliseconds interval);

    mutable std::shared_mutex mutex_;                 // protects map_
    std::unordered_map<std::string, Entry> map_;

    std::thread cleanupThread_;
    std::mutex cleanupMutex_;                         // protects stopRequested_
    std::condition_variable cleanupCv_;
    bool stopRequested_ = false;
};
