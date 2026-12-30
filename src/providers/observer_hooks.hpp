#pragma once

#include "hook_policy.hpp"

namespace agent_world::provider {

// Local adapters strip the provider payload before starting the relay.
// Only explicit worker events may address a child. No hook returns a directive.
inline constexpr HookPolicy<8> observer_hooks(Provider source) {
    return {source, {{
        {"session_start", EventKind::session_start, HookTarget::parent},
        {"turn_start", EventKind::turn_start, HookTarget::parent},
        {"turn_stop", EventKind::turn_stop, HookTarget::parent},
        {"turn_interrupted", EventKind::turn_interrupted, HookTarget::parent},
        {"turn_failed", EventKind::turn_failed, HookTarget::parent},
        {"session_end", EventKind::session_end, HookTarget::parent},
        {"subagent_start", EventKind::subagent_start, HookTarget::worker},
        {"subagent_stop", EventKind::subagent_stop, HookTarget::worker},
    }}};
}

}  // namespace agent_world::provider
