#pragma once

#include "voice_input.hpp"
#include <cstdlib>
#include <string_view>

namespace agent_world::voice_ui {

#ifdef AGENT_WORLD_PORTABLE
constexpr auto shortcut = "Ctrl+D";
constexpr auto setup = "Preparing Whisper";
inline const char* setup_hint() {
    const auto model = std::getenv("AGENT_WORLD_WHISPER_MODEL");
    return model && *model ? "Loading local model  ·  Esc cancels" :
                            "First use downloads 78 MB  ·  Esc cancels";
}
#else
constexpr auto shortcut = "Cmd+D";
constexpr auto setup = "Checking permissions";
inline const char* setup_hint() { return "Allow Speech and Microphone  ·  Esc cancels"; }

// Only the two native denial states can offer a settings action. Never
// construct a URL from a device error, provider message or draft.
using Permission = VoiceInput::Permission;
struct PermissionGuide {
    const char* label;
    const char* url;
    const char* notice;
    const char* manual;
};

inline constexpr PermissionGuide speech{
    "Speech Recognition settings",
    "x-apple.systempreferences:com.apple.preference.security?Privacy_SpeechRecognition",
    "Speech Recognition is off. Change access, then retry Voice.",
    "Open Privacy & Security > Speech Recognition. Retry Voice."};
inline constexpr PermissionGuide microphone{
    "Microphone settings",
    "x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone",
    "Microphone is off. Change access, then retry Voice.",
    "Open Privacy & Security > Microphone. Retry Voice."};

inline const PermissionGuide* guide(Permission denied) {
    if (denied == Permission::speech) return &speech;
    if (denied == Permission::microphone) return &microphone;
    return nullptr;
}

inline const PermissionGuide* visible_guide(const VoiceInput& voice, std::string_view notice) {
    const auto* help = guide(voice.denied());
    return help && voice.phase() == VoiceInput::Phase::idle && notice == help->notice ? help : nullptr;
}

inline void show_permission_settings(const VoiceInput& voice, std::string& notice) {
    if (const auto* help = visible_guide(voice, notice); help && !voice.open_settings())
        notice = help->manual;
}
#endif

// SDL cannot reliably distinguish policy denial from an absent default device.
// Keep the original failure when it identifies a disconnect or decoder error.
inline std::string notice(const std::string& error) {
#ifdef AGENT_WORLD_PORTABLE
    if (error.find("Can't open microphone") == 0 || error.find("Audio unavailable") == 0) {
#ifdef _WIN32
        return "Check input and allow desktop apps in Microphone settings.";
#else
        return "Check the default input and audio service permissions.";
#endif
    }
    if (error.find("Voice model download failed") == 0) return "Download failed. Check network or use a local model.";
#endif
    return error;
}

enum class Action { none, start, stop, cancel, send, delegate };

// Decide from the phase visible at input time. In particular, the same press
// must never stop capture and submit a just-completed draft.
inline Action action(VoiceInput::Phase phase, bool voice, bool primary, bool enter, bool delegate,
                     bool sendable) {
    using Phase = VoiceInput::Phase;
    if (phase != Phase::idle) {
        if (primary) return Action::cancel;
        if (voice || enter) {
            if (phase == Phase::authorizing) return Action::cancel;
            if (phase == Phase::listening) return Action::stop;
        }
        return Action::none;
    }
    if (voice) return Action::start;
    if (sendable && delegate) return Action::delegate;
    if (sendable && (primary || enter)) return Action::send;
    return Action::none;
}
}  // namespace agent_world::voice_ui
