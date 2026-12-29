#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>

#include "voice_ui.hpp"
#include "voice/apple_transcript.hpp"

#include <atomic>
#include <chrono>

namespace agent_world {
using Clock = std::chrono::steady_clock;

struct VoiceInput::Session : std::enable_shared_from_this<Session> {
    Phase phase = Phase::authorizing;
    voice::AppleTranscript transcript;
    std::string notice;
    std::atomic<bool> waiting{false};
    Clock::time_point started, deadline;
    SFSpeechRecognizer* recognizer = nil;
    SFSpeechAudioBufferRecognitionRequest* request = nil;
    SFSpeechRecognitionTask* task = nil;
    AVAudioEngine* engine = nil;
    bool tapped = false;

    ~Session() {
        end_audio();
        [task cancel];
    }

    void end_audio() {
        if (!engine) return;
        [engine stop];
        if (tapped) [engine.inputNode removeTapOnBus:0];
        engine = nil;
        [request endAudio];
    }

    void complete(std::string message = {}) {
        phase = Phase::complete;
        end_audio();
        notice = std::move(message);
        if (notice.empty() && transcript.text().empty()) notice = "No speech heard. Try Voice again.";
    }

    // System permission sheets may temporarily take focus. Their callbacks only
    // signal readiness. Only a foreground frame may open the next sheet or mic.
    void authorize(Permission& denied) {
        const auto weak = weak_from_this();
        const auto speech = [SFSpeechRecognizer authorizationStatus];
        if (speech == SFSpeechRecognizerAuthorizationStatusNotDetermined) {
            waiting = true;
            [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus) {
                if (auto session = weak.lock()) session->waiting = false;
            }];
            return;
        }
        if (speech == SFSpeechRecognizerAuthorizationStatusDenied) {
            denied = Permission::speech;
            complete(voice_ui::speech.notice);
            return;
        }
        if (speech != SFSpeechRecognizerAuthorizationStatusAuthorized) {
            complete("Speech Recognition is restricted. You can still type.");
            return;
        }
        if (!recognizer) recognizer = [[SFSpeechRecognizer alloc] init];
        if (!recognizer.supportsOnDeviceRecognition) {
            complete("On-device speech unavailable for this language.");
            return;
        }
        if (!recognizer.available) {
            complete("Speech unavailable. Try Voice again later.");
            return;
        }
        const auto mic = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
        if (mic == AVAuthorizationStatusNotDetermined) {
            waiting = true;
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL) {
                if (auto session = weak.lock()) session->waiting = false;
            }];
            return;
        }
        if (mic == AVAuthorizationStatusDenied) {
            denied = Permission::microphone;
            complete(voice_ui::microphone.notice);
            return;
        }
        if (mic != AVAuthorizationStatusAuthorized) {
            complete("Microphone access is restricted. You can still type.");
            return;
        }
        listen();
    }

    void listen() {
        const auto pauses = std::make_shared<voice::SpeechPauses>();
        request = [[SFSpeechAudioBufferRecognitionRequest alloc] init];
        request.requiresOnDeviceRecognition = YES;
        request.shouldReportPartialResults = YES;
        request.taskHint = SFSpeechRecognitionTaskHintDictation;
        request.contextualStrings = @[@"Agent World", @"Codex", @"Claude Code"];
        if (@available(macOS 13.0, *)) request.addsPunctuation = YES;

        // A device can disappear between checking its format and installing a tap.
        @try {
            engine = [[AVAudioEngine alloc] init];
            AVAudioInputNode* input = engine.inputNode;
            AVAudioFormat* format = [input outputFormatForBus:0];
            if (format.sampleRate <= 0 || !format.channelCount) {
                complete("No microphone found. Check Sound settings.");
                return;
            }
            auto audio = request;
            const double rate = format.sampleRate;
            AVAudioNodeTapBlock append = ^(AVAudioPCMBuffer* buffer, AVAudioTime*) {
                if (auto channels = buffer.floatChannelData)
                    pauses->observe(channels[0], buffer.frameLength, buffer.stride, rate);
                [audio appendAudioPCMBuffer:buffer];
            };
            const auto frames = static_cast<AVAudioFrameCount>(rate * 0.1);
#if __MAC_OS_X_VERSION_MIN_REQUIRED >= 270000
            tapped = [input installTapOnBus:0 bufferSize:frames format:format error:nil block:append];
#else
            [input installTapOnBus:0 bufferSize:frames format:format block:append];
            tapped = true;
#endif
            if (!tapped || ![engine startAndReturnError:nil]) {
                complete("Can't start the mic. Check Sound settings.");
                return;
            }
        } @catch (NSException*) {
            complete("Mic unavailable. Check Sound settings.");
            return;
        }

        phase = Phase::listening;
        started = Clock::now();
        // The recognition handler runs on the main queue. A canceled recording
        // can never update the draft of a later one, even after a rapid restart.
        const auto weak = weak_from_this();
        recognizer.queue = [NSOperationQueue mainQueue];
        task = [recognizer recognitionTaskWithRequest:request
            resultHandler:^(SFSpeechRecognitionResult* result, NSError* error) {
                auto session = weak.lock();
                if (!session || session->phase == Phase::complete) return;
                SFTranscription* best = result.bestTranscription;
                if (best.formattedString.length) {
                    auto segments = best.segments;
                    auto last = segments.lastObject;
                    double start = segments.firstObject.timestamp;
                    double end = last.timestamp + last.duration;
                    bool metadata = false;
                    if (@available(macOS 11.3, *)) {
                        auto info = result.speechRecognitionMetadata;
                        metadata = info != nil;
                        if (end <= start && info.speechDuration > 0) {
                            start = info.speechStartTimestamp;
                            end = start + info.speechDuration;
                        }
                    }
                    session->transcript.revise(best.formattedString.UTF8String, start, end, metadata,
                                               pauses->take_resume());
                }
                if (result.isFinal) session->complete();
                else if (error) session->complete(session->transcript.text().empty()
                    ? "Couldn't transcribe. Check Dictation settings."
                    : "Voice interrupted. Review your draft.");
            }];
        if (!task) complete("Couldn't start speech recognition.");
    }

    void stop() {
        if (phase != Phase::listening) return;
        phase = Phase::finishing;
        end_audio();
        deadline = Clock::now() + std::chrono::seconds(3);
    }
};

