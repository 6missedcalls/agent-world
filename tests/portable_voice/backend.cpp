#define SDL_MAIN_HANDLED
#include "voice/engine.hpp"
#include "voice/model.hpp"
#include "voice/sdl_capture.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;
using namespace agent_world::voice;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {
void check(bool condition, const char* failure) {
    if (!condition) throw std::runtime_error(failure);
}

void resampling() {
    for (const int frequency : {44100, 48000}) {
        SDL_AudioSpec input{};
        input.freq = frequency;
        input.channels = 2;
        input.format = AUDIO_S16SYS;
        Converter convert(input);
        // 440 Hz, left channel only. Mix to mono and resample across deliberately
        // irregular packet boundaries, then check duration, frequency and level.
        std::vector<short> source(frequency * 2);
        for (int i = 0; i < frequency; ++i)
            source[2 * i] = static_cast<short>(16000 * std::sin(2 * 3.14159265 * 440 * i / frequency));
        std::vector<float> output(2 * rate);
        std::size_t n = 0;
        for (int i = 0; i < frequency;) {
            const int count = std::min(i % 487 + 175, frequency - i);
            convert.push(&source[2 * i], count * 4);
            n += convert.drain(output.data() + n, output.size() - n, false);
            i += count;
        }
        n += convert.drain(output.data() + n, output.size() - n, true);
        check(n >= rate - 32 && n <= rate + 32, "resample duration");
        int crossings = 0;
        float peak = 0;
        for (std::size_t i = 1; i < n; ++i) {
            if (output[i-1] <= 0 && output[i] > 0) ++crossings;
            peak = std::max(peak, std::abs(output[i]));
        }
        check(crossings >= 438 && crossings <= 442 && peak > .19f && peak < .30f, "frequency or downmix error");
    }
}

const char* abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
int fetches = 0;
Bytes download(const std::atomic_bool&) { ++fetches; return {'a', 'b', 'c'}; }
Bytes corrupt(const std::atomic_bool&) { return {'b', 'a', 'd'}; }
std::atomic_bool stopped{false};
Bytes cancel_download(const std::atomic_bool&) { stopped = true; return {'a', 'b', 'c'}; }

void cache() {
    const auto directory = fs::temp_directory_path() / ("aw-model-test-" + std::to_string(std::random_device{}()));
    check(fs::create_directory(directory), "create test directory");
    const auto file = directory / "voice" / "model.bin";
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{directory};
    const Bytes expected{'a', 'b', 'c'};
    check(cached_model(file, abc, stopped, cancel_download).empty() && !fs::exists(file), "cancel published model");
    stopped = false;
    bool rejected = false;
    try { cached_model(file, abc, stopped, corrupt); } catch (const std::runtime_error&) { rejected = true; }
    check(rejected && !fs::exists(file), "invalid download accepted");
    check(cached_model(file, abc, stopped, download) == expected && fetches == 1, "populate cache");
    check(cached_model(file, abc, stopped, download) == expected && fetches == 1, "offline cache hit");
    std::ofstream(file, std::ios::binary) << "bad";
    check(cached_model(file, abc, stopped, download) == expected && fetches == 2, "repair corrupt cache");
    check(cached_model(file, abc, stopped, corrupt) == expected, "repaired model not cached");
    check(std::distance(fs::directory_iterator(file.parent_path()), fs::directory_iterator{}) == 1,
          "left staging file");
}

void dummy_device() {
    auto* driver = std::getenv("SDL_AUDIODRIVER");
    check(driver && std::string(driver) == "dummy", "Set SDL_AUDIODRIVER=dummy for the offline test");
    auto mic = open_microphone();
    std::vector<float> audio(rate);
    std::size_t n = 0;
    auto deadline = Clock::now() + 2s;
    while (!n && Clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
        n = mic->read(audio.data(), audio.size(), false);
    }
    check(n > 0 && !audible(audio.data(), n), "dummy capture failed");
    mic->read(audio.data(), audio.size(), true);
}

}  // namespace

int main() {
    try {
        cache();
        resampling();
        dummy_device();
        std::cout << "Cache, resampler and SDL dummy capture passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
