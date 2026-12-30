#include "arguments.hpp"
#include "path_utf8.hpp"

#include "character_provider.hpp"
#include "provider_io.hpp"
#include "character_data.hpp"
#include "roster_store.hpp"
#include "delegation.hpp"
#include "island_visibility.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace aw = agent_world;
using namespace std::chrono_literals;

void check(bool passed, const std::string& message) {
    if (!passed) throw std::runtime_error(message);
}

void ok(const std::string& error) { check(error.empty(), error); }

aw::CharacterPlacement current_placement(const aw::Characters& characters, const std::string& id) {
    const auto state = characters.snapshot();
    const auto* c = aw::find_character(*state, id);
    check(c != nullptr, "Missing placement");
    return aw::team_placement(*state, *c);
}

void check_team_watch() {
    aw::Character lead;
    lead.id = "lead";
    lead.orchestrator = true;
    lead.project = "/one";
    lead.completed_replies = 15;
    aw::Character worker;
    worker.id = "bee";
    worker.project = "/two";
    worker.reports_to = lead.id;
    check(!aw::assigned_to(worker,lead),"Team spans different projects");
    worker.project = lead.project;
    check(aw::assigned_to(worker,lead),"Missing teammate");
    aw::TeamWatch watch(lead);
    check(!watch.status(lead,0).finished,"Old answer shown as the new reply");
    lead.running = true;
    lead.activity = aw::Activity::planning;
    check(watch.status(lead,0).text=="Assigning work","Planning status");
    lead.queued = true;
    lead.running = false;
    lead.activity = aw::Activity::waiting;
    ++lead.completed_replies;
    check(watch.status(lead,3).text=="3 subagents working" && !watch.status(lead,0).finished,
          "Intermediate report ended an active delegation");
    lead.queued = false;
    lead.latest = aw::EventKind::turn_stop;
    check(watch.status(lead,0).text=="Reply ready","Missing final reply");
    lead.latest = aw::EventKind::turn_failed;
    check(watch.status(lead,0).failed,"Failure mistaken for success");
}

void check_reply_count() {
    auto state = aw::roster::decode_roster(R"({"projects":[],"characters":[{"id":"bee","name":"Bee",
        "messages":[{"from":"Bee","text":"saved reply","reply":true},{"from":"You","text":"question"}]}]})");
    auto& c = state.characters.front();
    check(c.completed_replies == 1,"Legacy reply credit");
    aw::roster::tell(c,"Agent World","Run interrupted.");
    aw::roster::tell(c,"From Lead","Please review.");
    aw::roster::tell(c,"Bee","",true);
    check(c.completed_replies == 1,"Earned a reward without a reply");
    for (int i=0; i<85; ++i) aw::roster::tell(c,"Bee","Here it is",true);
    check(c.placement_revision == 0, "Legacy placement must start at revision zero");
    c.placement_revision = 17;
    c.placed_ms = 97;
    c.turn_ms = 113;
    const auto snapshot = state;
    c.progress = "working";
    check(&c.messages.front() == &snapshot.characters.front().messages.front(),
          "Progress snapshot copied an unchanged transcript");
    auto writer = snapshot;
    auto& updated = writer.characters.front();
    aw::roster::tell(updated, "Bee", "Private to the new revision", true);
    check(updated.messages.size() == 80 && updated.messages.back().text == "Private to the new revision" &&
          updated.messages.front().text == c.messages[1].text && c.messages.back().text == "Here it is" &&
          snapshot.characters.front().messages.back().text == "Here it is",
          "Transcript rollover changed the published revision");
    const auto restored = aw::roster::decode_roster(aw::roster::encode_roster(state));
    check(restored.characters.front().placement_revision == 17, "Lost placement revision on restart");
    check(restored.characters.front().placed_ms == 97,"Reopening a roster lost its idle placement time");
    check(restored.characters.front().turn_ms == 113,"Reopening a roster lost the last turn time");
    check(restored.characters.front().messages.size()==80 &&
          restored.characters.front().completed_replies==86,"Rollover or restart lost progress");
}

void check_island_activity() {
    for (const auto provider : {aw::Provider::codex, aw::Provider::claude}) {
        aw::CharacterState roster;
        auto& c = roster.characters.emplace_back();
        c.id = "saved";
        c.project = "/project";
        c.session = "thread";
        c.provider = provider;
        c.turn_ms = 10;
        c.latest = aw::EventKind::turn_stop;
        aw::Agent hook{};
        hook.provider = provider;
        hook.session_id = c.session;
        hook.status = aw::Status::working;
        hook.last_event = aw::EventKind::turn_start;
        hook.last_event_ms = 20;
        const auto project = [&] {
            aw::Snapshot snapshot{};
            snapshot.agents.push_back(hook);
            aw::add_characters_to_world(snapshot, roster);
            return snapshot.agents;
        };
        const auto active = project();
        check(active.size() == 1 && active[0].character_id == c.id &&
              active[0].status == aw::Status::working && active[0].last_event_ms == 20 &&
              active[0].last_event == aw::EventKind::turn_start,
              "A saved character erased a newer active provider turn");
        c.turn_ms = 30;
        check(project().back().status == aw::Status::idle, "An old start revived a completed turn");
        c.turn_ms = 10;
        hook.status = aw::Status::stale;
        check(project().back().status == aw::Status::idle, "A stale hook revived a character");
        hook.status = aw::Status::working;
        hook.agent_id = "child";
        const auto family = project();
        check(family.size() == 2 && family[1].status == aw::Status::idle &&
              family[1].activity == aw::Activity::waiting, "A child's turn was attributed to its parent");
        hook.status = aw::Status::ended;
        hook.last_event = aw::EventKind::subagent_stop;
        check(project().back().last_event_ms == 20,"A lead disappeared as soon as the last worker returned");
        hook.status = aw::Status::working;
        hook.last_event = aw::EventKind::turn_start;
        hook.agent_id.clear();
        hook.provider = provider == aw::Provider::codex ? aw::Provider::claude : aw::Provider::codex;
        check(project().back().status == aw::Status::idle, "Another provider activated a saved character");
        hook.provider = provider;
        hook.status = aw::Status::idle;
        hook.last_event = aw::EventKind::turn_stop;
        check(project().back().last_event_ms == 20,"Missed a newer linked idle event");
        hook.last_child_stop_ms = 25;
        check(project().back().last_event_ms == 25,
              "Filtering a completed worker reset the linked parent's idle timer");
        hook.last_child_stop_ms = 0;
        c.placed_ms = 40;
        check(project().back().last_event_ms == 40,"A stale hook hid a recently placed character");
        hook.status = aw::Status::working;
        check(project().back().status == aw::Status::working && project().back().last_event_ms == 20,
              "Re-placement interrupted an external turn");
        hook.status = aw::Status::idle;
        c.queued = true;
        check(project().back().activity == aw::Activity::queued, "Queued character appeared idle");
        c.running = true;
        c.activity = aw::Activity::writing;
        const auto live = project();
        check(live[0].status == aw::Status::working && live[0].activity == aw::Activity::writing,
              "Hook or queued follow-up masked live runner activity");
    }
}

