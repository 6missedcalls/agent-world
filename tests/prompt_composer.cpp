#include "prompt.hpp"
#include "voice/apple_transcript.hpp"
#include "voice_ui.hpp"

#include <iostream>
#include <stdexcept>

// Drive the real composer with deterministic speech revisions. No microphone,
// macOS consent prompts, or provider credentials are needed by this test.
namespace agent_world {
struct VoiceInput::Session {
    Phase phase = Phase::authorizing;
};
static std::string words, error;
static bool final_result = false;
#ifndef AGENT_WORLD_PORTABLE
static auto denial = VoiceInput::Permission::none;
static bool settings_opened = false;
static std::string settings_url;
bool VoiceInput::open_settings() const {
    settings_url = voice_ui::guide(denied_)->url;
    return settings_opened;
}
#endif
void VoiceInput::start() {
#ifndef AGENT_WORLD_PORTABLE
    denied_ = Permission::none;
#endif
    session_ = std::make_shared<Session>();
    words.clear();
    error.clear();
    final_result = false;
}
void VoiceInput::update(bool focused) {
#ifndef AGENT_WORLD_PORTABLE
    if (focused && denial != Permission::none) {
        denied_ = denial;
        error = voice_ui::guide(denied_)->notice;
    }
#endif
    if (final_result || !error.empty()) session_->phase = Phase::complete;
    else if (focused && session_->phase == Phase::authorizing) session_->phase = Phase::listening;
    else if (!focused) stop();
}
void VoiceInput::stop() {
    if (session_->phase == Phase::listening) session_->phase = Phase::finishing;
}
void VoiceInput::cancel() { session_.reset(); }
VoiceInput::Phase VoiceInput::phase() const { return session_ ? session_->phase : Phase::idle; }
const std::string& VoiceInput::transcript() const { return words; }
const std::string& VoiceInput::notice() const { return error; }
int VoiceInput::seconds() const { return 14; }
}  // namespace agent_world

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

#ifndef AGENT_WORLD_PORTABLE
void permission_recovery() {
    using namespace agent_world;
    using Permission = VoiceInput::Permission;
    for (const auto permission : {Permission::microphone, Permission::speech}) {
        PromptComposer composer;
        auto& draft = composer.draft();
        draft.fill("Keep this draft");
        draft.selected = true;
        std::string notice = voice_ui::guide(permission)->notice;
        settings_url.clear();
        voice_ui::show_permission_settings(composer.voice(), notice);
        check(settings_url.empty(), "A matching string alone enabled a settings redirect");

        denial = permission;
        composer.start();
        composer.update(true, notice);
        check(!composer.active() && settings_url.empty(), "Denial opened settings without a click");
        check(voice_ui::visible_guide(composer.voice(), notice), "Missing settings action after denial");
        check(!voice_ui::visible_guide(composer.voice(), ""), "Dismissed help stayed visible");
        settings_opened = true;
        voice_ui::show_permission_settings(composer.voice(), notice);
        const auto route = permission == Permission::speech ? "Privacy_SpeechRecognition" : "Privacy_Microphone";
        check(settings_url == std::string("x-apple.systempreferences:com.apple.preference.security?") + route,
              "Wrong privacy pane");
        composer.update(false, notice);
        composer.update(true, notice);
        check(!composer.active(), "Returning from Settings started the microphone");
        settings_opened = false;
        voice_ui::show_permission_settings(composer.voice(), notice);
        check(notice.find("Privacy & Security > ") != std::string::npos &&
              !voice_ui::visible_guide(composer.voice(), notice), "No manual steps when settings failed");
        check(draft.text == "Keep this draft" && draft.selected, "Settings navigation changed the draft");
        denial = Permission::none;
        composer.start();
        composer.update(true, notice);
        check(composer.voice().denied() == Permission::none &&
              composer.voice().phase() == VoiceInput::Phase::listening, "Explicit retry did not clear denial");
        composer.leave(true);
    }
}
#endif

