#include "world.hpp"
#include "project_key.hpp"
#include "path_utf8.hpp"

#include <sqlite3.h>
#ifndef _WIN32
#include <pwd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

namespace agent_world {
namespace fs = std::filesystem;
#ifdef _WIN32
fs::path windows_account_folder(bool local);
fs::path windows_database(const fs::path& state, bool create);
void* windows_acquire_hook(const fs::path& file, std::chrono::steady_clock::time_point deadline);
void windows_release_hook(void* gate) noexcept;
#endif
namespace {

constexpr int schema_version = 1;
constexpr int batch_size = 32;
constexpr int queue_capacity = 4096;
constexpr int consumer_wait_ms = 1500;
constexpr std::int64_t stale_after_ms = 30 * 60 * 1000;

void check(sqlite3* database, int result) {
    if (result != SQLITE_OK) {
        throw std::runtime_error(database ? sqlite3_errmsg(database) : sqlite3_errstr(result));
    }
}

class Statement {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        check(db_, sqlite3_prepare_v2(db_, sql, -1, &statement_, nullptr));
    }

    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, std::int64_t value) {
        check(db_, sqlite3_bind_int64(statement_, index, value));
    }

    void bind(int index, const std::string& value) {
        check(db_, sqlite3_bind_text(statement_, index, value.c_str(),
                                    static_cast<int>(value.size()), SQLITE_TRANSIENT));
    }

    bool step() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) return true;
        if (result == SQLITE_DONE) return false;
        check(db_, result);
        return false;
    }

    std::int64_t number(int column) const { return sqlite3_column_int64(statement_, column); }

    std::string text(int column) const {
        return reinterpret_cast<const char*>(sqlite3_column_text(statement_, column));
    }

private:
    sqlite3* db_;
    sqlite3_stmt* statement_ = nullptr;
};

