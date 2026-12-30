#include "setup/wizard.hpp"
#include "window/sample_controls.hpp"
#include "window/gateway_setup.hpp"
#include "window_layout.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;
using namespace agent_world;
using namespace agent_world::setup;
using namespace agent_world::setup::wizard;

namespace {
int pressed = 0;
double clock_seconds = 0;
Vector2 pointer{-1,-1};
std::atomic<int> inspections{0}, writes{0};
std::atomic<bool> delay{false}, fail{false}, partial{false};
Selection requested{};

void check(bool condition, const char* failure) {
    if (!condition) throw std::runtime_error(failure);
}

Report found(bool codex=true, bool claude=true) {
    Report report{};
    report[1].provider = Provider::claude;
    report[0].available = codex;
    report[1].available = claude;
    return report;
}

void layouts() {
    for (int w : {minimum_window_width,700,919,920,921,1200,2560,8000}) {
        for (int h : {minimum_window_height,450,451,480,499,500,777,1080,3000}) {
            Layout layout(w,h);
            auto f=layout.frame;
            check(f.x>=0 && f.y>=0 && f.x+f.width<=w && f.y+f.height<=h,
                  "Setup frame escaped the window");
            check(layout.body.height>=60 && layout.body.y+layout.body.height<=layout.bounds[first].y,
                  "Consent or guidance text overlaps controls");
            check(layout.hit({0,0})==count,"Outside press hit a control");
            for (int i=0;i<count;++i) {
                auto r=layout.bounds[i];
                check(r.x>f.x && r.y>f.y && r.x+r.width<f.x+f.width && r.y+r.height<f.y+f.height,
                      "Setup control is outside the card");
                check(layout.hit({r.x+r.width*.5f,r.y+r.height*.5f})==i,"Incorrect setup hit target");
                for (int j=0;j<i;++j)
                    check(!CheckCollisionRecs(r,layout.bounds[j]),"Setup controls overlap");
            }
        }
    }
}

void select(Flow& flow, Slot slot, Command expected, std::int64_t now=123) {
    const auto command=flow.card().cells[slot].command;
    check(command==expected,"Unexpected setup action");
    flow.perform(command,slot,now);
}

void delivery() {
    Flow flow;
    flow.inspect(100);
    flow.complete(found(),100);
    check(flow.card().progress==1 &&
          flow.selected[0] && flow.selected[1],"Failed to detect both supported tools");
    select(flow,primary,Command::review);
    const auto review=flow.card();
    check(review.progress==2 && flow.escape()==Command::back && !flow.writing() &&
          review.cells[primary].label=="Install hooks","Connection did not require review");
    check(review.body.find("all your projects")!=std::string::npos &&
          review.body.find("locally")!=std::string::npos &&
          review.body.find("No prompts or file contents")!=std::string::npos &&
          review.cells[first].hint.find("/hooks")!=std::string::npos &&
          review.cells[second].hint.find("new session")!=std::string::npos,
          "Second screen missing consent or approval guidance");
    select(flow,primary,Command::connect);
    check(flow.writing() && flow.escape()==Command::none && flow.card().progress==2 &&
          flow.card().cells[primary].command==Command::none,"Writing allowed overlapping interaction");
    auto ok=found();
    ok[0].installed=ok[1].installed=true;
    flow.complete(ok,123);
    check(flow.page==Page::verify && !flow.received[0] && !flow.received[1] &&
          flow.card().cells[primary].command==Command::close && flow.escape()==Command::close,
          "Saving skipped real delivery verification, fabricated activity or blocked skipping");
    Snapshot observers_only{};
    observers_only.hook_activity_ms = {0,0,124,125};
    observers_only.hook_targets[2].scope = ProjectScope::eligible;
    observers_only.hook_targets[3].scope = ProjectScope::home;
    flow.observe(observers_only.hook_activity_ms,126);
    check(!flow.received[0] && !flow.received[1] && flow.card().title=="Waiting for activity",
          "Observer activity passed an unrelated installation check");
    check(std::string(observer_hint(&observers_only,Provider::hermes,126))=="Island ready" &&
          std::string(observer_hint(&observers_only,Provider::openclaw,126))=="Home folder excluded" &&
          std::string(observer_hint(&observers_only,Provider::hermes,900125))=="No recent activity" &&
          std::string(observer_hint(&observers_only,Provider::openclaw,124))=="No activity yet",
          "Watch used another provider's receipt, an expired event or a future event");
    check(std::string(flow.empty_hint(&observers_only,126)).find("Home")!=std::string::npos,
          "The empty map ignored incoming OpenClaw events");
    flow.observe({124,125},126,{ProjectScope::home,ProjectScope::eligible});
    check(flow.card().body.find("Enter the world")!=std::string::npos &&
          flow.card().cells[first].hint=="Home folder excluded" &&
          flow.card().cells[second].hint=="Island ready","An excluded folder overrode a ready island");
    flow.inspect(200);
    flow.complete(ok,200);
    check(!flow.observe({123,122},200),"Stale event counted after reentering setup");
    check(flow.observe({124,122},200) && flow.received[0] && !flow.received[1],
          "Fresh post-install activity was missed or crossed providers");
    select(flow,left,Command::scan);
    flow.complete(ok,200);
    check(flow.received[0] && !flow.received[1],"Recheck discarded confirmed activity");
}

void first_island() {
    Flow flow;
    flow.inspect(100);
    flow.complete(found(),110);
    select(flow,second,Command::toggle);
    select(flow,primary,Command::review);
    select(flow,primary,Command::connect,120);
    auto tools=found();
    tools[0].installed=true;
    flow.complete(tools,150);
    using Scope = ProjectScope;
    check(!flow.observe({140,201},200) && !flow.received[0],"Event during registration counted");
    check(flow.observe({},30150) && flow.card().body.find("Restart")!=std::string::npos,
          "Thirty-second advice needs to work without activity");
    select(flow,left,Command::scan);
    check(flow.action==Action::inspect && !flow.writing(),"Recheck modified settings");
    flow.complete(tools,30200);
    check(flow.page==Page::verify && flow.selected[0] && !flow.selected[1],"Recheck lost selection");
    for (auto scope : {Scope::home,Scope::filesystem,Scope::workspace,Scope::hidden,Scope::unknown}) {
        flow.observe({30210,30220},30300,{scope,Scope::eligible});
        auto card = flow.card();
        check(flow.received[0] && card.title=="Hook received" && card.cells[first].hint=="Hook received" &&
              card.cells[second].hint==(scope==Scope::unknown ? "Folder unknown" : project_hint(scope)),
              "Wrong exclusion or cross-provider island");
    }
    check(flow.observe({30310,0},30400,{Scope::eligible,Scope::unknown}) &&
          flow.card().title=="Your island is ready","Eligible project not recognized");
    Snapshot snap{};
    snap.projects.push_back({"/private-data",100,30350});
    snap.hook_activity_ms={30410,0};
    check(std::string(flow.empty_hint(&snap,30500)).find("Home")==std::string::npos,
          "A generic receipt was diagnosed using project history");
    snap.hook_targets[0].scope=Scope::home;
    check(std::string(flow.empty_hint(&snap,30500)).find("Home")!=std::string::npos,
          "Missing home-folder diagnosis");
    select(flow,right,Command::manage);
    select(flow,first,Command::details);
    select(flow,second,Command::paths);
    select(flow,primary,Command::test,31000);
    check(!flow.received[0] && flow.page==Page::verify && !flow.writing(),"Test fabricated delivery");
    flow.observe({31000,0},31002);
    check(!flow.received[0],"Test counted stale receipt");
    flow.observe({31001,0},31002);
    check(flow.received[0],"Test missed subsequent receipt");
    select(flow,right,Command::manage);
    select(flow,first,Command::details);
    select(flow,primary,Command::repair);
    select(flow,primary,Command::connect,32000);
    tools[0].connected_ms = 32100;
    flow.complete(tools,35000);
    flow.observe({32101,0},35001,{Scope::eligible,Scope::unknown});
    check(flow.received[0],"First hook lost while the other CLI was being checked");
}

void advanced() {
    Flow flow;
    auto tools=found();
    const auto path=fs::temp_directory_path()/"private-data";
    tools[0].choose_profile=true;
    tools[0].settings=path/"hooks.json";
    tools[0].alternative=path/"other";
    tools[0].relay=path/"relay";
    flow.inspect(1);
    flow.complete(tools,2);
    check(!flow.selected[0] && flow.selected[1],"Ambiguous profile auto-selected");
    select(flow,first,Command::details);
    check(flow.card().body.find("private-data")==std::string::npos,"Leaked paths before details");
    select(flow,primary,Command::paths);
    check(flow.card().body.find("private-data")!=std::string::npos,"Details hid the relay");
    select(flow,second,Command::edit);
    select(flow,second,Command::alternate);
    select(flow,primary,Command::use);
    check(!flow.writing() && flow.locations[0].profile==tools[0].alternative &&
          flow.locations[1].profile.empty(),"Profile choice wrote settings or crossed providers");
    flow.complete(tools,3);
    select(flow,second,Command::paths);
    select(flow,first,Command::edit);
    flow.input("relative/codex");
    select(flow,primary,Command::use);
    check(flow.page==Page::edit && flow.locations[0].executable.empty(),"Accepted a relative executable");
    flow.input("private-data");
    check(flow.card().body.find("private-data")==std::string::npos,"Displayed non-path clipboard data");
    flow.restrict_paths(true);
    check(flow.page==Page::tool && flow.card().body.find("private-data")==std::string::npos &&
          flow.card().cells[second].command==Command::none,"Restricted view leaked paths");
}

void existing_registration() {
    Flow flow;
    auto ok=found();
    ok[0].installed=ok[1].installed=true;
    ok[0].update_available=true;
    constexpr std::int64_t now=2'000'000;
    flow.inspect(now);
    flow.complete(ok,now);
    check(flow.page==Page::manage,"Inspecting a registration changed setup");
    check(flow.observe({now-7000,now-900001},now) && flow.card().cells[first].hint=="Activity received" &&
          flow.card().cells[second].hint=="Hooks installed","Recent and expired activity conflated");
    select(flow,first,Command::details);
    check(flow.card().cells[primary].label=="Update","A usable older relay required repair");
    select(flow,first,Command::help);
    check(flow.card().progress==0 && flow.card().cells[first].label=="/hooks" &&
          flow.card().body.find("trust")!=std::string::npos,"Codex approval help missing");
    check(!flow.observe({now-7000,now+100},now),"Future activity counted as real");
    check(flow.observe({now-7000,now+100},now+100) && flow.page==Page::help,
          "Activity dismissed optional help");
    select(flow,primary,Command::back);
    select(flow,primary,Command::repair);
    check(flow.card().cells[first].hint=="Activity received","Asked an active user for approval");
    select(flow,primary,Command::connect,now+200);
    check(flow.card().cells[first].hint=="Activity received","Pending update flashed approval guidance");
    ok[0].update_available=false;
    flow.complete(ok,now+200);
    check(flow.page==Page::verify,"Update skipped delivery verification");
    flow.inspect(now+300);
    flow.complete(ok,200);
    check(flow.observe({now-7000,now+100},now+300) && !flow.received[0] && flow.received[1],
          "Repair mixed old and new activity or cleared the other tool");
    check(flow.observe({now+301,now+100},now+301) && flow.received[0],"Missed activity during inspection");
    check(flow.observe({now+301,now+100},now+901000) && !flow.received[0] && !flow.received[1],
          "Old activity remained marked as recent");
}

void partial_connection() {
    for (const bool first_fails : {false,true}) {
        Flow flow;
        flow.inspect(100);
        flow.complete(found(),200);
        select(flow,primary,Command::review);
        select(flow,primary,Command::connect);
        auto split=found();
        split[0].installed=split[1].installed=true;
        const auto bad=first_fails ? first : second;
        const auto good=first_fails ? second : first;
        split[bad].failed=true;
        split[bad].message="Could not update settings.";
        flow.complete(split,150);
        check(flow.page==Page::manage &&
              flow.card().body.find(split[bad].message)!=std::string::npos,
              "Partial failure entered the world or hid the diagnostic");
        check(flow.observe({200,200},200) && flow.card().cells[good].hint=="Activity received" &&
              flow.card().cells[bad].hint=="Check setup","Failure overwritten by unrelated activity");
        select(flow,bad,Command::details);
        select(flow,primary,Command::repair);
        check(flow.selected[bad] && !flow.selected[good],"Retry changed the successful tool");
        select(flow,primary,Command::connect);
        split[bad].failed=false;
        split[bad].partial=true;
        flow.complete(split,220);
        check(flow.page!=Page::verify,"Incomplete registration counted as success");
    }
    Flow flow;
    flow.inspect(100);
    flow.complete(found(),200);
    select(flow,primary,Command::review);
    select(flow,primary,Command::connect);
    flow.complete(found(),150);
    check(flow.page==Page::manage &&
          flow.card().cells[first].hint=="Check setup" && flow.card().cells[second].hint=="Check setup",
          "Two missed writes entered the world");
}

void observer_privacy() {
    using namespace agent_world::viewer;
    ObserverForm form;
    GatewayAccess access;
    access.gateway_id = "other-device";
    form.open(false, "selected", access);
    check(form.project == "selected" && form.gateway == access.gateway_id &&
          form.initial(true) == GatewayPage::approvals && form.initial(false) == GatewayPage::home,
          "Lost normal project setup or pending review shortcut");
    form.fixed = true;
    form.agent = "other-agent";
    form.hermes_project = form.feedback = "private";
    form.open(true, "hidden", access);
    check(form.project.empty() && form.hermes_project.empty() && form.feedback.empty() &&
          !form.fixed && form.gateway == "local" && form.agent == "main",
          "Private observer setup inherited a path, identity or receipt");
    check(form.initial(true) == GatewayPage::home && form.permits(GatewayPage::home) &&
          form.permits(GatewayPage::hermes) && form.permits(GatewayPage::plugin),
          "Local setup must work without showing remote requests");
    for (auto page : {GatewayPage::connect, GatewayPage::chats, GatewayPage::approvals, GatewayPage::agents})
        check(!form.permits(page), "Private form exposed a remote screen");
    form.gateway = "new-id";
    form.open(false, {}, access);
    check(form.project.empty() && form.gateway == "other-device" && form.permits(GatewayPage::chats),
          "Local setup changed paired device or reused stale project");
}

void choices_and_recovery() {
    Flow flow;
    flow.inspect(50);
    flow.complete(found(false,false),200);
    check(flow.card().cells[observers].command==Command::watch,"Observer-only setup is unreachable");
    flow.restrict_paths(true);
    check(flow.card().cells[observers].command==Command::watch,"Privacy hid local observer setup");
    flow.restrict_paths(false);
    check(flow.card().cells[primary].command==Command::demo &&
          flow.card().cells[first].command==Command::details,"Missing tools did not offer a sample");
    select(flow,left,Command::scan);
    flow.complete(found(false,true),200);
    check(!flow.selected[0] && flow.selected[1],"Unavailable tool was selected");
    select(flow,second,Command::toggle);
    check(flow.card().cells[primary].command==Command::demo,"Empty tool selection can connect");
    select(flow,first,Command::details);
    select(flow,left,Command::back);
    check(!flow.selected[1],"Viewing an unavailable tool forgot an opt-out");
    select(flow,second,Command::toggle);
    select(flow,primary,Command::review);
    select(flow,primary,Command::connect);
    check(flow.card().cells[first].label=="Claude Code" && flow.card().cells[second].label=="Manage later",
          "Unselected provider instructions shown");
    auto failure=found(false,true);
    failure[1].partial=true;
    failure[1].failed=true;
    failure[1].message="Could not save";
    flow.complete(failure,150);
    check(!flow.observe({207,207},207) &&
          flow.card().body.find("Could not save")!=std::string::npos,
          "Failed registration hidden by incoming activity");
    select(flow,second,Command::details);
    select(flow,primary,Command::repair);
    check(flow.page==Page::consent && !flow.selected[0] && flow.selected[1],
          "Repair changed an unrelated provider or skipped consent");
    select(flow,left,Command::back);
    select(flow,right,Command::confirm_remove);
    check(flow.page==Page::remove && flow.escape()==Command::back,"Disconnect did not require confirmation");
    select(flow,primary,Command::disconnect);
    flow.complete(failure,200);
    check(flow.page==Page::tool && flow.card().body.find("incomplete")!=std::string::npos,
          "Failed disconnect reported success");
    select(flow,right,Command::confirm_remove);
    select(flow,primary,Command::disconnect);
    check(!flow.selected[0] && flow.selected[1],"Disconnect scope mismatch");
    flow.complete(found(false,false),200);
    check(flow.page==Page::choose && flow.card().body.find("removed")!=std::string::npos,
          "Disconnecting a missing tool was not supported");
}

void key(Wizard& wizard, int code, bool interactive=true) {
    pressed=code;
    wizard.tick(interactive,nullptr);
    pressed=0;
}

void sample_controls() {
    using Choice = viewer::SampleControls::Choice;
    const viewer::SampleControls controls(minimum_window_width, minimum_window_height);
    for (int code : {KEY_ENTER, KEY_KP_ENTER, KEY_ESCAPE}) {
        pressed=code;
        check(controls.input(false,pointer)==Choice::stay,"Sample reused input from another screen");
        check(controls.input(true,pointer)==(code==KEY_ESCAPE ? Choice::world : Choice::connect),
              "Sample routed a shortcut to the wrong screen");
    }
    pressed=0;
    pointer={controls.connect.x+2,controls.connect.y+2};
    check(controls.input(false,pointer)==Choice::stay,"Opening click returned to setup");
    check(controls.input(true,pointer)==Choice::connect,"Sample click did not reopen setup");
    pointer={controls.world.x+2,controls.world.y+2};
    check(controls.input(true,pointer)==Choice::world,"Sample click did not return to the world");
    pointer={-1,-1};
}

void click(Wizard& wizard, Slot slot) {
    auto r=Layout(440,380).bounds[slot];
    pointer={r.x+2,r.y+3};
    wizard.tick(true,nullptr);
    pointer={-1,-1};
}

void wait(Wizard& wizard) {
    for (int i=0; i<3000 && wizard.busy(); ++i) {
        wizard.tick(false,nullptr);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(!wizard.busy(),"Timed out waiting for setup service");
}

void lifecycle(const fs::path& root) {
    Wizard custom(root,false);
    check(!custom.active() && inspections==0,"Custom world unexpectedly started onboarding");
    Wizard wizard(root);
    check(wizard.active(),"Missing first launch");
    wait(wizard);
    check(inspections==1 && writes==0,"First launch changed provider settings");
    key(wizard,KEY_ESCAPE,false);
    check(wizard.active(),"Unfocused window processed input");
    click(wizard,second);
    click(wizard,primary);
    click(wizard,primary);
    check(!wizard.busy(),"Double-click accidentally authorized connection");
    clock_seconds+=1;
    key(wizard,KEY_DOWN);
    key(wizard,KEY_UP);
    key(wizard,KEY_UP);
    key(wizard,KEY_ENTER);
    wait(wizard);
    check(writes==1 && requested[0] && !requested[1],"Keyboard consent dropped or changed the selection");
    check(wizard.active() && !wizard.take_demo(),"Installation skipped the connection check");
    click(wizard,primary);
    check(wizard.active(),"Double-click skipped verification");
    key(wizard,KEY_ESCAPE);
    check(!wizard.active(),"No escape from verification");
    Wizard next(root);
    check(!next.active(),"First launch repeated after dismissal");
    fail=true;
    next.open();
    wait(next);
    fail=false;
    key(next,KEY_ENTER);
    wait(next);
    check(inspections==3 && writes==1,"Retry repeated a mutation");
    click(next,right);
    check(!next.active() && next.take_demo() && !next.take_demo(),"Sample trigger wasn't single use");
    delay=true;
    next.open();
    key(next,KEY_ESCAPE);
    check(!next.active(),"Slow inspection trapped user");
    next.open();
    delay=false;
    wait(next);
    check(inspections==4,"Reopening a pending check launched another scan");
    partial=true;
    click(next,primary);
    clock_seconds+=1;
    click(next,primary);
    wait(next);
    check(next.active() && writes==2,"Partial connection dismissed the wizard");
    click(next,second);
    click(next,primary);
    clock_seconds+=1;
    partial=false;
    click(next,primary);
    wait(next);
    check(next.active() && writes==3 && !requested[0] && requested[1],
          "Repair skipped verification or affected an unrelated tool");
    clock_seconds+=1;
    click(next,primary);
    check(!next.active(),"Could not enter without waiting for activity");
    next.open();
    wait(next);
    click(next,observers);
    check(!next.active() && next.take_watch() && !next.take_watch() && !next.take_demo() && writes==3,
          "Opening Watch registered a managed CLI or incorrectly routed the request");
}
}  // namespace

extern "C" bool TestSetupKeyPressed(int key) { return pressed==key; }
extern "C" bool TestSetupKeyDown(int) { return false; }
extern "C" bool TestSetupClick(int button) { return button==MOUSE_BUTTON_LEFT && pointer.x>=0; }
extern "C" Vector2 TestSetupMouse() { return pointer; }
extern "C" int TestSetupWidth() { return 440; }
extern "C" int TestSetupHeight() { return 380; }
extern "C" double TestSetupTime() { return clock_seconds; }

namespace agent_world::setup {
Report configure(const fs::path&,Action action,Selection selected, Locations) {
    if (action==Action::inspect) ++inspections;
    else { ++writes; requested=selected; }
    if (fail) throw std::runtime_error("Simulated probe failure");
    for (int i=0; i<3000 && delay; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    auto report=found();
    if (action==Action::connect) {
        report[0].installed=selected[0];
        report[1].installed=selected[1];
        report[1].failed=partial;
    }
    return report;
}
}  // namespace agent_world::setup

int main() {
    try {
        layouts();
        delivery();
        first_island();
        advanced();
        existing_registration();
        partial_connection();
        observer_privacy();
        choices_and_recovery();
        sample_controls();
        const auto root=fs::temp_directory_path()/("agent-world-setup-"+std::to_string(std::random_device{}()));
        check(fs::create_directory(root),"Unable to create isolated wizard fixture");
        lifecycle(root);
        fs::remove_all(root);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
