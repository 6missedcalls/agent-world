#include "island_visibility.hpp"
#include "path_utf8.hpp"
#include "window_layout.hpp"
#include "world_scene.hpp"
#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace agent_world;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void overview(const fs::path& dir) {
    const IslandVisibility prefs(dir);
    std::vector<const Project*> hidden;
    ProjectLabels labels;
    for (int count : {1,9,10,24}) {
        Snapshot snapshot{};
        for (int i=0; i<count; ++i)
            snapshot.projects.push_back({path_utf8(dir/("project-"+std::to_string(i))),i+1,i+1});
        const auto islands=make_islands(snapshot,prefs,hidden,labels);
        for (const auto size : {Vector2{440,780},Vector2{440,380},Vector2{700,500},
                                Vector2{1200,780},Vector2{1200,440}}) {
            const Rectangle map{0,0,size.x,size.y};
            const auto hud=make_window_layout(size.x,size.y,false,8);
            WorldScene scene;
            scene.fit(islands,map);
            const auto eye=scene.camera();
            const auto forward=Vector3Normalize(Vector3Subtract(eye.target,eye.position));
            const auto project=[&](Vector3 p) {
                return GetWorldToScreenEx(p,eye,static_cast<int>(size.x),static_cast<int>(size.y));
            };
            for (std::size_t i=0;i<islands.size();++i) {
                const auto center=islands[i].center;
                check(scene.pick(project(center),map,islands)==i, "Home left an island outside the pickable map");
                for (const auto control : {hud.companion,hud.collection,hud.party,hud.switch_view,hud.settings,
                                           hud.style,hud.zoom_in,hud.zoom_out,hud.reset})
                    check(!CheckCollisionPointRec(project(center),control), "HUD blocked the island center");
                for (auto x : {-5.f,5.f}) for (auto z : {-5.f,5.f}) for (auto y : {-1.65f,2.5f}) {
                    const auto corner=Vector3Add(center,{x,y,z});
                    const auto screen=project(corner);
                    check(CheckCollisionPointRec(screen,map), "Home cropped an island at the viewport edge");
                    const float depth=Vector3DotProduct(Vector3Subtract(corner,eye.position),forward);
                    check(depth>RL_CULL_DISTANCE_NEAR && depth<RL_CULL_DISTANCE_FAR,
                          "An island fitted in 2D but was clipped in 3D");
                }
            }
            scene.focus(islands.back().center,map);
            if (count>1) check(scene.camera().fovy<eye.fovy,"Jumping to a project did not zoom in");
            scene.fit(islands,map);
            check(scene.pick(project(islands.back().center),map,islands)==islands.size()-1,
                  "Home after a project jump lost the newest island");
            for (const auto card : {hud.watch, character_details_bounds(hud.party)}) {
                scene.fit(islands,map,card);
                for (std::size_t i=0; i<islands.size(); ++i) {
                    const auto p=GetWorldToScreenEx(islands[i].center,scene.camera(),
                        static_cast<int>(size.x),static_cast<int>(size.y));
                    check(!CheckCollisionPointRec(p,card), "Home hid an island behind the active session card");
                    check(!CheckCollisionPointRec(p,hud.companion) && !CheckCollisionPointRec(p,hud.collection)
                          && scene.pick(p,map,islands)==i, "Home card displaced an island outside the usable map");
                }
            }
            if (size.x>=1200) {
                const Rectangle uncovered{0,0,hud.dock.x,size.y};
                scene.right_inset(size.x-hud.dock.x,size.y);
                scene.fit(islands,uncovered);
                for (const auto& island : islands) {
                    const auto p=GetWorldToScreenEx(island.center,scene.camera(),
                        static_cast<int>(size.x),static_cast<int>(size.y));
                    check(CheckCollisionPointRec(p,uncovered),"An island was lost under the docked panel");
                }
            }
        }
    }
}