void execute(sqlite3* db, const char* sql) {
    check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

class Transaction {
public:
    Transaction(sqlite3* db, const char* begin) : db_(db) { execute(db_, begin); }
    ~Transaction() {
        if (!committed_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    void commit() {
        execute(db_, "COMMIT");
        committed_ = true;
    }

private:
    sqlite3* db_;
    bool committed_ = false;
};

#ifndef _WIN32
void verify_private(const fs::path& path, bool directory) {
    struct stat info {};
    if (lstat(path.c_str(), &info) != 0 || info.st_uid != geteuid() || (info.st_mode & 0077) ||
        (directory ? !S_ISDIR(info.st_mode) : !S_ISREG(info.st_mode))) {
        throw std::runtime_error("Expected a private, user-owned " +
                                 std::string(directory ? "directory: " : "file: ") + path.string());
    }
}

#endif

fs::path database_path(const fs::path& directory, World::Open mode) {
    if (!directory.is_absolute()) throw std::runtime_error("State path must be absolute");
    const auto state = directory.filename().empty() ? directory.parent_path() : directory;
#ifdef _WIN32
    return windows_database(state, mode == World::Open::initialize);
#else
    if (mode == World::Open::initialize) {
        fs::create_directories(state.parent_path());
        if (mkdir(state.c_str(), 0700) != 0 && errno != EEXIST) {
            throw std::runtime_error("Could not create state directory: " + state.string());
        }
    }
    verify_private(state, true);

    const auto path = state / "world.sqlite3";
    if (mode == World::Open::initialize) {
        // Create exclusively so SQLite never follows an existing symlink at this path.
        const int fd = open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
        if (fd >= 0) close(fd);
        else if (errno != EEXIST) throw std::runtime_error("Could not create world.sqlite3");
    }
    verify_private(path, false);
    return path;
#endif
}

fs::path canonical_or_normal(const fs::path& path) {
    std::error_code error;
    const auto canonical = fs::weakly_canonical(path, error);
    return error ? path.lexically_normal() : canonical;
}

bool is_date_directory(const std::string& name) {
    if (name.size() != 10 || name[4] != '-' || name[7] != '-') return false;
    return std::all_of(name.begin(), name.begin() + 4, [](char ch) { return ch >= '0' && ch <= '9'; }) &&
           name[5] >= '0' && name[5] <= '9' && name[6] >= '0' && name[6] <= '9' &&
           name[8] >= '0' && name[8] <= '9' && name[9] >= '0' && name[9] <= '9';
}

bool is_generated_workspace(const fs::path& project, const fs::path& codex_documents) {
    if (codex_documents.empty()) return false;
    const auto relative = project.lexically_relative(codex_documents);
    auto part = relative.begin();
    if (part == relative.end() || !is_date_directory(path_utf8(*part))) return false;
    const auto day = *part++;
    if (part == relative.end() || has_git_marker(project)) return false;

    // Projectless chats receive a dated working folder with work/ and outputs/.
    const auto workspace = codex_documents / day / *part;
    std::error_code error;
    return fs::is_directory(workspace / "work", error) &&
           fs::is_directory(workspace / "outputs", error);
}

const fs::path& canonical_home() {
    static const auto home = [] {
        const auto path = home_directory();
        return path.empty() ? fs::path{} : canonical_or_normal(path);
    }();
    return home;
}

fs::path project_root(const std::string& cwd) {
    std::error_code error;
    auto directory = fs::weakly_canonical(path_from_utf8(cwd), error);
    if (error) directory = path_from_utf8(cwd).lexically_normal();

    for (auto parent = directory;; parent = parent.parent_path()) {
        // A home dotfiles repository must not absorb every unrelated folder.
        if (parent == canonical_home() || parent == parent.root_path()) break;
        if (has_git_marker(parent)) return parent;
        if (parent == parent.parent_path()) break;
    }
    return directory;
}

struct PendingEvent {
    std::int64_t sequence;
    Event event;
    std::string project;
};

struct AgentState {
    Status status;
    std::int64_t changed_ms;
    EventKind last_event;
};

std::optional<AgentState> current_agent(sqlite3* db, const Event& event, const std::string& agent) {
    Statement query(db, R"sql(
        SELECT status, last_event_ms, last_event FROM agents
        WHERE provider = ?1 AND session_id = ?2 AND agent_id = ?3
    )sql");
    query.bind(1, static_cast<int>(event.provider));
    query.bind(2, event.session_id);
    query.bind(3, agent);
    if (!query.step()) return std::nullopt;
    return AgentState{static_cast<Status>(query.number(0)), query.number(1),
                      static_cast<EventKind>(query.number(2))};
}

Status status_after(EventKind event, bool working) {
    switch (event) {
        case EventKind::turn_start:
        case EventKind::subagent_start: return Status::working;
        case EventKind::session_end:
        case EventKind::subagent_stop: return Status::ended;
        case EventKind::session_start: return working ? Status::working : Status::idle;
        case EventKind::turn_stop:
        case EventKind::turn_failed:
        case EventKind::turn_interrupted: return Status::idle;
    }
    throw std::runtime_error("Unknown event kind");
}

bool reactivates(EventKind kind) {
    return kind == EventKind::session_start || kind == EventKind::turn_start ||
           kind == EventKind::subagent_start;
}

bool ends_turn(EventKind kind) {
    return kind == EventKind::turn_stop || kind == EventKind::turn_failed ||
           kind == EventKind::turn_interrupted;
}

void put_agent(sqlite3* db, const PendingEvent& pending, const std::string& agent,
               Status status, EventKind last_event) {
    const auto& event = pending.event;
    Statement upsert(db, R"sql(
        INSERT INTO agents (provider, session_id, agent_id, project, cwd, status,
                            last_event, last_event_ms, model, stop_revision)
        VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9,
                CASE WHEN ?11 THEN (SELECT revision+1 FROM world) ELSE 0 END)
        ON CONFLICT (provider, session_id, agent_id) DO UPDATE SET
            project = excluded.project, cwd = excluded.cwd, status = excluded.status,
            last_event = excluded.last_event, last_event_ms = excluded.last_event_ms,
            stop_revision = excluded.stop_revision,
            model = CASE WHEN ?10 OR agents.model = '' THEN COALESCE(NULLIF(excluded.model, ''), agents.model)
                         ELSE agents.model END
    )sql");
    upsert.bind(1, static_cast<int>(event.provider));
    upsert.bind(2, event.session_id);
    upsert.bind(3, agent);
    upsert.bind(4, pending.project);
    upsert.bind(5, event.cwd);
    upsert.bind(6, static_cast<int>(status));
    upsert.bind(7, static_cast<int>(last_event));
    upsert.bind(8, event.observed_ms);
    upsert.bind(9, agent == event.agent_id ? event.model : std::string{});
    // A stop can carry a background model. Retain the initiating turn's identity.
    upsert.bind(10, static_cast<int>(reactivates(event.kind)));
    upsert.bind(11, static_cast<int>(last_event == EventKind::subagent_stop));
    upsert.step();
}

// Session boundaries outlive a restart of the same parent. Hook processes
// timestamp input before enqueueing, so sequence order can differ from time.
bool record_session_event(sqlite3* db, const PendingEvent& pending) {
    const auto& event = pending.event;
    // The worker row can already contain a stop from a different directory.
    // Retain the latest start's resolved location only until that session ends.
    Statement update(db, R"sql(
        INSERT INTO session_activity(provider, session_id, ended_ms, returned_ms, worker_started_ms,
                                     worker_project, worker_cwd, parent_started_ms, prompt_ms, turn_ended_ms)
        VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10)
        ON CONFLICT(provider, session_id) DO UPDATE SET
            ended_ms = max(ended_ms, excluded.ended_ms),
            returned_ms = max(returned_ms, excluded.returned_ms),
            parent_started_ms = max(parent_started_ms, excluded.parent_started_ms),
            prompt_ms = max(prompt_ms, excluded.prompt_ms),
            turn_ended_ms = max(turn_ended_ms, excluded.turn_ended_ms),
            worker_project = CASE WHEN excluded.worker_started_ms > worker_started_ms THEN excluded.worker_project
                                  WHEN excluded.ended_ms >= worker_started_ms THEN NULL ELSE worker_project END,
            worker_cwd = CASE WHEN excluded.worker_started_ms > worker_started_ms THEN excluded.worker_cwd
                              WHEN excluded.ended_ms >= worker_started_ms THEN NULL ELSE worker_cwd END,
            worker_started_ms = max(worker_started_ms, excluded.worker_started_ms)
        WHERE (excluded.ended_ms = 0 OR excluded.ended_ms > ended_ms)
          AND (excluded.parent_started_ms = 0 OR excluded.parent_started_ms > ended_ms)
    )sql");
    update.bind(1, static_cast<int>(event.provider));
    update.bind(2, event.session_id);
    update.bind(3, event.kind == EventKind::session_end ? event.observed_ms : 0);
    update.bind(4, event.kind == EventKind::subagent_stop ? event.observed_ms : 0);
    const bool worker_start = !event.agent_id.empty() && reactivates(event.kind);
    update.bind(5, worker_start ? event.observed_ms : 0);
    if (worker_start) {
        update.bind(6, pending.project);
        // An unbound parameter is NULL. Store the path only once for a root cwd.
        if (event.cwd != pending.project) update.bind(7, event.cwd);
    }
    update.bind(8, event.agent_id.empty() && reactivates(event.kind) ? event.observed_ms : 0);
    update.bind(9, event.agent_id.empty() && event.kind == EventKind::turn_start ? event.observed_ms : 0);
    update.bind(10, event.agent_id.empty() && ends_turn(event.kind) ? event.observed_ms : 0);
    update.step();
    return sqlite3_changes(db) != 0;
}

// SessionStart refreshes the session's metadata without starting a turn.
// Derive its inherited status from actual turn times, independent of delivery order.
bool active_turn(sqlite3* db, const Event& event, std::int64_t at_ms) {
    Statement query(db, R"sql(
        SELECT prompt_ms FROM session_activity WHERE provider=?1 AND session_id=?2
          AND prompt_ms > max(ended_ms, turn_ended_ms)
    )sql");
    query.bind(1, static_cast<int>(event.provider));
    query.bind(2, event.session_id);
    return query.step() && at_ms - query.number(0) < stale_after_ms;
}

// A terminal can commit before the start that it belongs to. The parent row
// retains the result and its time, even while the session is ended. An older
// start or end can change visibility, but must never restart the finished turn.
void reconcile_finished_parent(sqlite3* db, const Event& event) {
    Statement reconcile(db, R"sql(
        UPDATE agents SET (status, model) = (
            SELECT CASE WHEN ended_ms > 0 AND ended_ms >= max(parent_started_ms, worker_started_ms)
                        THEN ?3 ELSE ?4 END,
                   CASE WHEN parent_started_ms = ?5 AND parent_started_ms > ended_ms AND ?6 <> ''
                        THEN ?6 ELSE agents.model END
            FROM session_activity WHERE provider=?1 AND session_id=?2
        )
        WHERE provider=?1 AND session_id=?2 AND agent_id=''
    )sql");
    reconcile.bind(1, static_cast<int>(event.provider));
    reconcile.bind(2, event.session_id);
    reconcile.bind(3, static_cast<int>(Status::ended));
    reconcile.bind(4, static_cast<int>(Status::idle));
    // A delayed prompt can supply the real model after a background stop.
    reconcile.bind(5, event.observed_ms);
    reconcile.bind(6, event.agent_id.empty() && reactivates(event.kind) ? event.model : std::string{});
    reconcile.step();
}

void apply(sqlite3* db, const PendingEvent& pending) {
    const auto& event = pending.event;
    const bool parent_event = event.agent_id.empty();
    const bool parent_start = parent_event && reactivates(event.kind);
    const bool parent_stop = parent_event && ends_turn(event.kind);
    const bool worker_start = !parent_event && reactivates(event.kind);
    const bool worker_stop = event.kind == EventKind::subagent_stop;
    // An older start can prove the session resumed even when a newer stop
    // is already on record. Preserve it before filtering stale observations.
    // A duplicate end or pre-boundary start supplies no new evidence, including
    // when an upgraded database no longer has the intervening start on record.
    if (parent_event && !record_session_event(db, pending)) return;
    if (event.kind == EventKind::session_end) {
        // Even an end older than the latest parent turn can retire workers
        // from the preceding turn. Do this before the per-agent stale check.
        Statement children(db, R"sql(
            UPDATE agents SET status = ?4, last_event = ?5, last_event_ms = ?3
            WHERE provider = ?1 AND session_id = ?2 AND agent_id <> ''
              AND last_event_ms <= ?3 AND status <> ?4
        )sql");
        children.bind(1, static_cast<int>(event.provider));
        children.bind(2, event.session_id);
        children.bind(3, event.observed_ms);
        children.bind(4, static_cast<int>(Status::ended));
        children.bind(5, static_cast<int>(event.kind));
        children.step();
    }
    const auto agent = current_agent(db, event, event.agent_id);
    // A worker can reach the queue before the prompt that spawned it. Its
    // synthetic parent is evidence of the worker's time, not the parent's.
    const bool placeholder = parent_event && agent && agent->last_event == EventKind::subagent_start &&
                             event.kind != EventKind::session_end;
    const bool older = agent && agent->changed_ms > event.observed_ms;
    if (parent_event && older && agent->last_event == EventKind::session_start) {
        const auto status = status_after(agent->last_event, active_turn(db, event, agent->changed_ms));
        if (status != agent->status) {
            Statement update(db, "UPDATE agents SET status=?3 WHERE provider=?1 AND session_id=?2 AND agent_id=''");
            update.bind(1, static_cast<int>(event.provider));
            update.bind(2, event.session_id);
            update.bind(3, static_cast<int>(status));
            update.step();
        }
        return;
    }
    if (parent_event && agent && ends_turn(agent->last_event) &&
        ((parent_start && event.observed_ms <= agent->changed_ms) ||
         (older && event.kind == EventKind::session_end))) {
        reconcile_finished_parent(db, event);
        return;
    }
    if (older && !placeholder && !worker_start) return;
    // A newer terminal advances the watermark for this exact identity
    // without reviving an ended session.
    const bool ended = agent && agent->status == Status::ended;
    if (ended && !reactivates(event.kind) && event.kind != EventKind::session_end) {
        if ((!worker_stop && !parent_stop) || event.observed_ms <= agent->changed_ms) return;
    }

    if (!parent_event || placeholder) {
        Statement boundary(db, "SELECT ended_ms FROM session_activity WHERE provider=?1 AND session_id=?2");
        boundary.bind(1, static_cast<int>(event.provider));
        boundary.bind(2, event.session_id);
        if (boundary.step() && boundary.number(0) > 0 && boundary.number(0) >= event.observed_ms) return;
    }
    if (!parent_event) {
        const auto parent = current_agent(db, event, "");
        if (worker_start || worker_stop) record_session_event(db, pending);
        // A worker can be the first event of a resumed session. A subsequent
        // stop must still be accepted, including if the parent end arrived late.
        const bool newer_placeholder = parent && parent->last_event == EventKind::subagent_start &&
                                       event.observed_ms > parent->changed_ms;
        if (worker_start && parent && parent->status == Status::ended && ends_turn(parent->last_event)) {
            reconcile_finished_parent(db, event);
        } else if ((!parent && !worker_stop) ||
                   (parent && worker_start && (parent->status == Status::ended || newer_placeholder))) {
            put_agent(db, pending, "", Status::idle, EventKind::subagent_start);
        } else if (parent && parent->status == Status::ended && !agent && !worker_stop) {
            return;
        }
    }

    Statement project(db, R"sql(
        INSERT INTO projects (root, first_seen_ms, last_seen_ms) VALUES (?1, ?2, ?2)
        ON CONFLICT(root) DO UPDATE SET
          first_seen_ms = min(first_seen_ms, excluded.first_seen_ms),
          last_seen_ms = max(last_seen_ms, excluded.last_seen_ms)
    )sql");
    project.bind(1, pending.project);
    project.bind(2, event.observed_ms);
    project.step();

    // The hook clock resolves only milliseconds. A stop wins ties for the
    // same worker ID, even if the matching start reached the inbox second.
    if (worker_start && agent && (older || (agent->changed_ms == event.observed_ms &&
                                          agent->last_event == EventKind::subagent_stop))) return;
    if (event.kind == EventKind::session_end) {
        // If the previous end arrived after the next worker started (and
        // possibly finished), replace the obsolete parent with the same idle
        // placeholder that an in-order start would have created.
        Statement resumed(db, R"sql(
            SELECT worker_started_ms, coalesce(worker_project, ''), coalesce(worker_cwd, worker_project, '')
            FROM session_activity
            WHERE provider=?1 AND session_id=?2 AND worker_started_ms > ended_ms
        )sql");
        resumed.bind(1, static_cast<int>(event.provider));
        resumed.bind(2, event.session_id);
        if (resumed.step()) {
            auto parent = pending;
            parent.event.observed_ms = resumed.number(0);
            // A timestamp-only legacy record may have no recoverable location.
            if (auto project = resumed.text(1); !project.empty()) {
                parent.project = std::move(project);
                parent.event.cwd = resumed.text(2);
            }
            parent.event.model.clear();
            put_agent(db, parent, "", Status::idle, EventKind::subagent_start);
            return;
        }
    }
    const bool still_working = event.kind == EventKind::session_start && active_turn(db, event, event.observed_ms);
    const auto status = parent_stop && ended ? Status::ended : status_after(event.kind, still_working);
    put_agent(db, pending, event.agent_id, status, event.kind);
}

}  // namespace

