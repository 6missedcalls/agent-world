#pragma once

#include "voice_input.hpp"

#include <chrono>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace agent_world {

constexpr std::size_t prompt_limit = 24000;

struct PromptDraft {
    std::string text;
    std::size_t cursor = 0;
    bool selected = false;
    // A rejected paste leaves the previous draft intact. Keep Enter from
    // sending it until the user edits, retries or explicitly dismisses the error.
    std::string paste_error{};

    bool blank() const { return text.find_first_not_of(" \t\r\n") == text.npos; }
    bool sendable() const { return paste_error.empty() && !blank(); }

    void fill(std::string value) {
        text = std::move(value);
        cursor = text.size();
        selected = false;
        paste_error.clear();
    }

    // VoiceInput combines completed phrases and the current revision for us.
    // Always insert into the original draft and keep the selection on failure.
    bool insert_speech(const std::string& speech) {
        auto first = speech.find_first_not_of(" \t\r\n");
        if (first == speech.npos) return true;
        auto words = speech.substr(first, speech.find_last_not_of(" \t\r\n") - first + 1);
        if (!selected) {
            if (cursor && std::string_view(" \t\r\n([{").find(text[cursor-1]) == text.npos &&
                std::string_view(".,!?)]}").find(words.front()) == text.npos) words.insert(0, " ");
            if (cursor < text.size() && std::string_view(" \t\r\n.,!?:;)]}").find(text[cursor]) == text.npos)
                words += ' ';
        }
        if (words.size() + (selected ? 0 : text.size()) > prompt_limit) return false;
        paste_error.clear();
        if (selected) fill(std::move(words));
        else {
            text.insert(cursor, words);
            cursor += words.size();
        }
        return true;
    }
};

class PromptComposer {
public:
    void select(std::string id, std::string project) {
        leave();
        key_ = {std::move(id), std::move(project)};
    }

    PromptDraft& draft() { return drafts_[key_]; }
    // A new pairing may represent another person, even at the same address.
    void forget_gateway_drafts() {
        const auto remote = [](const Key& key) { return key.first.rfind("openclaw:",0) == 0; };
        if (remote(key_)) leave();
        for (auto it = drafts_.begin(); it != drafts_.end(); ) {
            if (remote(it->first)) it = drafts_.erase(it);
            else ++it;
        }
    }
    // An acknowledgement may arrive after navigation or further edits.
    void acknowledge(const std::string& id, const std::string& project, const std::string& sent) {
        const auto it = drafts_.find({id, project});
        if (it != drafts_.end() && it->second.text == sent) it->second = {};
    }
    const VoiceInput& voice() const { return voice_; }
    bool active() const { return voice_.phase() != VoiceInput::Phase::idle; }

    bool has_drafts() const {
        for (const auto& draft : drafts_) if (!draft.second.text.empty()) return true;
        return false;
    }

    int elapsed() const {
        return static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - started_).count());
    }

    void start() {
        if (active()) return;
        original_ = draft();
        started_ = std::chrono::steady_clock::now();
        voice_.start();
    }
    void stop() { voice_.stop(); }
    void edit(PromptDraft corrected) {
        leave();
        draft() = std::move(corrected);
    }

    // On navigation keep the last visible words with their original character.
    // Explicit cancel restores the exact text, caret and selection from before Voice.
    void leave(bool discard = false) {
        if (!active()) return;
        if (discard) draft() = std::move(original_);
        original_ = {};
        voice_.cancel();
    }

    void update(bool focused, std::string& notice) {
        if (!active()) return;
        voice_.update(focused);
        auto preview = original_;
        if (!preview.insert_speech(voice_.transcript())) {
            leave(true);
            notice = "Voice text too long. Shorten the draft and retry.";
            return;
        }
        draft() = std::move(preview);
        if (voice_.phase() == VoiceInput::Phase::complete) {
            notice = voice_.notice();
            leave();
        }
    }

private:
    using Key = std::pair<std::string, std::string>;
    Key key_;
    std::map<Key, PromptDraft> drafts_;
    PromptDraft original_;
    std::chrono::steady_clock::time_point started_{};
    VoiceInput voice_;
};

}  // namespace agent_world