void label_collisions(const fs::path& dir) {
    const auto first=path_utf8(dir/"private-client"/"website");
    const auto second=path_utf8(dir/"private-demo"/"website");
    std::vector<Project> projects{{first,1,1},{second,2,2}};
    ProjectLabels labels;
    labels.rebuild(projects);
    const auto alias=labels.get(first);
    check(alias.find("website")!=std::string::npos && alias.find("private")==std::string::npos,
          "A duplicate name lost the folder name or included the parent");
    // A real folder may itself have the generated label as its name.
    const auto literal=path_utf8(dir/path_from_utf8(alias));
    projects.push_back({literal,3,3});
    labels.rebuild(projects);
    check(labels.get(literal)==alias && labels.get(first)!=alias && labels.get(second)!=alias &&
          labels.get(first)!=labels.get(second),"A real folder and generated alias collided");
    const auto before=labels;
    std::reverse(projects.begin(),projects.end());
    labels.rebuild(projects);
    for (const auto& p : projects)
        check(before.get(p.root)==labels.get(p.root),"Discovery order changed a project alias");
}

void concurrent_visibility(const fs::path& dir) {
    fs::create_directory(dir);
    IslandVisibility first(dir), second(dir);
    check(first.set_hidden("private",true), "Could not hide a private island");
    check(!second.start_solo("private") && second.refresh() && !second.visible("private"),
          "A stale second window exposed a hidden project");
    check(first.start_solo("demo") && !second.set_hidden("private",false) &&
          IslandVisibility(dir).solo(), "A stale writer overwrote Solo");
    check(second.refresh() && second.solo() && !second.visible("new") &&
          second.visible("demo") && !second.refresh(), "Solo did not propagate across windows");
    check(first.end_solo() && first.start_solo("another") && !second.end_solo() &&
          second.refresh() && second.needs_review() && !second.visible("demo") &&
          !second.visible("another"), "Changing Solo silently exposed a different project");
    check(!second.reset() && second.accept_change() && second.visible("another") &&
          IslandVisibility(dir).solo(), "Accepting a new Solo changed the shared preference");
    check(first.end_solo() && second.refresh() && second.locked() &&
          !second.visible("demo"), "Exiting Solo silently uncovered a recording window");
    check(first.start_solo("demo") && !second.accept_change() && second.refresh() &&
          second.accept_change() && second.visible("demo"),
          "A stale confirmation applied a different visibility policy");
    fs::remove(dir/"island-visibility");
    check(second.refresh() && second.locked() && !second.visible("new") &&
          !second.refresh() && !second.visible("new"), "Deleting the file silently exited Solo");
    check(second.accept_change() && second.visible("new") && !fs::exists(dir/"island-visibility"),
          "Accepting file removal recreated the preference");
    check(second.set_hidden("private",true) && IslandVisibility(dir).set_hidden("private",false) &&
          second.refresh() && !second.visible("private") && second.accept_change() &&
          second.visible("private"), "Unhiding a project bypassed local confirmation");
    std::ofstream(dir/"island-visibility") << "AW1 map\n1\n";
    check(second.refresh() && second.locked() && !second.visible("another"),
          "A running window did not fail closed on malformed preferences");
    check(first.refresh() && first.reset() && first.set_hidden("new",true) &&
          !second.reset() && second.refresh() && second.needs_review() && second.accept_change() &&
          !second.visible("new") && second.visible("demo"),
          "A stale reset discarded corrected privacy settings");
}

