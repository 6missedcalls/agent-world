#include "character_data.hpp"
#include "roster_store.hpp"
#include "path_utf8.hpp"
#include "delegation.hpp"
#include "character_provider.hpp"
#include "project_links.hpp"
#include "references/references.hpp"

#include <random>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace agent_world {
namespace fs = std::filesystem;
namespace {
using roster::tell;
using roster::new_id;

constexpr auto stale_placement = "Character moved. Reopen the project and confirm before trying again.";
constexpr auto stale_recipient = "Recipient changed. Review Report to before sending.";

std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \r\n\t");
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(" \r\n\t") - first + 1);
}

std::string limit(std::string text, std::size_t bytes) {
    if (text.size() <= bytes) return text;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xc0) == 0x80) --bytes;
    text.resize(bytes);
    return text;
}

}  // namespace

void roster::tell(Character& character, std::string from, std::string text, bool reply) {
    character.messages.append({std::move(from), limit(std::move(text), 32000), reply});
    if (reply && !character.messages.back().text.empty()) ++character.completed_replies;
    ++character.transcript_revision;
}

namespace {

Character* find_character(CharacterState& state, const std::string& id) {
    const auto it = std::find_if(state.characters.begin(), state.characters.end(),
                                 [&](const auto& character) { return character.id == id; });
    return it == state.characters.end() ? nullptr : &*it;
}

bool has_project(const std::vector<Project>& projects, const std::string& root) {
    return std::any_of(projects.begin(), projects.end(), [&](const auto& project) { return project.root == root; });
}

fs::path project_directory(const fs::path& path) {
    if (!path.is_absolute()) return {};
    std::error_code error;
    const auto root = fs::canonical(path, error);
    if (error || !fs::is_directory(root, error) || root == root.root_path()) return {};
    const auto home = home_directory();
    if (!home.empty() && fs::equivalent(root, home, error)) return {};
    return root;
}

constexpr auto linked_codex = "@codex";

}  // namespace

std::string roster::new_id() {
    std::random_device random;
    std::uniform_int_distribution<int> nibble(0, 15);
    std::string id = "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx";
    for (auto& c : id) {
        if (c == 'x' || c == 'y') {
            const int value = nibble(random);
            c = "0123456789abcdef"[c == 'y' ? (value & 3) | 8 : value];
        }
    }
    return id;
}

namespace {

enum class Phase { direct, followup, native_team, native_followup, plan, child, summary, report, external_report };

struct Job {
    std::string character;
    std::string prompt;
    Phase phase = Phase::direct;
    std::string recipient;
    std::vector<std::pair<std::string, std::string>> roster;
    std::size_t batch = 0;
};

struct Batch {
    std::string orchestrator;
    std::string recipient;
    std::size_t remaining;
    std::size_t report_bytes;
    std::string results;
};

std::string instructions_for_plan(const Job& job) {
    std::string instruction = "Plan the work for the assigned project team. Do not perform the requested work "
        "in this planning turn. Return a JSON object with a tasks array. Each entry must have a character "
        "field with an exact roster ID and a prompt string. Give at most one task to each character.\n\nGoal: ";
    instruction += job.prompt + "\n\nRoster:\n";
    for (const auto& [id, name] : job.roster) instruction += id + "  " + name + "\n";
    return instruction;
}

std::string team_instructions(Provider provider) {
    const std::string method = provider == Provider::codex
        ? "Use Codex's native subagents with their default roles and model settings."
        : "Use Claude Code's built-in Agent tool and run independent assignments in the background so you can receive messages while they work.";
    return method + " Delegate independent parts of this project task. Start additional subagents as needed. "
        "Collect the results and give "
        "one combined reply. Avoid overlapping edits. If subagents are unavailable or the task cannot be "
        "split safely, say so and handle it yourself.";
}

bool slash_command(const std::string& prompt) {
    if (prompt.empty() || prompt.front() != '/') return false;
    const auto head = prompt.substr(0,prompt.find_first_of(" \r\n\t"));
    const auto spans = references::scan(head);
    return spans.size() == 1 && spans.front().kind == references::Kind::skill &&
           spans.front().begin == 0 && spans.front().end == head.size();
}

// Add delegation instructions at the provider boundary, preserving the
// original text in history and on replay of a queued message.
CharacterInput provider_input(const Job& job, Provider provider) {
    if (job.phase == Phase::native_team || job.phase == Phase::native_followup) {
        if (provider == Provider::claude && slash_command(job.prompt))
            return {job.prompt, false, true, team_instructions(provider)};
        return {instructions_for_provider(job.prompt,provider), false, true};
    }
    if (job.phase == Phase::plan) return {instructions_for_plan(job)};
    // A generated worker assignment is never a user-invoked slash command.
    if (job.phase == Phase::child && provider == Provider::claude && !job.prompt.empty() && job.prompt.front() == '/')
        return {"Assigned task from the team lead:\n\n" + job.prompt};
    return {job.prompt, job.phase == Phase::report, job.phase == Phase::direct || job.phase == Phase::followup};
}

std::vector<std::pair<std::string, std::string>> parse_plan(const std::string& answer, const Job& job) {
    const auto start = answer.find('{');
    const auto end = answer.find_last_of('}');
    if (start == answer.npos || end == answer.npos || end < start) return {};
    auto tasks = roster::decode_tasks(answer.substr(start, end-start+1));
    if (tasks.empty() || tasks.size() > job.roster.size()) return {};
    std::unordered_set<std::string> used;
    for (auto& task : tasks) {
        const auto& id = task.first;
        auto& prompt = task.second;
        prompt = trim(std::move(prompt));
        const bool allowed = std::any_of(job.roster.begin(), job.roster.end(),
                                        [&](const auto& member) { return member.first == id; });
        if (prompt.empty() || prompt.size() > 24000 || !allowed || !used.emplace(id).second) return {};
    }
    return tasks;
}

}  // namespace

