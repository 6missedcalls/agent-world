#include "pets/companion.hpp"
#include "island_preferences.hpp"
#include "nameplate.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <set>
#include <stdexcept>
#include <string_view>

using namespace agent_world;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void check_wardrobe_motion() {
    unsigned first=0, retries=0;
    for(unsigned n=0;n<100;++n) {
        const auto outcome=greeting_for(0,n,Greeting::cookies);
        first+=outcome==Greeting::high_five;
        retries+=outcome==Greeting::retry;
        check(greeting_for(99,n,Greeting::umbrella)==Greeting::umbrella,"Visit always triggers clap");
    }
    check(first==95 && retries==5,"The shared high-five split changed");
    for (auto gesture : {Greeting::high_five,Greeting::retry}) {
        for (float seconds : {.72f,1.67f}) {
            Performer a,b;
            a.pose.position={-.66f,.054f,2.09f};
            b.pose.position={.71f,.054f,1.38f};
            b.pose.scale=.82f;
            paired_gesture(a,b,gesture,seconds);
            const auto l=hand_position(a.pose,true),r=hand_position(b.pose,false);
            const float d=std::hypot(l.x-r.x,l.y-r.y,l.z-r.z);
            check(seconds>1 ? d<.0001f : d>.12f,"Gloves missed or made premature contact");
            check(a.greeting==b.greeting && a.on_left!=b.on_left,"Unpaired high-five");
        }
    }
    Agent agent{};
    agent.character_id="active";
    agent.appearance=starters[2];
    agent.status=Status::working;
    agent.last_event=EventKind::turn_start;
    const std::vector<const Agent*> one{&agent};
    PlotMotion plot;
    plot.sync(one,{},0);
    plot.advance(one,0);
    agent.status=Status::idle;
    agent.last_event=EventKind::turn_stop;
    plot.sync(one,{},1);
    plot.advance(one,1.1);
    check(plot.cast()[0].routine==Routine::celebrate,"Successful finish did not animate");
    for(auto state:{Activity::queued,Activity::waiting}) {
        agent.activity=state;
        plot.sync(one,{},1.2);
        plot.advance(one,1.2);
        check(plot.cast()[0].routine==Routine::listen,"New work or input masked by previous finish");
    }
    agent.status=Status::working;
    agent.activity=Activity::ordinary;
    plot.sync(one,{},1.3);
    plot.advance(one,1.4);
    check(plot.cast()[0].routine==Routine::build,"Work did not preempt finish");
    for(const auto& scenery:{cafe_style(),tokyo_style()}) {
        PlotMotion team;
        Agent left{},right{};
        left.character_id="one";
        right.character_id="two";
        left.status=right.status=Status::idle;
        const std::vector<const Agent*> pair{&left,&right};
        team.sync(pair,{},0);
        for(int frame=0;frame<145;++frame) team.advance(pair,frame/30.,scenery.animation);
        check(team.has_meeting() && team.cast()[0].greeting==team.cast()[1].greeting &&
              team.cast()[0].greeting!=Greeting::wave && team.parcel().source<0,"Broken idle scene");
        left.activity=Activity::queued;
        team.sync(pair,{},4.85);
        team.advance(pair,4.85,scenery.animation);
        check(!team.has_meeting() && team.cast()[1].greeting==Greeting::wave,"Stale partner or prop");
    }
}

