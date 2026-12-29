#include "character_client.hpp"
#include "update_guard.hpp"
#include "character_data.hpp"
#include <sys/stat.h>
#include "character_wire.hpp"

#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <queue>
#include <thread>

namespace agent_world {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using wire::ns;

struct CharacterClient::Storage {
    Storage(const fs::path& path, const fs::path& executable) : directory(path), helper(executable) {
        World private_directory(directory);
        if (helper.empty()) {
            helper = fs::path(wire::value(NSBundle.mainBundle.bundlePath)) / "Contents/Helpers/agent-world-runner";
        }
        refresh = std::thread([this] {
            for (;;) {
                @autoreleasepool {
                    // This thread exclusively owns the socket, caches and
                    // upgrade spool. Never take the queue lock across I/O.
                    std::packaged_task<std::string(const std::string&)> task;
                    std::string history;
                    {
                        std::lock_guard<std::mutex> lock(wait_mutex);
                        if (!commands.empty()) {
                            task = std::move(commands.front());
                            commands.pop();
                        }
                        history = requested_history;
                        modified = false;
                    }
                    restart_safe = false;
                    if (task.valid()) task(history);
                    else poll_runner(history);
                    deliver_waiting();
                    const auto current = std::atomic_load(&shared);
                    const bool busy = std::any_of(current->characters.begin(), current->characters.end(),
                        [](const auto& c) { return c.queued || c.running; });
                    std::unique_lock<std::mutex> guard(wait_mutex);
                    // Never publish idle across a send, a queued command or a
                    // follow-up just delivered against the previous snapshot.
                    idle_at = restart_safe && !busy && !needs_upgrade && !modified && commands.empty()
                        ? sampled_at : updates::Clock::time_point{};
                    // An older runner may still own real jobs during an upgrade.
                    // Once idle, let its six-second lease expire naturally.
                    const auto delay = busy ? 200ms : needs_upgrade ? 7500ms : 1000ms;
                    wake.wait_for(guard,delay,[&] { return stopping || modified || !commands.empty(); });
                    if (stopping && commands.empty()) return;
                }
            }
        });
    }

    ~Storage() {
        {
            std::lock_guard<std::mutex> lock(wait_mutex);
            stopping = true;
        }
        wake.notify_one();
        refresh.join();
    }

    bool launch() {
        NSTask* runner = [NSTask new];
        runner.executableURL = [NSURL fileURLWithPath:ns(helper.string())];
        runner.arguments = @[ns(directory.string())];
        runner.currentDirectoryURL = [NSURL fileURLWithPath:@"/" isDirectory:YES];
        runner.standardInput = NSFileHandle.fileHandleWithNullDevice;
        runner.standardOutput = NSFileHandle.fileHandleWithNullDevice;
        runner.standardError = NSFileHandle.fileHandleWithNullDevice;
        return [runner launchAndReturnError:nil];
    }

    // A pre-upgrade runner owns its active processes and the exclusive
    // roster lock. Never give a helper without placement checks a prompt.
    // Only defer a follow-up for a known, busy session until upgrade.
    bool save_waiting(NSDictionary* action) {
        const auto current = std::atomic_load(&shared);
        const auto* c = find_character(*current, wire::value(action[@"id"]));
        // A symbolic linked chat can resolve to a different thread after an
        // upgrade. Keep those drafts in the composer until the new runner opens.
        if (!c || c->session.empty() || c->reports_to == "@codex" || !(c->running || c->queued) || c->project.empty() ||
            ([action[@"session"] length] && c->session != wire::value(action[@"session"])) ||
            c->project != wire::value(action[@"project"]) ||
            c->reports_to != wire::value(action[@"expectedRecipient"]) ||
            c->placement_revision != [action[@"placementRevision"] longLongValue]) return false;
        NSMutableDictionary* record = [action mutableCopy];
        record[@"project"] = ns(c->project);
        record[@"session"] = ns(c->session);
        const auto stamp = std::chrono::system_clock::now().time_since_epoch();
        const auto filename = "followup-" + std::to_string(std::chrono::duration_cast<
            std::chrono::microseconds>(stamp).count()) + "-" + wire::value(NSUUID.UUID.UUIDString) + ".plist";
        const auto file = directory / filename;
        if (![record writeToFile:ns(file.string()) atomically:YES]) return false;
        chmod(file.c_str(),0600);
        version.clear();
        return true;
    }

