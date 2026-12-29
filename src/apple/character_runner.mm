#include "character_wire.hpp"
#include "update_guard.hpp"

#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>

namespace aw = agent_world;
namespace fs = std::filesystem;
using namespace agent_world::wire;
using namespace std::chrono;

namespace {

bool flag(NSDictionary* request, NSString* key) {
    return [request[key] isEqual:@YES];
}

std::string execute(aw::Characters& roster, NSDictionary* request) {
    const auto op = value(request[@"op"]);
    const auto target = value(request[@"id"]);
    const auto project = value(request[@"project"]);
    if (op == "assign" || op == "report" || op == "send") {
        NSNumber* revision = request[@"placementRevision"];
        if (project.empty() || ![revision isKindOfClass:NSNumber.class] ||
            ![revision isEqualToNumber:@(revision.longLongValue)])
            return "Refresh the character before sending.";
        if (![request[@"expectedRecipient"] isKindOfClass:NSString.class])
            return "Refresh the report destination before sending.";
        aw::CharacterPlacement expected{project, revision.longLongValue, value(request[@"expectedRecipient"]), {},
                                        value(request[@"session"])};
        if (flag(request, @"roster")) {
            if (![request[@"expectedTeam"] isKindOfClass:NSArray.class]) return "Review the assigned team.";
            for (id member in request[@"expectedTeam"]) {
                if (![member isKindOfClass:NSString.class]) return "Review the assigned team.";
                expected.team.push_back(value(member));
            }
        }
        if (op == "assign") return roster.assign(target, expected, value(request[@"recipient"]));
        if (op == "report") return roster.report_latest(target, expected);
        return roster.send(target, expected, value(request[@"prompt"]), flag(request, @"delegate"),
                           flag(request, @"roster"));
    }
    if (op == "create") {
        const auto provider = value(request[@"provider"]);
        if (provider != "codex" && provider != "claude") return "Choose a provider.";
        const aw::CharacterModel model{
            provider == "codex" ? aw::Provider::codex : aw::Provider::claude,
            value(request[@"model"]), {}};
        return roster.create(value(request[@"name"]), model, flag(request, @"leader"),
                             appearance((NSDictionary*)request[@"look"]));
    }
    if (op == "restyle") return roster.restyle(target, appearance((NSDictionary*)request[@"look"]));
    if (op == "project") return roster.add_project(project);
    if (op == "place") return roster.place(target, project);
    if (op == "linked") return roster.linked_chat(project);
    if (op == "duplicate") return roster.duplicate(target);
    if (op == "limit" && [request[@"limit"] isKindOfClass:NSNumber.class])
        return roster.set_worker_limit([request[@"limit"] unsignedIntValue]);
    return "Unknown character action.";
}

// Owned by the runner's serial accept loop. A receipt lookup must never
// run an action, and a command reply must never depend on a transcript.
class Replies {
    std::shared_ptr<const aw::CharacterState> last;
    NSString* revision = nil;
    NSMutableDictionary* receipts = [NSMutableDictionary dictionary];
    NSMutableArray* order = [NSMutableArray array];

    void acknowledge(aw::Characters& roster, NSDictionary* request, NSMutableDictionary* response) {
        NSString* token = request[@"requestID"];
        const auto op = value(request[@"op"]);
        const bool command = op == "command" || op == "reviewed";
        if (![token isKindOfClass:NSString.class] || !token.length || token.length > 64 ||
            (!command && op != "receipt")) {
            response[@"result"] = @"Unknown runner request.";
            return;
        }
        response[@"requestID"] = token;
        if (command && !receipts[token] && [request[@"action"] isKindOfClass:NSDictionary.class]) {
            receipts[token] = ns(execute(roster, request[@"action"]));
            [order addObject:token];
            if (order.count > 256) {
                [receipts removeObjectForKey:order.firstObject];
                [order removeObjectAtIndex:0];
            }
        }
        response[@"known"] = @(receipts[token] != nil);
        if (receipts[token]) response[@"result"] = receipts[token];
    }

public:
    NSDictionary* reply(aw::Characters& roster, int client, NSDictionary* request) {
        NSMutableDictionary* response = [@{@"protocol":@(protocol), @"result":@"",
            @"liveWorkerReports":@YES, @"referenceInputs":@YES, @"routingChecks":@YES} mutableCopy];
        const bool query = [request[@"op"] isEqual:@"snapshot"];
        if (![request[@"protocol"] isEqual:@(protocol)]) {
            response[@"result"] = @"Update the Agent World viewer and reopen the project.";
            return response;
        }
        if (!query) acknowledge(roster, request, response);
        auto state = roster.snapshot();
        if (state != last) {
            last = std::move(state);
            revision = NSUUID.UUID.UUIDString;
        }
        response[@"version"] = revision;
        if (!query) return response;

        // Include the complete roster decision even on an unchanged heartbeat.
        response[@"restartSafe"] = @(aw::updates::runner_idle(*last));
        const bool verify = flag(request, @"verifyReferenceViewer");
        if (verify) response[@"referenceViewer"] = peer_identity(client);
        if (!verify && [revision isEqual:request[@"version"]]) return response;
        if (!verify && value(request[@"content"]) == last->content_version) {
            NSMutableDictionary* progress = [NSMutableDictionary dictionary];
            for (const auto& c : last->characters)
                if (c.running) progress[ns(c.id)] = ns(c.progress);
            response[@"progress"] = progress;
        } else {
            response[@"content"] = ns(last->content_version);
            response[@"state"] = encode(*last, true, value(request[@"history"]));
        }
        return response;
    }
};

int serve(const fs::path& directory) {
    aw::World private_directory(directory);
    const auto lock = open((directory / "runner.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0) return 1;
    // Only the winner of simultaneous viewer launches may reclaim a stale socket.
    if (flock(lock, LOCK_EX | LOCK_NB)) return errno == EWOULDBLOCK ? 0 : 1;
    aw::Characters roster(directory);
    const int listener = listen_for_windows(directory);
    if (listener < 0) return 1;

    Replies replies;
    auto last_contact = steady_clock::now();
    for (;;) {
        @autoreleasepool {
            pollfd event{listener, POLLIN, 0};
            const int ready = poll(&event, 1, 1000);
            if (ready < 0 && errno == EINTR) continue;
            if (ready > 0 && (event.revents & POLLIN)) {
                const int client = accept(listener, nullptr, nullptr);
                if (client < 0) continue;
                NSDictionary* request = prepare_peer(client) ? receive(client, 192 * 1024) : nil;
                if (request) {
                    last_contact = steady_clock::now();
                    transmit(client, replies.reply(roster, client, request));
                }
                close(client);
            }
            if (steady_clock::now() - last_contact < seconds(6)) continue;
            // Queued work and unsaved results must outlive the last window.
            const auto snapshot = roster.snapshot();
            if (snapshot->save_pending) continue;
            if (std::none_of(snapshot->characters.begin(), snapshot->characters.end(),
                             [](const auto& c) { return c.running || c.queued; })) break;
        }
    }
    close(listener);
    remove_socket(directory);
    // Keep both locks until the worker threads have joined on process exit.
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    umask(0077);
    // This process has no controlling window or pipes back to the viewer.
    setsid();
    @autoreleasepool {
        try {
            return serve(argv[1]);
        } catch (const std::exception& error) {
            std::cerr << "Agent World runner: " << error.what() << '\n';
            return 1;
        }
    }
}
