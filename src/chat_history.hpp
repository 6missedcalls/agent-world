#pragma once

#include "transcript.hpp"

#include <algorithm>

namespace agent_world {

struct HistoryChange {
    std::size_t dropped = 0, retained = 0;
};

// A single revision can append several messages, evicting the oldest ones
// at the history limit. Only reuse an exact suffix in the same conversation.
class ChatHistory {
public:
    const auto& messages() const { return saved_; }

    HistoryChange update(const Transcript& messages, bool same_layout) {
        const auto same = [](const CharacterMessage& a, const CharacterMessage& b) {
            return a.reply == b.reply && a.from == b.from && a.text == b.text;
        };
        if (same_layout) {
            if (saved_.shares_storage(messages)) return {0, saved_.size()};
            for (auto keep = std::min(saved_.size(), messages.size()); keep; --keep) {
                auto start = saved_.end() - keep;
                if (!std::equal(start, saved_.end(), messages.begin(), same)) continue;
                const auto dropped = saved_.size() - keep;
                saved_ = messages;
                return {dropped, keep};
            }
        }
        saved_ = messages;
        return {};
    }

private:
    Transcript saved_;
};

}  // namespace agent_world
