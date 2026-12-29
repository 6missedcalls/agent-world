// Opt-in timing harness. Only the physical microphone is replaced. This never
// runs under CTest, as first use may need the normal verified model download.
#define SDL_MAIN_HANDLED
#include "voice_input.hpp"
#include "voice/engine.hpp"
#include <SDL_audio.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using namespace agent_world;

namespace {
std::vector<float> pcm;
std::atomic_bool ended{false};

struct Replay final : voice::Microphone {
    Clock::time_point start = Clock::now();
    std::size_t offset = 0;
    std::size_t read(float* out, std::size_t capacity, bool) override {
        auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        auto end = std::min({pcm.size(), offset + capacity, static_cast<std::size_t>(elapsed * voice::rate)});
        auto n = end - offset;
        std::copy_n(pcm.data() + offset, n, out);
        offset = end;
        if (offset == pcm.size()) ended = true;
        return n;
    }
};

bool load(const char* path) {
    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 size = 0;
    if (!SDL_LoadWAV(path, &spec, &data, &size)) return false;
    std::unique_ptr<Uint8, decltype(&SDL_FreeWAV)> owner(data, SDL_FreeWAV);
    if (spec.freq != voice::rate || spec.channels != 1 || spec.format != AUDIO_S16LSB ||
        !size || size % 2 || size / 2 >= voice::limit) return false;
    pcm.reserve(size / 2);
    for (Uint32 i = 0; i < size; i += 2) {
        int sample = data[i] + 256 * data[i + 1];
        if (sample >= 32768) sample -= 65536;
        pcm.push_back(sample / 32768.f);
    }
    return true;
}
}  // namespace

namespace agent_world::voice {
std::unique_ptr<Microphone> open_microphone() { return std::make_unique<Replay>(); }
}

int main(int argc, char** argv) {
    if (argc != 2 || !load(argv[1])) {
        std::cerr << "Supply one 16 kHz, mono, 16-bit PCM WAV under 59 seconds.\n";
        return 1;
    }
    VoiceInput voice;
    const auto start = Clock::now();
    auto listening = start, stop = start;
    bool active = false, stopped = false;
    std::string draft;
    std::vector<double> polls;
    voice.start();
    while (Clock::now() - start < 7min) {
        const auto now = Clock::now();
        voice.update(true);
        polls.push_back(std::chrono::duration<double, std::micro>(Clock::now() - now).count());
        if (!active && voice.phase() == VoiceInput::Phase::listening) {
            active = true;
            listening = now;
            std::cout << "Ready in " << std::chrono::duration<double>(now-start).count() << " s\n";
        }
        if (draft != voice.transcript()) {
            draft = voice.transcript();
            std::cout << std::chrono::duration<double>(now-listening).count() << " s  " << draft << '\n';
        }
        if (!stopped && ended) {
            stopped = true;
            stop = now;
            voice.stop();
        }
        if (voice.phase() == VoiceInput::Phase::complete) {
            if (!voice.notice().empty()) {
                std::cerr << voice.notice() << '\n';
                return 1;
            }
            std::sort(polls.begin(), polls.end());
            std::cout << "Stop to final " << std::chrono::duration<double>(now-stop).count()
                      << " s, " << polls.size() << " polls, p99 " << polls[polls.size()*99/100]
                      << " us, max " << polls.back() << " us\n";
            return stopped && !draft.empty() ? 0 : 1;
        }
        std::this_thread::sleep_for(16ms);
    }
    std::cerr << "Replay timed out\n";
    return 1;
}