std::string instructions_for_provider(const std::string& prompt, Provider provider) {
    const auto instructions = team_instructions(provider);
    // Legacy macOS runners only accept a single text string.
    if (provider == Provider::claude && slash_command(prompt)) return prompt + "\n\n" + instructions;
    return instructions + "\n\n" + prompt;
}

const Character* find_character(const CharacterState& state, const std::string& id) {
    const auto it = std::find_if(state.characters.begin(), state.characters.end(),
                                 [&](const auto& character) { return character.id == id; });
    return it == state.characters.end() ? nullptr : &*it;
}

const CharacterMessage* latest_character_reply(const Character& character) {
    const auto it = std::find_if(character.messages.rbegin(), character.messages.rend(),
                                 [](const auto& message) { return message.reply; });
    return it == character.messages.rend() ? nullptr : &*it;
}

void add_characters_to_world(Snapshot& world, const CharacterState& state) {
    // Index the raw sessions once. A linked avatar takes the place of one
    // hook, without moving the remaining vector for every managed character.
    const auto raw_count = world.agents.size();
    std::unordered_map<Provider, std::unordered_map<std::string, std::size_t>> hooks;
    std::vector<bool> replaced(raw_count);
    world.agents.reserve(raw_count + state.characters.size());
    for (std::size_t i = 0; i < raw_count; ++i) {
        auto& agent = world.agents[i];
        if (!agent.character_id.empty()) continue;
        if (agent.agent_id.empty()) hooks[agent.provider].emplace(agent.session_id, i);
        agent.appearance = generated_look(agent.session_id, agent.agent_id);
    }
    std::unordered_set<std::string> roots;
    for (const auto& project : world.projects) roots.insert(project.root);
    for (const auto& project : state.projects) {
        if (roots.insert(project.root).second) world.projects.push_back(project);
    }
    for (const auto& c : state.characters) {
        if (c.project.empty()) continue;
        Agent avatar{c.provider, "character-" + c.id, "", c.project, c.project,
            c.running ? Status::working : Status::idle,
            c.running ? EventKind::turn_start : c.latest,
            c.turn_ms ? c.turn_ms : c.created_ms, c.reported_model.empty() ? c.model : c.reported_model,
            c.id, c.name, c.orchestrator, c.appearance, c.activity, c.session,
            c.completed_replies};
        if (c.queued && !c.running && c.activity == Activity::ordinary) avatar.activity = Activity::queued;
        if (!c.session.empty()) {
            const auto& candidates = hooks[c.provider];
            const auto match = candidates.find(c.session);
            if (match != candidates.end() && !replaced[match->second]) {
                replaced[match->second] = true;
                const auto* hook = &world.agents[match->second];
                avatar.last_child_stop_ms = hook->last_child_stop_ms;
                if (!hook->model.empty() && (c.reported_model.empty() || hook->last_event_ms > c.turn_ms))
                    avatar.model = hook->model;
                // A linked session can start work before the roster sees it. Keep
                // the runner's detailed activity and never revive an older turn.
                if (!c.running && hook->status == Status::working && hook->last_event_ms > c.turn_ms) {
                    avatar.status = hook->status;
                    avatar.last_event = hook->last_event;
                    avatar.last_event_ms = hook->last_event_ms;
                    avatar.activity = hook->activity;
                } else if (!c.running && !c.queued && hook->status == Status::idle &&
                           hook->last_event_ms > avatar.last_event_ms) {
                    avatar.last_event = hook->last_event;
                    avatar.last_event_ms = hook->last_event_ms;
                }
            }
        }
        if (avatar.status == Status::idle && !c.queued)
            avatar.last_event_ms = std::max(avatar.last_event_ms,c.placed_ms);
        if (roots.insert(c.project).second) world.projects.push_back({c.project, c.created_ms, c.created_ms});
        world.agents.push_back(std::move(avatar));
    }
    std::size_t keep = 0;
    for (std::size_t i = 0; i < world.agents.size(); ++i) {
        if (i < raw_count && replaced[i]) continue;
        if (i != keep) world.agents[keep] = std::move(world.agents[i]);
        ++keep;
    }
    world.agents.resize(keep);
    // Hooks identify children by (provider, parent session, child ID). Match
    // after replacing managed sessions so the flag belongs to the right avatar.
    std::unordered_map<Provider, std::unordered_map<std::string, Agent*>> parents;
    for (auto& parent : world.agents) {
        if (!parent.agent_id.empty() || parent.status==Status::ended || parent.status==Status::stale) continue;
        if (parent.status==Status::idle)
            parent.last_event_ms=std::max(parent.last_event_ms,parent.last_child_stop_ms);
        const auto& session=parent.character_id.empty()?parent.session_id:parent.provider_session;
        if (!session.empty()) parents[parent.provider].emplace(session,&parent);
    }
    for (auto& child : world.agents) {
        if (child.agent_id.empty() || (child.status!=Status::working &&
            child.last_event!=EventKind::subagent_stop)) continue;
        const auto& candidates=parents[child.provider];
        const auto it=candidates.find(child.session_id);
        if (it==candidates.end()) continue;
        auto& parent=*it->second;
        // A native worker may run in its own worktree.
        child.project=parent.project;
        if (child.status!=Status::working) {
            // A parent waiting on a long task only becomes idle when its
            // last child returns. Keep the parent visible for the handoff.
            if (parent.status==Status::idle)
                parent.last_event_ms=std::max(parent.last_event_ms,child.last_event_ms);
            continue;
        }
        ++parent.native_children;
        parent.orchestrator=true;
        if (parent.status==Status::idle) parent.activity=Activity::waiting;
    }
}