void check_session_merge() {
    aw::Snapshot snapshot{};
    aw::CharacterState roster;
    // Observe all four providers with the same session and worker IDs.
    // Only the managed providers may be replaced by their saved characters.
    for (const auto provider : {aw::Provider::hermes, aw::Provider::openclaw}) {
        aw::Agent external{};
        external.provider = provider;
        external.session_id = "shared";
        external.project = aw::name(provider);
        external.status = aw::Status::idle;
        snapshot.agents.push_back(external);
        external.agent_id = "worker";
        external.project = "/other";
        external.status = aw::Status::working;
        snapshot.agents.push_back(external);
        check(aw::discover_models(provider, [] { return false; }).rows.empty(),
              "An observer opened a managed provider catalog");
        aw::Character observed{};
        observed.provider = provider;
        check(!aw::run_character(observed, {}, [] { return false; }, {}, {}).error.empty(),
              "An observer opened a managed provider turn");
    }
    // Same session ID on both providers. Leave an unrelated hook between
    // replaced sessions, and a worker belonging to only one of the two.
    for (const auto provider : {aw::Provider::codex, aw::Provider::claude}) {
        auto& saved = roster.characters.emplace_back();
        saved.provider = provider;
        saved.id = provider == aw::Provider::codex ? "codex" : "claude";
        saved.session = "shared";
        saved.project = "/project";
        aw::Agent parent{};
        parent.provider = provider;
        parent.session_id = saved.session;
        parent.model = saved.id + "-model";
        parent.status = aw::Status::idle;
        snapshot.agents.push_back(parent);
        if (provider == aw::Provider::codex) {
            parent.session_id = "unrelated";
            snapshot.agents.push_back(parent);
        } else {
            parent.agent_id = "worker";
            parent.status = aw::Status::working;
            snapshot.agents.push_back(parent);
        }
    }
    aw::add_characters_to_world(snapshot, roster);
    const auto& agents = snapshot.agents;
    check(snapshot.projects.size()==1 && agents.size()==8 && agents[4].session_id=="unrelated" &&
          agents[5].agent_id=="worker" && agents[5].project=="/project" &&
          agents[6].character_id=="codex" && agents[6].model=="codex-model" && !agents[6].native_children &&
          agents[7].character_id=="claude" && agents[7].model=="claude-model" && agents[7].native_children==1,
          "Indexed hook merge discarded a session or crossed provider identities");
    for (const auto i : {0, 2})
        check(agents[i].native_children == 1 && agents[i].character_id.empty() &&
              agents[i + 1].project == aw::name(agents[i].provider) &&
              agents[i + 1].provider == agents[i].provider,
              "A worker joined a different provider's island");
}

aw::Character settled(aw::Characters& characters, const std::string& id) {
    const auto deadline = std::chrono::steady_clock::now() + 35s;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto state = characters.snapshot();
        const auto* character = aw::find_character(*state, id);
        check(character != nullptr, "Character was lost");
        if (!character->queued && !character->running) return *character;
        std::this_thread::sleep_for(10ms);
    }
    throw std::runtime_error("Character failed to finish before the test deadline");
}

void reply(const aw::Character& character, const std::string& expected) {
    check(!character.messages.empty(), "Character transcript is empty");
    const auto& last = character.messages.back();
    check(last.from == character.name && last.text == expected, character.name + " last message from " + last.from + ": " + last.text);
}

void check_destination_changes(const std::filesystem::path& state, const std::string& project) {
    aw::World private_directory(state);
    aw::Characters characters(state);
    const auto create = [&](const char* name, bool lead) {
        ok(characters.create(name, {aw::Provider::codex, "fixture", "Fixture"}, lead, {}));
        const auto id = characters.snapshot()->characters.back().id;
        ok(characters.place(id, project));
        return id;
    };
    const auto lead = create("Captain", true);
    const auto worker = create("Scout", false);
    const auto replacement = create("Ranger", false);
    const auto original = current_placement(characters, worker);
    auto previous_session = original;
    previous_session.session = "old-thread";
    check(characters.send(worker, previous_session, "Deferred follow-up", false).find("Session changed")
          != std::string::npos, "Queued a follow-up in another session");
    ok(characters.assign(worker, original, lead));
    for (bool delegate : {false, true})
        check(characters.send(worker, original, "Unreviewed recipient", delegate).find("Recipient changed")
              != std::string::npos, "Stale send accepted a new report destination");
    check(!characters.assign(worker, original, "").empty(), "Lost a concurrent assignment");
    const auto team = current_placement(characters, lead);
    check(team.team == std::vector<std::string>{worker}, "Missing reviewed team");
    ok(characters.assign(worker, current_placement(characters, worker), ""));
    ok(characters.assign(replacement, current_placement(characters, replacement), lead));
    check(characters.send(lead, team, "Unreviewed swap", true, true).find("Team changed") != std::string::npos,
          "Accepted a same-size team with a different member");
    const auto snapshot = characters.snapshot();
    for (const auto& c : snapshot->characters)
        check(!aw::has_character_history(c) && !c.running && !c.queued, "Stale send queued work");
}

void check_project_boundaries(const std::filesystem::path& state,
                              const std::string& project, const std::string& other) {
    aw::World private_directory(state);
    aw::IslandVisibility visibility(state);
    check(visibility.start_solo(other), "Destination Solo view unavailable");
    std::string id;
    aw::CharacterPlacement original;
    {
        aw::Characters characters(state);
        ok(characters.create("Traveler", {aw::Provider::codex, "fail-before-session", "Fixture"}, true, {}));
        id = characters.snapshot()->characters.front().id;
        ok(characters.place(id, project));
        original = current_placement(characters, id);
        ok(characters.place(id, project));
        check(original.matches(settled(characters, id)), "Same-island refresh invalidated a draft");
        ok(characters.place(id, other));
        const auto moved = current_placement(characters, id);
        check(!characters.send(id, {project, moved.revision, {}, {}}, "Wrong project", false).empty(),
              "Matching revision alone permitted cross-project delivery");
        ok(characters.place(id, project));
        const auto returned = current_placement(characters, id);
        check(returned.revision > moved.revision && moved.revision > original.revision,
              "Moving away and back reused a placement");
        for (bool delegate : {false, true}) {
            check(!characters.send(id, original, "Stale draft", delegate).empty(), "Stale launch allowed");
        }
        check(characters.send(id, original, "Stale team", true, true).find("moved") != std::string::npos &&
              characters.report_latest(id, original).find("moved") != std::string::npos &&
              characters.assign(id, original, "").find("moved") != std::string::npos,
              "Report, team or assignment bypassed placement validation");
        check(!aw::has_character_history(settled(characters, id)), "Rejected command recorded a prompt");
        ok(characters.send(id, returned, "Private draft", false));
        const auto failed = settled(characters, id);
        check(failed.session.empty() && failed.messages.size() >= 2 &&
              failed.messages.front().text == "Private draft" && failed.latest == aw::EventKind::turn_failed,
              "Failed launch did not record a prompt and error without a session");
        check(!characters.place(id, other).empty(), "Moved history belonging to another project");
        check(visibility.roster(characters.snapshot())->characters.empty(), "Solo disclosed private history");
    }
    aw::Characters reopened(state);
    const auto saved = settled(reopened, id);
    check(saved.project == project && saved.placement_revision > original.revision && !saved.messages.empty() &&
          saved.messages.front().text == "Private draft" && !reopened.place(id, other).empty(),
          "Restart forgot placement or history");
    ok(reopened.duplicate(id));
    const auto copy = reopened.snapshot()->characters.back().id;
    ok(reopened.place(copy, other));
    const auto solo = visibility.roster(reopened.snapshot());
    check(solo->characters.size() == 1 && solo->characters.front().id == copy &&
          !aw::has_character_history(solo->characters.front()), "Solo exposed the original transcript via a clone");
}

