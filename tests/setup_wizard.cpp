#include "setup/wizard.hpp"
#include "window/sample_controls.hpp"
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
    check(!flow.complete(found()) && flow.card().progress==1 &&
          flow.selected[0] && flow.selected[1],"Failed to detect both supported tools");
    select(flow,primary,Command::review);
    const auto review=flow.card();
    check(review.progress==2 && flow.escape()==Command::back && !flow.writing() &&
          review.cells[primary].label=="Connect & enter","Connection did not require review");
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
    check(flow.complete(ok) && !flow.received[0] && !flow.received[1],
          "Saving did not enter the world or fabricated activity");
    flow.inspect(200);
    flow.complete(ok);
    check(!flow.observe({123,122},200),"Stale event counted after reentering setup");
    check(flow.observe({124,122},200) && flow.received[0] && !flow.received[1],
          "Fresh post-install activity was missed or crossed providers");
    select(flow,left,Command::scan);
    flow.complete(ok);
    check(flow.received[0] && !flow.received[1],"Recheck discarded confirmed activity");
}

void existing_registration() {
    Flow flow;
    auto ok=found();
    ok[0].installed=ok[1].installed=true;
    ok[0].update_available=true;
    constexpr std::int64_t now=2'000'000;
    flow.inspect(now);
    check(!flow.complete(ok) && flow.page==Page::manage,"Inspecting a registration changed setup");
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
    check(flow.complete(ok),"Update did not complete");
    flow.inspect(now+300);
    flow.complete(ok);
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
        flow.complete(found());
        select(flow,primary,Command::review);
        select(flow,primary,Command::connect);
        auto split=found();
        split[0].installed=split[1].installed=true;
        const auto bad=first_fails ? first : second;
        const auto good=first_fails ? second : first;
        split[bad].failed=true;
        split[bad].message="Could not update settings.";
        check(!flow.complete(split) && flow.page==Page::manage &&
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
        check(!flow.complete(split),"Incomplete registration counted as success");
    }
    Flow flow;
    flow.inspect(100);
    flow.complete(found());
    select(flow,primary,Command::review);
    select(flow,primary,Command::connect);
    check(!flow.complete(found()) && flow.page==Page::manage &&
          flow.card().cells[first].hint=="Check setup" && flow.card().cells[second].hint=="Check setup",
          "Two missed writes entered the world");
}

void choices_and_recovery() {
    Flow flow;
    flow.inspect(50);
    flow.complete(found(false,false));
    check(flow.card().cells[primary].command==Command::demo &&
          flow.card().cells[first].command==Command::details,"Missing tools did not offer a sample");
    select(flow,left,Command::scan);
    flow.complete(found(false,true));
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
    check(!flow.complete(failure) && !flow.observe({207,207},207) &&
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
    flow.complete(failure);
    check(flow.page==Page::tool && flow.card().body.find("incomplete")!=std::string::npos,
          "Failed disconnect reported success");
    select(flow,right,Command::confirm_remove);
    select(flow,primary,Command::disconnect);
    check(!flow.selected[0] && flow.selected[1],"Disconnect scope mismatch");
    flow.complete(found(false,false));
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
    check(!wizard.active() && !wizard.take_demo(),"Successful install opened another step or sample");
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
    check(!next.active() && writes==3 && !requested[0] && requested[1],
          "Repair did not enter the world or affected an unrelated tool");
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
Report configure(const fs::path&,Action action,Selection selected) {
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
        existing_registration();
        partial_connection();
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
