#include "project_links.hpp"
#include "path_utf8.hpp"

#include <algorithm>
#include <fstream>

namespace agent_world {
namespace fs = std::filesystem;

CodexProjectLinks load_codex_project_links(const fs::path& file) {
    CodexProjectLinks links;
    std::ifstream input(file);
    std::string line;
    while (std::getline(input, line)) {
        const auto id_end = line.find('\t');
        if (id_end == 0 || id_end == std::string::npos) continue;
        const auto source_end = line.find('\t', id_end + 1);
        if (source_end == std::string::npos || line.find('\t', source_end + 1) != std::string::npos) continue;

        const auto session_id = line.substr(0, id_end);
        const auto source = path_from_utf8(line.substr(id_end + 1, source_end - id_end - 1));
        const auto target = path_from_utf8(line.substr(source_end + 1));
        if (!source.is_absolute() || !target.is_absolute() || source == target) continue;
        std::error_code error;
        const auto canonical_target = fs::canonical(target, error);
        if (error || !fs::is_directory(canonical_target, error)) continue;
        links.insert_or_assign(session_id, CodexProjectLink{path_utf8(source.lexically_normal()),
                                                            path_utf8(canonical_target)});
    }
    return links;
}

void apply_codex_project_links(Snapshot& snapshot, const CodexProjectLinks& links) {
    if (links.empty()) return;
    std::unordered_map<std::string, std::size_t> projects;
    for (std::size_t i = 0; i < snapshot.projects.size(); ++i) {
        projects.emplace(snapshot.projects[i].root, i);
    }

    for (auto& agent : snapshot.agents) {
        if (agent.provider != Provider::codex) continue;
        const auto link = links.find(agent.session_id);
        if (link == links.end() || agent.project != link->second.original_root) continue;

        const auto original = projects.find(agent.project);
        const auto first_seen = original == projects.end() ? agent.last_event_ms
            : snapshot.projects[original->second].first_seen_ms;
        agent.project = link->second.project_root;
        const auto [existing, inserted] = projects.emplace(agent.project, snapshot.projects.size());
        if (inserted) {
            snapshot.projects.push_back({agent.project, first_seen, agent.last_event_ms});
        } else {
            auto& project = snapshot.projects[existing->second];
            project.first_seen_ms = std::min(project.first_seen_ms, first_seen);
            project.last_seen_ms = std::max(project.last_seen_ms, agent.last_event_ms);
        }
    }
}

}  // namespace agent_world