void check_busy_team(MotionStyle style) {
    std::vector<Agent> agents(10);
    std::vector<const Agent*> team;
    for (std::size_t i=0;i<agents.size();++i) {
        auto& a=agents[i];
        a.session_id=std::to_string(i);
        a.status=i<5?Status::working:Status::idle;
        if (i==0) a.orchestrator=true;
        if (i==3) a.activity=Activity::writing;
        if (i==4) a.agent_id="child";
        team.push_back(&a);
    }
    PlotMotion plot;
    plot.sync(team,{},0);
    float low[5]={10,10,10,10,10},high[5]{};
    for (int frame=0;frame<60;++frame) {
        plot.advance(team,frame/30.,style);
        int portable=0;
        for (int i=0;i<10;++i) {
            const auto& a=plot.cast()[i];
            const auto r=a.routine;
            const bool busy=r==Routine::build || r==Routine::plan || r==Routine::study || r==Routine::operate;
            check(busy==(i<5),"Active and idle agents shared a work routine");
            const std::string_view label = ui::nameplate_activity(agents[i], r);
            if (i<5) check(label==(i==3?"Writing":"Working"),"Nameplate missed a working agent");
            else if (r==Routine::read) check(label=="Reading on break","Reading animation was mislabeled");
            else check(label=="Idle","Resting agent appeared busy");
            if (r==Routine::operate) ++portable;
            if (i>=5) continue;
            low[i]=std::min(low[i],a.pose.right_arm);
            high[i]=std::max(high[i],a.pose.right_arm);
        }
        check(portable==2,"Missing workspaces beyond the three stations");
    }
    for (int i=0;i<5;++i) check(high[i]-low[i]>.55f,"Active worker has no visible gesture");
    agents[4].status=Status::idle;
    agents[4].last_event=EventKind::turn_stop;
    plot.sync(team,{},2);
    plot.advance(team,2.01,style);
    check(plot.cast()[4].routine!=Routine::operate,"Stopped actor kept working");
    check(std::string_view(ui::nameplate_activity(agents[4],plot.cast()[4].routine))=="Finished",
          "Completed worker still appeared active");
}

void check_hover_priority() {
    Agent a{};
    const auto label = [&](Routine r) { return std::string_view(ui::nameplate_activity(a,r)); };
    check(label(Routine::wave)=="Waving" && label(Routine::walk)=="Moving" &&
          label(Routine::relax)=="Idle","Hover missed the free character's current animation");
    a.activity=Activity::queued;
    check(label(Routine::walk)=="Queued","Movement masked queued work");
    a.native_children=2;
    a.activity=Activity::waiting;
    check(label(Routine::receive)=="Waiting for team","Waiting lead appeared idle");
    a.status=Status::working;
    a.activity=Activity::tool;
    check(label(Routine::walk)=="Using a tool","Movement masked a live tool call");
    a.activity=Activity::ordinary;
    check(label(Routine::offer)=="Working","Handoff masked an active turn");
}

void check_overlapping_returns() {
    Agent parent{}, children[3]{};
    parent.session_id="burst";
    std::vector<const Agent*> remaining{&parent};
    for (auto& child : children) {
        child.session_id=parent.session_id;
        child.agent_id=std::to_string(remaining.size());
        child.status=Status::working;
        remaining.push_back(&child);
    }
    PlotMotion plot;
    plot.sync(remaining,{},0);
    plot.advance(remaining,0);
    for (int i=0;i<3;++i) {
        const double now=.1*(i+1);
        const auto origin=plot.cast().back().feet;
        auto& child=children[2-i];
        child.status=Status::ended;
        child.last_event=EventKind::subagent_stop;
        remaining.pop_back();
        plot.child_stopped(child,remaining,now);
        plot.sync(remaining,{},now);
        plot.advance(remaining,now,neon_style().animation);
        check(plot.notes().size()==static_cast<std::size_t>(i+1),"Dropped an overlapping native return");
        const auto& note=plot.notes().back();
        check(note.origin.x==origin.x && note.origin.y==origin.y && note.receiver==plot.cast().front().key &&
              note.started==now,"Native return lost its origin, receiver or start time");
    }
    plot.advance(remaining,1.4);
    check(plot.notes().size()==2,"Overlapping returns did not expire independently");
    plot.sync(remaining,{},1.6);
    check(plot.notes().empty(),"Offscreen island retained expired returns");
}