void viewer_projection(const fs::path& dir) {
    World world(fs::absolute(dir));
    const auto root = path_utf8(fs::absolute(dir));
    const auto now = now_ms();
    const auto send = [&](EventKind event, const std::string& worker, std::int64_t when) {
        check(world.enqueue({Provider::codex,event,"session",worker,root,when}), "Cannot enqueue event");
    };
    send(EventKind::session_start, "", now - 5000);
    for (int i=0; i<100; ++i)
        send(EventKind::subagent_stop, "old-" + std::to_string(i), now - 4000);
    send(EventKind::subagent_start, "worker", now - 3000);
    while (world.drain()) {}
    const auto initial = world.viewer_snapshot();
    check(initial.agents.size()==2 && initial.agents.back().agent_id=="worker",
          "Attaching a new window replayed old worker returns or lost live activity");
    send(EventKind::subagent_stop, "worker", now);
    world.drain();
    const auto returned = world.viewer_snapshot(initial.revision);
    IslandVisibility prefs(dir);
    std::vector<const Project*> hidden;
    ProjectLabels labels;
    const auto islands = make_islands(returned,prefs,hidden,labels);
    check(returned.agents.size()==2 && islands.size()==1 && islands.front().stopped.size()==1 &&
          islands.front().stopped.front()->agent_id=="worker", "Lost the worker's handoff");
    check(world.viewer_snapshot(initial.revision).agents.size()==2,
          "A competing window consumed another window's handoff");
    const auto after = world.viewer_snapshot(returned.revision);
    check(after.agents.size()==1 && after.agents.front().last_child_stop_ms==now &&
          world.viewer_snapshot().agents.size()==1,
          "Viewer replayed an old worker or forgot when the parent became idle");
    check(world.viewer_snapshot(after.revision, now+31*60000).agents.empty(),
          "Stale sessions leaked into the viewer");
    check(world.snapshot().agents.size()==102, "Viewer projection deleted CLI history");
}

void adult_mode(const fs::path& dir) {
    fs::create_directory(dir);
    const auto file=dir/"adult-mode";
    const auto temp=dir/"adult-mode.tmp";
    IslandVisibility prefs(dir);
    check(!prefs.adult_mode() && !prefs.set_adult_mode(false) && !fs::exists(file),
          "Adult mode must be an explicit opt-in");
    check(prefs.set_hidden("private",true) && prefs.start_solo("public") &&
          prefs.set_idle_minutes(15), "Setting up independent preferences");
    fs::create_directory(temp);
    check(!prefs.set_adult_mode(true) && !prefs.adult_mode() && !IslandVisibility(dir).adult_mode(),
          "Failed opt-in enabled adult animations");
    fs::remove(temp);
    check(prefs.set_adult_mode(true) && prefs.adult_mode() && !prefs.set_adult_mode(true),
          "An explicit opt-in did not apply once");
    IslandVisibility reopened(dir);
    check(reopened.adult_mode() && reopened.solo() && !reopened.visible("private") &&
          reopened.idle_minutes()==15, "Reopening lost the opt-in or other preferences");
    check(reopened.set_adult_mode(false) && !reopened.adult_mode() && !IslandVisibility(dir).adult_mode(),
          "Opt-out did not apply immediately and persist");
    for (auto invalid : {"","1","true","on extra","on\non\n","ON"}) {
        std::ofstream(file) << invalid;
        IslandVisibility damaged(dir);
        check(!damaged.adult_mode() && damaged.solo() && damaged.idle_minutes()==15,
              "Malformed preference enabled adult animations or changed other settings");
    }
    std::ofstream(file) << "on\n";
    std::ofstream(dir/"island-visibility") << "invalid";
    IslandVisibility locked(dir);
    check(locked.locked() && !locked.adult_mode() && !locked.set_adult_mode(true),
          "Corrupt visibility allowed adult controls during recovery");
}

