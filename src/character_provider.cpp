#include "providers/session.hpp"

#include <algorithm>

namespace agent_world::provider {

constexpr std::size_t max_answer = 32000;

void append(std::string& dest, std::string value) {
    if (dest.size() >= max_answer) return;
    auto count = std::min(value.size(), max_answer - dest.size());
    if (count < value.size()) {
        while (count > 0 && (static_cast<unsigned char>(value[count]) & 0xc0) == 0x80) --count;
    }
    dest.append(value, 0, count);
}

void Catalog::add(std::string id, std::string label, std::string resolved, bool recommended) {
    if (id.empty() || id.size() > 256 || id.front() == '-' ||
        id.find_first_of(" \t\r\n") != std::string::npos) return;
    if (std::any_of(models.begin(), models.end(), [&](const auto& m){ return m.id == id; })) return;
    if (label.empty() || label.size() > 128 || label.find_first_of("\r\n") != label.npos) label = id;
    if (models.size() < 512) models.push_back({source, id, label, resolved, recommended});
}

ModelDiscovery Catalog::finish(const ProcessResult& process, const Canceled& canceled) {
    if (!channel.done) {
        // Keep raw diagnostics (which can contain local paths) out of the model picker.
        if (!process.ok && !canceled()) return {{}, "Check the CLI, its runtime and sign-in."};
        return {};
    }
    return {std::move(models), {}};
}

Session::Session(const Character& character, const CharacterInput& prompt, const Canceled& canceled,
                 const NextInput& next_input, const CharacterUpdate& update)
    : character(character), prompt(prompt), canceled(canceled), next_input(next_input), update(update),
      result{character.session, {}, {}, {}} {
    if (prompt.worker_report) result.origin = ReplyOrigin::review;
}

void Session::fail(std::string why) {
    result.error = why.empty() ? "Provider request failed." : std::move(why);
    channel.done = true;
}

void Session::acknowledge() {
    next_input(true);
    const bool report = pending.worker_report;
    pending = {};
    update(result, report ? "Worker report received" : "Follow-up received");
}

void Session::publish_progress(const std::string& message) {
    if (!message.empty()) {
        update(result, message);
    } else if (!partial.empty() && result.activity == Activity::writing &&
               std::chrono::steady_clock::now() - last_update >= std::chrono::milliseconds(180)) {
        last_update = std::chrono::steady_clock::now();
        update(result, partial);
    }
}

CharacterResult Session::finish(const ProcessResult& process, bool finished, bool unconfirmed) {
    if (result.error.empty() && (!process.ok || !finished || result.answer.empty()))
        result.error = process.errors.empty() ? "The provider finished without a reply." : process.errors;
    if (unconfirmed) {
        // The provider may have acted before disconnecting. Avoid replaying
        // an unacknowledged instruction with unknown side effects.
        next_input(true);
        result.error = "Follow-up delivery uncertain. Check the session before retrying. " + result.error;
    }
    result.error = diagnostic_text(result.error);
    return std::move(result);
}

}  // namespace agent_world::provider

namespace agent_world {

ModelDiscovery discover_models(Provider provider, const std::function<bool()>& canceled) {
    if (provider == Provider::codex) return provider::codex_models(canceled);
    if (provider == Provider::claude) return provider::claude_models(canceled);
    return {{}, "This connection only displays activity."};
}

CharacterResult run_character(const Character& character, const CharacterInput& prompt,
                              const std::function<bool()>& canceled,
                              const std::function<CharacterInput(bool)>& next_input, const CharacterUpdate& update) {
    provider::Session session(character, prompt, canceled, next_input, update);
    if (character.provider == Provider::codex) return session.run_codex();
    if (character.provider == Provider::claude) return session.run_claude();
    return {{}, {}, {}, "This connection only displays activity."};
}

}  // namespace agent_world