void verify_early_report(aw::Characters& characters, const std::string& project) {
    std::string lead;
    for (const auto model : {"team-lead", "early-worker", "late-worker"}) {
        ok(characters.create(model, {aw::Provider::codex, model, model}, lead.empty(), {}));
        const auto id = characters.snapshot()->characters.back().id;
        ok(characters.place(id, project));
        if (lead.empty()) lead = id;
        else ok(characters.assign(id, current_placement(characters, id), lead));
    }
    ok(characters.send(lead, current_placement(characters, lead), "Run both workers", true, true));
    const auto slow = characters.snapshot()->characters.back().id;
    const auto wait_for = [&](auto ready) {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!ready(*characters.snapshot())) {
            check(std::chrono::steady_clock::now() < deadline, "Lead did not receive input during delegated work");
            std::this_thread::sleep_for(10ms);
        }
    };
    wait_for([&](const auto& state) { return aw::find_character(state, slow)->running; });
    ok(characters.send(lead, current_placement(characters, lead), "Status while workers run", false));
    wait_for([&](const auto& state) {
        const auto* latest = aw::latest_character_reply(*aw::find_character(state, lead));
        return latest && latest->text == "reviewed early result" && aw::find_character(state, slow)->running;
    });
    std::ofstream(aw::path_from_utf8(project) / "release-last-worker") << "ready";
    reply(settled(characters, lead), "combined both reports");
}

// Installed CLI probe. The Python driver checks private provider records and
// stops us once template expansion is visible, before a model can reply.
void probe_references(const std::filesystem::path& state, const std::string& project, bool delegate,
                      const std::string& skill) {
    aw::Characters characters(state);
    for (const auto provider : {aw::Provider::codex, aw::Provider::claude}) {
        const bool codex = provider == aw::Provider::codex;
        const std::string model = codex ? "gpt-6.2-astra" : "sonnet";
        ok(characters.create(codex ? "Codex" : "Claude", {provider,model,model}, true, {}));
        const auto id = characters.snapshot()->characters.back().id;
        ok(characters.place(id,project));
        const auto prompt = (codex ? "$" : "/") + skill +
            " Review @source.txt and @\"plan doc.txt\"";
        const auto placement = current_placement(characters, id);
        ok(characters.send(id, placement, prompt, delegate));
        ok(characters.send(id, placement, prompt + " again", delegate));
    }
    const auto deadline = std::chrono::steady_clock::now()+20s;
    while (!std::filesystem::exists(state / "stop")) {
        check(std::chrono::steady_clock::now() < deadline,"Reference probe timed out");
        std::this_thread::sleep_for(50ms);
    }
}

// The following checks use only the offline stdio peers and private rosters.
std::string fixture_character(aw::Characters& characters, const std::string& project,
                              const std::string& name, const std::string& model = "sonnet") {
    const auto provider = model == "sonnet" ? aw::Provider::claude : aw::Provider::codex;
    ok(characters.create(name, {provider, model, name}, false, {}));
    const auto id = characters.snapshot()->characters.back().id;
    ok(characters.place(id, project));
    return id;
}

void check_provider_diagnostics(const std::filesystem::path& state, const std::string& project) {
    std::string id;
    {
        aw::Characters characters(state);
        id = fixture_character(characters, project, "Diagnostic");
        for (const auto* prompt : {"diagnostic-tail", "diagnostic-invalid", "diagnostic-head"}) {
            ok(characters.send(id, current_placement(characters, id), prompt, false));
            const auto c = settled(characters, id);
            check(c.latest == aw::EventKind::turn_failed && c.completed_replies == 0,
                  "Counted a diagnostic as an answer");
        }
#ifdef AGENT_WORLD_PORTABLE
        const auto before = characters.snapshot();
        check(!characters.create("bad\xff", {aw::Provider::claude, "sonnet", "Fixture"}, false, {}).empty(),
              "Portable serializer accepted a malformed UTF-8 roster");
        check(characters.snapshot() == before, "Published an unreadable replacement roster");
#endif
    }
    aw::Characters reopened(state);
    const auto c = settled(reopened, id);
    check(c.messages.size() == 6 && c.messages[1].text == std::string(2047, '0') &&
          c.messages[3].text == "left\xef\xbf\xbdright" && c.messages[5].text == std::string(2047, 'x'),
          "A split scalar or malformed stderr damaged saved conversation history");
}

void check_resume_identity(const std::filesystem::path& state, const std::string& project) {
    const auto mismatch = aw::path_from_utf8(project) / ".mismatch-on-resume";
    for (const std::string provider : {"codex", "claude"}) {
        std::string id;
        const auto expected = provider + "-fixture-session";
        {
            aw::Characters characters(state);
            id = fixture_character(characters, project, provider, provider == "codex" ? "gpt-6.2-astra" : "sonnet");
            ok(characters.send(id, current_placement(characters, id), "First turn", false));
            const auto first = settled(characters, id);
            check(first.session == expected, "Missing initial session");
            std::ofstream(mismatch).put('1');
            ok(characters.send(id, current_placement(characters, id), "Resume mismatch", false));
            const auto rejected = settled(characters, id);
            std::filesystem::remove(mismatch);
            check(rejected.latest == aw::EventKind::turn_failed && rejected.session == first.session &&
                  rejected.reported_model == first.reported_model && rejected.completed_replies == 1,
                  provider + ": a rejected resume changed the character's identity or credited a reply");
        }
        aw::Characters reopened(state);
        check(settled(reopened, id).session == expected, provider + ": bad resume persisted across restart");
        ok(reopened.send(id, current_placement(reopened, id), "Follow up", false));
        reply(settled(reopened, id), provider + " reply");
    }
}

