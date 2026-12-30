#pragma once

#include "world.hpp"

#include <functional>
#include <utility>

namespace agent_world::setup {

// A connection uses a fixed per-user command even when the installed
// application is moved, updated or closed.
std::filesystem::path bundled_relay();
std::filesystem::path relay_path(const std::filesystem::path& state);
std::string hook_command(const std::filesystem::path& state, Provider which);
bool installed_relay(const std::filesystem::path& state);
bool relay_matches(const std::filesystem::path& state, const std::filesystem::path& source);
void deploy_relay(const std::filesystem::path& state, const std::filesystem::path& source,
                  const std::function<bool()>& commit_profiles);

// Only called with an absolute packaged binary or a known provider name.
// Returns stdout only, bounded in size and time. Never surface CLI diagnostics.
std::string probe(const std::string& executable, const std::filesystem::path& directory,
                  const std::vector<std::string>& arguments, std::string input = {},
                  std::pair<std::string, std::string> profile = {});

}  // namespace agent_world::setup