    void deliver_waiting() {
        const auto current = std::atomic_load(&shared);
        if (!current->storage_error.empty()) return;
        NSArray* files = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:ns(directory.string())
                             error:nil] sortedArrayUsingSelector:@selector(compare:)];
        if (!files) restart_safe = false;
        std::shared_ptr<CharacterState> display;
        for (NSString* file in files) {
            if (![file hasPrefix:@"followup-"]) continue;
            const bool rejected = [file hasSuffix:@".plist.draft"];
            const bool unconfirmed = [file hasSuffix:@".plist.sending"];
            if (!rejected && !unconfirmed && ![file hasSuffix:@".plist"]) continue;
            const auto path = directory / wire::value(file);
            NSDictionary* item = [NSDictionary dictionaryWithContentsOfFile:ns(path.string())];
            if (![item[@"op"] isEqual:@"send"] || ![item[@"prompt"] isKindOfClass:NSString.class]) continue;
            const auto* c = find_character(*current, wire::value(item[@"id"]));
            if (!c || c->project != wire::value(item[@"project"]) ||
                (![item[@"session"] isEqual:@""] && c->session != wire::value(item[@"session"]))) continue;
            if (c->placement_revision != [item[@"placementRevision"] longLongValue]) continue;
            if (rejected || unconfirmed || needs_upgrade) {
                if (c->id != loaded_history) continue;
                if (!display) display = std::make_shared<CharacterState>(*current);
                auto& target = display->characters[c-current->characters.data()];
                if (rejected) {
                    auto reason = wire::value(item[@"rejection"]);
                    if (reason.empty()) reason = "The runner declined the follow-up.";
                    roster::tell(target, "Not sent", reason + " Copy the draft below to edit and resend.");
                    roster::tell(target, "Unsent draft", wire::value(item[@"prompt"]));
                } else if (unconfirmed) {
                    roster::tell(target, "Delivery unconfirmed", "Check the conversation before retrying.");
                    roster::tell(target, "Pending confirmation", wire::value(item[@"prompt"]));
                } else roster::tell(target, "You (queued during upgrade)", wire::value(item[@"prompt"]));
                continue;
            }
            // Claim atomically across windows. A missing acknowledgement leaves
            // a private .sending file for inspection, never an automatic retry.
            {
                std::lock_guard<std::mutex> guard(wait_mutex);
                idle_at = {};
            }
            const auto claim = path.string() + ".sending";
            if (rename(path.c_str(), claim.c_str()) != 0) continue;
            NSMutableDictionary* guarded = [item mutableCopy];
            // Files from older viewers predate placement revisions. They can
            // only name the original (revision zero), session-bound placement.
            if (!guarded[@"placementRevision"]) {
                if (c->placement_revision || c->session.empty() || ![item[@"session"] isEqual:ns(c->session)]) {
                    rename(claim.c_str(), path.c_str());
                    continue;
                }
                guarded[@"placementRevision"] = @0;
            }
            // Records created by earlier viewers have no reviewed destination.
            // Preserve these as drafts rather than guessing whom to notify.
            bool acknowledged = false;
            std::string error;
            if (![guarded[@"expectedRecipient"] isKindOfClass:NSString.class] ||
                [guarded[@"expectedRecipient"] isEqual:@"@codex"]) {
                error = "Review the report destination after upgrading.";
                acknowledged = true;
            } else error = command(guarded, &acknowledged);
            if (acknowledged && error.empty()) {
                unlink(claim.c_str());
            } else if (acknowledged) {
                // A known refusal is safe to edit, never safe to auto-retry.
                // Even if persisting the reason fails, retain the original text.
                guarded[@"rejection"] = ns(error);
                [guarded writeToFile:ns(claim) atomically:YES];
                chmod(claim.c_str(),0600);
                rename(claim.c_str(), (path.string() + ".draft").c_str());
            }
            modified = true;
            return;
        }
        if (current != projected_source || ![projected_files isEqual:files]) {
            projected_source = current;
            projected_files = files;
            std::atomic_store(&projected, std::shared_ptr<const CharacterState>(display));
        }
    }

    std::future<std::string> post(NSDictionary* action) {
        std::packaged_task<std::string(const std::string&)> task([this, action](const std::string& history) {
            const auto result = command(action);
            // Publish the new placement before completing a successful drop.
            // A failed refresh cannot turn an acknowledged edit into a failure.
            poll_runner(history);
            return result;
        });
        auto result = task.get_future();
        {
            std::lock_guard<std::mutex> guard(wait_mutex);
            idle_at = {};
            commands.push(std::move(task));
        }
        wake.notify_one();
        return result;
    }

    std::string command(NSDictionary* action, bool* acknowledged = nullptr) {
        const bool lookup = [action[@"op"] isEqual:@"linked"];
        if (needs_upgrade) {
            if (lookup) return {};
            if ([action[@"op"] isEqual:@"send"] && ![action[@"roster"] boolValue] && save_waiting(action))
                return {};
            return "Waiting for the previous runner to finish. Your draft is still here.";
        }
        // An old runner cannot interpret this envelope as an unchecked send.
        // Query a lost receipt once by ID. Never resend the original command.
        NSString* token = NSUUID.UUID.UUIDString;
        const auto until = wire::deadline();
        for (int attempt=0; attempt<2 && std::chrono::steady_clock::now()<until; ++attempt) {
            const int fd = wire::connect_runner(directory);
            if (fd < 0) break;
            // An older runner appearing between snapshot and send understands
            // "command" but cannot safely honor a reviewed destination.
            NSString* operation = action[@"expectedRecipient"] ? @"reviewed" : @"command";
            NSDictionary* request = attempt == 0
                ? @{@"op":operation, @"protocol":@(wire::protocol), @"requestID":token, @"action":action}
                : @{@"op":@"receipt", @"protocol":@(wire::protocol), @"requestID":token};
            // Reserve time to reconcile even if the first reply times out.
            const auto reply_by = attempt == 0 ? until - 200ms : until;
            NSDictionary* response = wire::transmit(fd, request, reply_by)
                ? wire::receive(fd, 192 * 1024, reply_by) : nil;
            close(fd);
            if ([response[@"protocol"] isEqual:@(wire::protocol)] &&
                [response[@"requestID"] isEqual:token] && [response[@"known"] isEqual:@YES] &&
                [response[@"result"] isKindOfClass:NSString.class]) {
                if (acknowledged) *acknowledged = true;
                return wire::value(response[@"result"]);
            }
            if (response) break;
        }
        return lookup ? "" : "Delivery unconfirmed. Check the conversation before retrying.";
    }

    void poll_runner(const std::string& history) {
        try {
            int fd = wire::connect_runner(directory);
            if (fd < 0 && std::chrono::steady_clock::now() >= next_launch) {
                next_launch = std::chrono::steady_clock::now() + 3s;
                if (launch()) {
                    for (int n = 0; n < 40 && !stopping; ++n) {
                        std::this_thread::sleep_for(20ms);
                        fd = wire::connect_runner(directory);
                        if (fd >= 0) break;
                    }
                }
            }
            if (fd >= 0) {
                const auto current = std::atomic_load(&shared);
                const bool changed = history != loaded_history;
                NSMutableDictionary* request = [@{@"op":@"snapshot", @"protocol":@(wire::protocol),
                    @"history":ns(history), @"version":changed ? @"" : ns(version),
                    @"content":changed ? @"" : ns(current->content_version)} mutableCopy];
                NSDictionary* peer = verifying ? wire::peer_identity(fd) : nil;
                if (peer) request[@"verifyReferenceViewer"] = @YES;
                const auto until = wire::deadline();
                sampled_at = updates::Clock::now();
                NSDictionary* response = wire::transmit(fd, request, until)
                    ? wire::receive(fd, 64 * 1024 * 1024, until) : nil;
                close(fd);
                if (response && [response[@"version"] isKindOfClass:NSString.class]) {
                    restart_safe = [response[@"restartSafe"] isEqual:@YES];
                    // A runner can handle live reports but predate skill binding.
                    // Keep polling it normally while anything runs or is queued.
                    needs_upgrade = ![response[@"protocol"] isEqual:@(wire::protocol)] ||
                                    ![response[@"liveWorkerReports"] isEqual:@YES] ||
                                    ![response[@"referenceInputs"] isEqual:@YES] ||
                                    ![response[@"routingChecks"] isEqual:@YES];
                    if (response[@"state"] || response[@"progress"]) {
                        std::shared_ptr<CharacterState> state;
                        if (response[@"state"]) {
                            state = std::make_shared<CharacterState>(wire::decode(response[@"state"], true));
                            state->content_version = wire::value(response[@"content"]);
                            loaded_history = history;
                            if (!response[@"state"][@"worker_limit"]) {
                                for (auto& c : state->characters) {
                                    if (c.queued && !c.running)
                                        c.activity = c.orchestrator ? Activity::waiting : Activity::queued;
                                    const auto* was=find_character(*current,c.id);
                                    if (!was || !was->running || c.running || c.messages.empty()) continue;
                                    c.latest=c.messages.back().reply ? EventKind::turn_stop : EventKind::turn_failed;
                                    c.turn_ms=now_ms();
                                    // Only animate an acknowledged teammate report. The
                                    // old runner has author labels but no exchange IDs.
                                    const auto* lead=find_character(*state,c.reports_to);
                                    const auto* old_lead=find_character(*current,c.reports_to);
                                    if (!lead || !old_lead || lead->project!=c.project) continue;
                                    const auto added=std::min(lead->messages.size(),
                                        lead->transcript_revision-std::min(lead->transcript_revision,old_lead->transcript_revision));
                                    if (std::any_of(lead->messages.end()-added,lead->messages.end(),[&](const auto& msg){
                                        return msg.from=="From "+c.name || msg.from==c.name;
                                    })) state->exchanges.push_back({state->content_version+c.id,c.id,lead->id,true});
                                }
                            }
                        } else {
                            state = std::make_shared<CharacterState>(*current);
                            for (auto& c : state->characters) {
                                if (c.running) c.progress = wire::value(response[@"progress"][ns(c.id)]);
                            }
                        }
                        if (peer && response[@"state"] && state->storage_error.empty() &&
                            [response[@"result"] isEqual:@""] && !needs_upgrade)
                            verify_connection(response[@"referenceViewer"], peer);
                        std::atomic_store(&shared, std::shared_ptr<const CharacterState>(state));
                        std::atomic_store(&projected, std::shared_ptr<const CharacterState>());
                        projected_source.reset();
                        version = wire::value(response[@"version"]);
                    }
                    return;
                }
            }
        } catch (const std::exception&) {
            // Retain history while disconnected. A lost acknowledgement must
            // never automatically submit a second copy of a prompt or report.
        }
        version.clear();
        auto stale = std::make_shared<CharacterState>(*std::atomic_load(&shared));
        stale->content_version.clear();
        stale->storage_error = "Reconnecting to the character runner…";
        for (auto& c : stale->characters) {
            c.queued = c.running = false;
            c.progress.clear();
        }
        std::atomic_store(&shared, std::shared_ptr<const CharacterState>(stale));
        std::atomic_store(&projected, std::shared_ptr<const CharacterState>());
    }

    // Only the two process identities go into the launch receipt.
    void verify_connection(NSDictionary* viewer, NSDictionary* peer) {
        if (![viewer isKindOfClass:NSDictionary.class] || ![viewer[@"pid"] isEqual:@(getpid())] ||
            ![viewer[@"uuid"] isKindOfClass:NSString.class]) return;
        NSUUID* uuid = [[NSUUID alloc] initWithUUIDString:viewer[@"uuid"]];
        if (!uuid) return;
        NSDictionary* identity = @{@"viewer":@{@"pid":@(getpid()), @"uuid":uuid.UUIDString}, @"runner":peer};
        NSData* data = [NSJSONSerialization dataWithJSONObject:identity options:0 error:nil];
        if (!data) return;
        std::printf("AgentWorldConnected %.*s\n", (int)data.length, (const char*)data.bytes);
        std::fflush(stdout);
        verifying = false;
    }

    bool verifying = std::getenv("AGENT_WORLD_VERIFY_RUNNER") != nullptr;
    fs::path directory, helper;
    std::mutex wait_mutex;
    std::queue<std::packaged_task<std::string(const std::string&)>> commands;
    std::string requested_history, loaded_history;
    std::condition_variable wake;
    std::atomic<bool> stopping{false}, modified{false};
    updates::Clock::time_point idle_at{}, sampled_at{};
    bool restart_safe = false;
    bool needs_upgrade = false;
    std::shared_ptr<const CharacterState> shared = std::make_shared<CharacterState>();
    std::shared_ptr<const CharacterState> projected, projected_source;
    NSArray* projected_files = nil;
    std::string version;
    std::chrono::steady_clock::time_point next_launch{};
    std::thread refresh;
};

