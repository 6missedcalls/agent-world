#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace agent_world::voice {

constexpr std::size_t rate = 16000;
constexpr std::size_t limit = 59 * rate;

struct Microphone {
    virtual ~Microphone() = default;
    // Only the capture worker calls read. On stop, pause and drain before returning.
    virtual std::size_t read(float* destination, std::size_t capacity, bool stop) = 0;
};

struct Recognizer {
    virtual ~Recognizer() = default;
    virtual std::string decode(const float* mono, std::size_t count,
                               const std::atomic_bool& canceled) = 0;
};

std::unique_ptr<Microphone> open_microphone();
std::unique_ptr<Recognizer> prepare_recognizer(const std::atomic_bool& stopped);

struct Window {
    const float* samples;
    std::size_t count;
    bool commit;
};

// Fixed storage lets the decoder read a snapshot while capture writes beyond it.
// All offsets and text below are owned by the capture worker.
class Recording {
public:
    float* tail() { return samples_.data() + size_; }
    std::size_t remaining() const { return limit - size_; }
    void captured(std::size_t count) { size_ += count; }
    bool due(bool stopped) const {
        return stopped ? size_ > decoded_ : size_ - decoded_ >= rate * 6 / 5;
    }
    Window next();
    std::string revise(Window window, std::string words);

private:
    std::vector<float> samples_ = std::vector<float>(limit);
    std::size_t size_ = 0, begin_ = 0, decoded_ = 0;
    std::string committed_, draft_;
};

bool audible(const float* samples, std::size_t count);

}  // namespace agent_world::voice