void check_adult_mode(MotionStyle style) {
    Agent solo{};
    solo.status = Status::idle;
    solo.character_id = "solo";
    const std::vector<const Agent*> team{&solo};
    PlotMotion plot;
    plot.sync(team,{},0);
    const auto smoking = [&] { return plot.cast().front().routine == Routine::smoke; };
    for (int i=0; i<220; ++i) {
        plot.advance(team,i*.05,style);
        check(!smoking(),"Default settings allowed a smoke break");
    }
    // Opt in while a garden visit is due during the next break.
    for (int i=220; i<820 && !smoking(); ++i) plot.advance(team,i*.05,style,true);
    check(smoking() && std::string_view(ui::nameplate_activity(solo,plot.cast().front().routine))=="Smoke break",
          "Adult mode did not offer an idle smoke break");
    // Start from the same in-progress break for each interruption.
    const auto active = plot;
    const auto start = active.cast().front().smoke_at;
    for (int i=1; i<=30; ++i) {
        plot.advance(team,start+i*.1,style,true);
        check(smoking(),"An idle visit interrupted the smoke ring");
    }
    plot.advance(team,start+3.3,style,true);
    check(!smoking(),"Smoke break did not end");
    const auto idle = solo;
    for (int i=0; i<5; ++i) {
        plot=active;
        solo=idle;
        if (i==1) solo.status=Status::working;
        if (i==2) solo.native_children=1;
        if (i==3) solo.activity=Activity::waiting;
        if (i==4) solo.activity=Activity::queued;
        plot.advance(team,start+.01,style,i!=0);
        check(!smoking(),"Smoke break survived disabling Adult mode or starting work");
    }
}

void check_levels() {
    Companion pet{true};
    check(pet.level()==1 && pet.xp()==0 && Companion::xp_for_level(4)==9,
          "Egg or crown level changed");
    unsigned previous=0;
    for (unsigned level=2; level<=Companion::max_level; ++level) {
        const auto threshold=Companion::xp_for_level(level);
        check(threshold>=previous+3,"Level curve skipped a step");
        pet.replies=threshold-1;
        check(pet.level()==level-1,"Companion leveled early");
        pet.count_replies(1);
        check(pet.level()==level && pet.xp()==threshold,"Companion missed a level");
        previous=threshold;
    }
    check(Companion::xp_for_level(5000)==136247 && Companion::xp_for_level(9998)==999704 &&
          previous==999999 && pet.level()==9999,"Late levels lost their XP requirements");
    const auto large=std::numeric_limits<std::size_t>::max();
    pet.count_replies(large);
    check(pet.xp()==999999 && pet.level()==9999,"Additional replies wrapped the XP counter");
    pet.replies=2;
    pet.count_replies(large);
    check(pet.xp()==999999 && pet.level()==9999,"A large saved reply count wrapped during aggregation");
    for (const auto& reward : pet_milestones) {
        check(&Companion::milestone(reward.level)==&reward,"Missing reward at milestone");
        if (reward.level>1) check(Companion::next_milestone(reward.level-1)==&reward,
                                  "Next reward did not match its unlock level");
    }
    check(!Companion::next_milestone(9999),"Maximum level still has a locked reward");
}

