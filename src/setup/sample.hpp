#pragma once

#include "world_scene.hpp"

#include <array>

namespace agent_world::setup {

// Borrowed by the existing 3D renderer only. No project path, provider
// client, SQLite handle or reference to the user's live map.
class Sample {
public:
    explicit Sample(double time);
    Sample(const Sample&) = delete;
    Sample& operator=(const Sample&) = delete;

    bool advance(double time);
    const char* caption() const;
    const std::vector<Island>& islands() const { return islands_; }
    const std::vector<Exchange>& exchanges() const { return exchanges_; }

private:
    Project project_{"sample", 0, 0};
    std::array<Agent, 3> crew_{};
    std::vector<Island> islands_{1};
    std::vector<Exchange> exchanges_;
    double start_;
    int beat_ = -1;
};

}  // namespace agent_world::setup
