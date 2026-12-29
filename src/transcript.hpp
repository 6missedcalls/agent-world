#pragma once

#include <cstddef>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace agent_world {

struct CharacterMessage {
    std::string from;
    std::string text;
    bool reply = false;
};

// Progress snapshots, job inputs and chat layout can all retain the same
// transcript. No mutable reference escapes, even on the writer's copy.
class Transcript {
    using Entries = std::vector<CharacterMessage>;
    static constexpr std::size_t capacity = 80;

public:
    Transcript() = default;
    Transcript(std::initializer_list<CharacterMessage> messages) {
        for (const auto& message : messages) append(message);
    }

    void append(CharacterMessage message) {
        if (!entries_) {
            entries_ = std::make_shared<Entries>();
        } else if (entries_.use_count() != 1) {
            // Only the character receiving a message needs its own history.
            const auto first = entries_->cbegin() + (size() == capacity ? 1 : 0);
            auto copy = std::make_shared<Entries>();
            copy->reserve(entries_->cend() - first + 1);
            copy->insert(copy->end(), first, entries_->cend());
            entries_ = std::move(copy);
        }
        if (size() == capacity) entries_->erase(entries_->begin());
        entries_->push_back(std::move(message));
    }

    bool shares_storage(const Transcript& other) const { return entries_ == other.entries_; }
    bool empty() const { return size() == 0; }
    std::size_t size() const { return entries_ ? entries_->size() : 0; }
    const auto& front() const { return entries_->front(); }
    const auto& back() const { return entries_->back(); }
    const auto& at(std::size_t i) const { return view().at(i); }
    const auto& operator[](std::size_t i) const { return (*entries_)[i]; }
    auto begin() const { return view().begin(); }
    auto end() const { return view().end(); }
    auto rbegin() const { return view().rbegin(); }
    auto rend() const { return view().rend(); }

private:
    const Entries& view() const {
        static const Entries empty;
        return entries_ ? *entries_ : empty;
    }
    std::shared_ptr<Entries> entries_;
};

}  // namespace agent_world