struct Characters::Storage {
    explicit Storage(const fs::path& directory)
        : store(directory), links(load_codex_project_links(directory / "codex-project-links.tsv")) {
        const bool observing = !store.try_acquire();
        state = store.read();
        if (observing) state.storage_error = observer_notice;
        publish(false);
        worker = std::thread([this, observing] {
            if (observing) wait_for_writer();
            if (stopping.load()) return;
            work();
        });
    }

    static constexpr auto observer_notice = "Read only while the other window is open.";
    static constexpr auto save_error = "Could not save the character roster.";
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds first_retry{250}, max_retry{5000};

    // During an upgrade, keep showing saved replies while the previous viewer
    // finishes its jobs. Re-read the final state under the exclusive lock.
    void wait_for_writer() {
        fs::file_time_type previous{};
        bool owns_lock = false;
        while (!stopping.load()) {
            try {
                owns_lock = store.try_acquire();
            } catch (const std::exception&) {
                return;  // Keep the observer read-only on lock failure.
            }
            std::error_code ec;
            const auto modified = store.modified(ec);
            if (owns_lock || (!ec && modified != previous)) {
                try {
                    auto current = store.read();
                    if (!owns_lock) current.storage_error = observer_notice;
                    std::lock_guard<std::mutex> guard(mutex);
                    state = std::move(current);
                    publish(false);
                    previous = modified;
                    if (owns_lock) return;
                } catch (const std::exception&) {
                    // Keep the last readable snapshot and never overwrite unreadable data.
                }
            }
            std::unique_lock<std::mutex> guard(mutex);
            wake.wait_for(guard, std::chrono::milliseconds(750), [this] { return stopping.load(); });
        }
    }

    ~Storage() {
        {
            std::lock_guard<std::mutex> guard(mutex);
            stopping.store(true);
        }
        wake.notify_all();
        if (worker.joinable()) worker.join();
        for (auto& helper : helpers) helper.join();
        // Portable desktops own the roster in the window process. Give a
        // transient lock one last chance to clear without hanging shutdown.
        if (state.save_pending && !store.save(state)) {
            std::this_thread::sleep_for(first_retry);
            if (!store.save(state))
                std::fputs("Agent World closed with unsaved character results.\n", stderr);
        }
    }