void companion_projection(const fs::path& dir) {
    fs::create_directory(dir);
    Snapshot world{};
    world.projects = {{path_utf8(dir/"forest"),1,1}, {path_utf8(dir/"harbor"),2,2}};
    auto add = [&](std::size_t project, const char* id, std::size_t replies) {
        auto& agent = world.agents.emplace_back();
        agent.project = world.projects[project].root;
        agent.status = Status::idle;
        agent.character_id = id;
        agent.completed_replies = replies;
    };
    add(0,"lead",4);
    add(0,"helper",2);
    add(0,"",90); // An unmanaged hook session must not earn XP.
    add(1,"artist",13);
    IslandVisibility prefs(dir);
    std::vector<const Project*> hidden;
    ProjectLabels labels;
    const auto initial = make_islands(world,prefs,hidden,labels);
    check(initial.size()==2 && !initial[0].adult_mode && !initial[1].adult_mode &&
          initial[0].companion.xp()==6 && initial[1].companion.xp()==13,
          "Default adult mode or per-project XP is incorrect");
    check(prefs.set_adult_mode(true) && prefs.set_idle_minutes(0), "Updating scene preferences");
    prefs.idle.update(world,prefs.idle_minutes(),1000000);
    const auto quiet = make_islands(world,prefs,hidden,labels);
    check(quiet.size()==2 && quiet[0].adult_mode && quiet[1].adult_mode &&
          quiet[0].agents.empty() && quiet[1].agents.empty() &&
          quiet[0].companion.xp()==6 && quiet[1].companion.xp()==13,
          "Idle filtering changed XP or lost the adult animation preference");
    check(prefs.set_adult_mode(false), "Disabling adult mode");
    const auto safe = make_islands(world,prefs,hidden,labels);
    check(safe.size()==2 && !safe[0].adult_mode && !safe[1].adult_mode,
          "An island retained adult mode after opt-out");
}

void idle_characters(const fs::path& dir) {
    const auto project = path_utf8(dir/"forest");
    constexpr std::int64_t start = 1000000;
    Snapshot world{};
    world.projects = {{project,start,start}};
    Agent idle{};
    idle.status = Status::idle;
    idle.project = project;
    idle.last_event_ms = start;
    idle.character_id = "pixel";
    idle.completed_replies = 4;
    auto hook = idle;
    hook.character_id.clear();
    hook.session_id = "hook";
    world.agents = {idle,hook};
    IslandVisibility prefs(dir);
    std::vector<const Project*> hidden;
    ProjectLabels labels;
    auto map = [&](std::int64_t time) {
        prefs.idle.update(world,prefs.idle_minutes(),time);
        return make_islands(world,prefs,hidden,labels).at(0);
    };
    check(prefs.idle_minutes()==5 && map(start+299999).agents.size()==2 &&
          !prefs.idle.due(start+299999) && prefs.idle.due(start+300000),
          "Default idle deadline or timer wakeup");
    auto quiet = map(start+300000);
    check(quiet.agents.empty() && quiet.companion.present && quiet.companion.replies==4 &&
          !prefs.idle.due(start+600000),"Hiding idle characters changed the companion or left a timer");
    auto roster = std::make_shared<CharacterState>();
    auto& character = roster->characters.emplace_back();
    character.id = idle.character_id;
    character.project = project;
    character.messages.append({"You","Saved chat"});
    check(prefs.roster(roster)==roster && prefs.idle.hidden("pixel")==true &&
          !prefs.idle.hidden("unknown").has_value(),"Hidden idle characters lost their roster or chats");
    prefs.idle.toggle("pixel");
    check(map(start+600000).agents.size()==1 && prefs.idle.hidden("pixel")==false,
          "Show did not survive refresh");
    check(prefs.set_idle_minutes(0) && map(start+600000).agents.empty(),
          "Immediate mode did not clear the manual choice");
    check(prefs.set_idle_minutes(-1) && map(start+600000).agents.size()==2,"Always show");
    prefs.idle.toggle("pixel");
    check(map(start+600000).agents.size()==1 && prefs.idle.hidden("pixel")==true,
          "Manual hide while always showing");
    world.agents[0].last_event_ms += 1;
    check(map(start+600000).agents.size()==2,"An intervening turn left a manual override");
    prefs.idle.toggle("pixel");
    world.agents[0].status = Status::working;
    check(map(start+600000).working==1 && !prefs.idle.hidden("pixel").has_value(),
          "A manually hidden character did not return to work");
    check(prefs.set_idle_minutes(0) && map(start+600000).working==1 &&
          !prefs.idle.hidden("pixel").has_value(),"An active character can be hidden");
    world.agents[0].status = Status::idle;
    for (auto activity : {Activity::queued,Activity::waiting,Activity::planning,Activity::reviewing,
                          Activity::sending,Activity::writing,Activity::tool}) {
        world.agents[0].activity = activity;
        check(map(start+600000).agents.size()==1 && !prefs.idle.hidden("pixel").has_value(),
              "An active or queued task disappeared");
    }
    world.agents[0].activity = Activity::ordinary;
    world.agents[0].native_children = 1;
    check(map(start+600000).agents.size()==1,"Waiting team lead disappeared");
    world.agents[0].native_children = 0;
    world.agents[0].last_event_ms = start+600000;
    check(prefs.set_idle_minutes(1) && map(start+600000).agents.size()==1 &&
          map(start+660000).agents.empty(), "Fresh idle countdown after work");
    world.agents[0].last_event_ms = 0;
    IslandVisibility legacy(dir);
    legacy.idle.update(world,legacy.idle_minutes(),start);
    check(legacy.idle.hidden("pixel")==false,"A missing timestamp hid an older roster on load");
    legacy.idle.update(world,legacy.idle_minutes(),start+60000);
    check(legacy.idle.hidden("pixel")==true,"Missing timestamps kept an idle roster visible forever");
    for (int minutes : {-1,0,1,5,15,30})
        check(prefs.set_idle_minutes(minutes) && IslandVisibility(dir).idle_minutes()==minutes,
              "Idle choice was not restored");
    check(!prefs.set_idle_minutes(2) && prefs.idle_minutes()==30,"Accepted an invalid timeout");
    fs::create_directory(dir/"idle-characters.tmp");
    check(!prefs.set_idle_minutes(0) && prefs.idle_minutes()==30 &&
          IslandVisibility(dir).idle_minutes()==30,"Failed write changed the timer");
    std::ofstream(dir/"idle-characters") << "0 invalid";
    check(IslandVisibility(dir).idle_minutes()==5,"Invalid idle preference did not use the default");
}

