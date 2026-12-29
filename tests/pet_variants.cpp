#include "pets/companion.hpp"
#include "pets/pet_growth.hpp"
#include "pets/pet_variants.hpp"

#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>

void check_pet_variants() {
    using namespace agent_world;
    if (!variant_unlocked(0,0,0)) throw std::runtime_error("The classic pet must always be available");
    constexpr std::uint64_t costs[] = {100,1000,10000,100000};
    for (unsigned i=0; i<std::size(costs); ++i) {
        const auto index = i+1;
        if (variant_unlocked(index,costs[i]-1,0) || !variant_unlocked(index,costs[i],0) ||
            !variant_unlocked(index,costs[i],1))
            throw std::runtime_error("A rare variant unlocked early or disappeared after prestige");
    }
    constexpr auto max_xp = std::numeric_limits<std::uint64_t>::max();
    constexpr auto max_id = std::numeric_limits<unsigned>::max();
    if (variant_unlocked(5,max_xp,0) || !variant_unlocked(5,0,1) || !variant_unlocked(5,max_xp,2))
        throw std::runtime_error("The prestige variant requires a completed prestige");
    if (variant_unlocked(std::size(pet_variants),max_xp,max_id) || variant_unlocked(max_id,max_xp,max_id))
        throw std::runtime_error("Invalid pet variant index accepted");

    static_assert(std::size(early_pet_rewards)==25);
    std::set<std::string_view> rewards;
    for (unsigned i=0; i<std::size(early_pet_rewards); ++i) {
        const std::string_view name=early_pet_rewards[i];
        if (name.empty() || !rewards.insert(name).second || Companion::growth_level(i+1)!=i+1)
            throw std::runtime_error("A level from one through twenty-five has no distinct reward");
    }
    PlotMotion idle;
    for (auto style : {IslandStyle::meadow, IslandStyle::neon}) {
        const auto height=[&](const Companion& pet) { return companion_pose(pet,idle,style,3).position.y; };
        Companion pet{true,Companion::xp_for_level(20)-1,3};
        const auto grounded=height(pet);
        pet.count_replies(1);
        const auto hovering=height(pet);
        if (hovering-grounded<.20f) throw std::runtime_error("Level twenty failed to unlock levitation");
        pet.stage=2;
        if (height(pet)!=grounded) throw std::runtime_error("A pre-crown pet levitated early");
        pet.stage=3;
        pet.replies=Companion::max_xp;
        // The adult may be asleep at t=3. Its rest cycle and flight height
        // should both remain intact after a new run starts.
        const auto before=height(pet);
        const auto airborne=companion_pose(pet,idle,style,4).position.y;
        pet.prestige=1;
        if (height(pet)!=before || companion_pose(pet,idle,style,4).position.y!=airborne ||
            airborne<grounded+.15f) throw std::runtime_error("Prestige changed rest or levitation");
    }
}