    void saved() {
        if (state.save_pending) wake.notify_all();
        state.save_pending = false;
        state.storage_error.clear();
    }

    // Provider work has already happened. Retry only its latest roster state,
    // never the provider command. The dispatcher owns a single retry deadline.
    bool save_result() {
        if (store.save(state)) {
            saved();
            return true;
        }
        retry_delay = state.save_pending ? std::min(max_retry, retry_delay * 2) : first_retry;
        retry_at = Clock::now() + retry_delay;
        state.save_pending = true;
        state.storage_error = "Could not save the character roster. Retrying automatically.";
        wake.notify_one();
        return false;
    }

    void publish(bool durable, bool progress_only = false) {
        if (!progress_only) state.content_version = new_id();
        if (durable) save_result();
        std::atomic_store(&shared, std::make_shared<const CharacterState>(state));
    }

    // The caller holds mutex. The last immutable snapshot is our rollback
    // point while staging a user edit. A worker's already-executed results,
    // in contrast, must remain visible in publish() even on a failed save.
    std::string commit_edit(std::optional<Job> pending = std::nullopt) {
        const auto before = std::atomic_load(&shared);
        if (!store.save(state)) {
            state = *before;
            return save_error;
        }
        const bool reschedule = pending || state.worker_limit != before->worker_limit;
        if (pending) {
            if (pending->phase == Phase::external_report) queue.push_front(std::move(*pending));
            else queue.push_back(std::move(*pending));
        }
        saved();
        publish(false);
        if (reschedule) wake.notify_all();
        return {};
    }

    std::string linked(const std::string& project) const {
        std::string result;
        for (const auto& [thread, link] : links) {
            if (link.project_root != project) continue;
            if (!result.empty()) return {};
            result = thread;
        }
        return result;
    }

    void exchange(const std::string& from, const std::string& to, bool report) {
        // A pair of workers can finish between two viewer updates.
        if (state.exchanges.size() == 32) state.exchanges.erase(state.exchanges.begin());
        state.exchanges.push_back({new_id(), from, to, report});
    }

    static void mark_queued(Character& character, const Job& job, const std::string& author) {
        character.queued = true;
        if (!character.running) {
            character.progress = "Queued for a provider turn";
            character.activity = Activity::queued;
        }
        tell(character, author, job.prompt);
    }

    void enqueue(Job job, const std::string& author) {
        auto* character = find_character(state, job.character);
        if (!character) return;
        mark_queued(*character, job, author);
        queue.push_back(std::move(job));
    }

    bool has_pending(const std::string& id) const {
        return std::any_of(queue.begin(), queue.end(), [&](const auto& job) { return job.character == id; }) ||
               std::any_of(batches.begin(), batches.end(), [&](const auto& entry) {
                   return entry.second.orchestrator == id;
               });
    }

    bool finish_plan(Character& leader, const Job& job, const CharacterResult& result) {
        const auto assignments = parse_plan(result.answer, job);
        if (!result.error.empty() || assignments.empty()) {
            tell(leader, "Agent World", result.error.empty()
                ? "The orchestrator did not return a valid assignment plan." : result.error);
            return false;
        }
        for (const auto& [id, prompt] : assignments) {
            const auto* member = find_character(state, id);
            if (!member || member->project != leader.project || member->reports_to != leader.id) {
                tell(leader, "Agent World", "The roster changed. Start a new delegation with the updated team.");
                return false;
            }
        }
        const auto batch = ++next_batch;
        const auto share = 23000 / assignments.size();
        batches.emplace(batch, Batch{leader.id, job.recipient, assignments.size(),
            std::min<std::size_t>(7500, share), {}});
        for (const auto& [id, prompt] : assignments) {
            exchange(leader.id, id, false);
            tell(leader, "To " + find_character(state, id)->name, prompt);
            enqueue(Job{id, prompt, Phase::child, {}, {}, batch}, leader.name);
        }
        leader.queued = true;
        leader.progress = "Waiting for assigned work";
        leader.activity = Activity::waiting;
        return true;
    }

