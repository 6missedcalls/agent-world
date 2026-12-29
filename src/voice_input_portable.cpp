#include "voice_input.hpp"
#include "voice/engine.hpp"

#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace agent_world {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Phase = VoiceInput::Phase;

struct Snapshot {
    Phase phase = Phase::authorizing;
    Clock::time_point started{};
    std::string transcript, notice;
};

struct Job {
    std::atomic_bool stopped{false}, canceled{false};
    std::mutex mutex;
    Snapshot latest;

    void cancel() {
        canceled = true;
        stopped = true;
    }
    void finish(std::string message) {
        std::lock_guard lock(mutex);
        if (message.empty() && latest.transcript.empty()) message = "No speech heard. Try Voice again.";
        latest.notice = std::move(message);
        latest.phase = Phase::complete;
    }

    void run() {
        if (stopped) return finish("Voice stopped.");
        auto recognizer = voice::prepare_recognizer(stopped);
        if (stopped) return finish("Voice stopped.");
        voice::Recording recording;
        if (stopped) return finish("Voice stopped.");
        auto microphone = voice::open_microphone();
        const auto started = Clock::now();
        {
            std::lock_guard lock(mutex);
            latest.started = started;
            latest.phase = Phase::listening;
        }

        // The future is owned and destroyed here, never on the window thread.
        // At most one inference is in flight. Slow decoders skip stale previews.
        std::future<std::string> inference;
        voice::Window window{};
        auto last_audio = started;
        std::string device_error;
        while (!canceled) {
            if (microphone) {
                const auto now = Clock::now();
                const bool stop = stopped || now - started >= 59s;
                try {
                    auto count = microphone->read(recording.tail(), recording.remaining(), stop);
                    recording.captured(count);
                    if (count) last_audio = now;
                    if (!stop && now - last_audio > 3s)
                        throw std::runtime_error("No microphone data. Check your input device.");
                } catch (const std::exception& e) {
                    device_error = e.what();
                }
                if (stop || !device_error.empty() || !recording.remaining()) {
                    microphone.reset();
                    std::lock_guard lock(mutex);
                    latest.phase = Phase::finishing;
                }
            }

            if (inference.valid() && inference.wait_for(0ms) == std::future_status::ready) {
                auto draft = recording.revise(window, inference.get());
                std::lock_guard lock(mutex);
                latest.transcript = std::move(draft);
            }
            if (!inference.valid() && !canceled) {
                if (recording.due(!microphone)) {
                    window = recording.next();
                    inference = std::async(std::launch::async, [this, window, &recognizer] {
                        if (!voice::audible(window.samples, window.count)) return std::string{};
                        return recognizer->decode(window.samples, window.count, canceled);
                    });
                } else if (!microphone) {
                    return finish(std::move(device_error));
                }
            }
            std::this_thread::sleep_for(10ms);
        }
        // Release capture immediately even if whisper is still unwinding.
        microphone.reset();
    }
};

// A single owner serializes device setup and teardown across rapid restarts.
// Canceled sessions can be replaced before they ever open the microphone.
class Worker {
public:
    Worker() : thread_([this] { loop(); }) {}
    ~Worker() {
        {
            std::lock_guard lock(mutex_);
            closing_ = true;
            if (current_) current_->cancel();
        }
        wake_.notify_one();
        thread_.join();
    }
    void submit(std::shared_ptr<Job> job) {
        {
            std::lock_guard lock(mutex_);
            if ((current_ && !current_->canceled) || (pending_ && !pending_->canceled))
                return job->finish("Voice is already in use.");
            pending_ = std::move(job);
        }
        wake_.notify_one();
    }
private:
    void loop() {
        std::unique_lock lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return closing_ || pending_; });
            if (closing_) return;
            current_ = std::move(pending_);
            lock.unlock();
            try {
                current_->run();
            } catch (const std::exception& e) {
                current_->finish(e.what());
            } catch (...) {
                current_->finish("Couldn't transcribe. Try Voice again.");
            }
            lock.lock();
            current_.reset();
        }
    }
    std::mutex mutex_;
    std::condition_variable wake_;
    std::shared_ptr<Job> pending_, current_;
    bool closing_ = false;
    std::thread thread_;
};
}  // namespace

struct VoiceInput::Session {
    Snapshot view;
    std::shared_ptr<Job> job = std::make_shared<Job>();
    bool submitted = false;
    ~Session() { job->cancel(); }
};

void VoiceInput::start() { session_ = std::make_shared<Session>(); }
void VoiceInput::cancel() { session_.reset(); }
void VoiceInput::stop() {
    if (!session_ || phase() == Phase::complete) return;
    session_->job->stopped = true;
    session_->view.phase = Phase::finishing;
}

void VoiceInput::update(bool focused) {
    if (!session_ || phase() == Phase::complete) return;
    auto& session = *session_;
    if (!focused) stop();
    if (!session.submitted) {
        if (session.job->stopped) {
            session.view.phase = Phase::complete;
            return;
        }
        try {
            static Worker worker;
            worker.submit(session.job);
            session.submitted = true;
        } catch (const std::exception&) {
            session.view.notice = "Could not start voice worker.";
            session.view.phase = Phase::complete;
        }
        return;
    }
    std::unique_lock lock(session.job->mutex, std::try_to_lock);
    if (!lock) return;
    session.view = session.job->latest;
    if (session.job->stopped && phase() != Phase::complete) session.view.phase = Phase::finishing;
}

VoiceInput::Phase VoiceInput::phase() const { return session_ ? session_->view.phase : Phase::idle; }
const std::string& VoiceInput::transcript() const { return session_->view.transcript; }
const std::string& VoiceInput::notice() const { return session_->view.notice; }
int VoiceInput::seconds() const {
    if (!session_ || session_->view.started == Clock::time_point{}) return 0;
    return static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
        Clock::now() - session_->view.started).count());
}
}  // namespace agent_world