CharacterClient::CharacterClient(const fs::path& directory, const fs::path& helper)
    : storage_(std::make_unique<Storage>(directory, helper)) {}
CharacterClient::~CharacterClient() = default;

std::shared_ptr<const CharacterState> CharacterClient::snapshot() const {
    if (auto display=std::atomic_load(&storage_->projected)) return display;
    return std::atomic_load(&storage_->shared);
}

bool CharacterClient::ready_for_restart() const {
    std::lock_guard<std::mutex> guard(storage_->wait_mutex);
    return updates::fresh(storage_->idle_at, updates::Clock::now());
}

void CharacterClient::observe(std::string id) {
    {
        std::lock_guard<std::mutex> guard(storage_->wait_mutex);
        if (id == storage_->requested_history) return;
        storage_->requested_history = std::move(id);
        storage_->modified = true;
    }
    storage_->wake.notify_one();
}

std::future<std::string> CharacterClient::create(std::string name, const CharacterModel& model, bool orchestrator,
                                    Appearance appearance) {
    return storage_->post(@{@"op":@"create", @"name":ns(name), @"provider":ns(agent_world::name(model.provider)),
                            @"model":ns(model.id), @"leader":@(orchestrator), @"look":wire::appearance(appearance)});
}

std::future<std::string> CharacterClient::restyle(const std::string& id, Appearance appearance) {
    return storage_->post(@{@"op":@"restyle", @"id":ns(id), @"look":wire::appearance(appearance)});
}