void check_isolated_planning(const std::filesystem::path& state, const std::string& project) {
    aw::Characters characters(state);
    ok(characters.create("Planner", {aw::Provider::claude, "sonnet", "Fixture"}, true, {}));
    const auto planner = characters.snapshot()->characters.front().id;
    ok(characters.place(planner, project));
    const auto member = fixture_character(characters, project, "Member");
    ok(characters.assign(member, current_placement(characters, member), planner));
    ok(characters.send(planner, current_placement(characters, planner), "Plan while receiving a follow-up", true, true));
    ok(characters.send(planner, current_placement(characters, planner), "Status during planning", false));
    const auto lead = settled(characters, planner);
    check(settled(characters, member).completed_replies == 1, "A live follow-up replaced the assigned plan");
    reply(lead, "Team synthesis done");
    check(lead.completed_replies == 2 && std::count_if(lead.messages.begin(), lead.messages.end(),
          [](const auto& m) { return m.reply && m.text == "Status delivered"; }) == 1,
          "Lost the queued follow-up or credited the planning JSON");

    ok(characters.send(planner, current_placement(characters, planner), "Missing assignment reply", true, true));
    const auto until = std::chrono::steady_clock::now() + 5s;
    while (!aw::find_character(*characters.snapshot(), member)->running) {
        check(std::chrono::steady_clock::now() < until, "The second assignment did not start");
        std::this_thread::sleep_for(10ms);
    }
    ok(characters.send(member, current_placement(characters, member), "Status of assignment", false));
    check(settled(characters, member).latest == aw::EventKind::turn_failed,
          "An answer to a status question satisfied an unanswered assignment");
    reply(settled(characters, planner), "Missing assignment noted");
}

void check_reply_routing(const std::filesystem::path& state, const std::string& project) {
    aw::Characters characters(state);
    const auto lead = fixture_character(characters, project, "Lead");
    const auto courier = fixture_character(characters, project, "Courier");
    const auto observer = fixture_character(characters, project, "Observer");
    ok(characters.send(courier, current_placement(characters, courier), "Ignore stale results", false));
    const auto actual = settled(characters, courier);
    reply(actual, "Actual answer");
    check(actual.completed_replies == 1 && actual.messages.size() == 2,
          "Credited or displayed a duplicate or mismatched result");
    ok(characters.assign(courier, current_placement(characters, courier), lead));
    ok(characters.assign(lead, current_placement(characters, lead), observer));
    for (const std::string mode : {"Route separately", "Route together", "Route reversed", "Route legacy",
                                   "Route legacy together"}) {
        const auto before = settled(characters, lead).messages.size();
        ok(characters.send(courier, current_placement(characters, courier), mode, false));
        ok(characters.send(courier, current_placement(characters, courier), "Status during delivery", false));
        const auto worker = settled(characters, courier);
        check(worker.latest == aw::EventKind::turn_stop, "Live follow-up failed");
        const auto recipient = settled(characters, lead);
        std::vector<std::string> reports;
        for (auto i = before; i < recipient.messages.size(); ++i) {
            const auto& m = recipient.messages[i];
            if (m.from == "Courier") reports.push_back(m.text.substr(m.text.rfind('\n') + 1));
        }
        std::sort(reports.begin(), reports.end());
        const auto expected = mode.find("together") != mode.npos ? std::vector<std::string>{"Combined response"} :
            std::vector<std::string>{"Implemented the feature, tests failed", "Status delivered"};
        check(reports == expected, mode + ": lost a direct response or forwarded a merged response twice");
        check(settled(characters, observer).messages.empty(), "A report review triggered another report");
    }

    // A review can join a user turn, and a user steer can join a review turn.
    // A response to the review alone must never propagate to the next hop.
    ok(characters.send(lead, current_placement(characters, lead), "Await a report", false));
    ok(characters.send(courier, current_placement(characters, courier), "Request review", false));
    settled(characters, courier);
    settled(characters, lead);
    ok(characters.send(courier, current_placement(characters, courier), "Request live review", false));
    settled(characters, courier);
    ok(characters.send(lead, current_placement(characters, lead), "Status during review", false));
    settled(characters, lead);
    const auto destination = settled(characters, observer);
    std::vector<std::string> forwarded;
    for (const auto& message : destination.messages) {
        if (message.from == "Lead") forwarded.push_back(message.text.substr(message.text.rfind('\n') + 1));
    }
    check(forwarded == std::vector<std::string>{"Initial user answer", "Live user answer"},
          "Forwarded a report-only review or lost a user answer during review");
}

void check_background_completion(const std::filesystem::path& state, const std::string& project) {
    aw::Characters characters(state);
    const auto lead = fixture_character(characters, project, "Recipient");
    const auto worker = fixture_character(characters, project, "Worker");
    ok(characters.assign(worker, current_placement(characters, worker), lead));
    for (const std::string prompt : {"worker-missing", "worker-mismatch", "worker-no-final",
                                     "worker-failed", "worker-stopped"}) {
        ok(characters.send(worker, current_placement(characters, worker), prompt, false));
        const auto c = settled(characters, worker);
        check(c.latest == aw::EventKind::turn_failed && !aw::latest_character_reply(c) &&
              c.completed_replies == 0, prompt + ": Claude credited an incomplete delegation");
        const auto partial = prompt == "worker-stopped" ? "Stopped early" : "Waiting for worker";
        check(c.messages.size() >= 3 && c.messages[c.messages.size()-2].text.find(partial) != std::string::npos &&
              c.messages.back().text.find("background") != std::string::npos,
              prompt + ": Claude lost the partial result or omitted the incomplete-work warning");
        check(settled(characters, lead).messages.empty(), "Forwarded an incomplete worker report");
    }
    ok(characters.assign(worker, current_placement(characters, worker), {}));
    ok(characters.send(worker, current_placement(characters, worker), "worker-complete", false));
    const auto done = settled(characters, worker);
    reply(done, "Worker finished");
    check(done.completed_replies == 1, "Credited a temporary waiting message as a second reply");
}

void check_provider_line_limit(const std::filesystem::path& state, const std::string& project) {
    std::string oversized;
    {
        aw::Characters characters(state);
        for (const std::string model : {"resume-under", "resume-at", "resume-over"}) {
            const auto id = fixture_character(characters, project, model, model);
            const auto placement = current_placement(characters, id);
            ok(characters.send(id, placement, "Start", false));
            reply(settled(characters, id), "bounded reply");
            ok(characters.send(id, placement, "Prompt to retry", false));
            const auto c = settled(characters, id);
            if (model != "resume-over") {
                reply(c, "bounded reply");
                continue;
            }
            oversized = id;
            check(c.latest == aw::EventKind::turn_failed && c.completed_replies == 1 &&
                  c.messages.back().text.find("2 MiB") != std::string::npos,
                  "Oversized thread/resume did not report its limit");
            check(!std::filesystem::exists(aw::path_from_utf8(project) / ".oversize-turn-started"),
                  "Sent a turn after an oversized response");
        }
    }
    aw::Characters reopened(state);
    const auto c = settled(reopened, oversized);
    check(c.messages.size() == 4 && c.messages[2].from == "You" && c.messages[2].text == "Prompt to retry",
          "The oversized resume response lost the prompt on restart");
}

void check_store_ownership(const std::filesystem::path& directory) {
    aw::roster::Store observer(directory);
    check(!observer.save({}), "Store wrote without a lock");
    {
        aw::roster::Store owner(directory);
        check(owner.try_acquire() && owner.try_acquire(), "Could not retain the writer lock");
        aw::CharacterState original;
        original.worker_limit = 2;
        check(owner.save(original), "Owner could not save the roster");
        check(!observer.try_acquire() && !observer.save({}) && observer.read().worker_limit == 2,
              "A second window could overwrite the roster");
    }
    check(observer.try_acquire() && observer.read().worker_limit == 2 && observer.save({}),
          "Observer could not take over when the owner closed");
}

