#include "pets/pet_badges.hpp"

#include <limits>
#include <stdexcept>
#include <string_view>

void check_pet_badges() {
    using namespace agent_world;
    const auto check=[](bool ok,const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    Companion pet{true};
    check(earned_badge_count(pet)==0,"An untouched egg already has achievements");
    for (const auto& badge : pet_badges) {
        for (const auto* row : badge.pixels)
            check(std::string_view(row).size()==9,"Incomplete pet badge sprite");
    }

    pet.replies=1;
    check(earned_badge_count(pet)==1 && pet_badges[0].earned(pet),"First reply badge missing");
    pet.replies=9;
    pet.stage=2;
    check(earned_badge_count(pet)==1,"A crown badge requires claiming the upgrade");
    pet.stage=3;
    check(earned_badge_count(pet)==2 && pet_badges[1].earned(pet),"Crown badge missing");

    const unsigned thresholds[]={100,Companion::xp_for_level(100),Companion::xp_for_level(1000),
                                 100000,Companion::max_xp};
    for (unsigned i=0; i<std::size(thresholds); ++i) {
        const auto& badge=pet_badges[i+2];
        pet.replies=thresholds[i]-1;
        check(!badge.earned(pet) && earned_badge_count(pet)==i+2,"Pet badge unlocked too early");
        pet.count_replies(1);
        check(badge.earned(pet) && earned_badge_count(pet)==i+3,"Missing pet badge at its threshold");
    }
    check(!pet_badges[7].earned(pet),"The prestige badge requires a confirmed prestige");
    pet.prestige=1;
    check(pet.level()==1 && earned_badge_count(pet)==std::size(pet_badges),
          "Prestige lost previous achievements or missed its own badge");
    pet.replies=std::numeric_limits<std::uint64_t>::max();
    ++pet.prestige;
    check(earned_badge_count(pet)==std::size(pet_badges),"Lifetime badges wrapped or counted twice");
    check(!earned_badge_count(Companion{true}),"Badges crossed projects");
}