std::future<std::string> CharacterClient::add_project(const fs::path& path) {
    return storage_->post(@{@"op":@"project", @"project":ns(path.string())});
}

std::future<std::string> CharacterClient::place(const std::string& id, const std::string& project) {
    return storage_->post(@{@"op":@"place", @"id":ns(id), @"project":ns(project)});
}

std::future<std::string> CharacterClient::assign(const std::string& id, const CharacterPlacement& expected,
                                                   const std::string& recipient) {
    return storage_->post(@{@"op":@"assign", @"id":ns(id), @"project":ns(expected.project),
                            @"expectedRecipient":ns(expected.recipient),
                            @"placementRevision":@(expected.revision), @"recipient":ns(recipient)});
}

std::future<std::string> CharacterClient::linked_chat(const std::string& project) const {
    return storage_->post(@{@"op":@"linked", @"project":ns(project)});
}

std::future<std::string> CharacterClient::duplicate(const std::string& id) {
    return storage_->post(@{@"op":@"duplicate", @"id":ns(id)});
}

std::future<std::string> CharacterClient::set_worker_limit(unsigned limit) {
    return storage_->post(@{@"op":@"limit", @"limit":@(limit)});
}

std::future<std::string> CharacterClient::send(const std::string& id, const CharacterPlacement& expected,
                                                 std::string prompt, bool delegate, bool roster) {
    NSMutableArray* team = [NSMutableArray array];
    if (roster) for (const auto& member : expected.team) [team addObject:ns(member)];
    return storage_->post(@{@"op":@"send", @"id":ns(id), @"project":ns(expected.project),
                            @"expectedRecipient":ns(expected.recipient), @"expectedTeam":team, @"session":ns(expected.session),
                            @"placementRevision":@(expected.revision), @"prompt":ns(prompt), @"delegate":@(delegate), @"roster":@(roster)});
}

std::future<std::string> CharacterClient::report_latest(const std::string& id, const CharacterPlacement& expected) {
    return storage_->post(@{@"op":@"report", @"id":ns(id), @"project":ns(expected.project),
                            @"expectedRecipient":ns(expected.recipient),
                            @"placementRevision":@(expected.revision)});
}

}  // namespace agent_world
