#include "pet_collection.hpp"

#include "companion_hud.hpp"
#include "island_preferences.hpp"
#include "pet_badges.hpp"
#include "pet_flourish.hpp"
#include "pet_growth.hpp"
#include "text_layout.hpp"
#include "raymath.h"
#include "rlgl.h"

#include <cmath>
#include <iterator>

namespace agent_world {
namespace {
using namespace ui;

constexpr float portrait_size = 192;
constexpr unsigned slots = std::size(pet_variants);
constexpr unsigned last_evolution = std::size(pet_evolutions)-1;
static_assert(slots==6 && std::size(early_pet_rewards)==25);
static_assert(last_evolution>0 && pet_evolutions[last_evolution].level==Companion::max_level);

void centered(const Typography& type, Rectangle r, const std::string& text, float size, Color color) {
    const auto width=std::min(r.width-8,type.width(text,size,true));
    type.text(text,{std::round(r.x+(r.width-width)/2),std::round(r.y+(r.height-size)/2)-1},
              size,color,true,r.width-8);
}

unsigned previous_growth(unsigned level) {
    return Companion::growth_level(std::max(2u,level)-1);
}

// Each named evolution gets an equal stop, even the ones only five levels apart.
constexpr float marker_radius=6;
unsigned evolution_at(Rectangle bar, float x) {
    const auto t=std::clamp((x-bar.x-marker_radius)/(bar.width-2*marker_radius),0.f,1.f);
    return static_cast<unsigned>(std::round(t*last_evolution));
}

unsigned evolution_index(unsigned level) {
    return static_cast<unsigned>(&Companion::evolution(level)-pet_evolutions);
}

float portrait_span(unsigned level) {
    if (level==Companion::max_level) return 5.8f;
    if (level>=8000) return 5.2f;
    if (level>=5000) return 4.8f;
    if (level>=1000) return 4.3f;
    if (level>=100) return 3.9f;
    if (level>=75) return 3.65f;
    return 3.4f;
}

} // namespace

PetLayout::PetLayout(Rectangle body) {
    const float w=std::min(566.f,body.width), h=std::min(446.f,body.height);
    frame={std::round(body.x+(body.width-w)/2),std::round(body.y+(body.height-h)/2),w,h};
    const float x=frame.x+18, y=frame.y;
    close={x+w-104,y+13,68,32};
    area={x,y+104,w-36,h-146};
    footer={x,y+h-36,area.width,24};
    const float bottom=area.y+area.height;
    back={x,bottom-34,36,34};
    forward={x+area.width-36,bottom-34,36,34};
    slider={x+44,back.y+3,area.width-88,28};
    action={x+area.width-146,bottom-34,146,34};
    confirm={action.x-154,action.y,146,34};
}

Rectangle PetLayout::tab(unsigned i) const {
    constexpr float tabs = static_cast<float>(PetCollection::page_count);
    const float w = (area.width-6*(tabs-1))/tabs;
    return {area.x+(w+6)*i,frame.y+56,w,36};
}

Rectangle PetLayout::skin(unsigned i) const {
    const float w=(area.width-8)/2, h=(area.height-12)/3;
    return {area.x+(w+8)*(i%2),area.y+(h+6)*(i/2),w,h};
}

Rectangle PetLayout::effect(unsigned i) const {
    const float w=(area.width-16)/3;
    return {area.x+i*(w+8),action.y-42,w,34};
}

PetCollection::~PetCollection() {
    if (atlas_.id) UnloadRenderTexture(atlas_);
}

void PetCollection::open(const std::string& root, Companion& pet, IslandPreferences& prefs) {
    root_=root;
    page_=variants;
    dragging_=false;
    confirming_.reset();
    failed_=!prefs.restore_collection(root,pet);
    original_=pet.flourish==1;
    preview_=pet.flourish>1 ? pet.flourish : Companion::growth_level(pet.cosmetic_level());
    evolution_index_=evolution_index(pet.form ? pet.form : pet.cosmetic_level());
}

void PetCollection::close() {
    root_.clear();
    confirming_.reset();
}

void PetCollection::sync(const std::string& root, const Companion& pet, bool saved) {
    if (!active()) return;
    if (root_!=root || !pet.present) return close();
    if (confirming_ && (*confirming_!=pet.prestige || !pet.can_prestige())) confirming_.reset();
    failed_=!saved;
}

void PetCollection::input(Rectangle body, Vector2 mouse, float wheel, bool pressed, bool escape,
                          Companion& pet, IslandPreferences& prefs, bool down) {
    if (!active()) return;
    const PetLayout l(body);
    const auto on=[&](Rectangle r) { return CheckCollisionPointRec(mouse,r); };
    if (escape && confirming_) {
        confirming_.reset();
        return;
    }
    if (escape || (pressed && (on(l.close) || !on(l.frame)))) return close();
    if (pressed) {
        for (unsigned i=0; i<page_count; ++i) {
            if (!on(l.tab(i))) continue;
            page_=static_cast<Page>(i);
            dragging_=false;
            confirming_.reset();
            return;
        }
    }
    if (page_==variants && pressed && pet.stage) {
        for (unsigned i=0; i<slots; ++i) {
            if (on(l.skin(i)) && variant_unlocked(i,pet.lifetime_xp(),pet.prestige))
                failed_=!prefs.equip_variant(root_,pet,i);
        }
    } else if (page_==growth || page_==evolution) {
        const bool scroll=on(l.area);
        const bool back=(pressed && on(l.back)) || (scroll && wheel>0);
        const bool forward=(pressed && on(l.forward)) || (scroll && wheel<0);
        dragging_=pressed ? on(l.slider) : dragging_ && down;
        if (page_==evolution) {
            if (back && evolution_index_) --evolution_index_;
            if (forward && evolution_index_<last_evolution) ++evolution_index_;
            if (dragging_) evolution_index_=evolution_at(l.slider,mouse.x);
            if (!pressed || pet.stage<3) return;
            const auto level=pet_evolutions[evolution_index_].level;
            if (on(l.effect(1))) {
                failed_=!prefs.equip_form(root_,pet,0);
                if (!failed_) evolution_index_=evolution_index(pet.cosmetic_level());
            } else if (on(l.effect(2)) && pet.form_unlocked(level)) {
                failed_=!prefs.equip_form(root_,pet,level);
            }
            return;
        }
        const auto was=preview_;
        if (back) preview_=previous_growth(preview_);
        if (forward) {
            if (const auto next=Companion::next_growth(preview_)) preview_=next;
        }
        if (dragging_) {
            // Give the early levels enough space to select even in a small window.
            const float t=std::clamp((mouse.x-l.slider.x)/l.slider.width,0.f,1.f);
            preview_=Companion::growth_level(1+static_cast<unsigned>(std::round(t*t*9998)));
        }
        if (was!=preview_) original_=false;
        if (!pressed || pet.stage<3) return;
        if (on(l.effect(0)) || on(l.effect(1))) {
            failed_=!prefs.equip_flourish(root_,pet,on(l.effect(0)) ? 1 : 0);
            original_=pet.flourish==1;
            preview_=Companion::growth_level(pet.cosmetic_level());
        } else if (on(l.effect(2)) && pet.flourish_unlocked(preview_) && preview_>=Companion::first_flourish) {
            failed_=!prefs.equip_flourish(root_,pet,preview_);
            original_=false;
        }
    } else if (page_==prestige && pressed) {
        // Confirm in a separate spot so a double-click cannot spend a run.
        if (confirming_ && on(l.confirm)) {
            failed_=*confirming_!=pet.prestige || !prefs.prestige(root_,pet);
            confirming_.reset();
        } else if (on(l.action)) {
            if (confirming_) confirming_.reset();
            else if (pet.can_prestige()) confirming_=pet.prestige;
        }
    }
}

// Render the six looks together. Only the collection uses these preview copies.
// Looking at a locked reward never changes the pet used by the map or saves.
void PetCollection::previews(const Companion& pet, IslandStyle style, double now) {
    if (!atlas_.id) atlas_=LoadRenderTexture(slots*portrait_size,portrait_size);
    if (!atlas_.id) return;
    Companion model=pet;
    model.stage=std::max(1u,pet.stage);
    model.played=-10;
    model.upgraded=false;
    const bool trick=page_==growth;
    if (trick || page_==evolution) {
        const auto level=trick ? preview_ : pet_evolutions[evolution_index_].level;
        model.replies=Companion::xp_for_level(level);
        model.prestige=0;
        model.stage=std::min(level-1,3u);
        model.form=0;
        if (trick) {
            model.flourish=original_ ? 1 : 0;
            model.played=now-std::fmod(now,2.5);
        }
    }
    const auto level=model.form_level();
    // Leave room for the whole jump and the widest trail in the atlas slot.
    const float span=trick ? (preview_>=Companion::first_flourish ? 7.1f : 4.9f) : portrait_span(level);
    const float height=trick ? 2.0f : level==Companion::max_level ? 1.78f : level>=100 ? 1.55f : 1.16f;
    const Vector3 target=Vector3Add(companion_nest,{0,height,0});
    const Vector3 eye{13,!trick && level>=100 ? 7.5f : 12.f,15};
    const Vector3 right=Vector3Normalize({eye.z,0,-eye.x});
    Camera3D camera{Vector3Add(target,eye),target,{0,1,0},span,CAMERA_ORTHOGRAPHIC};
    BeginTextureMode(atlas_);
    ClearBackground(BLANK);
    BeginMode3D(camera);
    rlDisableBackfaceCulling();
    rlBegin(RL_QUADS);
    for (unsigned i=0;i<(page_==variants?slots:1);++i) {
        const auto center=Vector3Scale(right,(float(i)-(slots-1)*.5f)*span);
        draw_companion_preview(model,style,center,now,page_==variants ? i : pet.equipped_variant());
    }
    rlEnd();
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    EndMode3D();
    EndTextureMode();
}

void PetCollection::portrait(Rectangle r, unsigned slot, bool dim) const {
    if (!atlas_.id) return;
    const Rectangle src{slot*portrait_size,0,portrait_size,-portrait_size};
    DrawTexturePro(atlas_.texture,src,r,{},0,dim?Color{182,181,209,209}:WHITE);
}

void PetCollection::draw(Rectangle body, Vector2 mouse, const Typography& type, const Companion& pet,
                         IslandStyle style, double now) {
    using namespace ui;
    const PetLayout l(body);
    const auto a=l.area;
    const auto on=[&](Rectangle r){ return CheckCollisionPointRec(mouse,r); };
    const auto button=[&](Rectangle r, const std::string& label, bool active=false, bool enabled=true) {
        const bool over=enabled && on(r);
        plate(r,active?gold:over?hover:enabled?tile:well,active?bronze:over?cream:line,false);
        centered(type,r,label,19,active?edge:enabled?cream:lilac);
    };
    if (page_!=badges) previews(pet,style,now);
    DrawRectangleRec({0,0,float(GetScreenWidth()),float(GetScreenHeight())},{12,8,32,155});
    plate(l.frame,panel,line);
    type.text("Pet collection",{a.x,l.frame.y+13},27,gold,true);
    const auto rank=pet_rank(pet);
    const float gap=l.close.x-a.x-144;
    type.text(rank,{l.close.x-10-std::min(gap,type.width(rank,19,true)),l.frame.y+19},19,
              pet.prestige?gold:cream,true,gap);
    button(l.close,"Close");
    constexpr const char* tabs[]={"Variants","Growth","Evolution","Badges","Prestige"};
    static_assert(std::size(tabs)==page_count);
    for (unsigned i=0;i<std::size(tabs);++i) button(l.tab(i),tabs[i],page_==i);

    std::string help;
    PetTraining training{};
    if (page_==variants) {
        unsigned owned=0;
        for (unsigned i=0;i<slots;++i) {
            const auto& look=pet_variants[i];
            const bool unlocked=variant_unlocked(i,pet.lifetime_xp(),pet.prestige);
            const bool selected=pet.stage && i==pet.equipped_variant();
            const auto r=l.skin(i);
            const bool over=on(r) && unlocked && pet.stage;
            if (unlocked) ++owned;
            plate(r,over?hover:selected?tile:well,selected?gold:over?look.color:line,false);
            const float size=std::min(r.height-4,r.width*.43f);
            portrait({r.x+4,r.y+(r.height-size)/2,size,size},i,!unlocked);
            const float x=r.x+size+6, y=r.y+r.height/2, w=r.width-size-16;
            type.text(look.name,{x,y-28},22,cream,true,w);
            type.text(look.rarity,{x,y-6},13,look.color,false,w);
            const auto status=selected ? std::string("Equipped") :
                unlocked ? (pet.stage ? "Equip" : "Hatch to equip") :
                look.prestige ? "Prestige "+pet_number(look.prestige) : pet_number(look.xp)+" XP";
            type.text(status,{x,y+9},17,selected?gold:unlocked && pet.stage?green:lilac,true,w);
        }
        help=std::to_string(owned)+" / "+std::to_string(slots)+" unlocked";
    } else if (page_==badges) {
        draw_pet_badges(type,a,pet,mouse);
        help=std::to_string(earned_badge_count(pet))+" / "+std::to_string(std::size(pet_badges))+" earned";
    } else if (page_==growth) {
        const bool earned=preview_<=pet.cosmetic_level();
        const bool effect=preview_>=Companion::first_flourish && preview_<=Companion::last_flourish;
        const auto special=appearance_reward(preview_);
        const float size=std::min(a.height-82,a.width*.39f);
        const float mid=a.y+(a.height-82)/2;
        const float x=a.x+size+13, w=a.width-size-16;
        plate({a.x,mid-size/2,size,size},well,earned?gold:line,false);
        portrait({a.x+2,mid-size/2+2,size-4,size-4},0);
        type.text(level_label(preview_),{x,mid-55},23,earned?gold:lilac,true,w);
        const auto label=special.empty() ? pet_flourish_name(preview_) : special;
        const Color tint=effect ? pet_flourish_color(preview_) : green;
        type.text(label,{x,mid-30},23,special.empty()?tint:cream,true,w);
        const auto desc=effect ? (special.empty() ? std::string("Play effect") : pet_flourish_name(preview_)) :
            preview_<=4 ? "Companion stage" : "Appearance upgrade";
        type.text(desc,{x,mid-2},14,(!special.empty()&&effect)?tint:lilac,false,w);
        const auto cost=Companion::xp_for_level(preview_);
        const auto status=earned ? (pet.stage<std::min(preview_-1,3u) ? "Claim your upgrade on the map" : "Unlocked") :
            pet_number(cost-pet.xp())+" XP to unlock";
        type.text(status,{x,mid+21},14,earned?green:cream,false,w);
        button(l.effect(0),"Original",pet.flourish==1,pet.stage==3);
        button(l.effect(1),"Auto",pet.flourish==0,pet.stage==3);
        const bool equipped=pet.flourish==preview_ && effect;
        button(l.effect(2),equipped?"Equipped":"Use effect",equipped,pet.stage==3 && effect && earned);
        button(l.back,"<",false,preview_>1);
        button(l.forward,">",false,preview_<Companion::max_level);
        const auto progress=[](unsigned level){ return std::sqrt((level-1)/9998.f); };
        const auto bar=l.slider;
        const float y=bar.y+bar.height*.5f;
        cut({bar.x,y-3,bar.width,6},line,2);
        cut({bar.x,y-3,bar.width*progress(pet.cosmetic_level()),6},green,2);
        gem(bar.x+bar.width*progress(preview_),y,gold);
        help=pet.stage<3 ? "Crown to equip effects" :
            pet.flourish==0 ? "Auto uses the newest effect" :
            pet.flourish==1 ? "Original trick" : pet_flourish_name(pet.flourish);
    } else if (page_==evolution) {
        const auto& row=pet_evolutions[evolution_index_];
        const auto cost=Companion::xp_for_level(row.level);
        const auto highest=pet.cosmetic_level();
        const auto unlocked=highest<pet_evolutions[0].level ? 0u : evolution_index(highest)+1;
        const bool earned=row.level<=highest;
        const bool crowned=pet.stage==3;
        const bool pinned=pet.form==row.level;
        const auto accent=style==IslandStyle::neon ? Color{78,238,245,255} : green;
        const float size=std::min(a.height-82,a.width*.41f);
        const float mid=a.y+(a.height-82)/2;
        const float x=a.x+size+15, w=a.width-size-18;
        const bool compact=a.height<250;
        plate({a.x,mid-size/2,size,size},well,earned?gold:line,false);
        portrait({a.x+3,mid-size/2+3,size-6,size-6},0);
        const float y=mid-(compact?60:76);
        const auto requirement=level_label(row.level)+"   /   "+pet_number(cost)+" XP";
        type.text(requirement,{x,y},18,earned?gold:lilac,true,w);
        type.text(row.title,{x,y+(compact?19.f:23.f)},compact?25:29,cream,true,w);
        const std::string description=row.description(style);
        const float body_size=compact?14:16;
        // Leave a few words for a second line instead of an orphaned tail.
        const float measured=type.width(description,body_size);
        const float wrap=measured>w ? std::min(w,measured*.64f) : w;
        float line_y=y+(compact?49:60);
        for (const auto& line : wrap_text(description,type.regular(),wrap,true,body_size)) {
            type.text(description.substr(line.start,line.end-line.start),{x,line_y},body_size,lilac,false,w);
            line_y+=body_size+3;
        }
        const std::string status=!earned ? pet_number(cost-pet.xp())+" XP to unlock" :
            !crowned ? "Claim the crown to equip" :
            !pet.form && evolution_index_+1==unlocked ? "Current form on Auto" :
            pinned ? "Current form" : "Unlocked";
        type.text(status,{x,mid+(compact?36.f:49.f)},19,earned?accent:gold,true,w);
        auto summary=l.effect(0);
        type.text(std::to_string(unlocked)+" / "+std::to_string(last_evolution+1)+" unlocked",
                  {summary.x,summary.y+7},18,lilac,true,summary.width);
        button(l.effect(1),"Auto",crowned && !pet.form,crowned);
        button(l.effect(2),pinned?"Equipped":"Equip form",pinned,crowned && earned);
        button(l.back,"<",false,evolution_index_>0);
        button(l.forward,">",false,evolution_index_<last_evolution);
        const auto bar=l.slider;
        const float origin=bar.x+marker_radius, span=bar.width-2*marker_radius;
        const float cy=bar.y+bar.height/2, dx=span/last_evolution;
        const auto over=on(bar) ? evolution_at(bar,mouse.x) : last_evolution+1;
        cut({origin,cy-2,span,4},line,1);
        if (unlocked) cut({origin,cy-2,(unlocked-1)*dx,4},accent,1);
        for (unsigned i=0; i<=last_evolution; ++i) {
            const float cx=std::round(origin+i*dx);
            if (i==evolution_index_) gem(cx,cy,gold);
            else if (i==over) gem(cx,cy,cream);
            else cut({cx-3,cy-4,6,8},i<unlocked?accent:lilac,1);
            if (pet_evolutions[i].level==pet.form) star(cx,cy-10,1.25f,gold);
        }
        if (over<=last_evolution) {
            const auto& target=pet_evolutions[over];
            help=level_label(target.level)+"   "+target.title;
        } else if (!crowned) help="Crown to equip forms";
        else if (on(l.effect(1))) help="Auto follows the newest form";
        else if (on(l.effect(2)) && earned) help="Keep this form, home and habits";
        else {
            training=pet.training();
            help=training.goal ? training_label(training,pet.form_level()) :
                training.completed ? "Flight training complete" : "Flight training starts at Lv 1,000";
        }
    } else {
        const bool ready=pet.can_prestige();
        const bool confirm=confirming_.has_value();
        const float size=std::min(a.height-46,a.width*.36f);
        const float mid=a.y+(a.height-46)/2;
        const float x=a.x+size+11, w=a.width-size-12;
        plate({a.x,mid-size/2,size,size},well,ready?gold:line,false);
        portrait({a.x+2,mid-size/2+2,size-4,size-4},0);
        if (confirm) {
            auto after=pet;
            ++after.prestige;
            type.text("Prestige "+pet_number(after.prestige)+"?",{x,mid-72},24,gold,true,w);
            type.text("Continue at "+level_label(after.level()),{x,mid-40},19,cream,true,w);
            type.text(pet_number(after.xp())+" XP carries over.",{x,mid-15},14,green,false,w);
            type.text("All your rewards stay unlocked.",{x,mid+10},14,cream,false,w);
            type.text("This cannot be undone.",{x,mid+42},14,gold,false,w);
            button(l.action,"Cancel");
            button(l.confirm,"Confirm prestige",true);
        } else {
            type.text("Prestige "+pet_number(pet.prestige),{x,mid-73},24,gold,true,w);
            type.text(pet_number(pet.xp())+" / "+pet_number(Companion::max_xp)+" XP",{x,mid-44},18,cream,true,w);
            cut({x,mid-19,w,6},edge,2);
            cut({x,mid-19,w*pet.xp()/Companion::max_xp,6},gold,2);
            type.text(!pet.prestige?"Unlock Eclipse and a new rank.":"Earn another prestige rank.",
                      {x,mid-3},14,green,false,w);
            type.text("Keep forms, looks, badges,",{x,mid+20},14,cream,false,w);
            type.text("effects and extra XP.",{x,mid+39},14,cream,false,w);
            button(l.action,ready?"Prestige":pet.stage<3?"Crown required":"Reach Lv 9,999",ready,ready);
            if (!ready) type.text("Requires crown and Lv 9,999",{a.x,l.action.y+9},13,lilac,false,a.width-154);
        }
        help="Highest "+level_label(pet.cosmetic_level());
    }

    const auto total=pet_number(pet.lifetime_xp())+" lifetime XP";
    const auto w=std::min(type.width(total,17,true),a.width*.53f);
    if (failed_) centered(type,l.footer,"Could not save collection. Reopen to retry.",17,gold);
    else {
        type.text(total,{a.x,l.footer.y+2},17,cream,true,w+1);
        const float left=a.x+w+10, right=std::max(left,a.x+a.width-type.width(help,14));
        if (training.goal && right-left>=50) {
            const float width=std::min(right-left-9,94.f);
            cut({right-width-9,l.footer.y+8,width,6},edge,2);
            cut({right-width-9,l.footer.y+8,width*training.progress/training.goal,6},green,2);
        }
        type.text(help,{right,l.footer.y+4},14,lilac,false,a.width-w-10);
    }
}

} // namespace agent_world
