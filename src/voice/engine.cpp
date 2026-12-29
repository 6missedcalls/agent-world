#include "engine.hpp"

#include <string_view>

namespace agent_world::voice {
namespace {
constexpr std::size_t frame = rate / 50; // 20 ms
bool quiet(const float* samples) {
    float energy = 0;
    for (std::size_t i = 0; i < frame; ++i) energy += samples[i] * samples[i];
    return energy < frame * .002f * .002f;
}
}

bool audible(const float* samples, std::size_t count) {
    // Don't decode digital silence or an isolated click as speech.
    int voiced = 0;
    for (std::size_t i = 0; i + frame <= count; i += frame)
        if (!quiet(samples + i) && ++voiced == 3) return true;
    return false;
}

Window Recording::next() {
    // Each partial replaces the whole uncommitted phrase. Only freeze a prefix
    // at a pause, never at a sliding window edge that could bisect a word.
    // Continuous speech may extend to the session limit. Whisper handles its
    // internal 30s windows in a single call.
    std::size_t end = size_;
    bool commit = false;
    // The same boundaries apply while draining audio after Stop. Give short
    // phrases more context by requiring a longer pause in the first 4 seconds.
    unsigned silence = 0;
    for (auto i = begin_; i + frame <= size_; i += frame) {
        silence = quiet(samples_.data() + i) ? silence + 1 : 0;
        const auto pause = i < begin_ + 4 * rate ? 36u : 18u; // 720 or 360 ms
        if (silence >= pause) {
            end = i + frame;
            commit = true;
            break;
        }
    }
    decoded_ = end;
    return {samples_.data() + begin_, end - begin_, commit};
}

std::string Recording::revise(Window window, std::string words) {
    const auto first = words.find_first_not_of(" \n\t\r");
    // A final pass can return no segments for a very short or noisy tail.
    // Retain the last visible words, as the Apple implementation does.
    if (first != words.npos) {
        draft_ = committed_;
        if (!draft_.empty() && std::string_view(".,;:?!").find(words[first]) == words.npos)
            draft_ += ' ';
        draft_.append(words, first, words.find_last_not_of(" \n\t\r") - first + 1);
    }
    if (window.commit) {
        begin_ += window.count;
        committed_ = draft_;
    }
    return draft_;
}
}  // namespace agent_world::voice
