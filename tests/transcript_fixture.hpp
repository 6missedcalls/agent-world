#pragma once

#include "characters.hpp"

// Model corrected and shortened histories arriving from a different snapshot.
// Production writers only append. The previous layout can still own the old data.
inline void replace_first(agent_world::Character& c, const std::string& text) {
    auto first = c.messages.front();
    first.text = text;
    agent_world::Transcript changed{first};
    for (auto it = c.messages.begin() + 1; it != c.messages.end(); ++it) changed.append(*it);
    c.messages = std::move(changed);
}

inline void remove_first(agent_world::Character& c) {
    agent_world::Transcript shortened;
    for (auto it = c.messages.begin() + 1; it != c.messages.end(); ++it) shortened.append(*it);
    c.messages = std::move(shortened);
}