void check_reply_recovery(const std::filesystem::path& state, bool close_immediately) {
    namespace fs = std::filesystem;
    const auto file = state / "characters.json";
    const auto project = state / "project";
    const auto started = project / "limit-first";
    std::string id;
    {
        aw::Characters characters(state);
        fs::create_directory(project);
        std::ofstream(project / "AGENTS.md") << "Fixture project";
        id = fixture_character(characters, aw::path_utf8(project), "Recovery");
        ok(characters.send(id, current_placement(characters, id), "limit-first", false));
        const auto started_by = std::chrono::steady_clock::now() + 5s;
        while (!fs::exists(started)) {
            check(std::chrono::steady_clock::now() < started_by, "Recovery fixture did not start");
            std::this_thread::sleep_for(10ms);
        }
        // The accepted prompt is on disk. Force the final write to fail only
        // after the provider starts. A second invocation would recreate started.
        fs::remove(started);
        fs::rename(file, state / "pending.backup");
        fs::create_directory(file);
        std::ofstream(project / "release-first") << "finish";
        reply(settled(characters, id), "limit-first");
        const auto dirty = characters.snapshot();
        check(dirty->save_pending && !dirty->storage_error.empty(), "Missing save error for a completed turn");
        check(!characters.restyle(id, {2,1,2,0,0}).empty() && characters.snapshot() == dirty,
              "Failed user edit replaced the unsaved response");
        fs::remove(file);
        if (!close_immediately) {
            const auto saved_by = std::chrono::steady_clock::now() + 5s;
            while (!characters.snapshot()->storage_error.empty()) {
                check(std::chrono::steady_clock::now() < saved_by, "Completed reply was never retried");
                std::this_thread::sleep_for(20ms);
            }
            check(!characters.snapshot()->save_pending && fs::is_regular_file(file),
                  "Cleared the storage error before the roster was saved");
        }
    }
    aw::Characters reopened(state);
    const auto c = settled(reopened, id);
    reply(c, "limit-first");
    check(c.messages.size() == 2 && c.completed_replies == 1 && c.appearance == aw::Appearance{} &&
          !fs::exists(started), "Recovery repeated a turn or persisted a rejected edit");
}

void check_failed_edits(const std::filesystem::path& state, const std::string& project, const std::string& other) {
    namespace fs = std::filesystem;
    const auto cwd = aw::path_from_utf8(project);
    const auto file = state / "characters.json";
    const auto backup = state / "characters.backup";
    std::string idle, reporter;
    {
        aw::World private_directory(state);
        fs::copy_file(state.parent_path() / "codex-project-links.tsv", state / "codex-project-links.tsv");
        aw::Characters characters(state);
        ok(characters.set_worker_limit(1));
        const auto first = fixture_character(characters, project, "First");
        const auto second = fixture_character(characters, project, "Second");
        idle = fixture_character(characters, project, "Idle");
        reporter = fixture_character(characters, project, "Worker");
        ok(characters.send(reporter, current_placement(characters, reporter), "First turn", false));
        reply(settled(characters, reporter), "claude reply");
        ok(characters.send(first, current_placement(characters, first), "limit-first", false));
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!fs::exists(cwd / "limit-first")) {
            check(std::chrono::steady_clock::now() < deadline, "First worker did not start");
            std::this_thread::sleep_for(10ms);
        }
        ok(characters.send(second, current_placement(characters, second), "limit-second", false));
        const auto before = characters.snapshot();
        check(aw::find_character(*before, second)->queued, "Second worker did not queue");
        // Rename cannot atomically replace a directory, even for a privileged user.
        fs::rename(file, backup);
        fs::create_directory(file);
        const auto rejected = [&](const std::string& error) {
            check(error.find("Could not save") != std::string::npos, "Expected a save failure, got " + error);
            check(characters.snapshot() == before, "Published a rejected edit");
        };
        rejected(characters.set_worker_limit(0));
        rejected(characters.create("Ghost", {aw::Provider::claude, "sonnet", "Fixture"}, false, {}));
        rejected(characters.restyle(idle, {3,1,2,0,4}));
        rejected(characters.add_project(aw::path_from_utf8(other)));
        rejected(characters.place(idle, other));
        rejected(characters.assign(idle, current_placement(characters, idle), first));
        rejected(characters.duplicate(idle));
        rejected(characters.send(idle, current_placement(characters, idle), "Do not send", false));
        rejected(characters.report_latest(reporter, current_placement(characters, reporter)));
        fs::remove(file);
        fs::rename(backup, file);
        ok(characters.restyle(first, {2,1,2,0,0}));
        std::this_thread::sleep_for(200ms);
        check(!fs::exists(cwd / "limit-second") && aw::find_character(*characters.snapshot(), second)->queued,
              "Failed worker limit change started a second provider");
        std::ofstream(cwd / "release-first") << "ready";
        reply(settled(characters, first), "limit-first");
        reply(settled(characters, second), "limit-second");
        check(settled(characters, idle).messages.empty() && !fs::exists(cwd / ".fixture-report-queued"),
              "A rejected send or report reached a provider");
    }
    aw::Characters reopened(state);
    const auto saved = reopened.snapshot();
    const auto c = settled(reopened, idle);
    check(saved->worker_limit == 1 && saved->characters.size() == 4 && saved->projects.size() == 1 &&
          c.reports_to.empty() && c.project == project && c.placement_revision == 1 &&
          c.appearance == aw::Appearance{} && c.messages.empty() && settled(reopened, reporter).messages.size() == 2,
          "A later successful save persisted an earlier rejected edit");
}

// Optional Release measurement. Time only a progress snapshot, excluding
// provider I/O, encoding and UI work. Never use wall time as a test gate.
void benchmark_snapshots() {
    using Clock = std::chrono::steady_clock;
    for (int count : {1, 32, 64}) {
        aw::CharacterState state;
        for (int i = 0; i < count; ++i) {
            auto& c = state.characters.emplace_back();
            c.id = std::to_string(i);
            for (int j = 0; j < 80; ++j) c.messages.append({"reply", std::string(8192, 'x'), true});
        }
        std::shared_ptr<const aw::CharacterState> published;
        std::array<double, 21> times{};
        for (std::size_t i = 0; i < times.size(); ++i) {
            state.characters.front().progress = "test #" + std::to_string(i);
            const auto start = Clock::now();
            std::atomic_store(&published, std::make_shared<const aw::CharacterState>(state));
            times[i] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        }
        std::sort(times.begin(), times.end());
        std::cout << count << " characters, 80 messages of 8192 bytes each, "
                  << times[10] << " ms median, " << times[19] << " ms p95\n";
    }
}

