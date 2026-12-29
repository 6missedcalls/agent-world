#pragma once

#include "companion.hpp"
#include "typography.hpp"

#include <iterator>

namespace agent_world {

// The collection is a view of permanent progress. Never use the level or
// remaining XP of the current prestige run to decide which medals to show.
enum class BadgeGoal { xp, stage, level, prestige };

struct PetBadge {
    const char* name;
    const char* description;
    BadgeGoal goal;
    unsigned target;
    Color color, trim;
    const char* pixels[9];

    std::uint64_t progress(const Companion& pet) const {
        switch (goal) {
        case BadgeGoal::xp: return pet.lifetime_xp();
        case BadgeGoal::stage: return pet.stage;
        case BadgeGoal::level: return pet.cosmetic_level();
        case BadgeGoal::prestige: return pet.prestige;
        }
        return 0;
    }
    bool earned(const Companion& pet) const { return progress(pet)>=target; }
};

inline constexpr PetBadge pet_badges[] = {
    {"Hello World", "Get your first reply", BadgeGoal::xp, 1, ui::green, {53,170,168,255},
     {".*******.", "*+++++++*", "*+++++++*", "*+o+o+o+o", "*+++++++o",
      "o+++++++o", ".o++oooo.", "..+o.....", "..o......"}},
    {"Royalty", "Claim the crown", BadgeGoal::stage, 3, ui::gold, ui::bronze,
     {"....*....", "*..+++..*", "+..+++..+", "++o+++o++", ".+++*+++.",
      ".++*o*++.", ".ooooooo.", ".**+++++.", ".ooooooo."}},
    {"Hidden Gem", "Earn 100 XP", BadgeGoal::xp, 100, {70,220,248,255}, {67,127,223,255},
     {"..**+++..", ".*+*++++.", "*++*++ooo", "***++++++", ".+*+++oo.",
      "..+*++o..", "...++o...", "....o....", "........."}},
    {"High Flyer", "Reach level 100", BadgeGoal::level, 100, {255,150,180,255}, {246,87,132,255},
     {".......**", ".....**++", "...**++oo", ".**+++o..", "*++++++o.",
      "*+++ooo..", "*++++o...", ".++oo....", ".o......."}},
    {"Star Chaser", "Reach level 1,000", BadgeGoal::level, 1000, ui::gold, {245,123,86,255},
     {"....*....", "....+....", "...*++...", "***++++++", ".++++++o.",
      "..*+++o..", "..++++o..", ".+++o+oo.", ".+o...oo."}},
    {"Treasure", "Earn 100,000 XP", BadgeGoal::xp, 100000, ui::gold, {207,107,53,255},
     {"..*...*..", ".**+++*+.", "*oo+o+oo+", "+oo+o+oo+", "+++***+++",
      "ooo+o+ooo", "+oo+++oo+", "+ooooooo+", ".+++++++."}},
    {"Summit", "Reach level 9,999", BadgeGoal::level, Companion::max_level,
     {166,160,255,255}, {102,100,215,255},
     {"....*....", "...***...", "...**+...", "..***++..", "..*+*+o..",
      ".++**ooo.", ".++*++oo.", "++++++ooo", "+++oooooo"}},
    {"Encore", "Prestige once", BadgeGoal::prestige, 1, ui::gold, {255,99,158,255},
     {"oo.....oo", ".oo...oo.", "..oo.oo..", "...***...", "..*++++..",
      ".*++*+++.", ".++***++.", "..++*++..", "...+++..."}}
};

inline unsigned earned_badge_count(const Companion& pet) {
    unsigned count=0;
    for (const auto& badge : pet_badges) if (badge.earned(pet)) ++count;
    return count;
}

namespace ui {

inline void draw_pet_badges(const Typography& type, Rectangle area, const Companion& pet, Vector2 mouse) {
    const bool wide=area.width>=444;
    const bool tall=area.height>=240;
    const float gap=tall?8:5;
    const float w=std::floor((area.width-gap)/2);
    const float h=std::floor((area.height+gap)/((std::size(pet_badges)+1)/2))-gap;
    const float unit=wide && tall?3:2;
    for (std::size_t i=0; i<std::size(pet_badges); ++i) {
        const auto& badge=pet_badges[i];
        const auto progress=badge.progress(pet);
        const bool done=progress>=badge.target;
        const Rectangle r{area.x+(i%2)*(w+gap),area.y+(i/2)*(h+gap),w,h};
        const bool over=CheckCollisionPointRec(mouse,r);
        const float center=std::round(r.y+h*.5f);
        cut(r,over?hover:done?tile:well);

        // Each nine-pixel emblem has an ink color, a second shade and a glint.
        const float iconX=r.x+(unit==3?14:10);
        for (int y=0; y<9; ++y) for (int x=0; x<9; ++x) {
            const char p=badge.pixels[y][x];
            if (p=='.') continue;
            const auto ink=p=='*' ? (done?cream:lilac) :
                p=='+' ? (done?badge.color:line) : (done?badge.trim:tile);
            DrawRectangleRec({iconX+x*unit,center+(y-4.5f)*unit,unit,unit},ink);
        }

        // A check and a padlock keep the state readable without color.
        const float right=r.x+r.width-10;
        const float top=center-(tall?16:12);
        if (done) {
            for (int d=0; d<6; ++d)
                DrawRectangleRec({right-3-2*d,top+2*std::min(d,8-d),3,3},green);
        } else {
            cut({right-10,top+4,10,8},lilac,1);
            for (int d : {0,6}) DrawRectangleRec({right-9+d,top,2,5},lilac);
            DrawRectangleRec({right-8,top-1,6,2},lilac);
            DrawRectangleRec({right-6,top+6,2,4},well);
        }

        const float left=iconX+9*unit+(wide?13:9);
        const float width=right-left;
        type.text(badge.name,{left,center-(tall?24:20)},wide && tall?22:19,
                  done?cream:lilac,true,width-17);
        std::string label=badge.description;
        if (over && !done && badge.target>1) {
            const auto units=badge.goal==BadgeGoal::xp?" XP":badge.goal==BadgeGoal::level?" levels":" upgrades";
            label=std::to_string(progress)+" / "+std::to_string(badge.target)+units;
        }
        type.text(label,{left,center+(tall?1:0)},wide && tall?15:13,done?cream:lilac,false,width);
        const float bar=center+(tall?20:16);
        cut({left,bar,width,3},line,1);
        const float earned=done?width:std::floor(width*progress/badge.target);
        cut({left,bar,earned,3},badge.color,1);
    }
}

} // namespace ui
} // namespace agent_world
