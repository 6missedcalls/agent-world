#pragma once

#include "world.hpp"
#include "transcript.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace agent_world {

struct CharacterModel {
    Provider provider;
    std::string id;
    std::string label;
    std::string resolved{};
    bool recommended = false;
};

struct Character {
    std::string id;
    std::string name;
    Provider provider = Provider::codex;
    std::string model;
    std::string reported_model;
    std::string project;
    std::string session;
    std::string reports_to;
    bool orchestrator = false;
    Appearance appearance{};
    bool queued = false;
    bool running = false;
    std::string progress;
    Transcript messages;
    std::size_t transcript_revision = 0;
    std::int64_t created_ms = 0;
    Activity activity = Activity::ordinary;
    EventKind latest = EventKind::session_start;
    std::int64_t turn_ms = 0;
    // Survives the 80-message rolling transcript. Duplicates start at zero.
    std::size_t completed_replies = 0;
    // Placement refreshes idle visibility without superseding a provider event.
    std::int64_t placed_ms = 0;
    // Monotonic across project changes, even A -> B -> A within one clock tick.
    std::int64_t placement_revision = 0;
};

struct CharacterPlacement {
    std::string project;
    std::int64_t revision = 0;
    std::string recipient;
    std::vector<std::string> team;
    std::string session{};

    bool matches(const Character& c) const {
        return project == c.project && revision == c.placement_revision;
    }
};

inline CharacterPlacement placement_of(const Character& c) {
    return {c.project, c.placement_revision, c.reports_to, {}, c.session};
}

inline bool has_character_history(const Character& c) {
    // A failed launch can record a prompt without ever receiving a session ID.
    // Live snapshots may omit messages but still carry their revision.
    return !c.session.empty() || !c.messages.empty() || c.transcript_revision != 0 || c.completed_replies != 0;
}

struct CharacterState {
    std::vector<Project> projects;
    std::vector<Character> characters;
    std::string storage_error;
    // Changes to the roster or conversation history invalidate this token.
    // Pure provider progress can be sent without copying transcripts over IPC.
    std::string content_version;
    std::vector<Exchange> exchanges;
    unsigned worker_limit = 0;
    // Only the roster owner uses this flag. Observers can have an unrelated
    // read-only notice, and must never retry a write.
    bool save_pending = false;
};

std::string instructions_for_provider(const std::string& prompt, Provider provider);
const Character* find_character(const CharacterState& state, const std::string& id);
const CharacterMessage* latest_character_reply(const Character& character);
void add_characters_to_world(Snapshot& world, const CharacterState& state);

class Characters {
public:
    explicit Characters(const std::filesystem::path& directory);
    ~Characters();

    std::shared_ptr<const CharacterState> snapshot() const;
    std::string create(std::string name, const CharacterModel& model, bool orchestrator,
                       Appearance appearance);
    std::string restyle(const std::string& id, Appearance appearance);
    std::string add_project(const std::filesystem::path& path);
    std::string place(const std::string& id, const std::string& project);
    std::string assign(const std::string& id, const CharacterPlacement& expected, const std::string& recipient);
    std::string linked_chat(const std::string& project) const;
    std::string send(const std::string& id, const CharacterPlacement& expected, std::string prompt,
                     bool delegate, bool roster = false);
    std::string duplicate(const std::string& id);
    std::string set_worker_limit(unsigned limit);
    std::string report_latest(const std::string& id, const CharacterPlacement& expected);

private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
};

}  // namespace agent_world
