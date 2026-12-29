#pragma once

#include <atomic>
#include <string>
#include <string_view>
#include <vector>

namespace agent_world::voice {

// The audio tap owns the counters. Only the resume signal crosses to the
// recognition queue. No buffers are retained or allocated on the audio thread.
class SpeechPauses {
public:
    void observe(const float* samples, std::size_t frames, std::size_t stride, double rate) {
        if (!frames) return;
        float energy = 0;
        for (std::size_t i = 0; i < frames; ++i) {
            const float sample = samples[i * stride];
            energy += sample * sample;
        }
        if (energy < frames * .002f * .002f) {
            quiet_ += frames;
        } else {
            if (heard_ && quiet_ >= rate * .8) resumed_ = true;
            heard_ = true;
            quiet_ = 0;
        }
    }

    bool take_resume() { return resumed_.exchange(false); }

private:
    std::size_t quiet_ = 0;
    bool heard_ = false;
    std::atomic_bool resumed_{false};
};

// Apple Speech can switch from revising one utterance to reporting only
// the next one without ending the recognition task. Keep the stable prefix
// separate from the part the recognizer is still revising.
class AppleTranscript {
public:
    const std::string& text() const { return text_; }

    void revise(std::string_view words, double start, double end, bool metadata, bool resumed = false) {
        const auto first = words.find_first_not_of(" \t\r\n");
        if (first == words.npos) return;
        words = words.substr(first, words.find_last_not_of(" \t\r\n") - first + 1);

        const std::string_view previous = text_;
        const auto prefix = previous.substr(0, prefix_size());
        auto current = previous.substr(prefix.size());
        if (!current.empty() && current.front() == ' ') current.remove_prefix(1);
        const bool timed = end > start;
        const bool later = end_ > 0 && start > end_ + .1;
        // Prefer the audio timeline. For untimed partials, use an utterance
        // with metadata followed by a fresh partial, or a measured pause.
        const bool restart = (!timed || end_ == 0) && (resumed || (settled_ && !metadata)) &&
                             !continues(words, current) && !continues(words, previous);
        if (later || restart) {
            if (!text_.empty()) boundaries_.push_back({text_.size(), end_});
        } else if (timed && !boundaries_.empty() && boundaries_.back().end > 0) {
            // A correction can cover several earlier phrases. Replace only
            // those in its audio range, even when the final result is cumulative.
            while (!boundaries_.empty() && start < boundaries_.back().end && end > boundaries_.back().end)
                boundaries_.pop_back();
        } else if (continues(words, prefix) && !continues(words, current)) {
            boundaries_.clear();
        }

        if (timed || words != current) end_ = end;
        settled_ = metadata || (settled_ && words == current && !later);
        text_.resize(prefix_size());
        if (!text_.empty() && std::string_view(".,;:?!").find(words.front()) == words.npos)
            text_ += ' ';
        text_ += words;
    }

private:
    static bool continues(std::string_view words, std::string_view previous) {
        // Automatic punctuation can change when the user continues speaking.
        previous = previous.substr(0, previous.find_last_not_of(".,;:?!") + 1);
        return !previous.empty() && words.substr(0, previous.size()) == previous &&
               (words.size() == previous.size() ||
                std::string_view(" \t\r\n.,;:?!").find(words[previous.size()]) != words.npos);
    }

    struct Boundary { std::size_t bytes; double end; };
    std::size_t prefix_size() const { return boundaries_.empty() ? 0 : boundaries_.back().bytes; }

    std::string text_;
    std::vector<Boundary> boundaries_;
    double end_ = 0;
    bool settled_ = false;
};

}  // namespace agent_world::voice
