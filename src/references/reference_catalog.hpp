#pragma once

#include "references.hpp"
#include "world.hpp"

#include <string_view>

namespace agent_world::references {

struct Entry {
    // Skill/command name or project-relative path, without a trigger. Folders end in '/'.
    std::string name, detail;
};

struct Catalog {
    std::vector<Entry> skills, files;
    std::filesystem::path root;
};

// Skill targets include their provider prefix. File targets are unquoted.
struct Hover {
    Kind kind;
    std::string target;
};

// Resolve against the same immutable snapshot used for the suggestions.
// File excerpts are local display data only. Never attach them to a draft.
Entry preview(const Catalog& catalog, const Hover& hover, Provider provider);
Entry skill_preview(const std::vector<Entry>& skills, const std::string& target, Provider provider,
                    bool pending = false);
void sort_skills(std::vector<Entry>& skills);

// Disk I/O belongs on a worker. Filtering a snapshot needs no filesystem access.
Catalog discover(const std::filesystem::path& project, Provider provider);
std::vector<Entry> matches(const std::vector<Entry>& entries, std::string_view query, std::size_t limit);

}  // namespace agent_world::references
