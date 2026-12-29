#define SDL_MAIN_HANDLED
#include "engine.hpp"
#include "sdl_capture.hpp"

#include <SDL.h>
#include <array>
#include <stdexcept>

namespace agent_world::voice {

Converter::Converter(const SDL_AudioSpec& input)
    : stream_(SDL_NewAudioStream(input.format, input.channels, input.freq,
                                 AUDIO_F32SYS, 1, rate), SDL_FreeAudioStream) {
    if (!stream_) throw std::runtime_error("Unsupported microphone format.");
}
void Converter::push(const void* data, int bytes) {
    if (SDL_AudioStreamPut(stream_.get(), data, bytes) < 0)
        throw std::runtime_error("Couldn't convert microphone audio.");
}
std::size_t Converter::drain(float* output, std::size_t capacity, bool flush) {
    if (flush && SDL_AudioStreamFlush(stream_.get()) < 0)
        throw std::runtime_error("Couldn't finish microphone audio.");
    const int bytes = SDL_AudioStreamGet(stream_.get(), output, static_cast<int>(capacity * sizeof(float)));
    if (bytes < 0) throw std::runtime_error("Couldn't read microphone audio.");
    return static_cast<std::size_t>(bytes) / sizeof(float);
}

namespace {
struct Capture final : Microphone {
    SDL_AudioDeviceID device = 0;
    std::unique_ptr<Converter> converter;
    unsigned frame_bytes = 0;

    Capture() {
        SDL_SetMainReady();
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
            throw std::runtime_error("Audio unavailable. Check your microphone settings.");
    }
    ~Capture() override {
        if (device) SDL_CloseAudioDevice(device);
        converter.reset();
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    void begin() {
        SDL_AudioSpec wanted{}, obtained{};
        wanted.freq = rate;
        wanted.format = AUDIO_F32SYS;
        wanted.channels = 1;
        wanted.samples = 512;
        // SDL queues incoming packets on its own audio thread. No user callback,
        // inference, locks or device management on the real-time audio path.
        device = SDL_OpenAudioDevice(nullptr, SDL_TRUE, &wanted, &obtained, SDL_AUDIO_ALLOW_ANY_CHANGE);
        if (!device) throw std::runtime_error("Can't open microphone. Check input and app permissions.");
        frame_bytes = obtained.channels * (SDL_AUDIO_BITSIZE(obtained.format) / 8);
        if (!frame_bytes || obtained.freq <= 0) throw std::runtime_error("Invalid microphone format.");
        converter = std::make_unique<Converter>(obtained);
        SDL_PauseAudioDevice(device, 0);
    }
    std::size_t read(float* destination, std::size_t capacity, bool stop) override {
        if (SDL_GetAudioDeviceStatus(device) != SDL_AUDIO_PLAYING)
            throw std::runtime_error("Microphone disconnected. Review your draft.");
        if (stop) SDL_PauseAudioDevice(device, 1);
        std::array<unsigned char, 16384> packet;
        // SDL2-compat may report the hardware queue size in the hardware rate
        // while DequeueAudio returns converted bytes. Trust the actual read.
        const auto bytes = static_cast<Uint32>(packet.size() / frame_bytes * frame_bytes);
        for (;;) {
            const auto received = SDL_DequeueAudio(device, packet.data(), bytes);
            if (!received) break;
            if (received % frame_bytes)
                throw std::runtime_error("Couldn't read the microphone. Check your input device.");
            converter->push(packet.data(), static_cast<int>(received));
            if (received < bytes) break;
        }
        return converter->drain(destination, capacity, stop);
    }
};
}

std::unique_ptr<Microphone> open_microphone() {
    auto microphone = std::make_unique<Capture>();
    microphone->begin();
    return microphone;
}

}  // namespace agent_world::voice
