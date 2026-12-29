#pragma once

#include "world.hpp"

#include <string>
#include <unordered_map>

namespace agent_world {

struct CodexProjectLink {
    std::string original_root;
    std::string project_root;
};

using CodexProjectLinks = std::unordered_map<std::string, CodexProjectLink>;

CodexProjectLinks load_codex_project_links(const std::filesystem::path& file);
void apply_codex_project_links(Snapshot& snapshot, const CodexProjectLinks& links);

}  // namespace agent_world