ProjectScope project_scope(const std::string& project) {
    const auto root = path_from_utf8(project);
    if (!root.is_absolute()) return ProjectScope::unknown;
    if (root == root.root_path()) return ProjectScope::filesystem;
    const auto& home = canonical_home();
    if (root == home) return ProjectScope::home;
    // On macOS, resolving ~/Documents/Codex can raise a folder permission
    // sheet even for a project elsewhere. Match the path first. Only check
    // Git and workspace markers inside an actual dated Codex folder.
#ifdef __APPLE__
    static const auto documents = home.empty() ? fs::path{} : home / "Documents" / "Codex";
#else
    static const auto documents = home.empty() ? fs::path{} : canonical_or_normal(home / "Documents" / "Codex");
#endif
    return is_generated_workspace(root, documents) ? ProjectScope::workspace : ProjectScope::eligible;
}

bool has_git_marker(const fs::path& directory) {
    std::error_code error;
    const auto marker = fs::symlink_status(directory / ".git", error);
    return fs::is_directory(marker) || fs::is_regular_file(marker);
}

const char* name(Provider provider) {
    switch (provider) {
        case Provider::codex: return "codex";
        case Provider::claude: return "claude";
        case Provider::hermes: return "hermes";
        case Provider::openclaw: return "openclaw";
    }
    throw std::runtime_error("Unknown provider");
}

