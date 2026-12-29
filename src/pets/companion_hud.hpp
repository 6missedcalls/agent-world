#pragma once

#include "companion.hpp"
#include "pet_flourish.hpp"
#include "pet_growth.hpp"
#include "typography.hpp"

namespace agent_world::ui {

inline std::string pet_number(std::uint64_t value) {
    std::string digits = std::to_string(value);
    for (auto i=digits.size(); i>3; i-=3) digits.insert(i-3,",");
    return digits;
}

inline std::string level_label(unsigned level) {
    return "Lv "+pet_number(level);
}

inline std::string pet_rank(const Companion& pet) {
    return (pet.prestige ? "P"+pet_number(pet.prestige)+"  " : "")+level_label(pet.level());
}

inline std::string training_label(PetTraining training, unsigned form) {
    const auto number=pet_number(training.completed+1);
    return (form<1000 ? "Lesson "+number+" this run" : "Flight lesson "+number)+"   "+
           pet_number(training.progress)+" / "+pet_number(training.goal)+" XP";
}

inline std::string appearance_reward(unsigned level) {
    if (level>=1 && level<=std::size(early_pet_rewards)) return early_pet_rewards[level-1];
    const auto& milestone=Companion::milestone(level);
    if (milestone.level==level) return milestone.reward;
    const auto& evolution=Companion::evolution(level);
    return evolution.level==level ? evolution.title : "";
}

inline void collection_button(const Typography& type, Rectangle r, bool pointed, const Companion& pet) {
    plate(r,pointed?hover:tile,pointed||pet.can_prestige()?gold:line);
    const float x=r.x+r.width*.5f, y=r.y+22;
    const Color trim=pet.prestige ? pet_variants[std::size(pet_variants)-1].color : gold;
    cut({x-14,y-10,28,21},edge,3);
    cut({x-12,y-8,24,17},bronze,2);
    cut({x-12,y-8,24,8},trim,2);
    DrawRectangleRec({x-12,y,24,2},edge);
    gem(x,y+1,pet.can_prestige()?green:cream);
    const auto label=pet.prestige ? "P"+pet_number(pet.prestige) : std::string("Pets");
    type.text(label,{std::max(r.x+6,x-type.width(label,17,true)*.5f),r.y+32},17,
              pet.prestige?gold:cream,true,r.width-12);
}

inline void companion_button(const Typography& type, Rectangle r, const Companion& pet,
                             bool neon, bool pointed, bool level_up, double now) {
    const float t = static_cast<float>(now);
    const auto level = pet.level();
    const bool maximum = level==Companion::max_level;
    const Color accent = neon ? Color{78,238,245,255} : green;
    const bool playing = now-pet.played < 1.6;
    const bool ready = pet.ready() && !playing;
    const bool highlight = maximum || level_up || ready;
    plate(r,pointed?hover:panel,highlight?gold:pointed?accent:line);
    const float x = r.x+22, y = r.y+26+std::round(1.6f*std::sin(4*t));
    const auto px = [&](float u,float v,float w,float h,Color color) {
        DrawRectangleRec({x+u,y+v,w,h},color);
    };
    // Pixel portrait doubles as a preview of the hatched pet.
    if (!pet.stage) {
        px(-6,-8,12,17,cream); px(-8,-4,16,10,cream); px(-3,-11,6,4,cream);
        if (neon) { px(-8,-3,16,6,edge); px(-5,-1,10,2,accent); }
        else { px(-5,-3,4,4,bronze); px(1,2,4,4,accent); }
    } else {
        const auto variant=pet.equipped_variant();
        const auto coat=variant ? pet_variants[variant].color : neon?lilac:gold;
        px(-10,-6,20,14,coat);
        px(-9,-2,18,8,neon?edge:cream);
        for (int d : {-1,1}) {
            px(7*d-2,-10,4,6,variant?coat:neon?accent:gold);
            px(4*d-1,0,2,4,neon?accent:edge);
        }
    }
    if (pet.stage==3) {
        px(-5,-13,10,3,gold);
        for (int d : {-1,0,1}) px(4*d-1,-16,2,4,gold);
    }
    if (highlight) star(x+10,y-10,1.55f+.65f*std::sin(6*t),gold);
    const float left = r.x+41, right = r.x+r.width-12;
    const auto label = playing && pet.upgraded ? (pet.stage==1?"Hatch!":pet.stage==2?"Wings!":"Crown!") :
        playing ? (pet.stage ? "Play!" : "Egg") :
        !pet.stage && !ready ? "Egg" : pet.action();
    type.text(level_label(level),{left,r.y+4},22,maximum?gold:cream,true);
    type.text(label,{right-type.width(label,19,true),r.y+6},19,ready?gold:cream,true);
    type.text(level_up ? "Level up!" : Companion::milestone(level).title,{left,r.y+25},16,
              maximum||level_up?gold:lilac,true,right-left-43);
    const auto start = Companion::xp_for_level(level);
    const auto cost = Companion::xp_for_level(level+1)-start;
    if (pet.stage<3) {
        for (unsigned i=0; i<3; ++i)
            gem(right-33+14*i,r.y+34,i<pet.lights()?(ready?gold:accent):line);
    } else if (maximum) {
        type.text("MAX",{right-type.width("MAX",16,true),r.y+25},16,gold,true);
    } else {
        const auto earned = std::to_string(pet.xp()-start)+"/"+std::to_string(cost);
        type.text(earned,{right-type.width(earned,15,true),r.y+26},15,accent,true);
    }
    const float progress = maximum ? 1.f : float(pet.xp()-start)/float(cost);
    cut({r.x+10,r.y+43,r.width-20,7},edge,2);
    const float fill = std::round((r.width-22)*progress);
    cut({r.x+11,r.y+44,fill,5},maximum?gold:accent,1);
    if (maximum || level_up)
        star(r.x+11+(r.width-22)*std::fmod(t*.55f,1.f),r.y+46,1.5f,cream);
}

inline void companion_details(const Typography& type, Rectangle r, const Companion& pet) {
    const unsigned level = pet.level();
    const auto next = Companion::next_growth(level);
    const float x = r.x+14, width = r.width-28;
    plate(r,well,next?line:gold);
    const auto total = pet_number(pet.xp())+" XP";
    type.text(Companion::milestone(level).title,{x,r.y+7},22,gold,true);
    type.text(total,{x+width-type.width(total,20,true),r.y+8},20,cream,true);
    const std::string progress = next ?
        std::to_string(Companion::xp_for_level(level+1)-pet.xp())+" XP to "+level_label(level+1) :
        "Maximum level reached";
    type.text(progress,{x,r.y+32},14,cream,false,width);
    const auto appearance=appearance_reward(next);
    std::string reward;
    if (pet.can_prestige()) reward="Prestige available in Pet collection";
    else if (pet.prestige) reward="All forms and cosmetics kept";
    else if (!next) reward="Nine-star constellation";
    else if (pet.stage==3 && level>=pet_evolutions[0].level) {
        for (const auto& row : pet_evolutions) {
            if (row.level<=level) continue;
            reward="Evolution at "+level_label(row.level)+"   "+row.title;
            break;
        }
    } else reward=level_label(next)+"   "+(appearance.empty() ? pet_flourish_name(next) : appearance);
    type.text(reward,{x,r.y+53},15,green,false,width);
    std::string hint = "Each saved character reply earns 1 XP.";
    if (pet.ready()) {
        hint = pet.stage==0 ? "Click to hatch your companion." :
            pet.stage==1 ? "Click to give your companion wings." : "Click to unlock the crown and rewards.";
    } else if (pet.stage<3) {
        hint = std::to_string(pet.lights())+"/3 replies to "+
               (pet.stage==0 ? "hatch" : pet.stage==1 ? "unlock wings" : "earn a crown")+". Each reply earns 1 XP.";
    } else if (const auto training=pet.training(); training.goal) {
        hint=training_label(training,pet.form_level());
    } else if (pet.form) {
        hint=std::string("Equipped form   ")+Companion::evolution(pet.form).title;
    } else if (!next) {
        hint="Click to launch your stars.";
    }
    type.text(hint,{x,r.y+75},13,lilac,false,width);
}

} // namespace agent_world::ui
