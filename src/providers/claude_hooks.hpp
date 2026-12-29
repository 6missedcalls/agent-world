#pragma once

#include "hook_policy.hpp"

namespace agent_world::provider {

// Claude Code hooks return silently. A failed turn can belong to the
// parent or to a worker and does not itself end that session.
inline constexpr HookPolicy<7> claude_hooks{Provider::claude, {{
    {"SessionStart", EventKind::session_start, HookTarget::parent},
    {"UserPromptSubmit", EventKind::turn_start, HookTarget::parent_or_worker},
    {"Stop", EventKind::turn_stop, HookTarget::parent_or_worker},
    {"StopFailure", EventKind::turn_failed, HookTarget::parent_or_worker},
    {"SessionEnd", EventKind::session_end, HookTarget::parent},
    {"SubagentStart", EventKind::subagent_start, HookTarget::worker},
    {"SubagentStop", EventKind::subagent_stop, HookTarget::worker},
}}};

}  // namespace agent_world::provider
