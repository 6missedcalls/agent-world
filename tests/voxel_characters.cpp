#include "voxel_character.hpp"
#include "window_layout.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace aw = agent_world;

void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

std::string pixels(aw::Appearance look, bool leader) {
    const auto portrait = aw::make_avatar_portrait(look, leader);
    check(IsImageValid(portrait) && portrait.width == portrait.height, "Portrait geometry");
    std::string rendered;
    int coverage = 0;
    for (int y=0; y<portrait.height; ++y) {
        for (int x=0; x<portrait.width; ++x) {
            const auto color = GetImageColor(portrait,x,y);
            rendered.append(reinterpret_cast<const char*>(&color), sizeof(color));
            if (!color.a) continue;
            ++coverage;
            check(x && y && x<portrait.width-1 && y<portrait.height-1, "Clipped portrait");
        }
    }
    check(coverage > portrait.width*portrait.height/12, "Portrait missing");
    UnloadImage(portrait);
    return rendered;
}

int main() {
    try {
        using aw::Appearance;
        const auto initial = aw::generated_look("session");
        check(initial == aw::generated_look("session"), "Hook session changed looks");
        for(auto look : aw::starters) check(look.valid(),"Invalid wardrobe starter");
        for (int i=0; i<100; ++i)
            check(aw::generated_look("old",std::to_string(i)).outfit<5,"Legacy identity changed outfit");
        for(int outfit:{5,7,10}) {
            Appearance look{};
            look.outfit=outfit;
            auto fixed=pixels(look,true);
            for(int hat=1;hat<Appearance::hats;++hat) {
                look.hat=hat;
                check(pixels(look,true)==fixed,"Hidden hat pierced built-in headwear");
            }
        }
        std::set<std::string> variants;
        for (int i=0; i<100; ++i) {
            auto look = aw::generated_look("session", std::to_string(i));
            check(look.valid() && look.shell != look.trim, "Generator picked invalid parts");
            variants.insert(pixels(look, false));
        }
        check(variants.size() > 85, "Insufficient variety in generated characters");

        const aw::AvatarPose walking{{3, 0, -2}, .8f, .7f, .1f};
        const Ray flag_ray{{3-.78f*.8f, (1.55f+.1f)*.8f, 1}, {0, 0, -1}};
        check(aw::pick_avatar(flag_ray, initial, true, walking).hit, "Cannot pick moving standard");
        check(!aw::pick_avatar(flag_ray, initial, false, walking).hit, "Worker has a standard");

        auto turned=walking;
        turned.yaw=1.5707963f;
        const Ray side{{6,(1.55f+.1f)*.8f,-2+.78f*.8f},{-1,0,0}};
        check(aw::pick_avatar(side, initial, true, turned).hit, "Rotated standard is not selectable");
        check(!aw::pick_avatar(flag_ray, initial, true, turned).hit, "Picking still uses old facing");

        auto distinct = [](int Appearance::*part, int options) {
            std::set<std::string> appearances;
            for (int n=0; n<options; ++n) {
                Appearance look;
                look.*part = n;
                for (bool leader : {false,true})
                    check(appearances.insert(pixels(look,leader)).second, "Part or role has no visible effect");
            }
        };
        distinct(&Appearance::hat, Appearance::hats);
        distinct(&Appearance::face, Appearance::faces);
        distinct(&Appearance::outfit, Appearance::outfits);
        distinct(&Appearance::shell, Appearance::colors);
        distinct(&Appearance::trim, Appearance::colors);
        for (float w : {440, 540, 699, 700, 768, 1024, 1200, 2000}) for (float h : {380, 455, 740, 1170}) {
            const auto hud = aw::make_window_layout(w,h,true,12);
            check(hud.switch_view.x+hud.switch_view.width < hud.settings.x &&
                  hud.settings.x+hud.settings.width < hud.style.x, "Settings overlaps navigation or style");
            const auto settings = hud.sidebar_settings();
            check(settings.x>hud.sidebar.x && settings.x+settings.width<hud.sidebar.x+hud.sidebar.width &&
                  settings.y+settings.height<=hud.sidebar.y+44, "Settings outside project list heading");
            check(hud.style.x+hud.style.width < hud.zoom_out.x, "Style overlaps zoom");
            check(hud.companion.y > hud.switch_view.y+hud.switch_view.height &&
                  hud.companion.x+hud.companion.width <= hud.switch_view.x+hud.switch_view.width &&
                  hud.companion.y+hud.companion.height < hud.party.y, "Companion button overlaps controls");
            const auto pet = hud.companion_details();
            check(pet.y>hud.companion.y+hud.companion.height && pet.x+pet.width<=w &&
                  pet.y+pet.height<hud.watch.y, "Companion details cover the team status");
            check(hud.watch.x>=hud.body.x && hud.watch.x+hud.watch.width<=hud.body.x+hud.body.width &&
                  hud.watch.y>hud.companion.y+hud.companion.height && hud.watch.y+hud.watch.height<hud.party.y,
                  "Team status overlaps the HUD");
            check(hud.party.x >= 0 && hud.party.x+hud.party.width <= w, "Party outside window");
            check(hud.slot(hud.slots-1).x+48 <= hud.characters.x, "Party overlaps roster");
            check(hud.sidebar.y+hud.sidebar.height <= h, "Project list outside window");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
