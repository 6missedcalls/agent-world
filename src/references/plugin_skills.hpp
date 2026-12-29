#pragma once

#include "reference_catalog.hpp"

#include <functional>

namespace agent_world::references {

// Shared bounded reader for names, descriptions and invocation restrictions.
Entry read_skill(const std::filesystem::path& file, Provider provider, const std::string& command = {},
                 bool prefer_header = false);
Entry read_skill_header(std::string header, const std::filesystem::path& file, Provider provider,
                        const std::string& command, bool prefer_header);
std::filesystem::path config_home(Provider provider, const std::filesystem::path& home);

std::vector<Entry> codex_plugin_skills(const std::string& project, const std::function<bool()>& canceled);
std::vector<Entry> claude_plugin_skills(const std::string& project, const std::function<bool()>& canceled);

// Runs only on the skill picker worker, never on the render thread or for @files.
std::vector<Entry> plugin_skills(const std::string& project, Provider provider,
                                 const std::function<bool()>& canceled);

}  // namespace agent_world::references
