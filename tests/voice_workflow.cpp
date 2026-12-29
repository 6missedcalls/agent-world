// Link the same backend as the game. CTest supplies a missing explicit file,
// so preparation must fail offline before any device or model can be opened.
#include "prompt.hpp"
#include "voice_ui.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

int main() {
    using namespace agent_world;
    using namespace std::chrono_literals;
    if (!std::getenv("AGENT_WORLD_WHISPER_MODEL")) return 2;
    PromptComposer composer;
    std::string notice;
    composer.select("Pip", "project");
    auto& draft = composer.draft();
    draft.fill("Before Voice");
    draft.cursor = 6;
    draft.selected = true;
    composer.start();
    if (composer.voice().phase() != VoiceInput::Phase::authorizing) return 3;
    const auto end = std::chrono::steady_clock::now() + 4s;
    while (composer.active() && std::chrono::steady_clock::now() < end) {
        composer.update(true, notice);
        std::this_thread::sleep_for(1ms);
    }
    if (composer.active() || notice.find("AGENT_WORLD_WHISPER_MODEL") == notice.npos ||
        draft.text != "Before Voice" || draft.cursor != 6 || !draft.selected) {
        std::cerr << "Missing model did not return to the original draft: " << notice << '\n';
        return 4;
    }
    composer.start();
    composer.update(true, notice);
    composer.leave(true);
    composer.select("Another", "project");
    composer.draft().fill("Typed while setup is canceled");
    for (int n = 0; n < 30; ++n) {
        composer.update(true, notice);
        std::this_thread::sleep_for(1ms);
    }
    return composer.active() || composer.draft().text != "Typed while setup is canceled" ||
           voice_ui::action(composer.voice().phase(), false, false, false, false, true) != voice_ui::Action::none;
}
