#pragma once

#include "world.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace agent_world::provider {

// Session events address the parent even if a provider includes agent_id.
// Turn events may belong to either identity. Worker events require an ID.
enum class HookTarget { parent, parent_or_worker, worker };

struct HookRule {
    std::string_view name;
    EventKind kind;
    HookTarget target;
    bool acknowledge_json = false;
};

// Own the rules in the policy itself. Each provider chooses its own size.
template<std::size_t N>
struct HookPolicy {
    Provider provider;
    std::array<HookRule, N> rules;
};

}  // namespace agent_world::provider
