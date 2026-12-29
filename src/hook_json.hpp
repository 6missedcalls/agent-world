#pragma once

#include "world.hpp"

namespace agent_world {
struct HookFields {
    std::string event, session, cwd, agent, model;
    // A malformed child identity must never be treated as an absent one.
    bool invalid_agent = false;
};

HookFields decode_hook(const std::string& input);
std::string encode_snapshot(const Snapshot& snapshot);
}  // namespace agent_world
