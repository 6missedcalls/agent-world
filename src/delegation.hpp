#pragma once

#include "characters.hpp"

namespace agent_world {

inline bool assigned_to(const Character& worker, const Character& lead) {
    return lead.orchestrator && !lead.project.empty() && worker.project == lead.project &&
           worker.id != lead.id && worker.reports_to == lead.id;
}

// Capture the actual membership, including people beyond the portrait limit.
inline CharacterPlacement team_placement(const CharacterState& state, const Character& lead) {
    auto expected = placement_of(lead);
    if (!lead.orchestrator) return expected;
    for (const auto& worker : state.characters)
        if (assigned_to(worker, lead)) expected.team.push_back(worker.id);
    return expected;
}

// Remember the pre-send state so an old answer can't light up "View reply"
// while a new request is crossing the local runner connection.
struct TeamWatch {
    std::string id;
    std::size_t replies;
    std::size_t revision;
    std::int64_t turn_ms;

    explicit TeamWatch(const Character& lead)
        : id(lead.id), replies(lead.completed_replies), revision(lead.transcript_revision), turn_ms(lead.turn_ms) {}

    struct Status {
        std::string text;
        bool finished = false;
        bool failed = false;
    };

    Status status(const Character& lead, std::size_t children) const {
        if (children) return {std::to_string(children) + (children == 1 ? " subagent working" : " subagents working")};
        if (lead.running || lead.queued) {
            if (lead.activity == Activity::planning) return {"Assigning work"};
            if (lead.activity == Activity::reviewing) return {"Reviewing reports"};
            if (lead.activity == Activity::waiting) return {"Waiting for reports"};
            return {lead.running ? "Working" : "Queued"};
        }
        if (lead.turn_ms == turn_ms && lead.transcript_revision == revision && lead.completed_replies == replies)
            return {"Request sent"};
        if (lead.latest == EventKind::turn_failed || lead.latest == EventKind::turn_interrupted)
            return {"Needs attention",true,true};
        if (lead.completed_replies > replies) return {"Reply ready",true,false};
        return {"Check chat",true,true};
    }
};

} // namespace agent_world
