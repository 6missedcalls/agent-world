#include "window/feed.hpp"

#include "project_links.hpp"

#include <chrono>
#include <exception>
#include <utility>

namespace agent_world::viewer {

WorldFeed::WorldFeed(std::filesystem::path path)
    : worker_([this, path = std::move(path)] { run(path); }) {}

WorldFeed::~WorldFeed() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

FeedUpdate WorldFeed::update() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return published_;
}

void WorldFeed::run(const std::filesystem::path& path) {
    using namespace std::chrono;
    std::unique_ptr<World> world;
    CodexProjectLinks links;
    auto refresh = steady_clock::now();
    std::int64_t last_revision = -1;
    while (true) {
        try {
            if (!world) {
                world = std::make_unique<World>(path);
                links = load_codex_project_links(path / "codex-project-links.tsv");
            }
            int batch = 0;
            while (batch < 8 && world->drain() != 0) ++batch;
            const auto now = steady_clock::now();
            if (world->revision() != last_revision || now >= refresh) {
                auto snapshot = std::make_shared<Snapshot>(world->viewer_snapshot(last_revision));
                apply_codex_project_links(*snapshot, links);
                last_revision = snapshot->revision;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    published_ = {std::move(snapshot), false, {}};
                }
                refresh = now + seconds(4);
            }
            std::lock_guard<std::mutex> lock(mutex_);
            published_.checked_at = batch < 8 ? now : steady_clock::time_point{};
        } catch (const std::exception&) {
            world.reset();
            last_revision = -1;
            std::lock_guard<std::mutex> lock(mutex_);
            published_.retrying = true;
        }
        std::unique_lock<std::mutex> lock(mutex_);
        const bool idle = background_.load(std::memory_order_relaxed) || published_.retrying;
        if (wake_.wait_for(lock, milliseconds(idle ? 950 : 220), [this] { return stopped_; })) return;
    }
}

}  // namespace agent_world::viewer
