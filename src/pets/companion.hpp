#pragma once

#include "island_style.hpp"
#include "pet_variants.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace agent_world {

struct PetMilestone {
    unsigned level;
    const char* title;
    const char* reward;
};

inline constexpr PetMilestone pet_milestones[] = {
    {1,    "Rookie",       "Egg"},
    {10,   "Trailblazer",  "Scarf"},
    {50,   "Dusk",         "Dusk colors"},
    {100,  "Skybound",     "Soaring wings"},
    {500,  "Twin Stars",   "Orbiting stars"},
    {1000, "Celestial",    "Halo"},
    {5000, "Aurora",       "Crystal wings"},
    {8000, "Guardian",     "Seven tails or fins"},
    {9999, "Ascendant",    "Star constellation"}
};

// Selection IDs are levels, never row numbers. New milestones must not
// change a saved form, and both styles share exactly the same unlocks.
struct PetEvolution {
    unsigned level;
    const char *title, *meadow, *neon;
    const char* description(IslandStyle style) const {
        return style==IslandStyle::neon ? neon : meadow;
    }
};

inline constexpr PetEvolution pet_evolutions[] = {
    {25, "Heart flight", "Hovers over its perch with two tails.", "Hovers over its pad with two fins."},
    {30, "Favorite spot", "Waits beside a favorite desk.", "Stands by at a favorite terminal."},
    {35, "First find", "Brings a seed home after a reply.", "Brings a power cell home after a reply."},
    {40, "Taking care", "Waters a sprout on the way home.", "Charges the cell on the way home."},
    {45, "A place of its own", "Weaves a nest from leaves.", "Builds a charging dock."},
    {50, "Dusk", "Curls up in the nest when work quiets down.", "Powers down in the dock between jobs."},
    {75, "First jumps", "Hops from home toward a nearby desk.", "Jets from the dock toward a nearby terminal."},
    {100, "Skybound", "Glides between desks on swept wings.", "Unfolds into a glider to visit terminals."},
    {250, "Homeward", "Circles home along a familiar route.", "Flies a return loop over its dock."},
    {500, "Twin Stars", "Escorts the letter during a handoff.", "Escorts the data packet during a handoff."},
    {1000, "Celestial", "Steers with three tails to land on a narrow perch.", "Steers with three fins to land on a narrow pad."},
    {2000, "Rooftop roost", "Watches the team from a raised lookout.", "Surveys the team from a high platform."},
    {3500, "Diving practice", "Drops from the lookout and flares its wings.", "Dives from the platform and fires its jets."},
    {5000, "Aurora", "Brakes with five tails after diving below the island.", "Flares five fins to brake below the island."},
    {6500, "Hidden garden", "Grows a hanging garden under the island.", "Tends a bank of lights beneath the island."},
    {7500, "Updraft", "Rides an updraft from the garden to the lookout.", "Surfs a thermal from the lights to the platform."},
    {8000, "Guardian", "Banks on seven tails and greets a returning worker.", "Banks on seven fins to meet a returning worker."},
    {8500, "Formation flight", "Flies in formation with two returning workers.", "Paces two returning workers in formation."},
    {9000, "First star", "Sends a star to guide a worker home.", "Deploys a guide star for a returning worker."},
    {9500, "Star paths", "Guides stars along separate routes and back.", "Dispatches stars on separate return routes."},
    {9900, "Rehearsal", "Practices a seven-star formation over the nest.", "Aligns seven stars over the dock."},
    {9995, "Final approach", "Gathers two more lights in the nest.", "Charges two more lights in the dock."},
    {9999, "Ascendant", "Nine stars escort the crew and return to nine tails.", "Nine stars escort the crew and return to nine fins."}
};

struct PetTraining {
    unsigned completed = 0, progress = 0, goal = 0;
};

// Only a saved character reply earns a light. Hook stops, chat prompts and
// error notices say nothing about whether the player received an answer.
struct Companion {
    bool present = false;
    std::uint64_t replies = 0;
    unsigned stage = 0;
    double played = -10;
    bool upgraded = false;
    unsigned prestige = 0;
    unsigned variant = 0;
    unsigned flourish = 0; // 0 follows the newest effect, 1 plays the original trick.
    unsigned form = 0; // 0 follows the newest evolution.

    static constexpr unsigned max_level = 9999;
    static constexpr unsigned max_xp = 999999;

