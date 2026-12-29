#include "prompt.hpp"
#include "voice/engine.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace agent_world;
using namespace std::chrono_literals;
using Phase = VoiceInput::Phase;
using Clock = std::chrono::steady_clock;

namespace {
void check(bool condition, const char* failure) {
    if (!condition) throw std::runtime_error(failure);
}

// Each fake is owned by a single session. The window thread controls exactly
// when audio, device failures and recognition results become available.
struct Fixture {
    std::atomic_size_t pending{0};
    std::atomic_int calls{0}, opened{0}, closed{0};
    std::atomic_bool loading{false}, hold_load{false}, hold_inference{false}, aborted{false};
    std::atomic_bool fail_open{false}, fail_read{false}, fail_decode{false}, silent{false};
};
std::shared_ptr<Fixture> fixture;
std::shared_ptr<Fixture> next_fixture() {
    auto next = std::make_shared<Fixture>();
    std::atomic_store(&fixture, next);
    return next;
}
struct Device final : voice::Microphone {
    std::shared_ptr<Fixture> f = std::atomic_load(&fixture);
    Device() { ++f->opened; }
    ~Device() override { ++f->closed; }
    std::size_t read(float* out, std::size_t capacity, bool) override {
        if (f->fail_read) throw std::runtime_error("unplugged");
        auto count = std::min(capacity, f->pending.exchange(0));
        std::fill_n(out, count, f->silent ? 0.f : .1f);
        return count;
    }
};
struct Decoder final : voice::Recognizer {
    std::shared_ptr<Fixture> f = std::atomic_load(&fixture);
    std::string decode(const float*, std::size_t n, const std::atomic_bool& canceled) override {
        ++f->calls;
        while (f->hold_inference && !canceled) std::this_thread::sleep_for(1ms);
        if (canceled) { f->aborted = true; return "stale"; }
        if (f->fail_decode) throw std::runtime_error("decoder failed");
        if (n == voice::limit) return "time limit";
        return n < 2 * voice::rate ? "one" : n < 3 * voice::rate ? "one two" : "one two three";
    }
};

template<class Condition>
void wait(VoiceInput& v, Condition done) {
    const auto deadline = Clock::now() + 3s;
    while (!done()) {
        if (Clock::now() >= deadline) throw std::runtime_error("Timed out waiting for session state");
        v.update(true);
        std::this_thread::sleep_for(1ms);
    }
}

void windows() {
    voice::Recording recording;
    auto append = [&](std::size_t n, float value) {
        std::fill_n(recording.tail(), n, value);
        recording.captured(n);
    };
    append(2 * voice::rate, .1f);
    auto a = recording.next();
    check(!a.commit && recording.revise(a, " go") == "go", "first partial");
    append(2 * voice::rate, .1f);
    append(voice::rate / 2, 0);
    append(voice::rate, .1f);
    auto b = recording.next();
    check(b.commit && b.samples == a.samples && b.count > a.count, "missing pause boundary");
    check(recording.revise(b, " go go now ") == "go go now", "lost repetition or duplicated preview");
    auto c = recording.next();
    check(c.samples == b.samples + b.count && c.count + b.count == 11 * voice::rate / 2,
          "overlap or missing samples at pause");
    check(recording.revise(c, " now please") == "go go now now please", "intentional repetition lost");
    check(!recording.due(true), "duplicate final");
    append(100, 0);
    check(recording.revise(recording.next(), "") == "go go now now please", "empty final erased text");
}

void short_phrases() {
    voice::Recording recording;
    auto append = [&](std::size_t n, float value) {
        std::fill_n(recording.tail(), n, value);
        recording.captured(n);
    };
    append(voice::rate, .1f);
    append(voice::rate / 4, 0);
    auto a = recording.next();
    check(!a.commit && recording.revise(a, "one") == "one", "split a brief hesitation");
    append(voice::rate, 0);
    append(voice::rate, .1f);
    auto b = recording.next();
    check(b.commit && b.count < 9 * voice::rate / 4, "missed pause after a short phrase");
    check(recording.revise(b, "one") == "one", "repeated short preview at pause");
    // Stop while several pieces of audio are waiting for the decoder.
    append(voice::rate, 0);
    append(voice::rate, .1f);
    auto c = recording.next();
    check(c.commit && c.samples == b.samples + b.count && recording.revise(c, "two") == "one two",
          "Stop combined distinct phrases");
    auto d = recording.next();
    check(d.samples == c.samples + c.count && b.count + c.count + d.count == 21 * voice::rate / 4 &&
          recording.revise(d, "three") == "one two three" && !recording.due(true),
          "lost speech while draining paused audio");
}

void sessions() {
    VoiceInput v;
    auto f = next_fixture();
    v.start();
    v.update(false);
    check(v.phase() == Phase::complete && f->opened == 0, "opened in background");
    v.cancel();
    f->hold_load = true;
    v.start();
    wait(v, [&] { return f->loading.load(); });
    v.stop();
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(f->opened == 0, "opened after setup stop");

    f = next_fixture();
    f->pending = 3 * voice::rate / 2;
    v.start();
    wait(v, [&] { return v.transcript() == "one"; });
    f->pending = 13 * voice::rate / 10;
    wait(v, [&] { return v.transcript() == "one two"; });
    f->pending = voice::rate / 4;
    v.update(false);
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(v.transcript() == "one two three" && v.notice().empty() && f->closed == 1, "focus stop lost tail");

    f = next_fixture();
    f->hold_inference = true;
    f->pending = 2 * voice::rate;
    v.start();
    wait(v, [&] { return f->calls == 1; });
    VoiceInput other;
    other.start();
    wait(other, [&] { return other.phase() == Phase::complete; });
    check(!other.notice().empty() && !f->aborted, "second input took over active device");
    f->pending = 2 * voice::rate;
    v.stop();
    wait(v, [&] { return f->closed == 1; });
    check(v.phase() == Phase::finishing, "mic stayed open until inference completed");
    f->hold_inference = false;
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(f->calls == 2 && v.transcript() == "one two three", "final decode lost pending audio");

    f = next_fixture();
    f->hold_inference = true;
    f->pending = 2 * voice::rate;
    v.start();
    wait(v, [&] { return f->calls == 1; });
    const auto before = Clock::now();
    for (int i = 0; i < 10000; ++i) v.update(true);
    v.cancel();
    const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - before).count();
    std::cout << "10000 polls and cancel during held inference: " << elapsed << " us\n";
    check(v.phase() == Phase::idle, "cancel busy");
    auto fresh = next_fixture();
    fresh->pending = 2 * voice::rate - 1;
    v.start();
    wait(v, [&] { return v.transcript() == "one"; });
    check(f->aborted && f->closed == 1 && fresh->opened == 1, "restart leaked old session");
    fresh->fail_read = true;
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(v.notice() == "unplugged" && v.transcript() == "one", "lost partial on device error");