void VoiceInput::start() {
    denied_ = Permission::none;
    session_ = std::make_shared<Session>();
}

bool VoiceInput::open_settings() const {
    const auto* help = voice_ui::guide(denied_);
    if (!help || session_) return false;
    NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:help->url]];
    return url && [NSWorkspace.sharedWorkspace openURL:url];
}
void VoiceInput::cancel() { session_.reset(); }
void VoiceInput::stop() { if (session_) session_->stop(); }

void VoiceInput::update(bool focused) {
    if (!session_) return;
    auto& session = *session_;
    if (session.phase == Phase::authorizing && !session.waiting) {
        if (focused) {
            session.deadline = {};
            session.authorize(denied_);
        }
        else if (session.deadline == Clock::time_point{}) session.deadline = Clock::now() + std::chrono::seconds(2);
        else if (Clock::now() >= session.deadline) session.complete("Voice paused. Tap Voice to try again.");
    } else if (session.phase == Phase::listening) {
        if (!focused || seconds() >= 59 || !session.engine.running) session.stop();
    } else if (session.phase == Phase::finishing && Clock::now() >= session.deadline) {
        session.complete(session.transcript.text().empty() ? "No speech heard. Try Voice again."
                                                   : "Using partial speech. Review your draft.");
    }
}

VoiceInput::Phase VoiceInput::phase() const { return session_ ? session_->phase : Phase::idle; }
const std::string& VoiceInput::transcript() const { return session_->transcript.text(); }
const std::string& VoiceInput::notice() const { return session_->notice; }
int VoiceInput::seconds() const {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - session_->started).count());
}

}  // namespace agent_world
