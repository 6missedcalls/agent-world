#include "pets/companion.hpp"
#include "raymath.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace agent_world;

void check(bool ok, const char* failure) {
    if (!ok) throw std::runtime_error(failure);
}

Companion crowned(unsigned level) { return {true,Companion::xp_for_level(level),3}; }

float distance(Vector3 p, Vector3 q) { return std::hypot(p.x-q.x,p.z-q.z); }

void patrols(IslandStyle style) {
    PlotMotion empty, plot;
    Agent worker{}, lead{};
    lead.character_id="lead";
    lead.orchestrator=true;
    worker.character_id="worker";
    lead.status=worker.status=Status::working;
    const std::vector<const Agent*> team{&lead,&worker};
    plot.sync(team,{},0);
    plot.advance(team,0);
    for (const auto& row : pet_evolutions) {
        const auto pet=crowned(row.level);
        for (const auto* scene : {&plot,&empty}) {
            auto previous=companion_pose(pet,*scene,style,0);
            for (int frame=1;frame<=26*60;++frame) {
                const auto pose=companion_pose(pet,*scene,style,frame/60.);
                const auto p=pose.position;
                check(std::abs(p.x)<8 && std::abs(p.z)<8 && p.y> -1.5f && p.y<5,
                      "Patrol left its island");
                check(p.y>.48f || std::max(p.x,p.z)>5.3f,"Dive clipped through the deck");
                check(std::abs(pose.bank)<=1 && pose.flight>=0 && pose.flight<=1 &&
                      pose.rest>=0 && pose.rest<=1 && pose.dive>=0 && pose.dive<=1,
                      "Pose blend outside its range");
                check(Vector3Distance(p,previous.position)<.31f,"Discontinuous patrol");
                previous=pose;
            }
        }
        const auto preview=companion_pose(pet,plot,style,8,true);
        check(preview.preview && distance(preview.position,companion_nest)<.001f &&
              (preview.rest>0)==(row.level==50),
              "Collection preview left the portrait");
    }
    const auto sample=[&](unsigned level,double t) { return companion_pose(crowned(level),plot,style,t); };
    check(distance(sample(25,7).position,companion_nest)<.01f &&
          distance(sample(30,7).position,plot.cast()[1].pose.position)<1.1f,
          "Favorite desk visit missing or unlocked early");
    check(companion_pose(crowned(50),empty,style,2).rest>.95f && !sample(50,2).rest,
          "Dusk nap ignored active desks");
    check(distance(sample(75,7).position,plot.cast()[0].pose.position)<1.1f &&
          sample(75,4.5).flight>.9f,"First jumps did not target the nearest desk");
    check(distance(sample(100,7).position,sample(100,10).position)>2 &&
          sample(100,8.5).flight>.9f,"Missing flight between desks");
    check(distance(sample(100,11.5).position,sample(250,11.5).position)>.7f,
          "Missing homeward loop");
    check(sample(2000,16).position.y>sample(1000,16).position.y+1,
          "Lookout is no higher than the first perch");
    check(sample(3500,17.5).dive>.9f && !sample(2000,17.5).dive,
          "Diving practice missed its unlock");
    check(sample(5000,19.5).position.y<0 && sample(6500,19.5).position.y<0 &&
          sample(7500,22).position.y>2.5f,"Missing below-deck pass or updraft");
    check(sample(8000,8.5).bank>sample(7500,8.5).bank,"Guardian failed to bank over desks");

    auto trained=crowned(1000);
    const auto before=companion_pose(trained,plot,style,23.5);
    trained.count_replies(trained.training().goal);
    check(before.bank*companion_pose(trained,plot,style,23.5).bank<0,
          "Finished practice session did not change the next drill");
    auto equipped=crowned(9999);
    equipped.form=25;
    check(distance(companion_pose(equipped,plot,style,7).position,companion_nest)<.01f,
          "An equipped early form flew a late-game patrol");
}

