#include "engine.hpp"
#include "model.hpp"

#include <whisper.h>
#include <ggml-backend.h>
#include <algorithm>
#include <stdexcept>
#include <thread>

namespace agent_world::voice {
namespace {
static_assert(rate == WHISPER_SAMPLE_RATE);

class Whisper final : public Recognizer {
public:
    explicit Whisper(Bytes& bytes) {
        // Package managers can build ggml with the CPU backend as a plugin.
        // Without a registered device some whisper.cpp builds assert on init.
        if (!ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU)) ggml_backend_load_all();
        if (!ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU))
            throw std::runtime_error("Whisper CPU backend unavailable. Check the app installation.");
        auto options = whisper_context_default_params();
        options.use_gpu = false;
        context_.reset(whisper_init_from_buffer_with_params(bytes.data(), bytes.size(), options));
        if (!context_) throw std::runtime_error("Can't load Whisper model. Check the model file.");
        if (!whisper_is_multilingual(context_.get())) language_ = "en";
    }

    std::string decode(const float* mono, std::size_t count, const std::atomic_bool& canceled) override {
        if (canceled) return {};
        auto options = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        options.n_threads = static_cast<int>(std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u));
        options.print_progress = options.print_realtime = options.print_timestamps = false;
        options.translate = false;
        options.no_context = true;
        options.language = language_.c_str();
        options.greedy.best_of = 1;
        options.temperature_inc = 0;
        options.suppress_nst = true;
        options.abort_callback = [](void* flag) { return static_cast<const std::atomic_bool*>(flag)->load(); };
        options.abort_callback_user_data = const_cast<std::atomic_bool*>(&canceled);
        auto* ctx = context_.get();
        const int status = whisper_full(ctx, options, mono, static_cast<int>(count));
        if (canceled) return {};
        if (status != 0) throw std::runtime_error("Local transcription failed. Review your draft.");
        std::string words;
        for (int i = 0; i < whisper_full_n_segments(ctx); ++i)
            words += whisper_full_get_segment_text(ctx, i);
        // Very short previews are a poor basis for choosing the session language.
        if (language_ == "auto" && count >= 3 * rate && !words.empty()) {
            if (auto* language = whisper_lang_str(whisper_full_lang_id(ctx))) language_ = language;
        }
        return words;
    }
private:
    std::unique_ptr<whisper_context, decltype(&whisper_free)> context_{nullptr, whisper_free};
    std::string language_ = "auto";
};
}

std::unique_ptr<Recognizer> prepare_recognizer(const std::atomic_bool& stopped) {
    auto bytes = load_model(stopped);
    if (stopped) return {};
    return std::make_unique<Whisper>(bytes);
}
}  // namespace agent_world::voice
