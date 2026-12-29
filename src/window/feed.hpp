#pragma once

#include "world.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

namespace agent_world::viewer {

struct FeedUpdate {
    std::shared_ptr<const Snapshot> snapshot;
    bool retrying = false;
    std::chrono::steady_clock::time_point checked_at{};
};

// Owns the polling thread. Readers share an immutable snapshot and never
// wait for database access while drawing a frame.
class WorldFeed {
public:
    explicit WorldFeed(std::filesystem::path path);
    ~WorldFeed();

    FeedUpdate update() const;
    void set_background(bool value) { background_.store(value, std::memory_order_relaxed); }

private:
    void run(const std::filesystem::path& path);
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    FeedUpdate published_;
    bool stopped_ = false;
    std::atomic<bool> background_{false};
    std::thread worker_;
};

}  // namespace agent_world::viewer