const char* name(EventKind kind) {
    switch (kind) {
        case EventKind::session_start: return "session_start";
        case EventKind::turn_start: return "turn_start";
        case EventKind::turn_stop: return "turn_stop";
        case EventKind::session_end: return "session_end";
        case EventKind::subagent_start: return "subagent_start";
        case EventKind::subagent_stop: return "subagent_stop";
        case EventKind::turn_failed: return "turn_failed";
        case EventKind::turn_interrupted: return "turn_interrupted";
    }
    throw std::runtime_error("Unknown event kind");
}

const char* name(Status status) {
    switch (status) {
        case Status::idle: return "idle";
        case Status::working: return "working";
        case Status::ended: return "ended";
        case Status::stale: return "stale";
    }
    throw std::runtime_error("Unknown status");
}

std::int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

fs::path home_directory() {
#ifdef _WIN32
    const auto home = _wgetenv(L"USERPROFILE");
#else
    const auto home = std::getenv("HOME");
#endif
    if (home && fs::path(home).is_absolute()) return fs::path(home);
#ifdef _WIN32
    return windows_account_folder(false);
#else
    // Desktop launches may omit HOME. Use the account database on both
    // macOS and Linux, never a shell or the process working directory.
    struct passwd entry{}, *result = nullptr;
    for (std::vector<char> buffer(4096); buffer.size() <= 65536; buffer.resize(buffer.size()*2)) {
        const int error = getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &result);
        if (error == ERANGE) continue;
        if (!error && result && entry.pw_dir && entry.pw_dir[0] == '/') return entry.pw_dir;
        break;
    }
    return {};
