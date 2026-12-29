#pragma once

#include "hook_policy.hpp"

namespace agent_world::provider {

// Codex stop hooks expect a neutral JSON acknowledgement, even if a
// malformed identity or unavailable relay prevents recording the event.
inline constexpr HookPolicy<7> codex_hooks{Provider::codex, {{
    {"SessionStart", EventKind::session_start, HookTarget::parent},
    {"UserPromptSubmit", EventKind::turn_start, HookTarget::parent_or_worker},
    {"Stop", EventKind::turn_stop, HookTarget::parent_or_worker, true},
    {"Interrupt", EventKind::turn_interrupted, HookTarget::parent_or_worker},
    {"SessionEnd", EventKind::session_end, HookTarget::parent},
    {"SubagentStart", EventKind::subagent_start, HookTarget::worker},
    {"SubagentStop", EventKind::subagent_stop, HookTarget::worker, true},
}}};

}  // namespace agent_world::provider
