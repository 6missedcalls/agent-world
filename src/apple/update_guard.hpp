#pragma once

#include "characters.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

namespace agent_world::updates {
using Clock = std::chrono::steady_clock;

inline bool runner_idle(const CharacterState& state) {
    return !state.save_pending && state.storage_error.empty() &&
        std::none_of(state.characters.begin(), state.characters.end(),
                     [](const Character& c) { return c.running || c.queued; });
}

inline bool fresh(Clock::time_point sample, Clock::time_point now) {
    return sample != Clock::time_point{} && sample <= now && now - sample < std::chrono::seconds(3);
}

inline bool hooks_idle(const Snapshot* snapshot, bool retrying, Clock::time_point checked, Clock::time_point now) {
    return snapshot && !retrying && fresh(checked, now) &&
        std::none_of(snapshot->agents.begin(), snapshot->agents.end(),
                     [](const Agent& agent) { return agent.status == Status::working; });
}

// Sparkle calls its postponement delegate only once. A second attempt must
// never bypass the pending decision, including during modal UI or after sleep.
class Restart {
public:
    bool pending() const { return static_cast<bool>(resume_); }
    void cancel() { resume_ = {}; }
    void defer(std::function<void()> resume) {
        if (pending()) return;
        resume_ = std::move(resume);
        last_ = quiet_ = {};
    }

    template <typename Check>
    void poll(Clock::time_point now, Check idle) {
        using namespace std::chrono;
        if (!pending() || now - last_ < milliseconds(250)) return;
        if (now - last_ > seconds(2)) quiet_ = {};
        last_ = now;
        if (!idle()) {
            quiet_ = {};
            return;
        }
        if (quiet_ == Clock::time_point{}) quiet_ = now;
        if (now - quiet_ >= seconds(5)) {
            auto resume = std::exchange(resume_, {});
            resume();
        }
    }

private:
    std::function<void()> resume_;
    Clock::time_point last_{}, quiet_{};
};

}  // namespace agent_world::updates
