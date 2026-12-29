#pragma once

#include "world.hpp"

#include <array>
#include <filesystem>
#include <string>

namespace agent_world::setup {

enum class Action { inspect, connect, disconnect };

struct Tool {
    Provider provider = Provider::codex;
    bool available = false;  // CLI supports these hooks and registration is allowed
    bool installed = false;  // all hooks are registered and the relay exists
    bool partial = false;    // repair or remove an incomplete registration
    bool update_available = false;  // registered helper differs from this build
    bool failed = false;     // requested change could not be applied
    std::string version;
    std::string message;     // short, safe status or error, no paths
};

using Report = std::array<Tool, 2>;  // Codex, Claude
using Selection = std::array<bool, 2>;

// Blocking operation for a background thread. Inspect never modifies profiles.
Report configure(const std::filesystem::path& state, Action action = Action::inspect,
                 Selection selected = {false, false});

}  // namespace agent_world::setup