void check_provider_progress(const std::string& project) {
    for (auto provider : {aw::Provider::codex, aw::Provider::claude}) {
        const bool codex = provider == aw::Provider::codex;
        aw::Character c;
        c.provider = provider;
        c.model = codex ? "gpt-6.2-astra" : "sonnet";
        c.project = project;
        std::vector<std::string> cues;
        auto result = aw::run_character(c, {"Progress probe", false, true}, [] { return false; },
            [](bool) { return aw::CharacterInput{}; }, [&](const auto& state, const std::string& message) {
                check(message.find("hidden fixture input") == std::string::npos, "Raw tool inputs reached progress");
                if (state.activity == aw::Activity::tool || state.activity == aw::Activity::waiting)
                    cues.push_back(message);
            });
        check(result.error.empty() && result.answer == (codex ? "Codex done" : "Claude done"),
              "An unrelated event closed a provider turn: " + result.error);
        const auto expected = codex ?
            std::vector<std::string>{"Running a command", "Editing project files", "Using an MCP tool",
                                     "Coordinating subagents"} :
            std::vector<std::string>{"Using a project tool", "Waiting for 2 background agents"};
        for (const auto& cue : expected)
            check(std::find(cues.begin(), cues.end(), cue) != cues.end(), "Missing provider cue: " + cue);
    }
}

void check_provider_launch(const std::string& mode, const std::string& project) {
    const auto canceled = [] { return false; };
    if (mode == "native") {
        bool received = false;
        const auto result = aw::provider::run_process("codex", project, {"--native-probe"}, canceled,
            [&](aw::provider::Record row) { received = row.flag("native"); });
        check(result.ok && received, "Failed native CLI discovery");
        return;
    }
    for (auto provider : {aw::Provider::codex, aw::Provider::claude}) {
        auto result = aw::discover_models(provider, canceled);
        if (mode == "missing") {
            check(result.rows.empty() && result.diagnostic.find("runtime") != std::string::npos,
                  "Missing interpreter produced no startup guidance");
            continue;
        }
        check(!result.rows.empty(), "Could not discover models from a GUI launch");
        aw::Character c;
        c.provider = provider;
        c.model = provider == aw::Provider::codex ? "gpt-6.2-astra" : "sonnet";
        c.project = project;
        const auto turn = aw::run_character(c, {"First turn", false, true}, canceled,
            [](bool) { return aw::CharacterInput{}; }, [](const auto&, const auto&) {});
        check(turn.error.empty() && turn.answer == std::string(aw::name(provider)) + " reply",
              "Could not run the fallback CLI: " + turn.error);
    }
}

