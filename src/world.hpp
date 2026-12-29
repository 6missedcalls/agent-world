#pragma once

#include "appearance.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace agent_world {

enum class Provider { codex, claude };
enum class EventKind {
    session_start, turn_start, turn_stop, session_end, subagent_start, subagent_stop,
    turn_failed, turn_interrupted
};
enum class Status { idle, working, ended, stale };

const char* name(Provider provider);
const char* name(EventKind kind);
const char* name(Status status);
std::int64_t now_ms();
std::filesystem::path home_directory();
std::filesystem::path default_state_path();
bool has_git_marker(const std::filesystem::path& directory);

struct Event {
    Provider provider;
    EventKind kind;
    std::string session_id;
    std::string agent_id;  // Empty for the main agent.
    std::string cwd;
    std::int64_t observed_ms;
    std::string model{};
};

struct Project {
    std::string root;
    std::int64_t first_seen_ms;
    std::int64_t last_seen_ms;
};

// Scene cues are transient. They never enter the hook inbox or SQLite.
enum class Activity { ordinary, planning, tool, writing, waiting, queued, reviewing, sending, count };
struct Exchange {
    std::string id, from, to;
    bool report;
};

struct Agent {
    Provider provider;
    std::string session_id;
    std::string agent_id;
    std::string project;
    std::string cwd;
    Status status;
    EventKind last_event;
    std::int64_t last_event_ms;
    std::string model{};
    std::string character_id{};
    std::string character_name{};
    bool orchestrator = false;  // Assigned role of a player-created character.
    Appearance appearance{};
    Activity activity = Activity::ordinary;
    std::string provider_session{};  // For matching hook children to a managed character.
    std::size_t completed_replies = 0;
    std::size_t native_children = 0;
    std::int64_t last_child_stop_ms = 0;
};

struct Snapshot {
    std::int64_t revision;
    std::vector<Project> projects;
    std::vector<Agent> agents;
    // Last consumed hook for each provider, independent of visible agents.
    std::array<std::int64_t, 2> hook_activity_ms{};
};

class World {
public:
    enum class Open { initialize, hook };

    explicit World(const std::filesystem::path& directory, Open mode = Open::initialize,
                   std::chrono::steady_clock::time_point hook_started = std::chrono::steady_clock::now());
    ~World();

    bool enqueue(const Event& event);
    std::size_t drain();
    std::int64_t revision() const;
    Snapshot snapshot(std::int64_t at_ms = now_ms()) const;
    // A newly attached window starts with the live set. Later updates include
    // child returns since the last observed revision to animate the handoff.
    Snapshot viewer_snapshot(std::int64_t since_revision = -1, std::int64_t at_ms = now_ms()) const;

private:
    Snapshot read_snapshot(std::int64_t at_ms, std::optional<std::int64_t> since_revision) const;
    struct Storage;
    std::unique_ptr<Storage> storage_;
};

}  // namespace agent_world
