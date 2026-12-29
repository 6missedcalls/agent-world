#pragma once

#include "plot_motion.hpp"

namespace agent_world::ui {

inline const char* nameplate_activity(const Agent& agent, Routine routine) {
    if (agent.status == Status::ended) return "Ended";
    if (agent.status == Status::stale) return "Inactive";
    switch (agent.activity) {
    case Activity::planning: return "Planning";
    case Activity::tool: return "Using a tool";
    case Activity::writing: return "Writing";
    case Activity::waiting: return agent.native_children ? "Waiting for team" : "Waiting";
    case Activity::queued: return "Queued";
    case Activity::reviewing: return "Reviewing";
    case Activity::sending: return "Sending a report";
    case Activity::ordinary:
    case Activity::count: break;
    }
    if (agent.status == Status::working) return "Working";

    // A free character can still move or interact on the island. Describe
    // that animation without implying a provider turn is in progress.
    switch (routine) {
    case Routine::walk: return "Moving";
    case Routine::read: return "Reading on break";
    case Routine::smoke: return "Smoke break";
    case Routine::companion: return "Greeting a visitor";
    case Routine::wave: return "Waving";
    case Routine::offer: return "Handing off";
    case Routine::receive: return "Receiving";
    case Routine::celebrate: return "Finished";
    case Routine::attention: return agent.last_event == EventKind::turn_failed ? "Failed" : "Interrupted";
    default: return "Idle";
    }
}

}  // namespace agent_world::ui