void check_companion() {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path()/("aw-companion-"+std::to_string(std::random_device{}()));
    check(fs::create_directory(dir),"Could not create a test island");
    struct Scratch { fs::path dir; ~Scratch() { std::error_code ec; fs::remove_all(dir,ec); } } scratch{dir};
    IslandPreferences prefs(dir);
    Companion pet{true};
    for (unsigned stage=0; stage<3; ++stage) {
        pet.stage=stage;
        pet.replies=stage*3+2;
        check(!pet.ready() && pet.lights()==2,"Early upgrade");
        check(prefs.play("one",pet.ready(),1) && prefs.pet("one").stage==stage,"Play spent an unearned light");
        ++pet.replies;
        check(pet.ready() && prefs.play("one",pet.ready(),3),"Earned upgrade unavailable");
        IslandPreferences reopened(dir);
        check(reopened.pet("one").stage==stage+1 && reopened.pet("one").played<0 &&
              !reopened.pet("two").stage,"Upgrade did not survive reload or crossed projects");
        check(prefs.set("one",IslandStyle::neon) && prefs.pet("one").stage==stage+1,"Theme lost the companion");
    }
    pet.stage=3;
    check(!pet.ready() && prefs.play("one",false,14) && prefs.pet("one").stage==3,"Play advanced the final stage");

    Agent a{}, b{};
    a.character_id="first";
    b.character_id="other";
    a.completed_replies=4;
    PlotMotion plot;
    plot.sync({&a,&b},{},0);
    check(plot.cast().front().reply_at<0,"Old replies triggered a delivery");
    ++a.completed_replies;
    plot.sync({&b,&a},{},1);
    plot.sync({&a,&b},{},2);
    check(plot.cast().front().reply_at==1 && plot.cast().back().reply_at<0,"Reply replayed or changed owner");
    ++b.completed_replies;
    plot.sync({&a,&b},{},2.5);
    check(plot.cast()[1].reply_at==2.5 && plot.cast()[1].visit_at<0,
          "Second delivery interrupted a trip or lost its spark");
    for (auto style : {IslandStyle::meadow,IslandStyle::neon}) {
        const auto away=companion_pose(pet,plot,style,2.6);
        const auto home=companion_pose(pet,plot,style,6);
        const auto source=plot.cast().front().pose.position;
        check(std::hypot(away.position.x-source.x,away.position.z-source.z)<1.1f &&
              std::hypot(away.position.x-home.position.x,away.position.z-home.position.z)>2.f,
              "Companion failed to visit the reporting character and return");
    }
}