void handoffs(IslandStyle style) {
    Agent lead{}, worker{}, second{};
    lead.character_id="lead";
    lead.orchestrator=true;
    lead.provider_session=worker.session_id=second.session_id="team";
    worker.agent_id="one";
    second.agent_id="two";
    worker.character_id="worker";
    lead.status=worker.status=second.status=Status::working;
    PlotMotion plot;
    std::vector<const Agent*> team{&lead,&worker,&second};
    plot.sync(team,{{"id","worker","lead",true}},0);
    bool flew=false;
    for (int i=0;i<=300;++i) {
        const double t=i/60.;
        plot.advance(team,t);
        const auto parcel=plot.parcel();
        if (parcel.source<0 || parcel.flight<.45f || parcel.flight>.55f) continue;
        const auto p=companion_pose(crowned(500),plot,style,t);
        check(p.flight>.95f && distance(p.position,plot.cast()[0].pose.position)<1.7f &&
              distance(p.position,companion_nest)>2,"Pet failed to escort a team handoff");
        flew=true;
    }
    check(flew,"Handoff fixture never took flight");
    worker.last_event=second.last_event=EventKind::subagent_stop;
    team.resize(1);
    plot.child_stopped(worker,team,10);
    plot.child_stopped(second,team,10);
    plot.sync(team,{},10);
    const auto solo=companion_pose(crowned(8000),plot,style,10.43);
    const auto paired=companion_pose(crowned(8500),plot,style,10.43);
    check(plot.notes().size()==2 && distance(solo.position,paired.position)>.6f,
          "Formation flight ignored the second returning worker");
    const auto guide=pet_star_position(0,companion_nest,plot,{},10.43,paired);
    const auto other=pet_star_position(1,companion_nest,plot,{},10.43,paired);
    check(distance(guide,other)>.8f,"Two simultaneous returns shared a guide star");
    ++lead.completed_replies;
    plot.sync(team,{},14);
    const auto visiting=companion_pose(crowned(9999),plot,style,15.5);
    check(distance(visiting.position,plot.cast().front().pose.position)<1.1f &&
          distance(companion_pose(crowned(9999),plot,style,17.6).position,companion_nest)<.01f,
          "A patrol interrupted reply collection");
    auto playing=crowned(9999);
    playing.played=14.7;
    const auto trick=companion_pose(playing,plot,style,15.5);
    check(trick.bounce>.99f && distance(trick.position,visiting.position)<1,
          "Play teleported the companion away from a delivery");

    const Vector3 center{13.6f,0,27.2f};
    const auto tip=Vector3Add(center,companion_nest);
    const auto pose=companion_pose(crowned(9999),plot,style,8);
    const auto preview=companion_pose(crowned(9999),plot,style,8,true);
    playing.played=1;
    const auto launch=companion_pose(playing,plot,style,1.8);
    check(distance(pet_star_position(0,tip,plot,center,1.8,launch),tip)>3,
          "Play did not launch a guide star outside patrol time");
    Vector3 previous{};
    for (unsigned i=0;i<9;++i) {
        const auto star=pet_star_position(i,tip,plot,center,8,pose);
        check(Vector3Distance(star,previous)>.3f && distance(star,tip)>3,
              "Stars followed identical paths or never launched");
        check(distance(Vector3Subtract(star,center),plot.cast()[0].pose.position)<1.4f,
              "Guide star targeted a departed worker or the wrong island");
        check(Vector3Distance(pet_star_position(i,tip,plot,center,13,pose),tip)<.001f &&
              Vector3Distance(pet_star_position(i,tip,plot,center,8,preview),tip)<.001f,
              "Stars failed to rejoin animated tips or left the portrait");
        previous=star;
    }
}
} // namespace

int main() {
    try {
        for (auto style : {IslandStyle::meadow,IslandStyle::neon}) {
            patrols(style);
            handoffs(style);
        }
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
