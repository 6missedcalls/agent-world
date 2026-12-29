#include "pets/companion_hud.hpp"
#include "island_preferences.hpp"
#include "pets/pet_badges.hpp"
#include "pets/pet_collection.hpp"
#include "window_layout.hpp"

#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>

void check_pet_preferences();
void check_pet_variants();
void check_pet_badges();
void check_pet_flourish();

namespace {
using namespace agent_world;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void check_growth() {
    Companion pet{true,0,3};
    unsigned rewards=0, effects=0;
    for (unsigned level=1;level<=Companion::max_level;++level) {
        pet.replies=Companion::xp_for_level(level);
        const auto earned=Companion::growth_level(level);
        const auto next=Companion::next_growth(level);
        check(earned<=level && (level==9999 ? !next : next>level),"Invalid preview range");
        check(earned==(level<=25 || level==9999 ? level : level/5*5),"Missing growth milestone");
        if (earned==level) ++rewards;
        if (level>=30 && level%5==0) {
            check(pet.flourish_level()==level && !pet.flourish_unlocked(level+5),"Incorrect unlock");
            ++effects;
        }
        if (level>=30) check(pet.flourish_level()==std::min(level/5*5,9995u),"Auto skipped a Play effect");
        else check(!pet.flourish_level(),"A Play effect appeared early");
    }
    check(rewards==2020 && effects==1994,"Growth milestones are missing");
    check(pet.flourish_level()==9995 && !pet.flourish_unlocked(9999),"Capstone lost the final effect");
    check(ui::pet_number(12345678901ULL)=="12,345,678,901","Lifetime total lost digit grouping");
    pet.flourish=30;
    pet.variant=4;
    pet.prestige=1;
    check(pet.level()==1 && pet.cosmetic_level()==9999 && pet.xp()==0 && !pet.can_prestige() &&
          pet.equipped_variant()==4 && pet.flourish_level()==30 &&
          earned_badge_count(pet)==std::size(pet_badges),"Prestige cost the pet a reward");
}

void check_panel(float width, float height) {
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("aw-collection-"+std::to_string(std::random_device{}()));
    check(fs::create_directory(dir),"Could not create a test directory");
    struct Scratch {
        fs::path path;
        ~Scratch() { std::error_code ec; fs::remove_all(path,ec); }
    } scratch{dir};
    IslandPreferences prefs(dir);
    const auto layout=make_window_layout(width,height,false);
    const PetLayout l(layout.body);
    check(layout.collection.x>layout.companion.x+layout.companion.width &&
          layout.collection.x+layout.collection.width<width &&
          l.area.width>=372 && l.area.height>=203 && l.skin(5).y+l.skin(5).height<=l.footer.y &&
          l.effect(2).y+l.effect(2).height<l.slider.y, "Collection controls overlap");
    for (unsigned i=0;i<PetCollection::page_count;++i) {
        const auto tab=l.tab(i);
        check(tab.width>=70 && tab.x+tab.width<=l.area.x+l.area.width+.01f &&
              tab.y+tab.height<l.area.y && (!i || tab.x>l.tab(i-1).x+l.tab(i-1).width),
              "Collection tab escaped its row");
    }
    PetCollection book;
    Companion pet{true,100,3};
    book.open("one",pet,prefs);
    const auto click=[&](Rectangle r) {
        book.input(layout.body,{r.x+r.width/2,r.y+r.height/2},0,true,false,pet,prefs);
    };
    click(l.skin(2));
    check(!pet.variant,"Locked preview was equipped");
    click(l.skin(1));
    check(pet.equipped_variant()==1,"Earned variant did not equip");
    click(l.tab(PetCollection::growth));
    click(l.forward);
    click(l.effect(2));
    check(!pet.flourish,"Future effect was equipped");
    click(l.back);
    click(l.effect(2));
    check(pet.flourish==30,"Could not pin an earned effect");
    click(l.tab(PetCollection::evolution));
    click(l.forward);
    click(l.effect(2));
    check(!pet.form,"Equipped a locked evolution");
    click(l.back);
    click(l.effect(2));
    check(pet.form==30 && pet.flourish==30,"Equipping a form changed the Play effect");
    click(l.back);
    click(l.effect(2));
    check(pet.form==25 && pet.form_level()==25 && pet.flourish==30 && pet.variant==1,
          "Pinning an old form changed another reward");
    click(l.tab(PetCollection::growth));
    click(l.effect(0));
    check(!pet.flourish_level(),"Original Play trick unavailable");
    click(l.effect(1));
    check(pet.flourish_level()==30 && !pet.flourish && pet.form==25,"Automatic effects changed the form");
    click(l.tab(PetCollection::prestige));
    click(l.action);
    click(l.confirm);
    check(!pet.prestige,"Prestige before 9,999");
    pet.replies=Companion::max_xp+17;
    click(l.action);
    click(l.action);
    check(!pet.prestige,"Double click spent a run unintentionally");
    click(l.action);
    book.input(layout.body,{},0,false,true,pet,prefs);
    click(l.confirm);
    check(!pet.prestige && book.active(),"Escape did not dismiss confirmation");
    click(l.action);
    book.sync("two",pet,true);
    click(l.confirm);
    check(!pet.prestige && !book.active(),"Confirmation crossed project boundaries");
    book.open("one",pet,prefs);
    click(l.tab(PetCollection::prestige));
    click(l.action);
    click(l.confirm);
    check(pet.prestige==1 && pet.xp()==17 && pet.cosmetic_level()==9999 &&
          pet.equipped_variant()==1 && pet.form_level()==25,"Prestige failed to carry progress");
    click(l.tab(PetCollection::evolution));
    // Each tick must remain reachable in the smallest window, including the
    // tightly spaced unlocks at 9,995 and 9,999.
    constexpr auto count=std::size(pet_evolutions);
    for (unsigned i=0;i<count;++i) {
        const Vector2 mouse{std::round(l.slider.x+6+i*(l.slider.width-12)/(count-1)),l.slider.y+12};
        const auto before=pet.form;
        book.input(layout.body,mouse,0,true,false,pet,prefs,true);
        check(pet.form==before,"Previewing a form equipped it");
        click(l.effect(2));
        check(pet.form==pet_evolutions[i].level && pet.form_level()==pet.form && pet.xp()==17,
              "Could not choose an earned form after prestige");
    }
    click(l.forward);
    click(l.effect(2));
    check(pet.form==9999,"Stepping beyond Ascendant lost the selection");
    book.input(layout.body,{l.area.x+3,l.area.y+6},1,false,false,pet,prefs);
    click(l.effect(2));
    check(pet.form==9995,"Wheel skipped Final approach");
    click(l.slider);
    book.input(layout.body,{l.slider.x-15,l.slider.y+10},0,false,false,pet,prefs,true);
    click(l.effect(2));
    check(pet.form==25,"Drag failed to reach the first form");
    click(l.effect(1));
    check(pet.form==0 && pet.form_level()==9999,"Auto did not restore the highest form");
    click(l.effect(2));
    check(pet.form==9999,"Auto left a stale preview selected");
    click(l.tab(PetCollection::variants));
    click(l.skin(5));
    check(pet.equipped_variant()==5,"Eclipse did not unlock");
    click(l.close);
    check(!book.active(),"Close failed");
    pet=Companion{true,Companion::max_xp,2};
    book.open("uncrowned",pet,prefs);
    click(l.tab(PetCollection::evolution));
    click(l.effect(2));
    check(!pet.form && !pet.form_level(),"Crown requirement bypassed in Evolution");
    pet=Companion{true,Companion::xp_for_level(25)-1,3};
    book.open("growing",pet,prefs);
    click(l.tab(PetCollection::evolution));
    click(l.effect(2));
    check(!pet.form && pet.form_level()==24,"First form unlocked a reply early");
    pet.count_replies(1);
    book.sync("growing",pet,true);
    click(l.effect(2));
    check(pet.form==25,"An unlock during a preview required reopening the collection");
}
} // namespace

int main() {
    try {
        check_pet_preferences();
        check_pet_variants();
        check_pet_badges();
        check_pet_flourish();
        check_growth();
        check_panel(440,380);
        check_panel(1200,780);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