    // Early levels keep the three-reply cadence. Distribute the remaining
    // cost cubically, using integer arithmetic for identical cutoffs on all
    // desktops. The largest numerator is less than 10^18.
    static constexpr unsigned xp_for_level(unsigned level) {
        if (level <= 1) return 0;
        if (level >= max_level) return max_xp;
        constexpr std::uint64_t last = max_level-1;
        const std::uint64_t n = level-1;
        return static_cast<unsigned>(3*n + (max_xp-3*last)*n*n*n/(last*last*last));
    }
    // Each prestige uses exactly one full run. Keep extra replies in the
    // lifetime total so waiting to claim a rank never costs earned XP.
    std::uint64_t lifetime_xp() const { return replies; }
    unsigned xp() const {
        const auto spent = std::uint64_t(prestige)*max_xp;
        return replies <= spent ? 0 : static_cast<unsigned>(std::min<std::uint64_t>(max_xp,replies-spent));
    }
    void count_replies(std::uint64_t count) {
        replies += std::min(count,std::numeric_limits<std::uint64_t>::max()-replies);
    }
    bool can_prestige() const {
        return present && stage==3 && xp()==max_xp && prestige<std::numeric_limits<unsigned>::max();
    }
    unsigned equipped_variant() const {
        return stage && variant_unlocked(variant,lifetime_xp(),prestige) ? variant : 0;
    }
    unsigned cosmetic_level() const { return prestige ? max_level : level(); }
    static const PetEvolution& evolution(unsigned level) {
        const auto* current = &pet_evolutions[0];
        for (const auto& row : pet_evolutions) {
            if (row.level>level) break;
            current=&row;
        }
        return *current;
    }
    bool form_unlocked(unsigned value) const {
        return !value || (value<=cosmetic_level() && evolution(value).level==value);
    }
    unsigned form_level() const {
        if (stage!=3) return 0;
        return form && form_unlocked(form) ? form : cosmetic_level();
    }
    // Split the XP between major evolutions into even practice sessions.
    // Each ends on a saved reply and the last lands exactly on the unlock.
    PetTraining training() const {
        constexpr unsigned start=1000;
        const auto earned=xp();
        if (stage!=3 || earned<xp_for_level(start)) return {};
        unsigned previous=xp_for_level(start), completed=0;
        for (const auto& row : pet_evolutions) {
            if (row.level<=start) continue;
            const auto end=xp_for_level(row.level);
            const auto span=end-previous;
            const unsigned pace=row.level<=5000 ? 110 : row.level<=8000 ? 175 : 250;
            const unsigned count=(span+pace-1)/pace;
            if (earned<end) {
                const auto offset=earned-previous;
                const auto done=offset*count/span;
                const auto boundary=[=](unsigned i) { return (span*i+count-1)/count; };
                const auto begin=boundary(done);
                return {completed+done,offset-begin,boundary(done+1)-begin};
            }
            completed+=count;
            previous=end;
        }
        return {completed,0,0};
    }
    static constexpr unsigned first_flourish = 30;
    static constexpr unsigned last_flourish = 9995;
    static constexpr unsigned growth_level(unsigned level) {
        return level>=max_level ? max_level : level<=25 ? level : level/5*5;
    }
    static constexpr unsigned next_growth(unsigned level) {
        return level>=max_level ? 0 : level<25 ? level+1 : std::min(max_level,level/5*5+5);
    }
    bool flourish_unlocked(unsigned value) const {
        return value<=1 || (value>=first_flourish && value<=last_flourish &&
                            value%5==0 && value<=cosmetic_level());
    }
    unsigned flourish_level() const {
        if (stage<3 || flourish==1) return 0;
        if (flourish && flourish_unlocked(flourish)) return flourish;
        const auto latest = std::min(last_flourish,growth_level(cosmetic_level()));
        return latest>=first_flourish ? latest : 0;
    }
    unsigned level() const {
        unsigned lo=1, hi=max_level;
        while (lo < hi) {
            const auto mid = (lo+hi+1)/2;
            if (xp_for_level(mid) <= xp()) lo = mid;
            else hi = mid-1;
        }
        return lo;
    }
    static const PetMilestone& milestone(unsigned level) {
        const auto* current = &pet_milestones[0];
        for (const auto& row : pet_milestones) {
            if (row.level > level) break;
            current = &row;
        }
        return *current;
    }
    static const PetMilestone* next_milestone(unsigned level) {
        for (const auto& row : pet_milestones) if (row.level > level) return &row;
        return nullptr;
    }

    unsigned lights() const {
        const std::size_t spent = 3 * stage;
        if (stage == 3) return 3;
        if (replies <= spent) return 0;
        return static_cast<unsigned>(std::min<std::uint64_t>(3,replies-spent));
    }
    bool ready() const { return present && stage < 3 && lights() == 3; }
    const char* action() const {
        return stage == 0 ? "Hatch" : stage == 1 ? "Wings" : stage == 2 ? "Crown" : "Play";
    }
};

struct CompanionPose {
    Vector3 position;
    float yaw, bounce;
    float bank = 0, flight = 0, rest = 0, dive = 0;
    bool preview = false;
};

inline constexpr Vector3 companion_nest{4.15f,.08f,4.15f};
CompanionPose companion_pose(const Companion& pet, const PlotMotion& motion, IslandStyle style, double now,
                             bool preview=false);
void draw_pet_habitat(const Companion& pet, const PlotMotion& motion, IslandStyle style, Vector3 center,
                      double now, const CompanionPose& pose);
Vector3 pet_star_position(unsigned index, Vector3 tip, const PlotMotion& motion, Vector3 center,
                          double now, const CompanionPose& pose);
void draw_companion(const Companion& pet, const PlotMotion& motion, IslandStyle style, Vector3 center, double now);
void draw_companion_preview(const Companion& pet, IslandStyle style, Vector3 center, double now, unsigned index);

} // namespace agent_world