#endif
}

fs::path default_state_path() {
#ifdef _WIN32
    const auto local = _wgetenv(L"LOCALAPPDATA");
    const auto root = local && fs::path(local).is_absolute() ? fs::path(local) : windows_account_folder(true);
    if (root.empty()) throw std::runtime_error("Set LOCALAPPDATA or --state-dir");
    return root / "Agent World";
#else
#ifndef __APPLE__
    const auto state = std::getenv("XDG_STATE_HOME");
    if (state && fs::path(state).is_absolute()) return fs::path(state) / "agent-world";
#endif
    const auto home = home_directory();
    if (home.empty()) throw std::runtime_error("Set HOME or --state-dir");
#ifdef __APPLE__
    return home / "Library" / "Application Support" / "Agent World";
#else
    return home / ".local" / "state" / "agent-world";
#endif
#endif
}

struct World::Storage {
    static constexpr unsigned hook_wait_ms = 250;

    static int wait_for_writer(void* data, int attempts) noexcept {
        using namespace std::chrono;
        auto& storage = *static_cast<Storage*>(data);
        const auto now = steady_clock::now();
        if (now >= storage.busy_until || !storage.wait_left_ms) return 0;
        // SQLite's increasing backoff can miss the short gaps between a burst
        // of writers. Charge the requested sleep, not time descheduled by
        // the host. The separate wall deadline still bounds the entire hook.
        const auto delay = std::min(storage.wait_left_ms, 1u + attempts % 3);
        storage.wait_left_ms -= delay;
        std::this_thread::sleep_until(std::min(storage.busy_until, now + milliseconds(delay)));
        // Always try the lock after sleeping, even on a delayed wakeup.
        return 1;
    }

    Storage(const fs::path& path, Open mode, std::chrono::steady_clock::time_point hook_started) {
        const auto file = database_path(path, mode);
        if (mode == Open::hook) {
            using namespace std::chrono;
#ifdef _WIN32
            // Serialize short-lived hook processes from open through close. A
            // SQLite busy handler alone cannot coordinate WAL file teardown.
            // Share the original 450 ms input + 400 ms admission allowance.
            // A ready pipe leaves more time for a burst of concurrent writers.
            const auto deadline = hook_started + milliseconds(850);
            hook_gate.reset(windows_acquire_hook(file, deadline));
            busy_until = std::min(deadline, steady_clock::now() + milliseconds(hook_wait_ms));
#else
            // A fast input read leaves room for delayed wakeups without
            // extending the original 150 ms input + 250 ms write allowance.
            busy_until = hook_started + milliseconds(150 + hook_wait_ms);
#endif
        }
        const int result = sqlite3_open_v2(path_utf8(file).c_str(), &db, SQLITE_OPEN_READWRITE, nullptr);
        try {
            check(db, result);
            if (mode == Open::hook) {
                check(db, sqlite3_busy_handler(db, wait_for_writer, this));
#ifdef _WIN32
                // Avoid deleting and recreating the WAL between adjacent hooks.
                // Automatic checkpoints and normal consumer cleanup stay enabled.
                int disabled = 0;
                check(db, sqlite3_db_config(db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, &disabled));
#endif
            } else {
                check(db, sqlite3_busy_timeout(db, consumer_wait_ms));
            }
            execute(db, "PRAGMA foreign_keys = ON; PRAGMA trusted_schema = OFF");
            int version = read_version();
            if (version == 0 && mode == Open::initialize) {
                initialize();
                version = read_version();
            }
            if (version != schema_version) throw std::runtime_error("Unsupported world schema");
            if (mode == Open::initialize) {
                add_model_columns();
                add_activity_schema();
                add_hook_receipts();
            }
        } catch (...) {
            sqlite3_close(db);
            throw;
        }
    }

    ~Storage() { sqlite3_close(db); }

    int read_version() const {
        Statement version(db, "PRAGMA user_version");
        version.step();
        return static_cast<int>(version.number(0));
    }

    bool has_column(const char* sql, const char* name) const {
        Statement columns(db, sql);
        while (columns.step()) {
            if (columns.text(1) == name) return true;
        }
        return false;
    }

    void add_model_columns() {
        if (has_column("PRAGMA table_info(inbox)", "model") &&
            has_column("PRAGMA table_info(agents)", "model")) return;

        // Add optional fields without making the existing installed hooks incompatible.
        Transaction transaction(db, "BEGIN IMMEDIATE");
        if (!has_column("PRAGMA table_info(inbox)", "model")) {
            execute(db, "ALTER TABLE inbox ADD COLUMN model TEXT NOT NULL DEFAULT ''");
        }
        if (!has_column("PRAGMA table_info(agents)", "model")) {
            execute(db, "ALTER TABLE agents ADD COLUMN model TEXT NOT NULL DEFAULT ''");
        }
        transaction.commit();
    }

