#pragma once

#include "provider_io.hpp"
#include "path_utf8.hpp"

namespace agent_world::provider {

inline constexpr char codex_initialize[] =
    R"({"id":1,"method":"initialize","params":{"clientInfo":{"name":"agent_world","title":"Agent World","version":")"
    AGENT_WORLD_VERSION R"("}}})";

inline std::string codex_list_skills(int id, const std::string& project) {
    return "{\"id\":" + std::to_string(id) +
        ",\"method\":\"skills/list\",\"params\":{\"cwds\":[" + quote(project) + "]}}\n";
}

// The picker and turn adapter apply the same rules. Paths always come from
// this provider response and are never constructed from a typed mention.
template<class Visit>
void enabled_codex_skills(Record reply, const std::string& project, Visit visit) {
    reply.rows("data", [&](Record row) {
        if (row.text("cwd") != project) return;
        row.rows("skills", [&](Record skill) {
            if (!skill.flag("enabled")) return;
            const auto name = skill.text("name"), path = skill.text("path");
            if (name.empty() || path.empty() || path.size() > 4096 ||
                path.find_first_of("\r\n") != path.npos) return;
            const auto file = path_from_utf8(path);
            if (!file.is_absolute() || file.filename() != "SKILL.md") return;
            visit(skill,name,path);
        });
    });
}

}  // namespace agent_world::provider