void speech_pauses() {
    using namespace agent_world;
    PromptComposer composer;
    std::string notice;
    auto& draft = composer.draft();
    draft.fill("Please today.");
    draft.cursor = 7;
    composer.start();
    voice::AppleTranscript speech;
    auto receive = [&](const char* phrase, double start, double end, bool metadata = false) {
        speech.revise(phrase, start, end, metadata);
        words = speech.text();
        composer.update(true, notice);
    };
    receive("check the logs", .2, 1.2);
    receive("check the tests", .2, 1.4);
    receive("and", 3.1, 3.4);
    check(draft.text == "Please check the tests and today.", "Pause erased the first phrase");
    receive("and rerun all", 3.1, 4.2);
    receive("and rerun", 3.1, 4.1, true);
    receive("and rerun", 3.1, 4.1, true);
    receive("  ", 0, 0);
    check(draft.text == "Please check the tests and rerun today.", "Duplicated a speech revision");
    // On-device recognition can deliver metadata at a pause and no segment
    // timing on the next few partials.
    receive("the", 0, 0);
    receive("the build", 0, 0);
    check(draft.text == "Please check the tests and rerun the build today.", "Lost untimed phrase");
    composer.stop();
    final_result = true;
    receive("the suite", 6.3, 7.2, true);
    check(!composer.active() && draft.text == "Please check the tests and rerun the suite today." &&
          draft.text.substr(draft.cursor) == "today.", "Final phrase replaced earlier speech or suffix");

    voice::AppleTranscript repeated;
    repeated.revise("Go", 0, .4, true);
    repeated.revise("Go", 2, 2.4, false);
    repeated.revise("Go now", 2, 2.8, true);
    check(repeated.text() == "Go Go now", "Dropped intentional repetition after a pause");
    repeated.revise("Go, go now!", 0, 2.8, true);
    check(repeated.text() == "Go, go now!", "Duplicated cumulative final result");

    voice::AppleTranscript overlap;
    overlap.revise("Keep this.", .2, 1, true);
    overlap.revise("Test", 2, 2.4, true);
    overlap.revise("again", 4, 4.5, false);
    overlap.revise("Test it again.", 2, 4.5, true);
    check(overlap.text() == "Keep this. Test it again.", "Overlapping correction lost the first phrase");
    overlap.revise("Keep this.", 0, 0, false);
    check(overlap.text() == "Keep this. Test it again. Keep this.", "Repetition erased intervening speech");

    voice::AppleTranscript cumulative;
    cumulative.revise("Review this.", 0, 1, true);
    cumulative.revise("Review this and fix it", 0, 0, false);
    check(cumulative.text() == "Review this and fix it", "Repeated a cumulative partial at a pause");
    cumulative.revise("Review it", 0, 2, true);
    check(cumulative.text() == "Review it", "Mistook a cumulative correction for new speech");

    // Exercise the fallback with interleaved samples, without mic permissions.
    voice::SpeechPauses pauses;
    const float silence[20] = {};
    const float audio[20] = {.1f};
    auto quiet = [&](int count) {
        for (int i = 0; i < count; ++i) pauses.observe(silence, 10, 2, 100);
    };
    quiet(12);
    pauses.observe(audio, 10, 2, 100);
    check(!pauses.take_resume(), "Leading silence counted as a phrase");
    voice::AppleTranscript untimed;
    untimed.revise("First", 0, 0, false);
    quiet(2);
    pauses.observe(audio, 10, 2, 100);
    untimed.revise("Start here.", 0, 0, false, pauses.take_resume());
    check(untimed.text() == "Start here.", "Split a live correction during a hesitation");
    quiet(12);
    check(!pauses.take_resume(), "Silence alone started a new phrase");
    pauses.observe(audio, 10, 2, 100);
    untimed.revise("Then", 0, 0, false, pauses.take_resume());
    untimed.revise("Then continue", 0, 0, false, pauses.take_resume());
    check(untimed.text() == "Start here. Then continue", "Untimed speech replaced an earlier phrase");
    untimed.revise("Start here. Then continue.", 0, 4, true);
    check(untimed.text() == "Start here. Then continue.", "Repeated untimed prefix on Stop");
}