    void finish_child(Character& member, const Job& job, const std::string& reply) {
        auto it = batches.find(job.batch);
        if (it == batches.end()) return;
        auto& batch = it->second;
        auto* leader = find_character(state, batch.orchestrator);
        if (!leader) return;
        exchange(member.id, leader->id, true);
        batch.results += limit("\n\n" + member.name + "\n" + reply, batch.report_bytes);
        if (--batch.remaining != 0) {
            enqueue(Job{leader->id, "Progress report from " + member.name +
                        ". Other assignments are still running.\n\n" + limit(reply, 23000),
                        Phase::report, {}, {}, 0}, "From " + member.name);
            return;
        }
        tell(*leader, "From " + member.name, reply);
        enqueue(Job{leader->id,
                    "Compile the following teammate reports for the user. Note any blockers or incomplete work.\n" +
                    limit(std::move(batch.results), 23000),
                    Phase::summary, batch.recipient, {}, 0}, "Agent World");
        batches.erase(it);
    }

    static Job prepare_codex_report(Character& sender, const std::string& thread, const std::string& reply) {
        sender.queued = true;
        if (!sender.running) sender.progress = "Queued to send a report";
        return {sender.id, "From Agent World character " + sender.name + "\n\n" + reply,
                Phase::external_report, thread, {}, 0};
    }

    void finish_report(Character& sender, const std::string& destination, const std::string& reply) {
        if (destination.empty()) return;
        if (destination == linked_codex) {
            if (const auto thread = linked(sender.project); !thread.empty()) {
                // Keep delivery ahead of new work, in the original reply order.
                auto next = std::find_if(queue.begin(), queue.end(),
                    [](const Job& j) { return j.phase != Phase::external_report; });
                queue.insert(next, prepare_codex_report(sender, thread, reply));
            } else {
                tell(sender, "Agent World", "This project no longer has a single linked Codex chat.");
            }
        } else if (const auto* recipient = find_character(state, destination);
                   recipient && recipient->project == sender.project && recipient->id != sender.id) {
            exchange(sender.id, recipient->id, true);
            tell(sender, "Agent World", "Reported to " + recipient->name + ".");
            enqueue(Job{recipient->id, "Report from " + sender.name + ". Review this report and respond to it.\n\n" +
                        limit(reply, 23000), Phase::report, {}, {}, 0}, sender.name);
        } else {
            tell(sender, "Agent World", "The selected recipient is no longer in this project.");
        }
    }

    void record_reply(Character& character, const Job& job, const CharacterResult& reply) {
        tell(character, character.name, reply.answer, reply.origin != ReplyOrigin::progress);
        if (reply.origin == ReplyOrigin::initial) {
            if (job.phase == Phase::child) finish_child(character, job, reply.answer);
            else finish_report(character, job.recipient, reply.answer);
        } else if (reply.origin == ReplyOrigin::followup) {
            // Assignments cannot change while a character is running or queued.
            // A follow-up can have joined a report review with no recipient.
            finish_report(character, character.reports_to, reply.answer);
        }
    }

