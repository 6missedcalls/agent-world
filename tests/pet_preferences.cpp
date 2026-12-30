#include "island_preferences.hpp"

#include <limits>
#include <random>
#include <stdexcept>

namespace {
void check_evolutions() {
    using namespace agent_world;
    constexpr unsigned levels[]{25,30,35,40,45,50,75,100,250,500,1000,2000,3500,5000,6500,
                                7500,8000,8500,9000,9500,9900,9995,9999};
    static_assert(std::size(pet_evolutions)==std::size(levels));
    Companion pet{true,0,3};
    for (unsigned i=0;i<std::size(levels);++i) {
        const auto level=levels[i];
        const auto& row=pet_evolutions[i];
        pet.replies=Companion::xp_for_level(level)-1;
        pet.form=level;
        if (pet.form_unlocked(level) || pet.form_level()!=level-1)
            throw std::runtime_error("Locked evolution selected or unlocked early");
        pet.count_replies(1);
        if (row.level!=level || &Companion::evolution(level)!=&row || !*row.title ||
            !*row.description(IslandStyle::meadow) || !*row.description(IslandStyle::neon) ||
            !pet.form_unlocked(level) || pet.form_level()!=level || pet.training().progress)
            throw std::runtime_error("An evolution failed to unlock on its exact XP boundary");
        pet.count_replies(5000);
        if (pet.form_level()!=level) throw std::runtime_error("New replies changed a pinned form");
    }
    pet.form=0;
    // Track every XP boundary, including lessons adjacent to major unlocks.
    const auto start=Companion::xp_for_level(1000);
    pet.replies=start-1;
    if (pet.training().goal) throw std::runtime_error("Practice started before Celestial");
    unsigned finished=0, progress=0;
    for (pet.replies=start;pet.replies<Companion::max_xp;++pet.replies) {
        const auto lesson=pet.training();
        if (lesson.goal<100 || lesson.goal>250 || lesson.completed!=finished ||
            lesson.progress!=progress || lesson.progress>=lesson.goal)
            throw std::runtime_error("Practice progress skipped a reply or reset before a lesson ended");
        if (++progress==lesson.goal) {
            ++finished;
            progress=0;
        }
    }
    if (progress || pet.training().completed!=finished || pet.training().goal)
        throw std::runtime_error("Ascendant should complete the final lesson");
    pet.prestige=1;
    if (pet.training().completed || pet.training().goal || pet.form_level()!=9999)
        throw std::runtime_error("Prestige should restart practice and keep earned forms");
    pet.count_replies(start+1);
    if (pet.training().progress!=1) throw std::runtime_error("Practice ignored the new run");
    pet.stage=2;
    if (pet.form_level() || pet.training().goal) throw std::runtime_error("Crown requirement bypassed");
}
} // namespace