int main() {
    try {
#ifndef AGENT_WORLD_PORTABLE
        permission_recovery();
#endif
        speech_pauses();
        {
            agent_world::PromptComposer drafts;
            drafts.select("Pip", "/A");
            check(!drafts.has_drafts(), "An empty composer blocked updates");
            drafts.draft().fill("submitted");
            drafts.select("Pip", "/B");
            check(drafts.has_drafts(), "A background project draft was missed");
            drafts.draft().fill("unrelated");
            drafts.acknowledge("Pip", "/A", "submitted");
            check(drafts.draft().text == "unrelated", "Late reply cleared another project's draft");
            drafts.select("Pip", "/A");
            check(drafts.draft().blank(), "Acknowledged draft was left ready to resend");
            check(drafts.has_drafts(), "A different draft must still block updates");
            drafts.acknowledge("Pip", "/B", "unrelated");
            check(!drafts.has_drafts(), "Acknowledged drafts blocked updates");
            drafts.draft().fill("new edit");
            drafts.acknowledge("Pip", "/A", "submitted");
            check(drafts.draft().text == "new edit", "Late acknowledgement cleared an edit");
        }
        using namespace agent_world;
        using voice_ui::Action;
        using voice_ui::action;
        using Phase = VoiceInput::Phase;
#ifdef AGENT_WORLD_PORTABLE
        check(std::string(voice_ui::shortcut) == "Ctrl+D", "Wrong desktop shortcut");
        check(std::string(voice_ui::setup).find("Whisper") != std::string::npos, "Missing model setup state");
        const auto denial = voice_ui::notice("Can't open microphone. Check input and app permissions.");
#ifdef _WIN32
        check(denial.find("desktop apps") != std::string::npos, "Windows microphone guidance missing");
#else
        check(denial.find("audio service") != std::string::npos, "Linux microphone guidance missing");
#endif
#else
        check(std::string(voice_ui::shortcut) == "Cmd+D", "Wrong macOS shortcut");
#endif
        check(action(Phase::idle,true,false,false,false,false) == Action::start, "Cannot dictate while busy");
        check(action(Phase::authorizing,true,false,false,false,true) == Action::cancel, "Cannot cancel setup");
        check(action(Phase::listening,false,false,true,false,true) == Action::stop, "Enter sent a live draft");
        check(action(Phase::finishing,false,false,true,false,true) == Action::none, "Enter sent a finalizing draft");
        check(action(Phase::idle,false,false,true,false,false) == Action::none, "Submitted a disabled draft");
        check(action(Phase::idle,false,false,true,false,true) == Action::send, "Explicit send failed");
        check(action(Phase::idle,false,false,false,true,true) == Action::delegate, "Explicit delegation failed");
        for (auto phase : {Phase::authorizing, Phase::listening, Phase::finishing, Phase::complete}) {
            check(action(phase,false,true,false,false,true) == Action::cancel, "Cancel submitted a draft");
            check(action(phase,false,false,false,true,true) == Action::none, "Delegated during voice");
        }
        PromptComposer composer;
        std::string notice;
        composer.select("Pip", "/one");
        auto& draft = composer.draft();
        draft.fill("Check tests.");
        draft.cursor = 6;
        composer.start();
        words = "one";
        composer.update(true, notice);
        check(draft.text == "Check one tests.", "Did not insert at caret");
        words = "all the";
        composer.update(true, notice);
        check(draft.text == "Check all the tests.", "Duplicated partial results");
        composer.stop();
        check(composer.active(), "Stopped before final result");
        words = "all";
        final_result = true;
        composer.update(true, notice);
        check(!composer.active() && draft.text == "Check all tests." && draft.cursor == 10,
              "Lost final revision or suffix");

        draft.selected = true;
        composer.start();
        words = "replace";
        composer.update(true, notice);
        check(draft.text == "replace" && !draft.selected, "Selection not replaced");
        composer.leave(true);
        check(draft.text == "Check all tests." && draft.cursor == 10 && draft.selected, "Cancel lost draft");
        composer.start();
        error = "Mic permission denied";
        composer.update(true, notice);
        check(!composer.active() && notice == error && draft.selected && draft.text == "Check all tests.",
              "Permission failure lost draft");

        draft.fill("Café");
        composer.start();
        words = "au lait";
        composer.update(true, notice);
        composer.select("Pip", "/two");
        check(composer.draft().blank() && !composer.active(), "Draft followed a move to another island");
        words = "late result";
        composer.update(true, notice);
        composer.select("Sky", "/one");
        check(composer.draft().blank(), "Draft leaked between characters");
        composer.draft().fill("Different task");
        composer.select("Pip", "/one");
        check(composer.draft().text == "Café au lait", "Lost draft across conversations");

        composer.start();
        words = "a live transcript";
        composer.update(true, notice);
        auto edit = draft;
        edit.fill("Manually corrected");
        composer.edit(edit);
        words = "a late revision";
        final_result = true;
        composer.update(true, notice);
        check(!composer.active() && draft.text == "Manually corrected", "Voice overwrote a live edit");

        draft.fill("Notes:\n");
        composer.start();
        words = "  résumé  ";
        composer.update(true, notice);
        composer.update(false, notice);
        check(composer.voice().phase() == VoiceInput::Phase::finishing, "Focus loss kept listening");
        error = "Interrupted";
        composer.update(false, notice);
        check(!composer.active() && draft.text == "Notes:\nrésumé" && notice == error, "Lost partial on error");
        draft.fill(std::string(prompt_limit-3, 'a'));
        composer.start();
        words = "é";
        composer.update(true, notice);
        check(draft.text.size() == prompt_limit, "Rejected exactly fitting text");
        words = "éé";
        composer.update(true, notice);
        check(!composer.active() && !notice.empty() && draft.text == std::string(prompt_limit-3, 'a'),
              "Overflow damaged original or truncated a character");
        draft.fill(" \t\n ");
        check(draft.blank(), "Whitespace was sendable");
        composer.select("openclaw:session-a", "");
        composer.draft().fill("private prompt");
        composer.select("openclaw:session-b", "");
        composer.draft().fill("second prompt");
        composer.start();
        composer.forget_gateway_drafts();
        check(!composer.active() && composer.draft().blank(), "Disconnect kept live remote draft");
        composer.select("openclaw:session-a", "");
        check(composer.draft().blank(), "Disconnect kept another remote draft");
        composer.select("Sky", "/one");
        check(composer.draft().text=="Different task", "Disconnect changed a local draft");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