    void add_hook_receipts() {
        // Older consumers already drained events into agents. Preserve their
        // original timestamps, including short-lived sessions, once on upgrade.
        constexpr auto columns = "PRAGMA table_info(hook_receipts)";
        if (has_column(columns, "project_key")) return;
        Transaction transaction(db, "BEGIN IMMEDIATE");
        if (!has_column(columns, "observed_ms")) {
            execute(db, R"sql(
                CREATE TABLE hook_receipts(provider INTEGER PRIMARY KEY, observed_ms INTEGER NOT NULL);
                INSERT INTO hook_receipts(provider, observed_ms)
                    SELECT provider, max(last_event_ms) FROM agents
                    WHERE session_id NOT GLOB 'demo-*' GROUP BY provider;
            )sql");
        }
        if (!has_column(columns, "project_key")) {
            // Never attribute old receipts by guessing from session history.
            // Older consumers only update observed_ms, invalidating the pair.
            execute(db, "ALTER TABLE hook_receipts ADD COLUMN project_key TEXT;"
                        "ALTER TABLE hook_receipts ADD COLUMN target_ms INTEGER;");
        }
        transaction.commit();
    }

    void add_activity_schema() {
        // Keep v1 inbox writers compatible. Migrate once in the consumer, with
        // the second check serialized against another window starting up.
        constexpr auto activity = "PRAGMA table_info(session_activity)";
        if (has_column(activity, "turn_ended_ms")) return;
        Transaction transaction(db, "BEGIN IMMEDIATE");
        if (!has_column(activity, "ended_ms")) {
            execute(db, R"sql(
                ALTER TABLE agents ADD COLUMN stop_revision INTEGER NOT NULL DEFAULT 0;
                CREATE INDEX agent_activity ON agents(status, last_event_ms);
                CREATE INDEX agent_stops ON agents(stop_revision) WHERE stop_revision > 0;
                CREATE TABLE session_activity (
                    provider INTEGER NOT NULL,
                    session_id TEXT NOT NULL,
                    ended_ms INTEGER NOT NULL DEFAULT 0,
                    returned_ms INTEGER NOT NULL DEFAULT 0,
                    PRIMARY KEY(provider, session_id)
                ) WITHOUT ROWID;
            )sql");
            Statement backfill(db, R"sql(
                INSERT INTO session_activity(provider, session_id, ended_ms, returned_ms)
                SELECT provider, session_id,
                    max(CASE WHEN last_event=?1 THEN last_event_ms ELSE 0 END),
                    max(CASE WHEN last_event=?2 THEN last_event_ms ELSE 0 END)
                FROM agents WHERE last_event IN (?1, ?2)
                GROUP BY provider, session_id
            )sql");
            backfill.bind(1, static_cast<int>(EventKind::session_end));
            backfill.bind(2, static_cast<int>(EventKind::subagent_stop));
            backfill.step();
        }
        if (!has_column(activity, "worker_started_ms")) {
            execute(db, "ALTER TABLE session_activity ADD COLUMN worker_started_ms INTEGER NOT NULL DEFAULT 0");
        }
        if (!has_column(activity, "worker_project")) {
            execute(db, R"sql(
                ALTER TABLE session_activity ADD COLUMN worker_project TEXT;
                ALTER TABLE session_activity ADD COLUMN worker_cwd TEXT;
            )sql");
            // Backfill from known worker starts, never from stops alone.
            // Keep existing session ends and handoff times intact.
            Statement starts(db, R"sql(
                INSERT INTO session_activity(provider, session_id, worker_started_ms, worker_project, worker_cwd)
                SELECT provider, session_id, last_event_ms, project, nullif(cwd, project)
                FROM agents INDEXED BY agent_activity
                WHERE status=?1 AND agent_id<>'' AND last_event IN (?2, ?3)
                ON CONFLICT(provider, session_id) DO UPDATE SET
                    worker_started_ms=excluded.worker_started_ms,
                    worker_project=excluded.worker_project,
                    worker_cwd=excluded.worker_cwd
                WHERE excluded.worker_started_ms >= worker_started_ms AND excluded.worker_started_ms > ended_ms
            )sql");
            starts.bind(1, static_cast<int>(Status::working));
            starts.bind(2, static_cast<int>(EventKind::subagent_start));
            starts.bind(3, static_cast<int>(EventKind::turn_start));
            starts.step();
        }
        if (!has_column(activity, "parent_started_ms")) {
            execute(db, "ALTER TABLE session_activity ADD COLUMN parent_started_ms INTEGER NOT NULL DEFAULT 0");
        }
        if (!has_column(activity, "turn_ended_ms")) {
            execute(db, R"sql(
                ALTER TABLE session_activity ADD COLUMN prompt_ms INTEGER NOT NULL DEFAULT 0;
                ALTER TABLE session_activity ADD COLUMN turn_ended_ms INTEGER NOT NULL DEFAULT 0;
            )sql");
            // A legacy terminal has no recoverable start time. Only import
            // actual parent starts, never the time of a stop or a placeholder.
            Statement starts(db, R"sql(
                INSERT INTO session_activity(provider, session_id, parent_started_ms, prompt_ms, turn_ended_ms)
                SELECT provider, session_id,
                    CASE WHEN last_event IN (?3, ?4) THEN last_event_ms ELSE 0 END,
                    CASE WHEN last_event=?4 THEN last_event_ms ELSE 0 END,
                    CASE WHEN last_event IN (?5, ?6, ?7) THEN last_event_ms ELSE 0 END
                FROM agents INDEXED BY agent_activity
                WHERE status IN (?1, ?2) AND agent_id='' AND last_event IN (?3, ?4, ?5, ?6, ?7)
                ON CONFLICT(provider, session_id) DO UPDATE SET
                    parent_started_ms=max(parent_started_ms, excluded.parent_started_ms),
                    prompt_ms=excluded.prompt_ms, turn_ended_ms=excluded.turn_ended_ms
            )sql");
            starts.bind(1, static_cast<int>(Status::idle));
            starts.bind(2, static_cast<int>(Status::working));
            starts.bind(3, static_cast<int>(EventKind::session_start));
            starts.bind(4, static_cast<int>(EventKind::turn_start));
            starts.bind(5, static_cast<int>(EventKind::turn_stop));
            starts.bind(6, static_cast<int>(EventKind::turn_failed));
            starts.bind(7, static_cast<int>(EventKind::turn_interrupted));
            starts.step();
        }
        transaction.commit();
    }