    void work() {
        for (;;) {
            Job job;
            Character active;
            {
                std::unique_lock<std::mutex> guard(mutex);
                // Different characters can work together. Keep each provider
                // session serial even when reports arrive mid-turn.
                auto next = queue.end();
                const auto ready = [&] {
                    if (stopping.load()) return true;
                    if (state.save_pending) return false;
                    next = std::find_if(queue.begin(), queue.end(), [&](const Job& candidate) {
                        const auto* owner = find_character(state, candidate.character);
                        if (!owner) return true;
                        if (owner->running) return false;
                        // A limit applies to managed workers. Keep leaders reachable.
                        if (!owner->orchestrator && state.worker_limit &&
                            std::count_if(state.characters.begin(), state.characters.end(),
                                [](const Character& c) { return c.running && !c.orchestrator; }) >= state.worker_limit)
                            return false;
                        if (owner->session.empty()) return true;
                        return std::none_of(state.characters.begin(), state.characters.end(),
                            [&](const Character& other) {
                                return other.running && other.provider == owner->provider &&
                                       other.session == owner->session;
                            });
                    });
                    return next != queue.end();
                };
                while (!ready()) {
                    if (!state.save_pending) {
                        wake.wait(guard);
                    } else if (const auto deadline = retry_at; Clock::now() < deadline) {
                        wake.wait_until(guard, deadline);
                    } else if (save_result()) {
                        publish(false);
                    }
                }
                if (stopping.load()) return;
                job = std::move(*next);
                queue.erase(next);
                auto* c = find_character(state, job.character);
                if (!c) continue;
                c->queued = has_pending(c->id);
                c->running = true;
                // Grow on demand. Keep one dispatcher available while all other
                // threads are inside providers. Reuse idle threads on later turns.
                if (++active_count > helpers.size()) {
                    try { helpers.emplace_back([this] { work(); }); }
                    catch (const std::system_error&) {
                        // OS resource pressure. This worker can still drain the queue.
                    }
                }
                c->turn_ms = now_ms();
                c->activity = job.phase == Phase::plan ? Activity::planning :
                    job.phase == Phase::report || job.phase == Phase::summary ? Activity::reviewing :
                    job.phase == Phase::external_report ? Activity::sending : Activity::ordinary;
                c->progress = job.phase == Phase::external_report ? "Sending report" : "Opening provider session";
                active = *c;
                publish(true);
            }
            const auto canceled = [&] { return stopping.load(); };
            CharacterResult result;
            bool child_reported = false;
            try {
                if (job.phase == Phase::external_report) {
                    auto delivery = deliver_codex_report(job.recipient, active.project, job.prompt, canceled);
                    if (delivery.status == ReportDelivery::Status::failed) result.error = std::move(delivery.message);
                    else result.answer = std::move(delivery.message);
                } else {
                    // The live provider owns this character until it exits. Admit messages
                    // to its open stream while keeping assignments and final synthesis as separate turns.
                    auto next_input = [&](bool consume) -> CharacterInput {
                        // Planning has one structured result. A user follow-up
                        // or report must get its own turn after plan validation.
                        if (job.phase == Phase::plan) return {};
                        std::lock_guard<std::mutex> guard(mutex);
                        // Pause new deliveries along with the dispatcher. An
                        // already sent message must still be acknowledged.
                        if (state.save_pending && !consume) return {};
                        auto it = std::find_if(queue.begin(), queue.end(), [&](const Job& pending) {
                            return pending.character == job.character &&
                                   (pending.phase == Phase::followup || pending.phase == Phase::native_followup ||
                                    pending.phase == Phase::report);
                        });
                        if (it == queue.end()) return {};
                        const auto input = provider_input(*it,active.provider);
                        if (consume) {
                            queue.erase(it);
                            find_character(state, job.character)->queued = has_pending(job.character);
                            publish(false);
                        }
                        return input;
                    };
                    result = run_character(active, provider_input(job,active.provider), canceled, next_input,
                        [&](const CharacterResult& current, const std::string& progress) {
                            std::lock_guard<std::mutex> guard(mutex);
                            auto* c = find_character(state, job.character);
                            if (!c) return;
                            if (current.intermediate && !current.answer.empty() && job.phase != Phase::plan) {
                                record_reply(*c, job, current);
                                if (job.phase == Phase::child && current.origin == ReplyOrigin::initial)
                                    child_reported = true;
                            }
                            const bool changed = current.intermediate || (!current.session.empty() && current.session != c->session) ||
                                (!current.model.empty() && current.model != c->reported_model);
                            if (!current.session.empty()) c->session = current.session;
                            if (!current.model.empty()) c->reported_model = current.model;
                            auto message = limit(progress, 12000);
                            const bool new_action = (job.phase == Phase::child || job.phase == Phase::direct || job.phase == Phase::native_team) &&
                                                    c->activity != current.activity;
                            if (new_action) c->activity = current.activity;
                            if (!changed && !new_action && message == c->progress) return;
                            c->progress = std::move(message);
                            publish(changed, !changed && !new_action);
                            if (current.intermediate) wake.notify_all();
                        });
                }
            } catch (const std::exception& error) {
                result.error = error.what();
            }
            std::lock_guard<std::mutex> guard(mutex);
            auto* c = find_character(state, job.character);
            --active_count;
            if (!c) continue;
            c->running = false;
            c->turn_ms = now_ms();
            c->latest = result.error.empty() ? EventKind::turn_stop : EventKind::turn_failed;
            c->activity = Activity::ordinary;
            c->queued = has_pending(c->id);
            c->progress = c->queued ? "Waiting for assigned work" : "";
            if (c->queued) c->activity = Activity::waiting;
            if (!result.session.empty()) c->session = result.session;
            if (!result.model.empty()) c->reported_model = result.model;
            if (stopping.load()) {
                tell(*c, "Agent World", "Run interrupted.");
                publish(true);
                return;
            }
            if (job.phase == Phase::plan) {
                if (!finish_plan(*c, job, result)) c->latest = EventKind::turn_failed;
            } else if (job.phase == Phase::external_report) {
                tell(*c, "Agent World", result.error.empty() ? result.answer : result.error);
            } else if (result.error.empty()) {
                record_reply(*c, job, result);
                if (job.phase == Phase::child && !child_reported && result.origin != ReplyOrigin::initial) {
                    // A provider may disconnect after answering only a steer.
                    // Don't substitute that answer or leave the batch waiting.
                    const std::string notice = "The provider did not answer the assigned task.";
                    c->latest = EventKind::turn_failed;
                    tell(*c, "Agent World", notice);
                    finish_child(*c, job, notice);
                }
            } else {
                if (!result.answer.empty())
                    tell(*c, "Agent World", "Incomplete response from " + c->name + "\n\n" + result.answer);
                tell(*c, "Agent World", result.error);
                if (job.phase == Phase::child && !child_reported) finish_child(*c, job, result.error);
            }
            publish(true);
            wake.notify_all();
        }
    }

