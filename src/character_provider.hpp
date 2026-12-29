#pragma once

#include "characters.hpp"

#include <functional>

namespace agent_world {

struct ModelDiscovery {
    std::vector<CharacterModel> rows;
    std::string diagnostic;
};

ModelDiscovery discover_models(Provider provider, const std::function<bool()>& canceled);

// A connection can answer several requests. A review is never itself a new
// report, and a progress message earns no reply credit.
enum class ReplyOrigin { initial, followup, review, progress };

struct CharacterResult {
    std::string session;
    std::string model;
    std::string answer;
    std::string error;
    Activity activity = Activity::ordinary;
    bool intermediate = false;
    ReplyOrigin origin = ReplyOrigin::initial;
};

using CharacterUpdate = std::function<void(const CharacterResult&, const std::string&)>;
struct CharacterInput {
    std::string text;
    bool worker_report = false;
    bool user_authored = false;
    std::string claude_preface{};
};

CharacterResult run_character(const Character& character, const CharacterInput& prompt,
                              const std::function<bool()>& canceled, const std::function<CharacterInput(bool)>& next_input,
                              const CharacterUpdate& update);

struct ReportDelivery {
    enum class Status { queued, queued_without_resume, failed };
    Status status;
    std::string message;
};

ReportDelivery deliver_codex_report(const std::string& thread, const std::string& project,
                                    const std::string& message, const std::function<bool()>& canceled);

}  // namespace agent_world