    void initialize() {
        // Concurrent first opens can both hold rollback-journal read locks.
        // SQLite returns BUSY immediately on a deadlock-prone lock upgrade,
        // bypassing its busy handler. Finalize each attempt before retrying.
        using namespace std::chrono;
        const auto deadline = steady_clock::now() + milliseconds(consumer_wait_ms);
        for (;;) {
            const int result = sqlite3_exec(db, "PRAGMA journal_mode = WAL", nullptr, nullptr, nullptr);
            if (result != SQLITE_BUSY || steady_clock::now() >= deadline) {
                check(db, result);
                break;
            }
            std::this_thread::sleep_until(std::min(deadline, steady_clock::now() + milliseconds(5)));
            const auto remaining = ceil<milliseconds>(deadline - steady_clock::now()).count();
            if (remaining <= 0) check(db, result);
            check(db, sqlite3_busy_timeout(db, static_cast<int>(remaining)));
        }
        check(db, sqlite3_busy_timeout(db, consumer_wait_ms));
        {
            Statement journal(db, "PRAGMA journal_mode");
            if (!journal.step() || journal.text(0) != "wal") {
                throw std::runtime_error("Could not enable SQLite WAL");
            }
        }
        Transaction transaction(db, "BEGIN IMMEDIATE");
        if (read_version() == 0) {
            execute(db, R"sql(
                CREATE TABLE inbox (
                    seq INTEGER PRIMARY KEY AUTOINCREMENT,
                    provider INTEGER NOT NULL,
                    kind INTEGER NOT NULL,
                    session_id TEXT NOT NULL,
                    agent_id TEXT NOT NULL,
                    cwd TEXT NOT NULL,
                    observed_ms INTEGER NOT NULL,
                    model TEXT NOT NULL DEFAULT ''
                );
                CREATE TABLE projects (
                    root TEXT PRIMARY KEY,
                    first_seen_ms INTEGER NOT NULL,
                    last_seen_ms INTEGER NOT NULL
                ) WITHOUT ROWID;
                CREATE TABLE agents (
                    provider INTEGER NOT NULL,
                    session_id TEXT NOT NULL,
                    agent_id TEXT NOT NULL,
                    project TEXT NOT NULL REFERENCES projects(root) DEFERRABLE INITIALLY DEFERRED,
                    cwd TEXT NOT NULL,
                    status INTEGER NOT NULL,
                    last_event INTEGER NOT NULL,
                    last_event_ms INTEGER NOT NULL,
                    model TEXT NOT NULL DEFAULT '',
                    PRIMARY KEY (provider, session_id, agent_id)
                ) WITHOUT ROWID;
                CREATE TABLE world (revision INTEGER NOT NULL);
                INSERT INTO world VALUES (0);
                PRAGMA user_version = 1;
            )sql");
        }
        transaction.commit();
    }

#ifdef _WIN32
    // Released after sqlite3_close(), including when opening the database fails.
    std::unique_ptr<void, decltype(&windows_release_hook)> hook_gate{nullptr, windows_release_hook};
#endif
    std::chrono::steady_clock::time_point busy_until{};
    unsigned wait_left_ms = hook_wait_ms;
    sqlite3* db = nullptr;
};

World::World(const fs::path& directory, Open mode, std::chrono::steady_clock::time_point hook_started)
    : storage_(std::make_unique<Storage>(directory, mode, hook_started)) {}
World::~World() = default;

bool World::enqueue(const Event& event) {
    auto* db = storage_->db;
    Statement insert(db, R"sql(
        INSERT INTO inbox (provider, kind, session_id, agent_id, cwd, observed_ms, model)
        SELECT ?1, ?2, ?3, ?4, ?5, ?6, ?7
        WHERE NOT EXISTS (SELECT 1 FROM inbox LIMIT 1 OFFSET ?8)
    )sql");
    insert.bind(1, static_cast<int>(event.provider));
    insert.bind(2, static_cast<int>(event.kind));
    insert.bind(3, event.session_id);
    insert.bind(4, event.agent_id);
    insert.bind(5, event.cwd);
    insert.bind(6, event.observed_ms);
    insert.bind(7, event.model);
    insert.bind(8, queue_capacity - 1);
    insert.step();
    return sqlite3_changes(db) == 1;
}

