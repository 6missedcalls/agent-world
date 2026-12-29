#import <Foundation/Foundation.h>
#include "character_client.hpp"
#include "character_wire.hpp"
#include "delegation.hpp"

#include <arpa/inet.h>
#include <unistd.h>

#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>

namespace aw = agent_world;
using namespace std::chrono_literals;

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void ok(std::future<std::string> pending) {
    const auto message = pending.get();
    check(message.empty(), message);
}

template<class Predicate>
auto wait_for(aw::CharacterClient& window, Predicate ready) {
    for (int n = 0; n < 400; ++n) {
        const auto state = window.snapshot();
        if (state->storage_error.empty() && ready(state->characters)) return state;
        std::this_thread::sleep_for(30ms);
    }
    throw std::runtime_error("Timed out waiting for runner. " + window.snapshot()->storage_error);
}

// Exercise the same byte-count check at a small cap without allocating
// three more 64 MiB buffers. Whitespace padding is valid JSON.
void check_wire_bounds() {
    for (std::uint32_t size : {15,16,17}) {
        int pair[2];
        check(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0, "Cannot create local socket");
        const auto prefix = htonl(size);
        const std::string body = "{}" + std::string(size-2, ' ');
        check(write(pair[0], &prefix, sizeof(prefix)) == sizeof(prefix) &&
              write(pair[0], body.data(), size) == size, "Short test packet");
        check((aw::wire::receive(pair[1], 16) != nil) == (size <= 16), "Incorrect packet limit");
        close(pair[0]);
        close(pair[1]);
    }
    int pair[2];
    check(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0, "Cannot create held socket");
    const auto prefix = htonl(2);
    check(write(pair[0], &prefix, sizeof(prefix)) == sizeof(prefix), "Cannot write held packet");
    const auto start = std::chrono::steady_clock::now();
    check(!aw::wire::receive(pair[1], 16, start+50ms), "Accepted a packet with no body");
    check(std::chrono::steady_clock::now()-start < 750ms, "Partial body restarted the socket timeout");
    close(pair[0]);
    close(pair[1]);
}