    f = next_fixture();
    f->fail_open = true;
    v.start();
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(v.notice() == "open failed", "open error not propagated");
    f = next_fixture();
    f->pending = voice::limit;
    f->fail_decode = true;
    v.start();
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(v.notice() == "decoder failed" && f->closed == 1, "decode error not propagated");
    f = next_fixture();
    f->pending = voice::limit + 200;
    v.start();
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(v.transcript() == "time limit" && f->closed == 1, "59s cap");
    f = next_fixture();
    f->pending = voice::rate;
    f->silent = true;
    v.start();
    wait(v, [&] { return v.phase() == Phase::listening; });
    v.stop();
    wait(v, [&] { return v.phase() == Phase::complete; });
    check(v.transcript().empty() && !v.notice().empty() && !f->calls, "decoded silence");
    v.cancel();

    f = next_fixture();
    f->pending = 2 * voice::rate;
    PromptComposer composer;
    composer.select("Pip", "/project");
    composer.draft().fill("Test");
    composer.start();
    std::string notice;
    const auto deadline = Clock::now() + 3s;
    while (composer.draft().text == "Test" && Clock::now() < deadline) {
        composer.update(true, notice);
        std::this_thread::sleep_for(1ms);
    }
    check(composer.draft().text == "Test one two", "composer preview");
    composer.leave(true);
    check(composer.draft().text == "Test" && !composer.active(), "composer cancel");
}
}  // namespace

namespace agent_world::voice {
std::unique_ptr<Recognizer> prepare_recognizer(const std::atomic_bool& stopped) {
    auto f = std::atomic_load(&fixture);
    f->loading = true;
    while (f->hold_load && !stopped) std::this_thread::sleep_for(1ms);
    return std::make_unique<Decoder>();
}
std::unique_ptr<Microphone> open_microphone() {
    if (std::atomic_load(&fixture)->fail_open) throw std::runtime_error("open failed");
    return std::make_unique<Device>();
}
}

int main() {
    try {
        windows();
        short_phrases();
        sessions();
        std::cout << "Session and window tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