int main(int argc, char** raw) {
    const auto argv = aw::arguments(argc, raw);
    try {
        if (argc == 2 && argv[1] == "--native-probe") {
            std::cout << R"({"native":true})" << '\n';
            return 0;
        }
        if (argc == 4 && argv[1] == "--probe-launch") {
            check_provider_launch(argv[2], argv[3]);
            return 0;
        }
        if (argc == 2 && argv[1] == "--benchmark") {
            benchmark_snapshots();
            return 0;
        }
        if ((argc == 5 || argc == 6) && argv[1] == "--probe-references") {
            probe_references(aw::path_from_utf8(argv[2]),argv[3],argv[4] == "delegate",
                             argc == 6 ? argv[5] : "aw-check");
            return 0;
        }
        check(argc == 4 || argc == 5, "Expected scratch state and two project folders");
        check_island_activity();
        check_session_merge();
        check_reply_count();
        check_team_watch();
        const auto state = aw::path_from_utf8(argv[1]);
        const std::string project = argv[2], other = argv[3];
        const bool real_providers = argc == 5;
        aw::CharacterModel astra{aw::Provider::codex, "gpt-6.2-astra", "Astra"};
        aw::CharacterModel sonnet{aw::Provider::claude, "sonnet", "Sonnet"};
        if (!real_providers) {
            check_store_ownership(state / "ownership");
            check_reply_recovery(state / "result-retry", false);
            check_reply_recovery(state / "result-shutdown", true);
            check_project_boundaries(state / "placement-tests", project, other);
            check_destination_changes(state / "destination-tests", project);
            check_provider_progress(project);
            check_provider_diagnostics(state / "diagnostics", project);
            check_resume_identity(state / "resume", project);
            check_isolated_planning(state / "planning", project);
            check_reply_routing(state / "routing", project);
            check_background_completion(state / "background", project);
            check_provider_line_limit(state / "line-limit", project);
            check_failed_edits(state / "failed-edits", project, other);
            const auto codex = aw::discover_models(aw::Provider::codex, [] { return false; }).rows;
            const auto claude = aw::discover_models(aw::Provider::claude, [] { return false; }).rows;
            check(codex.size() == 2 && codex[0].id == "new-model-99" &&
                  codex[1].recommended && codex[1].id == astra.id, "Codex model list or pagination failed");
            check(claude.size() == 3 && claude[0].recommended && claude[1].id == sonnet.id &&
                  claude[1].resolved == "claude-test" && claude[2].id == "claude-new[1m]",
                  "Claude model aliases or context suffix lost");
            astra = codex[1];
            sonnet = claude[1];
        }
        std::unique_ptr<aw::Characters> viewer;
        std::string leader, member, saved_session;
        const aw::Appearance custom{6,3,5,1,7,2,3,3};
        const aw::Appearance updated{4,1,2,3,10,1,4,2};
        {
            aw::Characters characters(state);
            ok(characters.create("Lead", astra, true, custom));
            ok(characters.create("Worker", sonnet, false, custom));
            ok(characters.create("Other", astra, false, updated));
            const auto roster = characters.snapshot();
            leader = roster->characters.at(0).id;
            member = roster->characters.at(1).id;
            const auto outside = roster->characters.at(2).id;
            check(roster->characters[0].appearance == roster->characters[1].appearance &&
                  !(roster->characters[0].appearance == roster->characters[2].appearance),
                  "A provider or model determined the appearance");
            check(!characters.restyle(leader, {-1,2,3,1,1}).empty(), "Accepted invalid appearance");
            check(!characters.restyle(leader, {0,1,1,0,10,0,0,4}).empty(), "Invalid finish accepted");
            check(!characters.send(leader, {}, "Unplaced", false).empty(), "Unplaced character could run");
            check(!characters.place(leader, "/").empty(), "The disk root became a project");
            ok(characters.add_project(aw::path_from_utf8(project)));
            ok(characters.place(leader, project));
            ok(characters.place(member, project));
            ok(characters.place(outside, other));
            const auto placed = settled(characters,leader);
            const auto lead_placement = aw::placement_of(placed);
            const auto member_placement = current_placement(characters, member);
            check(placed.placed_ms >= placed.created_ms && placed.placed_ms > 0 && !placed.turn_ms,
                  "Placement did not refresh idle time or faked a provider turn");
            check(!characters.assign(leader, lead_placement, outside).empty(), "Cross-project routing succeeded");

            ok(characters.send(leader, lead_placement, "First turn", false));
            auto first = settled(characters, leader);
            reply(first, "codex reply");
            saved_session = first.session;
            check(!saved_session.empty(), "Codex session ID missing");
            check(!characters.place(leader, other).empty(), "Moved an existing session into another project");
            ok(characters.send(leader, lead_placement, "Follow up", false));
            auto resumed = settled(characters, leader);
            reply(resumed, "codex reply");
            check(resumed.session == saved_session, "Codex follow-up did not resume the session");

            ok(characters.send(member, member_placement, "First turn", false));
            auto worker = settled(characters, member);
            reply(worker, "claude reply");
            check(!worker.session.empty() && !worker.reported_model.empty(), "Claude session metadata missing");
            ok(characters.send(member, member_placement, "Follow up", false));
            auto next = settled(characters, member);
            reply(next, "claude reply");
            check(next.session == worker.session, "Claude follow-up did not resume the session");

            const auto before = aw::find_character(*characters.snapshot(),leader)->transcript_revision;
            check(!characters.send(leader, lead_placement, "Empty roster",true,true).empty() &&
                  aw::find_character(*characters.snapshot(),leader)->transcript_revision == before,
                  "An empty assigned team silently sent a native request");
            if (!real_providers) {
                ok(characters.send(leader, lead_placement, "Native team check", true));
                reply(settled(characters,leader),"codex native request");
                ok(characters.send(member, member_placement, "Native team check", true));
                reply(settled(characters,member),"claude native request");
                for (const auto& id : {leader, member}) {
                    const auto placement = current_placement(characters, id);
                    // Verify both transport paths using only the offline peers.
                    const auto mentions = std::string(id == leader ? "$aw-tools:check $aw-tools:off" : "/check") +
                        " @\"docs/café plan.md\" @src/main.cpp#L2 https://example.org/a?q=1&b=2";
                    ok(characters.send(id, placement, mentions,false));
                    const auto delivered = settled(characters,id);
                    reply(delivered,"references received");
                    check(delivered.messages.at(delivered.messages.size()-2).text == mentions,
                          "Reference prompt changed in history");
                    ok(characters.send(id, placement, mentions,true));
                    reply(settled(characters,id),"delegated references received");
                    for (const bool delegate : {false,true}) {
                        ok(characters.send(id, placement, delegate ? "Delegated Live input" : "Live input", true));
                        for (int n=0; n<300 && !aw::find_character(*characters.snapshot(),id)->running; ++n)
                            std::this_thread::sleep_for(10ms);
                        const auto text = delegate ? mentions : "Follow up while busy\n"+mentions;
                        ok(characters.send(id, placement, text,delegate));
                        const auto live = settled(characters, id);
                        reply(live, "steered");
                        if (id==member) check(live.messages.at(live.messages.size()-2).text=="first", "Lost initial Claude result");
                        check(live.messages.at(live.messages.size()-(id==member ? 3 : 2)).text==text,
                              "Steering instructions leaked into user history");
                    }
                }
                const std::string skills = "`echo $inline` $check $check $aw-tools:check $aw-tools:check "
                                           "$disabled $missing $bad\n```\n$fenced\n```";
                ok(characters.send(leader, lead_placement, skills,false));
                reply(settled(characters,leader),"skill list checked");
                ok(characters.send(leader, lead_placement, "Finish during discovery",false));
                ok(characters.send(leader, lead_placement, skills,false));
                const auto resumed_skill = settled(characters,leader);
                reply(resumed_skill,"skill list checked");
                check(resumed_skill.messages.at(resumed_skill.messages.size()-2).text=="finished before lookup",
                      "Lost or repeated a skill follow-up when the previous turn finished during discovery");
                std::ofstream(aw::path_from_utf8(project) / ".no-skills-api") << "unsupported";
                ok(characters.send(leader, lead_placement, skills,false));
                reply(settled(characters,leader),"skill list checked");
                check(characters.snapshot()->exchanges.empty(),"Native request fabricated a roster handoff");
            } else {
                // The loopback endpoint checks actual Claude template expansion.
                for (const auto command : {"/aw-check", "/aw:review"}) {
                    for (bool delegate : {false,true}) {
                        const auto text = std::string(command) + (delegate ? " delegate" : " send") + " \"two words\"";
                        ok(characters.send(member, member_placement, text,delegate));
                        const auto result = settled(characters,member);
                        reply(result,"claude reply");
                        check(result.messages.at(result.messages.size()-2).text == text && result.session == worker.session,
                              "Claude command changed in history or started a fresh session");
                    }
                }
            }
            ok(characters.assign(member, current_placement(characters, member), leader));
            check(!characters.assign(leader, current_placement(characters, leader), member).empty(), "Created a reporting loop");
            if (!real_providers) {
                ok(characters.send(member, current_placement(characters, member), "Report work", false));
                const auto reported = settled(characters, member);
                check(reported.messages.back().text == "Reported to Lead.", "Worker report was not queued");
                const auto report = settled(characters, leader);
                reply(report, "codex received report");
                ok(characters.send(leader, current_placement(characters, leader), "Native team check", true));
                reply(settled(characters,leader),"codex native request");
                ok(characters.send(leader, current_placement(characters, leader), "Delegate a task", true, true));
                const auto team_result = settled(characters, leader);
                reply(team_result, "codex synthesized team reports");
                reply(settled(characters, member), "claude completed delegated work");
                check(team_result.messages.at(team_result.messages.size() - 3).from == "From Worker",
                      "Missing worker report in the leader's transcript");
                const auto events=characters.snapshot()->exchanges;
                check(events.size()==3 && events[0].report && !events[1].report && events[2].report &&
                      events[1].from==leader && events[2].to==leader && events[2].from==member,
                      "Report, delegation or synthesis animation event missing");
                ok(characters.assign(member, current_placement(characters, member), "@codex"));
                ok(characters.send(member, current_placement(characters, member), "Report to the linked chat", false));
                const auto external = settled(characters, member);
                check(external.latest == aw::EventKind::turn_stop &&
                      external.messages.back().text == "Report queued for the linked Codex chat.",
                      "Linked chat queue did not receive the report");
                ok(characters.assign(member, current_placement(characters, member), leader));
                ok(characters.report_latest(member, current_placement(characters, member)));
                auto forwarded = settled(characters, member);
                check(forwarded.latest == aw::EventKind::turn_stop &&
                      forwarded.messages.back().text.find("Codex queued the report and could not resume") == 0,
                      "Successful enqueue with failed resume was not shown clearly");
                check(aw::latest_character_reply(forwarded)->text == "claude reply",
                      "Forwarding sent a status message instead of the last reply");
                const auto failure = aw::path_from_utf8(project) / ".fixture-queue-failure";
                std::ofstream(failure).put('1');
                ok(characters.report_latest(member, current_placement(characters, member)));
                const auto rejected = settled(characters, member);
                std::filesystem::remove(failure);
                check(rejected.latest == aw::EventKind::turn_failed &&
                      rejected.messages.back().text.find("fixture queue unavailable") != std::string::npos,
                      "Queue rejection was not reported as a failed turn");
                check(rejected.completed_replies == forwarded.completed_replies &&
                      aw::latest_character_reply(rejected)->text == "claude reply",
                      "Failed delivery changed reply credit or lost the original answer");
                for (const auto& receiver : {leader, member}) {
                    const auto sender = receiver == leader ? member : leader;
                    ok(characters.assign(receiver, current_placement(characters, receiver), ""));
                    ok(characters.assign(sender, current_placement(characters, sender), receiver));
                    ok(characters.send(receiver, current_placement(characters, receiver), "Receive a report while busy", true));
                    const bool interrupt_save = receiver == leader;
                    ok(characters.send(sender, current_placement(characters, sender),
                                       interrupt_save ? "Delay report for recovery" : "Report work", false));
                    namespace fs = std::filesystem;
                    const auto cwd = aw::path_from_utf8(project);
                    const auto roster_file = state / "characters.json";
                    if (interrupt_save) {
                        const auto deadline = std::chrono::steady_clock::now() + 6s;
                        while (!fs::exists(cwd / "sender-ready") || !fs::exists(cwd / "recipient-ready")) {
                            check(std::chrono::steady_clock::now() < deadline, "Live report fixtures did not start");
                            std::this_thread::sleep_for(10ms);
                        }
                        fs::rename(roster_file, state / "report.backup");
                        fs::create_directory(roster_file);
                        std::ofstream(cwd / "release-report") << "finish";
                    }
                    settled(characters, sender);
                    if (interrupt_save) {
                        check(characters.snapshot()->save_pending, "Report save failure did not reach the scheduler");
                        std::this_thread::sleep_for(350ms);
                        check(!fs::exists(cwd / "received-report"), "Live recipient took an unsaved report");
                        fs::remove(roster_file);
                        const auto deadline = std::chrono::steady_clock::now() + 6s;
                        while (characters.snapshot()->save_pending || !fs::exists(cwd / "received-report")) {
                            check(std::chrono::steady_clock::now() < deadline, "Saved report was never delivered");
                            std::this_thread::sleep_for(10ms);
                        }
                    }
                    ok(characters.send(receiver, current_placement(characters, receiver), "Status after report", false));
                    const auto finished = settled(characters, receiver);
                    reply(finished, "received both messages");
                    check(std::count_if(finished.messages.begin(), finished.messages.end(), [&](const auto& m) {
                        return m.reply == (receiver == leader) && m.text == "first reply";
                    }) == 1, "Lost or repeated the reply preceding report admission");
                }
                ok(characters.assign(leader, current_placement(characters, leader), ""));
                ok(characters.assign(member, current_placement(characters, member), leader));
            }
            viewer = std::make_unique<aw::Characters>(state);
            check(!viewer->snapshot()->storage_error.empty(), "Two roster writers active");
            check(!viewer->create("Blocked", astra, false, custom).empty(), "Viewer created a character");
            check(!viewer->send(leader, current_placement(*viewer, leader), "Blocked", false).empty(), "Viewer launched a prompt");
            check(!viewer->restyle(leader, updated).empty(), "Viewer mutated an existing character");
            ok(characters.restyle(leader, updated));
            aw::Snapshot projected{};
            aw::Agent hook_agent{};
            hook_agent.provider = aw::Provider::codex;
            hook_agent.session_id = saved_session;
            hook_agent.model = "gpt-6.3-astra";
            hook_agent.last_event_ms = aw::now_ms()+1;
            projected.agents.push_back(hook_agent);
            aw::add_characters_to_world(projected, *characters.snapshot());
            check(projected.projects.size() == 2 && projected.agents.size() == 3,
                  "Projection lost characters or duplicated a provider session");
            check(projected.agents[0].model == "gpt-6.3-astra", "Lost active session model");
            auto unrelated = hook_agent;
            unrelated.session_id = "independent-session";
            unrelated.model = "gpt-6-luna";
            aw::Snapshot mixed{};
            mixed.agents = {unrelated,hook_agent};
            aw::add_characters_to_world(mixed,*characters.snapshot());
            check(mixed.agents.at(0).model=="gpt-6-luna" && mixed.agents.at(1).model=="gpt-6.3-astra",
                  "Background session relabeled the lead");
            check(projected.agents[0].character_id == leader && projected.agents[0].orchestrator &&
                  projected.agents[1].character_id == member && !projected.agents[1].orchestrator,
                  "The island lost the saved team roles");
            check(projected.agents[0].appearance == updated && projected.agents[1].appearance == custom,
                  "Projection lost appearance after model reporting");
            for (auto provider : {aw::Provider::codex,aw::Provider::claude}) {
                aw::Agent root{},child{},stranger{};
                root.session_id=child.session_id=stranger.session_id="same-id";
                root.project=project;
                child.project=other;
                root.provider=child.provider=provider;
                stranger.provider=provider==aw::Provider::codex?aw::Provider::claude:aw::Provider::codex;
                child.agent_id="native";
                child.status=aw::Status::working;
                aw::Snapshot group{};
                group.agents={root,child,stranger};
                aw::add_characters_to_world(group,{});
                check(group.agents[0].orchestrator && group.agents[0].native_children==1 &&
                      group.agents[1].project==project && !group.agents[2].orchestrator,
                      "Misidentified native provider parent");
                child.status=aw::Status::ended;
                child.last_event=aw::EventKind::subagent_stop;
                group.agents={root,child};
                aw::add_characters_to_world(group,{});
                check(!group.agents[0].orchestrator,"Temporary flag persisted after stop");
            }
            aw::Snapshot managed{};
            aw::Agent native{};
            native.provider=aw::Provider::claude;
            native.session_id=worker.session;
            native.agent_id="native-worker";
            native.status=aw::Status::working;
            managed.agents.push_back(native);
            aw::add_characters_to_world(managed,*characters.snapshot());
            check(managed.agents.at(2).character_id==member && managed.agents.at(2).native_children==1 &&
                  managed.agents.at(2).orchestrator && !characters.snapshot()->characters[1].orchestrator,
                  "Managed parent was duplicated or promoted permanently");
            aw::Snapshot live{};
            live.agents.push_back(hook_agent);
            aw::add_characters_to_world(live, {});
            const auto hook_look = live.agents.front().appearance;
            live.agents.front().model = "different-model";
            aw::add_characters_to_world(live, {});
            check(live.agents.front().appearance == hook_look, "Hook model changed appearance");
        }
        for (int i=0; i<60 && !viewer->snapshot()->storage_error.empty(); ++i)
            std::this_thread::sleep_for(50ms);
        check(viewer->snapshot()->storage_error.empty(), "Viewer failed to acquire released roster");
        check(settled(*viewer,leader).appearance == updated, "Viewer missed final writer update");
        check(viewer->snapshot()->characters.size()==3, "Read-only operation changed roster");
        check(aw::latest_character_reply(settled(*viewer,leader)), "Final reply lost during handover");
        ok(viewer->restyle(leader, updated));
        ok(viewer->set_worker_limit(4));
        ok(viewer->duplicate(member));
        const auto copy=viewer->snapshot()->characters.back();
        check(copy.id!=member && copy.messages.empty() && copy.session.empty() &&
              copy.appearance==custom && copy.project==project && copy.reports_to==leader &&
              copy.name=="Worker #2", "Clone did not get an independent identity");
        viewer.reset();
        aw::Characters reopened(state);
        check(reopened.snapshot()->worker_limit==4 && reopened.snapshot()->characters.size()==4,
              "Worker preferences or clone lost on restart");
        check(settled(reopened, leader).appearance == updated && settled(reopened, member).appearance == custom,
              "Appearance did not persist across restarts");
        check(settled(reopened, leader).session == saved_session, "Session did not persist across restarts");
        check(settled(reopened, member).reports_to == leader, "Assignment did not persist across restarts");
        if (!real_providers) verify_early_report(reopened, project);
        std::cout << "Character placement, provider resume, reporting, and durable world state passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