int main(int argc, char** argv) {
    @autoreleasepool {
        try {
            check(argc == 5, "Expected runner, state, project, and phase");
            aw::CharacterClient window(argv[2], argv[1]);
            const std::filesystem::path project = argv[3];
            const std::string phase = argv[4];
            const bool recovery = phase == "rejected" || phase == "unconfirmed" || phase == "unreviewed";
            if (!recovery && phase != "large" && phase != "references" && phase != "slow") window.observe("lead");
            auto state = wait_for(window, [&](const auto& team) {
                return !team.empty() && (recovery || phase == "large" || !team[0].transcript_revision || !team[0].messages.empty());
            });
            const auto& lead = state->characters.front();
            if (phase == "stale") {
                aw::CharacterClient other(argv[2],argv[1]);
                wait_for(other, [](const auto& team) { return !team.empty(); });
                check(lead.project == project / "A", "Expected project A");
                ok(other.place(lead.id, (project / "B").string()));
                const auto old = aw::placement_of(lead);
                for (const auto& error : {window.send(lead.id,old,"Run in A",false).get(),
                    window.send(lead.id,old,"Delegate in A",true,true).get(),
                    window.assign(lead.id,old,"").get(), window.report_latest(lead.id,old).get()})
                    check(error.find("moved") != std::string::npos, "Stale action was not rejected: " + error);
                ok(other.place(lead.id, (project / "A").string()));
                check(window.send(lead.id,old,"Stale after return",true).get().find("moved") != std::string::npos,
                      "A -> B -> A lost the placement guard");
                ok(other.create("Scout", {aw::Provider::codex, "fixture", "Fixture"}, false, {}));
                const auto scout = other.snapshot()->characters.back().id;
                ok(other.place(scout,lead.project));
                auto before = wait_for(window, [](const auto& team) {
                    return team.size() == 2 && team.back().project == team.front().project;
                });
                const auto unassigned = aw::placement_of(before->characters.back());
                const auto reviewed = aw::team_placement(*before,before->characters.front());
                ok(other.assign(scout, unassigned, lead.id));
                check(window.send(scout, unassigned, "Private", false).get().find("Recipient changed") != std::string::npos,
                      "Second window silently added a recipient");
                check(window.send(lead.id, reviewed, "Stale team", true, true).get().find("Team changed") != std::string::npos,
                      "Second window silently added a worker");
                ok(window.assign(scout, aw::placement_of(window.snapshot()->characters.back()), ""));
                return 0;
            }
            if (phase == "large") {
                check_wire_bounds();
                check(state->characters.size() == 31, "Large roster was lost");
                for (const auto& c : state->characters)
                    check(c.messages.empty() && c.transcript_revision == 80, "History leaked into metadata");
                ok(window.set_worker_limit(3));
                check(window.snapshot()->worker_limit == 3, "Missing acknowledged edit");
                for (const auto* id : {"agent-30","agent-0"}) {
                    window.observe(id);
                    const auto page = wait_for(window, [&](const auto& team) {
                        for (const auto& c : team) if (c.id == id) return c.messages.size() == 80;
                        return false;
                    });
                    for (const auto& c : page->characters) {
                        if (c.id != id) check(c.messages.empty(), "Unselected transcript was sent");
                        else check(c.messages.back().text.size() == 32000 && c.messages.back().reply,
                                   "Selected transcript lost messages");
                    }
                }
                return 0;
            }
            if (phase == "slow") {
                // The peer withholds a poll until the game thread signals that
                // both operations returned. Waiting on I/O here deadlocks the test.
                window.observe("lead");
                wait_for(window, [&](const auto&) { return std::filesystem::exists(project / "polling"); });
                auto chat = window.linked_chat(project.string());
                auto limit = window.set_worker_limit(3);
                check(!window.ready_for_restart(), "Restart allowed during an unacknowledged command");
                check(chat.wait_for(0ms) != std::future_status::ready && limit.wait_for(0ms) != std::future_status::ready,
                      "Commands blocked the caller or bypassed the outstanding poll");
                for (int i=0; i<100; ++i) check(window.snapshot()->characters.size()==1, "Lost snapshot");
                std::ofstream(project / "responsive") << "ready";
                check(chat.get()=="thread", "Lookup failed");
                ok(std::move(limit));
                return 0;
            }
            if (phase == "references") {
                check(lead.running && lead.session == "busy", "Did not start with the previous runner");
                wait_for(window, [](const auto& team) {
                    return team.size() == 1 && team[0].session == "resumed" && !team[0].running;
                });
                wait_for(window, [&](const auto&) { return std::filesystem::exists(project / "verified"); });
                return 0;
            }
            if (recovery) {
                check(lead.messages.empty(), "Upgrade notice projected onto unopened history");
                window.observe("lead");
                const bool unknown = phase == "unconfirmed";
                const auto displayed = wait_for(window, [=](const auto& team) {
                    if (team.size() != 1 || team.front().messages.size() != 3) return false;
                    const auto& last = team.front().messages.back();
                    return last.from == (unknown ? "Pending confirmation" : "Unsent draft");
                });
                const auto& c = displayed->characters.front();
                check(c.messages.back().text == "Keep my text" && !c.completed_replies && !c.queued,
                      "Missing unsent text or accidental reply credit");
                const auto expected = unknown ? "Check the conversation" :
                    (phase == "unreviewed" ? "Review the report destination" : "Could not save");
                check(c.messages.front().text == "Original conversation", "Missing prior conversation");
                check(c.messages[1].text.find(expected) != std::string::npos, "Missing draft recovery reason");
                return 0;
            }
            if (phase == "upgrade") {
                ok(window.send(lead.id,aw::placement_of(lead),"Keep the first phrase",false));
                wait_for(window, [](const auto& team) {
                    return !team.empty() && !team[0].messages.empty() &&
                           team[0].messages.back().from == "You (queued during upgrade)";
                });
                std::ofstream(project / "accepted") << "saved";
                wait_for(window, [](const auto& team) {
                    return !team.empty() && !team[0].messages.empty() && team[0].messages.back().from == "You";
                });
                return 0;
            }
            check(lead.name == "Lead" && lead.messages.size() >= 2 &&
                  lead.messages[1].text.find("interrupted") != std::string::npos,
                  "Legacy interruption was not recorded");
            if (phase == "start") {
                check(!lead.running && !lead.queued && lead.session == "leader", "Stale pending flag survived");
                wait_for(window, [&](const auto&) { return window.ready_for_restart(); });
                ok(window.add_project(project));
                for (const auto* name : {"One", "Two", "Three"}) {
                    ok(window.create(name, {aw::Provider::codex, name, name}, false, {}));
                    const auto id = window.snapshot()->characters.back().id;
                    ok(window.place(id, project));
                    ok(window.assign(id, aw::placement_of(window.snapshot()->characters.back()), lead.id));
                }
                ok(window.set_worker_limit(2));
                const auto current = window.snapshot();
                ok(window.send(lead.id,aw::team_placement(*current,current->characters.front()), "Run the team", true, true));
                wait_for(window, [](const auto& team) {
                    return team[1].running && team[2].running && team[3].queued && !team[3].running;
                });
                check(!window.ready_for_restart(), "Update allowed while a teammate was queued");
                ok(window.set_worker_limit(0));
            }
            if (phase == "start" || phase == "reconnect") {
                auto running = wait_for(window, [](const auto& team) {
                    return team.size() == 4 && team[0].queued && team[1].running && team[2].running &&
                        !team[1].session.empty() && !team[2].session.empty() && team[3].running && !team[3].session.empty();
                });
                check(!window.ready_for_restart(), "Restart allowed during delegated work");
                check(!window.send(lead.id,aw::placement_of(lead), "duplicate", true, true).get().empty(), "Accepted a duplicate delegation");
                if (phase=="start") {
                    ok(window.send(lead.id,aw::placement_of(lead),"Status now",false));
                    wait_for(window, [](const auto& team) {
                        return team[0].messages.back().text=="still working" && team[0].queued &&
                               team[1].running && team[2].running && team[3].running;
                    });
                }
                std::ofstream(project / phase) << "ready";
                if (phase == "start") std::this_thread::sleep_for(30s); // Killed by the test.
                return 0; // Exercise ordinary close as well as forced termination.
            }
            auto finished = wait_for(window, [](const auto& team) {
                for (const auto& c : team) if (c.queued || c.running) return false;
                return team.size() == 4;
            });
            const auto& result = finished->characters.front();
            check(result.messages.back().reply && result.messages.back().text == "team finished" &&
                  result.session == "leader", "Lost final report or session");
            for (std::size_t i = 1; i < 4; ++i) {
                window.observe(finished->characters[i].id);
                const auto page = wait_for(window,[i](const auto& team) {
                    return team.size()==4 && !team[i].messages.empty();
                });
                const auto& c = page->characters[i];
                check(c.messages.size() == 2 && c.messages.back().reply && c.session == c.name,
                      "Missing or repeated worker result");
            }
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}