void exercise(const fs::path& dir) {
    const auto private_root = path_utf8(dir/"a"/"website");
    const auto featured = path_utf8(dir/"b"/"website");
    const auto other = path_utf8(dir/"studio");
    Snapshot snapshot{};
    snapshot.projects = {{private_root,1,1}, {featured,2,2}, {other,3,3}};
    Agent worker{};
    worker.project = private_root;
    worker.character_id = "private";
    worker.status = Status::working;
    snapshot.agents.push_back(worker);
    worker.status = Status::ended;
    worker.last_event = EventKind::subagent_stop;
    snapshot.agents.push_back(worker);

    auto state = std::make_shared<CharacterState>();
    state->projects = snapshot.projects;
    state->worker_limit = 2;
    state->content_version = "v1";
    auto character = [&](std::string id, const std::string& project) {
        Character c;
        c.id = id;
        c.project = project;
        c.messages.append({id,"Message",true});
        state->characters.push_back(c);
    };
    character("private",private_root);
    character("lead",featured);
    character("helper",featured);
    character("artist",other);
    character("new","");
    state->exchanges = {{"1","private","lead",true}, {"2","helper","lead",true},
                        {"3","lead","private",false}};

    std::vector<const Project*> hidden;
    ProjectLabels labels;
    IslandVisibility prefs(dir);
    check(prefs.roster(state)==state, "Default view unnecessarily copied transcripts");
    const auto all=make_islands(snapshot,prefs,hidden,labels);
    check(all.size()==3 && hidden.empty(), "Missing initial islands");
    check(all[0].label!=all[1].label && all[2].label=="studio",
          "Same-named projects must be distinguishable without changing unique names");
    for (const auto& island : all)
        check(island.label.find_first_of("/\\")==std::string::npos, "An island label included a parent path");
    check(prefs.set_hidden(private_root,true), "Cannot hide island");
    const auto islands = make_islands(snapshot,prefs,hidden,labels);
    check(islands.size()==2 && islands[0].project->root==featured && islands[0].center.x==0 &&
          hidden.size()==1 && hidden[0]->root==private_root, "Wrong project hidden or gap left behind");
    check(islands.front().label==all[1].label && labels.get(hidden.front()->root)==all[0].label,
          "Hiding a sibling changed the visible or explicitly revealed project label");
    for (const auto& i : islands)
        check(i.agents.empty() && i.stopped.empty() && !i.companion.present && !i.working,
              "Hidden activity leaked into the scene");
    const auto roster = prefs.roster(state);
    check(roster->projects.size()==2 && roster->characters.size()==4 && roster->characters[0].id=="lead" &&
          roster->exchanges.size()==1 && roster->exchanges[0].id=="2" && roster->worker_limit==2 &&
          roster->content_version=="v1", "Roster, settings or exchanges incorrectly projected");
    check(state->characters.size()==5 && state->characters[0].messages.size()==1 &&
          state->exchanges.size()==3 && snapshot.agents.size()==2, "Source state modified");

    IslandVisibility reopened(dir);
    check(!reopened.visible(private_root) && reopened.visible(featured) && !reopened.start_solo(private_root),
          "A hidden project resurfaced");
    check(reopened.start_solo(featured), "Cannot start Solo");
    const auto later = path_utf8(dir/"next");
    snapshot.projects.insert(snapshot.projects.begin(),{later,0,4});
    state->projects = snapshot.projects;
    character("newcomer",later);
    IslandVisibility solo(dir);
    auto single = make_islands(snapshot,solo,hidden,labels);
    check(single.size()==1 && single.front().label==all[1].label,
          "Solo, restart or project discovery changed a project label");
    check(solo.solo() && single.size()==1 && single.front().project->root==featured && hidden.empty(),
          "Solo allowed another project after restart or discovery");
    const auto filtered = solo.roster(state);
    check(filtered->characters.size()==3 && filtered->characters.back().project.empty() &&
          filtered->projects.size()==1 && filtered->exchanges.size()==1, "Solo leaked another roster");
    check(labels.get(filtered->characters.front().project)==single.front().label,
          "The conversation and Solo island have different project labels");
    Snapshot absent{};
    absent.projects = {{other,3,3}};
    check(make_islands(absent,solo,hidden,labels).empty(), "Missing Solo island fell back to another project");
    check(solo.end_solo() && solo.visible(other) && solo.visible(later) && !solo.visible(private_root),
          "Leaving Solo lost previous choices");

    const auto path = dir/"island-visibility";
    std::ifstream file(path);
    const std::string saved{std::istreambuf_iterator<char>(file),{}};
    file.close();
    check(saved.find("website")==std::string::npos && saved.find(path_utf8(dir))==std::string::npos,
          "Saved project names in visibility preferences");
    const auto temp = dir/"island-visibility.tmp";
    {
        island_storage::SaveLock other_writer(dir/"island-visibility.lock");
        check(other_writer.held() && !solo.set_hidden(private_root,false) && !solo.visible(private_root) &&
              !IslandVisibility(dir).visible(private_root), "Failed write changed visibility");
    }
    std::ofstream(temp) << "older-viewer";
    check(solo.set_hidden(private_root,false) && IslandVisibility(dir).visible(private_root),
          "Could not restore a project");
    std::string untouched;
    std::ifstream(temp) >> untouched;
    check(untouched=="older-viewer", "Reused another viewer's temporary file");

    std::ofstream(path) << "AW1 map\n2\n12\n";
    IslandVisibility corrupt(dir);
    check(corrupt.locked() && make_islands(snapshot,corrupt,hidden,labels).empty() && hidden.empty() &&
          corrupt.roster(state)->characters.empty(), "Damaged preferences exposed projects");
    check(corrupt.reset() && !corrupt.locked() && IslandVisibility(dir).visible(featured),
          "Could not reset damaged preferences");
}
} // namespace

int main() {
    const auto dir = fs::temp_directory_path()/("aw-visibility-"+std::to_string(std::random_device{}()));
    if (!fs::create_directory(dir)) return 1;
    int result = 0;
    try {
        overview(dir);
        label_collisions(dir);
        concurrent_visibility(dir/"concurrent");
        viewer_projection(dir/"projection");
        adult_mode(dir/"settings");
        companion_projection(dir/"scene");
        idle_characters(dir);
        exercise(dir);
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; result=1; }
    fs::remove_all(dir);
    return result;
}