    roster::Store store;
    CodexProjectLinks links;
    mutable std::mutex mutex;
    std::condition_variable wake;
    // Recovery itself can fail before the dispatcher starts.
    Clock::time_point retry_at = Clock::now() + first_retry;
    std::chrono::milliseconds retry_delay = first_retry;
    std::atomic<bool> stopping{false};
    CharacterState state;
    std::shared_ptr<const CharacterState> shared;
    std::deque<Job> queue;
    std::unordered_map<std::size_t, Batch> batches;
    std::size_t next_batch = 0;
    std::thread worker;
    std::vector<std::thread> helpers;
    std::size_t active_count = 0;
};

Characters::Characters(const fs::path& directory) : storage_(std::make_unique<Storage>(directory)) {}
Characters::~Characters() = default;

std::shared_ptr<const CharacterState> Characters::snapshot() const {
    return std::atomic_load(&storage_->shared);
}

std::string Characters::create(std::string name, const CharacterModel& model, bool orchestrator,
                               Appearance appearance) {
    if (model.provider != Provider::codex && model.provider != Provider::claude)
        return "Choose a provider that supports managed characters.";
    if (!appearance.valid()) return "Choose a valid appearance.";
    name = trim(std::move(name));
    if (name.empty()) return "Enter a character name.";
    if (model.id.empty()) return "Choose a model.";
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (storage_->state.storage_error == Storage::observer_notice) return Storage::observer_notice;
    auto& c = storage_->state.characters.emplace_back();
    c.id = new_id();
    c.name = limit(std::move(name), 72);
    c.provider = model.provider;
    c.model = model.id;
    c.orchestrator = orchestrator;
    c.appearance = appearance;
    c.created_ms = now_ms();
    return storage_->commit_edit();
}

std::string Characters::restyle(const std::string& id, Appearance appearance) {
    if (!appearance.valid()) return "Choose a valid appearance.";
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (storage_->state.storage_error == Storage::observer_notice) return Storage::observer_notice;
    auto* c = find_character(storage_->state, id);
    if (!c) return "Character is unavailable.";
    c->appearance = appearance;
    return storage_->commit_edit();
}

std::string Characters::add_project(const fs::path& path) {
    const auto root = project_directory(path);
    if (root.empty()) return "Choose a specific project folder.";
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (storage_->state.storage_error == Storage::observer_notice) return Storage::observer_notice;
    auto& projects = storage_->state.projects;
    const auto project = path_utf8(root);
    if (!has_project(projects, project)) projects.push_back({project, now_ms(), now_ms()});
    return storage_->commit_edit();
}

std::string Characters::place(const std::string& id, const std::string& target) {
    const auto project = path_utf8(project_directory(path_from_utf8(target)));
    if (project.empty()) return "Choose a specific project folder.";
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (storage_->state.storage_error == Storage::observer_notice) return Storage::observer_notice;
    auto* c = find_character(storage_->state, id);
    if (!c) return "Character is unavailable.";
    if (c->running || c->queued) return "Wait until the character finishes its turn.";
    if (c->project != project) {
        if (has_character_history(*c)) return "Duplicate this character to start fresh in another project.";
        if (c->placement_revision == (std::numeric_limits<std::int64_t>::max)())
            return "Cannot move this character. Duplicate it to start fresh.";
        for (auto& teammate : storage_->state.characters) {
            if (teammate.reports_to == id) {
                if (teammate.running || teammate.queued) return "Wait until this character's team finishes its work.";
            }
        }
        for (auto& teammate : storage_->state.characters) {
            if (teammate.reports_to == id) teammate.reports_to.clear();
        }
        c->reports_to.clear();
        ++c->placement_revision;
    }
    c->project = project;
    c->placed_ms = now_ms();
    if (!has_project(storage_->state.projects, project)) {
        storage_->state.projects.push_back({project, now_ms(), now_ms()});
    }
    return storage_->commit_edit();
}

