#include "hook_json.hpp"
#include "json.hpp"

namespace agent_world {
using namespace data;

HookFields decode_hook(const std::string& input) {
    const auto row = decode(input);
    HookFields fields{text(row, "hook_event_name"), text(row, "session_id"), text(row, "cwd"),
                      text(row, "agent_id"), text(row, "model")};
    const auto& agent = field(row, "agent_id");
    fields.invalid_agent = !agent.is_null() && fields.agent.empty() &&
                           (!agent.is_string() || !agent.as_string().empty());
    return fields;
}

std::string encode_snapshot(const Snapshot& snapshot) {
    json::array projects, agents;
    for (const auto& p : snapshot.projects)
        projects.emplace_back(json::object{{"root", p.root}, {"first_seen_ms", p.first_seen_ms},
                                             {"last_seen_ms", p.last_seen_ms}});
    for (const auto& a : snapshot.agents)
        agents.emplace_back(json::object{
            {"provider", name(a.provider)}, {"session_id", a.session_id},
            {"agent_id", a.agent_id.empty() ? json::value(nullptr) : json::value(a.agent_id)},
            {"model", a.model}, {"project", a.project}, {"cwd", a.cwd}, {"status", name(a.status)},
            {"last_event", name(a.last_event)}, {"last_event_ms", a.last_event_ms}});
    return json::serialize(json::object{{"revision", snapshot.revision},
                                       {"projects", std::move(projects)}, {"agents", std::move(agents)}});
}
}  // namespace agent_world