void check_pet_preferences() {
    check_evolutions();
    namespace fs = std::filesystem;
    using namespace agent_world;
    const auto check = [](bool ok, const char* why) {
        if (!ok) throw std::runtime_error(why);
    };
    const auto dir = fs::temp_directory_path()/("aw-pet-prefs-"+std::to_string(std::random_device{}()));
    check(fs::create_directory(dir),"Could not create collection fixture");
    struct Scratch {
        fs::path dir;
        ~Scratch() { std::error_code ec; fs::remove_all(dir,ec); }
    } scratch{dir};
    const std::string root = "one";
    const auto prefix = "island-"+std::to_string(island_key(root));
    const auto stage = dir/(prefix+".companion");
    const auto file = dir/(prefix+".collection");
    const auto temp = dir/(prefix+".collection.tmp");
    constexpr std::uint64_t cap = Companion::max_xp;
    IslandPreferences prefs(dir), other(dir);
    {
        auto current=IslandStyle::meadow;
        for(auto style:island_styles) {
            check(current==style && parse_style(style_key(style))==style,"Inconsistent style cycle");
            check(prefs.set("styling",style) && IslandPreferences(dir).get("styling")==style,
                  "Style did not survive restart");
            current=alternate(current);
        }
        check(current==IslandStyle::meadow && parse_style("future")==IslandStyle::meadow,
              "Last style or unknown key did not fall back to Meadow");
    }
    Companion pet{true};
    check(prefs.restore_collection(root,pet) && !fs::exists(file) && !fs::exists(dir/"companions.lock") &&
          !other.pet(root).stage,
          "An empty island created collection progress");
    pet.replies = cap;
    check(!prefs.equip_variant(root,pet,1) && !prefs.prestige(root,pet) &&
          !prefs.equip_flourish(root,pet,30) && !prefs.equip_form(root,pet,25),
          "An egg can equip cosmetics or prestige");
    std::ofstream(stage) << "3\n";
    pet.stage = prefs.pet(root).stage;
    pet.played = 7;
    pet.upgraded = true;
    pet.replies = cap-1;
    check(pet.stage==3 && prefs.restore_collection(root,pet) && !prefs.prestige(root,pet),
          "Legacy crown did not migrate or an early prestige succeeded");
    check(!prefs.equip_variant(root,pet,5) && !prefs.equip_variant(root,pet,99) &&
          prefs.equip_variant(root,pet,4), "Invalid, locked or unlocked variant handled incorrectly");
    check(!prefs.equip_flourish(root,pet,29) && !prefs.equip_flourish(root,pet,31) &&
          !prefs.equip_flourish(root,pet,10000) && prefs.equip_flourish(root,pet,9995),
          "Invalid or unlocked Play effect handled incorrectly");
    check(!prefs.equip_form(root,pet,9999) && !prefs.equip_form(root,pet,9990) &&
          !prefs.equip_form(root,pet,10000) && prefs.equip_form(root,pet,6500),
          "Invalid form level accepted or unlocked form rejected");
    pet.count_replies(1);
    check(prefs.restore_collection(root,pet) && pet.prestige==0 && pet.level()==9999,
          "Awarding the final XP automatically claimed a rank");

    // Explicit changes must fail without changing the saved rank or selection.
    check(fs::create_directory(temp) && !prefs.prestige(root,pet) && !prefs.equip_variant(root,pet,2) &&
          !prefs.equip_flourish(root,pet,1) && !prefs.equip_form(root,pet,0) &&
          pet.prestige==0 && pet.variant==4 && pet.flourish==9995 && pet.form==6500,
          "Failed atomic replacement changed the pet");
    Companion lower{true,2,3};
    check(other.restore_collection(root,lower) && lower.lifetime_xp()==cap && lower.variant==4,
          "Restoring a smaller roster rewrote or lost lifetime XP");
    check(fs::remove(temp) && prefs.prestige(root,pet) && pet.prestige==1 && !prefs.prestige(root,pet) &&
          pet.level()==1 && pet.cosmetic_level()==9999 && pet.equipped_variant()==4 && pet.flourish==9995 &&
          pet.form_level()==6500 && pet.stage==3 && pet.played==7 && pet.upgraded,
          "Prestige reset earned looks or counted twice");
    check(prefs.equip_variant(root,pet,5) && prefs.set(root,IslandStyle::neon) &&
          prefs.equip_flourish(root,pet,1) && prefs.equip_flourish(root,pet,0) &&
          prefs.equip_flourish(root,pet,35),"First prestige lost access to unlocked effects or skins");

    // Another viewer can have enough XP queued for several ranks, but its
    // confirmation was for the already claimed rank only.
    pet.replies = 2*cap+13;
    check(prefs.restore_collection(root,pet) && !other.prestige(root,lower) &&
          lower.prestige==1 && lower.variant==5 && lower.flourish==35 && lower.lifetime_xp()==2*cap+13,
          "Stale confirmation skipped a prestige or reverted an equipped cosmetic");
    check(other.prestige(root,lower) && lower.prestige==2 && lower.xp()==13 &&
          lower.cosmetic_level()==9999 && lower.equipped_variant()==5 && lower.flourish==35,
          "Prestige lost overflow XP, rank or cosmetics");
    check(other.equip_flourish(root,lower,40) && other.equip_form(root,lower,8000) &&
          prefs.equip_variant(root,pet,2) && pet.form==8000 &&
          pet.flourish==40 && pet.prestige==2 && other.equip_flourish(root,lower,45) && lower.variant==2,
          "Editing one cosmetic reverted another window's choice");
    check(other.play(root,true,9) && other.pet(root).stage==3,
          "Stale stage replaced a previously earned crown");

    IslandPreferences reopened(dir);
    Companion restored{true,0,reopened.pet(root).stage}, separate{true,99,1};
    check(reopened.get(root)==IslandStyle::neon && reopened.restore_collection(root,restored) &&
          restored.stage==3 && restored.xp()==13 && restored.prestige==2 && restored.equipped_variant()==2 &&
          restored.flourish==45 && restored.form_level()==8000,
          "Style change or restart lost the pet collection");
    check(reopened.restore_collection("two",separate) && separate.lifetime_xp()==99 &&
          !separate.prestige && !separate.variant && !separate.flourish && !separate.form &&
          !reopened.equip_variant("two",separate,1) && !reopened.equip_flourish("two",separate,30),
          "A separate island inherited another collection");
    separate.stage = 3;
    check(!reopened.equip_flourish("two",separate,35) && reopened.equip_flourish("two",separate,30),
          "The crown bypassed or suppressed a Play effect level requirement");
    separate.replies = std::numeric_limits<std::uint64_t>::max();
    check(reopened.restore_collection("two",separate),"Could not save a large lifetime total");
    separate.replies = 0;
    check(IslandPreferences(dir).restore_collection("two",separate) &&
          separate.lifetime_xp()==std::numeric_limits<std::uint64_t>::max(),"Lifetime XP was narrowed");

    // Simulate a temporarily unavailable lock, then an unwritable save. The
    // viewer must retain the last good progress and retry the unsaved reply.
    const auto lock = dir/"companions.lock";
    Companion pending{true,2*cap+14,3};
    check(fs::remove(lock) && fs::create_directory(lock) && !reopened.restore_collection(root,pending) &&
          pending.prestige==2 && pending.variant==2 && pending.flourish==45 && pending.xp()==14,
          "Missing lock discarded cached unlocks or the newest reply");
    pending = {true,2*cap+14,3};
    check(fs::remove(lock) && fs::create_directory(temp) && !reopened.restore_collection(root,pending) &&
          pending.prestige==2 && pending.variant==2 && pending.flourish==45 && pending.xp()==14,
          "Failed progress save discarded the last valid appearance or XP");
    check(fs::remove(temp) && reopened.restore_collection(root,pending) &&
          IslandPreferences(dir).restore_collection(root,restored) && restored.xp()==14,
          "A temporary failure prevented persisting the newest reply");

    check(reopened.equip_form(root,pending,9999) && reopened.equip_form(root,pending,0) &&
          IslandPreferences(dir).restore_collection(root,restored) && !restored.form &&
          restored.form_level()==9999 && restored.flourish==45 && restored.variant==2,
          "Returning to automatic evolution changed other cosmetics");
    std::ofstream(file,std::ios::binary) << "AW1 297 0 0 35\n";
    Companion legacy{true,0,3};
    check(IslandPreferences(dir).restore_collection(root,legacy) && !legacy.form &&
          legacy.form_level()==100 && legacy.flourish==35,"Old collection lost its automatic appearance");
    for (const std::string bad : {"","AW1 -1 0 0 0\n","AW1 5 1 0 0\n","AW1 99 0 1 0\n","AW1 99 0 99 0\n",
                                  "AW2 72 0 0 0 30\n","AW2 999999 0 0 0 9990\n","AW2 999999 0 0 0 25",
                                  "AW1 50 0 0 30\n","AW1 1000 0 0 34\n","AW1 1 0 0",
                                  "AW1 1 0 0 0\nextra","AW2 1 0 0 0\n"}) {
        std::ofstream(file,std::ios::binary) << bad;
        IslandPreferences damaged(dir);
        Companion fallback{true,cap,3};
        check(!damaged.restore_collection(root,fallback) && !damaged.equip_variant(root,fallback,1) &&
              !damaged.prestige(root,fallback) && !damaged.equip_flourish(root,fallback,30) &&
              fs::file_size(file)==bad.size(),
              "Invalid or unsupported collection was accepted or overwritten");
    }
}