std::size_t World::drain() {
    auto* db = storage_->db;
    // Resolve paths before acquiring a write lock. A competing consumer can finish
    // these rows first, so recheck each sequence inside the transaction.
    std::vector<PendingEvent> events;
    {
        Statement read(db, R"sql(
            SELECT seq, provider, kind, session_id, agent_id, cwd, observed_ms, model
            FROM inbox ORDER BY seq LIMIT ?1
        )sql");
        read.bind(1, batch_size);
        while (read.step()) {
            events.push_back({read.number(0),
                              {static_cast<Provider>(read.number(1)),
                               static_cast<EventKind>(read.number(2)), read.text(3), read.text(4),
                               read.text(5), read.number(6), read.text(7)}, {}});
        }
    }
    if (events.empty()) return 0;
    for (auto& item : events) item.project = path_utf8(project_root(item.event.cwd));

    Transaction transaction(db, "BEGIN IMMEDIATE");
    std::size_t drained = 0;
    std::array<const PendingEvent*, provider_count> latest{};
    for (const auto& item : events) {
        Statement remove(db, "DELETE FROM inbox WHERE seq = ?1");
        remove.bind(1, item.sequence);
        remove.step();
        if (sqlite3_changes(db) == 0) continue;
        apply(db, item);
        const auto index = static_cast<std::size_t>(item.event.provider);
        if (index < latest.size() && item.event.session_id.compare(0, 5, "demo-") != 0 &&
            item.event.observed_ms > 0 && (!latest[index] || item.event.observed_ms >= latest[index]->event.observed_ms))
            latest[index] = &item;
        ++drained;
    }
    // Sessions can start and end between viewer frames, or another consumer
    // may win the drain. Record proof of delivery inside the same transaction.
    for (std::size_t i = 0; i < latest.size(); ++i) {
        if (!latest[i]) continue;
        Statement receipt(db, R"sql(
            INSERT INTO hook_receipts(provider, observed_ms, project_key, target_ms) VALUES(?1,?2,?3,?2)
            ON CONFLICT(provider) DO UPDATE SET observed_ms=excluded.observed_ms,
                project_key=excluded.project_key, target_ms=excluded.target_ms
            WHERE excluded.observed_ms >= hook_receipts.observed_ms
        )sql");
        receipt.bind(1, static_cast<int>(i));
        receipt.bind(2, latest[i]->event.observed_ms);
        receipt.bind(3, std::to_string(island_key(latest[i]->project)));
        receipt.step();
    }
    if (drained != 0) execute(db, "UPDATE world SET revision = revision + 1");
    transaction.commit();
    return drained;
}

std::int64_t World::revision() const {
    Statement query(storage_->db, "SELECT revision FROM world");
    query.step();
    return query.number(0);
}

Snapshot World::snapshot(std::int64_t at_ms) const {
    return read_snapshot(at_ms, std::nullopt);
}

Snapshot World::viewer_snapshot(std::int64_t since_revision, std::int64_t at_ms) const {
    return read_snapshot(at_ms, since_revision);
}

Snapshot World::read_snapshot(std::int64_t at_ms, std::optional<std::int64_t> since_revision) const {
    auto* db = storage_->db;
    Transaction transaction(db, "BEGIN");
    Snapshot snapshot{revision(), {}, {}};
    std::array<std::string, provider_count> target_keys;
    if (since_revision) {
        Statement receipt(db, "SELECT provider, observed_ms, CASE WHEN observed_ms = target_ms "
                              "THEN project_key ELSE '' END FROM hook_receipts");
        while (receipt.step()) {
            const auto index = static_cast<std::size_t>(receipt.number(0));
            if (index >= snapshot.hook_activity_ms.size()) continue;
            snapshot.hook_activity_ms[index] = receipt.number(1);
            target_keys[index] = receipt.text(2);
        }
    }

    const bool has_targets = std::any_of(target_keys.begin(), target_keys.end(),
        [](const auto& key) { return !key.empty(); });
    Statement projects(db, "SELECT root, first_seen_ms, last_seen_ms FROM projects ORDER BY root");
    while (projects.step()) {
        snapshot.projects.push_back({projects.text(0), projects.number(1), projects.number(2)});
        if (has_targets) {
            const auto& root = snapshot.projects.back().root;
            const auto key = std::to_string(island_key(root));
            for (std::size_t i=0; i<target_keys.size(); ++i) {
                if (key != target_keys[i]) continue;
                auto& target = snapshot.hook_targets[i];
                if (target.root.empty()) target = {root, project_scope(root)};
                else target.scope = ProjectScope::unknown; // ambiguous key
            }
        }
    }

    // A plain ORDER BY can make SQLite scan all historical sessions in
    // primary-key order. Restrict both branches to their activity indexes.
    Statement agents(db, since_revision ? R"sql(
        SELECT a.provider, a.session_id, a.agent_id, a.project, a.cwd, a.status, a.last_event,
               a.last_event_ms, a.model, coalesce(s.returned_ms, 0)
        FROM agents a INDEXED BY agent_activity LEFT JOIN session_activity s
          ON a.agent_id='' AND s.provider=a.provider AND s.session_id=a.session_id
        WHERE a.status IN (?1, ?2) AND a.last_event_ms > ?3
        UNION ALL
        SELECT provider, session_id, agent_id, project, cwd, status, last_event, last_event_ms, model, 0
        FROM agents INDEXED BY agent_stops WHERE stop_revision > 0 AND stop_revision > ?4
        ORDER BY 1, 2, 3
    )sql" : R"sql(
        SELECT provider, session_id, agent_id, project, cwd, status, last_event, last_event_ms, model, 0
        FROM agents ORDER BY provider, session_id, agent_id
    )sql");
    if (since_revision) {
        agents.bind(1, static_cast<int>(Status::idle));
        agents.bind(2, static_cast<int>(Status::working));
        agents.bind(3, at_ms - stale_after_ms);
        agents.bind(4, *since_revision < 0 ? snapshot.revision : *since_revision);
    }
    while (agents.step()) {
        auto status = static_cast<Status>(agents.number(5));
        const auto timestamp = agents.number(7);
        if ((status == Status::working || status == Status::idle) && timestamp <= at_ms - stale_after_ms) {
            status = Status::stale;
        }
        snapshot.agents.push_back({static_cast<Provider>(agents.number(0)), agents.text(1),
            agents.text(2), agents.text(3), agents.text(4), status,
            static_cast<EventKind>(agents.number(6)), timestamp, agents.text(8)});
        snapshot.agents.back().last_child_stop_ms = agents.number(9);
    }
    transaction.commit();
    return snapshot;
}

}  // namespace agent_world
