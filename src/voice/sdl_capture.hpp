#pragma once

#include <SDL_audio.h>
#include <cstddef>
#include <memory>

namespace agent_world::voice {

// SDL keeps the filter state across device packets, including fractional rates.
class Converter {
public:
    explicit Converter(const SDL_AudioSpec& input);
    void push(const void* data, int bytes);
    std::size_t drain(float* output, std::size_t capacity, bool flush);
private:
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_FreeAudioStream)> stream_;
};

}  // namespace agent_world::voice