int main() {
    try {
        check_levels();
        check_adult_mode({});
        check_adult_mode(neon_style().animation);
        check_companion();
        Agent lead{}, worker{}, other{};
        lead.character_id="lead";
        lead.orchestrator=true;
        lead.activity=Activity::waiting;
        lead.status=Status::idle;
        worker.character_id="worker";
        worker.status=Status::working;
        other.character_id="other";
        other.status=Status::working;
        PlotMotion plot;
        std::vector<const Agent*> team{&lead,&worker,&other};
        plot.sync(team,{},0);
        plot.advance(team,0);
        check(plot.cast()[0].routine==Routine::listen,"Lead isn't waiting for the team");
        check(plot.cast()[1].routine==Routine::build,"No worker at the bench");
        check(plot.cast()[2].routine==Routine::study,"No worker at the crystal");
        const auto original=plot.cast()[1];
        const auto crystal=plot.cast()[2];
        float swing=0;
        double time=0;
        for(int i=0;i<48;++i) {
            plot.advance(team,time+=1./30.);
            const auto& smith=plot.cast()[1];
            check(smith.feet.x==original.feet.x && smith.feet.y==original.feet.y,"Smith orbiting a station");
            swing=std::max(swing,smith.pose.right_arm);
        }
        check(swing>1.7f,"Work animation lacks a stroke");
        std::swap(team.front(),team.back());
        worker.status=Status::idle;
        worker.last_event=EventKind::turn_stop;
        plot.sync(team,{{"1","worker","lead",true},{"2","lead","other",false}},time);
        check(plot.cast()[0].key=="other" && plot.cast()[0].station==crystal.station,"Sorting moved a busy worker");
        check(plot.cast()[1].feet.x==original.feet.x,"Teleported on activity change");
        int reports=0, tasks=0;
        bool walking=false, gliding=false, switched=false, in_flight=false;
        for(int i=0;i<360;++i) {
            if (i==51) {
                std::swap(team.front(),team.back());
                plot.sync(team,{},time);
            }
            const bool use_neon=i>0 && !switched;
            plot.advance(team,time+=1./30.,use_neon?neon_style().animation:MotionStyle{});
            if (plot.cast()[1].routine==Routine::walk) {
                const auto& pose=plot.cast()[1].pose;
                if (use_neon) gliding |= pose.stride==0 && pose.position.y>.2f;
                else walking=true;
            }
            const auto parcel=plot.parcel();
            if (parcel.source>=0) {
                if (use_neon && parcel.flight>.35f && parcel.flight<.65f) {
                    const auto before=plot.cast()[parcel.source];
                    plot.advance(team,time,MotionStyle{});
                    const auto& after=plot.cast()[parcel.source];
                    check(plot.parcel().flight==parcel.flight && plot.parcel().report &&
                          before.key==after.key && before.feet.x==after.feet.x &&
                          before.pose.right_arm!=after.pose.right_arm,"Style reset a report or reused the gesture");
                    switched=true;
                }
                if (!in_flight) parcel.report?++reports:++tasks;
                const auto& giver=plot.cast()[parcel.source];
                const auto& receiver=plot.cast()[parcel.target];
                check(giver.key==(parcel.report?"worker":"lead"),"Swapped sender");
                check(receiver.key==(parcel.report?"lead":"other"),"Swapped recipient");
                check(giver.routine==Routine::offer && receiver.routine==Routine::receive,"Out of sync");
                check(std::hypot(giver.feet.x-receiver.feet.x,giver.feet.y-receiver.feet.y)<1.7f,"Distant handoff");
            }
            in_flight=parcel.source>=0;
        }
        check(walking && gliding && switched,"Missing theme-specific movement or mid-report switch");
        check(reports==1 && tasks==1,"Dropped or repeated mail");
        check(!plot.has_meeting(),"Team remained stuck in a meeting");

        lead.activity=Activity::ordinary;
        team={&lead,&worker};
        plot.sync(team,{},time);
        bool greeting=false;
        for (int i=0;i<240;++i) {
            plot.advance(team,time+=1./12.);
            greeting |= plot.cast()[0].routine==Routine::wave;
            check(plot.parcel().source<0,"Idle actors invented a report");
        }
        check(greeting,"No idle interaction");

        Agent native{};
        native.status=Status::working;
        native.agent_id="child";
        native.session_id=lead.provider_session="same-session";
        team.push_back(&native);
        plot.sync(team,{},time);
        check(plot.has_meeting(),"Native spawn missed");
        native.last_event=EventKind::subagent_stop;
        team.pop_back();
        plot.child_stopped(native,team,time);
        plot.sync(team,{},time);
        check(plot.notes().size()==1 && plot.notes()[0].receiver=="lead" && plot.cast().size()==2,
              "Missing native return or dead agent retained");
        plot.child_stopped(native,team,time);
        check(plot.notes().size()==1,"Replayed old stop");
        plot.advance(team,time+2);
        check(plot.notes().empty(),"Return note leaked");
        check_overlapping_returns();
        check_hover_priority();
        check_wardrobe_motion();
        check_busy_team({});
        check_busy_team(cafe_style().animation);
        check_busy_team(tokyo_style().animation);
        check_busy_team(neon_style().animation);

        std::vector<Agent> crowd(128);
        team.clear();
        for (std::size_t i=0;i<crowd.size();++i) {
            crowd[i].session_id=std::to_string(i);
            crowd[i].status=Status::working;
            team.push_back(&crowd[i]);
        }
        plot.sync(team,{},time+3);
        std::set<int> assigned;
        for (const auto& actor : plot.cast()) assigned.insert(actor.station);
        check(assigned.size()==crowd.size() && *assigned.begin()==0,"Crowded island assigned overlapping stations");
        plot.advance(team,time+3.1);
        team.resize(7);
        plot.sync(team,{},time+3.2);
        plot.advance(team,time+3.3);
        check(plot.cast().size()==7,"Crowd failed to shrink");
        plot.sync({}, {},time+4);
        plot.advance({},time+4);
        check(plot.cast().empty(),"Removed project retained actors");
        std::cout<<"Motion, targeting, handoffs, idle behavior and native returns passed\n";
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