std::string Characters::assign(const std::string& id, const CharacterPlacement& expected,
                               const std::string& recipient) {
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (storage_->state.storage_error == Storage::observer_notice) return Storage::observer_notice;
    auto* c = find_character(storage_->state, id);
    if (!c || c->project.empty()) return "Place the character first.";
    if (!expected.matches(*c)) return stale_placement;
    if (expected.recipient != c->reports_to) return stale_recipient;
    if (c->running || c->queued) return "Wait until the character finishes its turn.";
    if (id == recipient) return "Select another recipient.";
    if (recipient == linked_codex) {
        if (storage_->linked(c->project).empty()) return "There is no linked Codex chat for this project.";
    } else if (!recipient.empty()) {
        const auto* target = find_character(storage_->state, recipient);
        if (!target || target->project != c->project) return "Select a recipient in this project.";
        std::unordered_set<std::string> visited{id};
        for (auto* node = target; node; node = find_character(storage_->state, node->reports_to)) {
            if (!visited.emplace(node->id).second) return "That assignment would create a reporting loop.";
        }
    }
    c->reports_to = recipient;
    return storage_->commit_edit();
}

std::string Characters::linked_chat(const std::string& project) const { return storage_->linked(project); }

std::string Characters::report_latest(const std::string& id, const CharacterPlacement& expected) {
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (!storage_->state.storage_error.empty()) return storage_->state.storage_error;
    auto* character = find_character(storage_->state, id);
    if (!character || character->project.empty()) return "Place the character first.";
    if (!expected.matches(*character)) return stale_placement;
    if (expected.recipient != character->reports_to) return stale_recipient;
    if (character->running || character->queued) return "Wait until the character finishes its turn.";
    const auto thread = storage_->linked(character->project);
    if (thread.empty()) return "This project has no single linked Codex chat.";
    const auto* reply = latest_character_reply(*character);
    if (!reply) return "Send a prompt and wait for a reply first.";
    return storage_->commit_edit(Storage::prepare_codex_report(*character, thread, reply->text));
}

std::string Characters::set_worker_limit(unsigned limit) {
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (!storage_->state.storage_error.empty()) return storage_->state.storage_error;
    storage_->state.worker_limit = limit;
    return storage_->commit_edit();
}

std::string Characters::duplicate(const std::string& id) {
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (!storage_->state.storage_error.empty()) return storage_->state.storage_error;
    const auto* source = find_character(storage_->state, id);
    if (!source) return "Character is unavailable.";
    Character copy;
    copy.id = new_id();
    copy.created_ms = now_ms();
    copy.provider = source->provider;
    copy.model = source->model;
    copy.appearance = source->appearance;
    copy.orchestrator = source->orchestrator;
    copy.project = source->project;
    copy.reports_to = source->reports_to;
    auto& roster = storage_->state.characters;
    unsigned index = 2;
    do {
        copy.name = limit(source->name, 59) + " #" + std::to_string(index++);
    } while (std::any_of(roster.begin(), roster.end(), [&](const auto& other) { return other.name == copy.name; }));
    roster.push_back(std::move(copy));
    return storage_->commit_edit();
}

std::string Characters::send(const std::string& id, const CharacterPlacement& expected, std::string prompt,
                             bool delegate, bool roster) {
    prompt = trim(std::move(prompt));
    if (prompt.empty() || prompt.size() > 24000) return "Enter a prompt up to 24,000 bytes.";
    std::lock_guard<std::mutex> guard(storage_->mutex);
    if (!storage_->state.storage_error.empty()) return storage_->state.storage_error;
    auto* c = find_character(storage_->state, id);
    if (!c || c->project.empty()) return "Drag the character onto a project first.";
    if (!expected.matches(*c)) return stale_placement;
    if (expected.recipient != c->reports_to) return stale_recipient;
    if (!expected.session.empty() && expected.session != c->session)
        return "Session changed. Review the conversation before sending.";
    if (delegate && roster && (c->running || c->queued)) return "An assigned team is already active.";
    Job job{id, std::move(prompt), Phase::direct, c->reports_to, {}, 0};
    if ((c->running || c->queued) && !(delegate && roster)) {
        job.phase = delegate ? Phase::native_followup : Phase::followup;
    } else if (delegate) job.phase = Phase::native_team;
    if (delegate && roster) {
        if (team_placement(storage_->state, *c).team != expected.team)
            return "Team changed. Review the assigned team before sending.";
        for (const auto& worker : storage_->state.characters) {
            if (assigned_to(worker,*c)) {
                job.roster.emplace_back(worker.id, worker.name);
            }
        }
        if (job.roster.empty()) return "No assigned team. Choose subagents or assign teammates first.";
        job.phase = Phase::plan;
    }
    Storage::mark_queued(*c, job, "You");
    return storage_->commit_edit(std::move(job));
}

}  // namespace agent_world
