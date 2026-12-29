#include "companion.hpp"
#include "pet_flourish.hpp"
#include "pet_variants.hpp"
#include "raymath.h"

#include <cmath>

namespace agent_world {
namespace {

constexpr auto nest = companion_nest;
constexpr float tau = 6.2831853f, front = .714f;
constexpr Color night{32,25,65,255}, ice{204,245,255,255}, cyan{38,246,245,255},
    pink{255,90,167,255}, lilac{147,126,238,255}, sun{255,194,54,255},
    honey{255,144,60,255}, milk{255,244,197,255}, wood{130,76,66,255}, leaf{85,185,109,255};

float ramp(float t) {
    t = std::clamp(t,0.f,1.f);
    return t*t*(3-2*t);
}

Vector3 local(Vector3 p, float x, float y, float z, float yaw = front) {
    const float s = std::sin(yaw), c = std::cos(yaw);
    return {p.x+x*c+z*s,p.y+y,p.z+z*c-x*s};
}

void spark(Vector3 p, float size, Color color) {
    draw_block(p,{size,.34f*size,.34f*size},color,front);
    draw_block(p,{.34f*size,size,.34f*size},color,front);
}

void draw_perch(Vector3 base, unsigned level, unsigned lights, bool neon, Color glow, float t) {
    const auto rim = level>=16 ? sun : neon ? night : wood;
    const auto cushion = level>=16 ? (neon ? Color{105,57,153,255} : Color{164,59,99,255}) : neon ? lilac : leaf;
    draw_block(base,{1.15f,.15f,1.04f},rim,front);
    draw_block(local(base,0,.115f,0),{1.03f,.09f,.97f},cushion,front);
    for (unsigned i=0;i<3;++i)
        draw_block(local(base,(i-1.f)*.29f,.036f,.535f),{.18f,.105f,.06f},i<lights?glow:night,front);
    if (level<7) return;
    for (int d : {-1,1}) {
        draw_block(local(base,d*.615f,.06f,0),{.145f,.24f,1.04f},rim,front);
        const float flight = level>=19 ? .7f+.3f*std::sin(t*3+d) : 0;
        spark(local(base,d*(.62f+.37f*flight),.22f+.38f*flight,.46f),.26f,flight>0?glow:milk);
    }
    if (level>=15) {
        // The heart starts as a clasp on the cushion and lifts off at 25.
        auto heart = local(base,0,.19f,.68f);
        if (level>=100)
            heart = local(base,1.30f+.12f*std::sin(2*t),.43f+.14f*std::cos(3*t),.53f);
        else if (level>=25)
            heart = local(base,1.15f+.16f*std::sin(2*t),.95f+.19f*std::cos(3*t),.3f);
        constexpr Color rose{255,60,108,255};
        for (int d : {-1,1})
            draw_block(local(heart,.11f*d,.09f,0),{.16f,.14f,.10f},rose,front);
        draw_block(heart,{.32f,.12f,.10f},rose,front);
        draw_block(local(heart,0,-.09f,0),{.16f,.10f,.10f},rose,front);
    }
}

// Each accessory follows the head through hops, visits and jet spins. Keep the
// center clear for the crown and the Celestial halo.
template<class Part>
void draw_accessory(unsigned variant, float t, const Part& part) {
    const float sway = .044f*std::sin(4*t);
    switch (variant) {
    case 1: { // Clover
        constexpr Color jade{14,151,95,255}, lime{175,249,87,255};
        part(-.42f,.54f,.12f,.09f,.29f,.09f,jade);
        for (int d : {-1,1}) {
            part(-.49f+.14f*d,.75f+sway,.22f,.19f,.19f,.13f,d<0?leaf:lime);
            part(-.49f,.75f+sway+.15f*d,.21f,.19f,.19f,.13f,d<0?jade:lime);
        }
        part(-.49f,.75f+sway,.29f,.125f,.125f,.07f,sun);
        break;
    }
    case 2: { // Sakura
        constexpr Color blush{255,215,220,255};
        for (int i=0; i<5; ++i) {
            const float a = i*tau/5+sway*3;
            part(.46f+.17f*std::sin(a),.64f+.17f*std::cos(a),.26f,.18f,.18f,.12f,blush);
        }
        part(.46f,.64f,.33f,.17f,.17f,.12f,sun);
        for (int d : {-1,1}) {
            const float u = std::fmod(.5f*t+(d>0?.5f:0.f),1.f);
            const float size = .14f*std::sin(u*tau*.5f);
            part(d*(.62f+.25f*u)+.08f*std::sin(u*tau),.89f-1.22f*u,.44f,
                 size,.44f*size,.8f*size,blush,t*3);
        }
        break;
    }
    case 3: // Frostbite
        for (int d : {-1,1}) {
            part(.47f*d,.58f,-.08f,.32f,.12f,.13f,cyan);
            part(.53f*d,.75f,-.08f,.12f,.34f,.13f,ice);
            part(.65f*d,.68f,-.08f,.17f,.095f,.13f,cyan);
            part(.74f*d,.75f,-.08f,.095f,.21f,.12f,ice);
            part(.53f*d,.95f+sway,.01f,.08f,.12f,.08f,WHITE);
        }
        break;
    case 4: // Magma
        for (int d : {-1,1}) {
            const float flame = .1f*std::sin(9*t+d);
            part(.39f*d,.7f,0,.25f,.29f,.21f,{240,55,31,255});
            part(.45f*d,.84f+flame*.5f,0,.165f,.26f+flame,.145f,honey);
            part(.38f*d,.69f,.11f,.115f,.23f+flame,.075f,sun);
            part(.53f*d,1.12f+flame,0,.087f,.087f,.087f,sun,t*4);
        }
        break;
    case 5: // Eclipse
        for (int d : {-1,1}) {
            const float y = .81f+sway*d;
            part(.63f*d,y,.14f,.14f,.46f,.12f,sun);
            for (int side : {-1,1}) {
                part(.53f*d,y+.23f*side,.14f,.15f,.14f,.12f,sun);
                part(.43f*d,y+.29f*side,.14f,.1f,.1f,.12f,milk);
            }
            part(.86f*d,y,.14f,.12f,.12f,.12f,milk,t*2);
        }
        break;
    }
}

// Skybound and later bodies turn in three-quarter view. The head and the
// wing roots stay near the click target while the hindquarters extend back.
struct FlightBody {
    const CompanionPose& pose;
    Vector3 origin;
    unsigned level;
    float t;
    bool neon;
    Color coat, glow, white;

    static constexpr Color blue{51,105,242,255}, copper{210,80,54,255}, mint{115,255,205,255};

    void torso() const {
        const float yaw = pose.yaw-.82f;
        const float tuck = std::max(pose.rest,pose.flight*.76f);
        const float pitch = .30f*pose.dive;
        const auto body = local(origin,.05f,-.28f+.09f*pose.rest,-.04f,pose.yaw);
        draw_block(body,{.60f,neon?.40f:.49f,level<1000?1.40f:1.24f},coat,yaw,pitch);
        draw_block(local(body,0,-.07f,.40f,yaw),{.57f,.38f,.51f},white,yaw,pitch);
        if (neon) {
            draw_block(local(body,0,-.24f,.10f,yaw),{.64f,.16f,.53f},night,yaw,pitch);
            draw_block(local(body,0,-.32f,.21f,yaw),{.27f,.11f,.27f},glow,yaw,pitch);
        }
        for (int side : {-1,1}) {
            if (neon) {
                // Independently gimballed thrusters flare as the dive ends.
                const float drop = .29f-.18f*pose.rest+side*.11f*pose.bank;
                const auto pod = local(body,.40f*side,-drop,.17f,yaw);
                const float angle = .55f*pose.flight+.20f*pose.bank*side;
                draw_block(pod,{.23f,.39f,.51f},blue,yaw,angle);
                draw_block(local(pod,0,-.20f,-.09f,yaw),{.24f,.13f,.33f},glow,yaw,angle);
                const float jet = (.16f+.16f*pose.flight+.05f*std::sin(19*t+side))*(1-pose.rest);
                if (jet>.01f)
                    draw_block(local(pod,0,-.23f-jet*.45f,-.13f-.18f*angle,yaw),
                               {.12f,jet,.22f},ice,yaw,angle);
            } else {
                for (int end : {-1,1}) {
                    // Front paws reach while the rear paws trail in flight.
                    const float step = .055f*std::sin(t*5+side*end)*(1-tuck);
                    const float bend = end*(.09f+.55f*pose.flight-.42f*pose.rest);
                    const auto leg = local(body,.205f*side,-.31f+.16f*tuck+step,.43f*end,yaw);
                    draw_block(leg,{.19f,.36f,.21f},coat,yaw,-bend);
                    draw_block(local(leg,0,-.10f,.10f*bend,yaw),
                               {.21f,.065f,.23f},level==Companion::max_level ? sun : copper,yaw,-bend);
                    draw_block(local(leg,0,-.20f+.045f*tuck,.045f+.23f*bend,yaw),
                               {.25f,.155f,.31f},white,yaw,-bend*.4f);
                }
            }
        }
    }

    void wings() const {
        constexpr Color prism[] = {pink,sun,mint,lilac,ice};
        const Color crystal[] = {lilac,ice,neon ? pink : cyan};
        const float fold = std::max(pose.rest,pose.dive);
        for (int d : {-1,1}) {
            const float flap = (.10f+.22f*pose.flight)*std::sin((neon?5.f:8.f)*t+.16f*d);
            const float lift = (level<1000?.26f:-.13f)+flap+pose.bank*d*.37f;
            const float reach = level<1000 && d>0 ? .66f : .91f;
            for (int i=0;i<5;++i) {
                const float f = i*.25f;
                const auto feather = level==Companion::max_level ? prism[i] :
                    i==0 ? (neon?blue:copper) : i==1 ? coat : i==2 ? glow : white;
                const float x = d*(.31f+f*reach*(1-.75f*fold));
                const float y = -.24f+.13f*std::sin(PI*f)+f*lift*(1-fold);
                const float z = .17f-f*(.20f+.75f*fold);
                draw_block(local(origin,x,y,z,pose.yaw),{.27f,.36f-.12f*f,.42f-.09f*f},
                           feather,pose.yaw-d*.42f,.22f*fold);
            }
            if (level>=5000) {
                // A second, smaller pair of crystal wings sweeps back in a dive.
                for (int k=0;k<3;++k) {
                    const float x = d*(.42f+.17f*k*(1-fold));
                    const float y = .02f+k*(.1f+.1f*lift)*(1-fold);
                    const auto q = local(origin,x,y,-.12f-.15f*k-.19f*fold,pose.yaw);
                    draw_block(q,{.22f,.37f-.075f*k,.27f},crystal[k],pose.yaw,.44f+fold);
                }
            }
        }
    }

    // Meadow plumes are curved overlapping tufts. Neon fins have a joint,
    // a segmented blade and a luminous cap. Return the moving tip so the
    // stars can depart and reunite without a jump as the pet turns.
    Vector3 plume(unsigned index, float angle, float length) const {
        constexpr Color accents[] = {sun,pink,cyan,lilac,honey,mint,pink,ice,sun};
        const bool final = level==Companion::max_level;
        const auto accent = final ? accents[index] : glow;
        const float fold = std::max(pose.rest,.87f*pose.dive);
        const float side = angle<0 ? -1.f : 1.f;
        const float wag = .058f*std::sin(t*3.6f+index*.64f)*(1-pose.rest);
        const float a = angle+wag-.30f*pose.bank;
        const float sa = std::sin(a), ca = std::cos(a);
        const float sweep = .16f+.88f*fold+.22f*pose.flight;
        const float spread = std::cos(sweep), back = std::sin(sweep);
        const float anchor = level<1000 ? .42f : .08f;
        const int steps = neon?8:12;
        Vector3 point{};
        // All tails share a root. Draw its block just once.
        for (int k=index?1:0;k<=steps;++k) {
            if (neon && level>=5000 && k==3) continue;
            const float u = float(k)/steps;
            const float r = length*u;
            const float curl = (neon?.045f:.19f)*std::sin(PI*u)*side*std::min(1.f,std::abs(angle));
            const float x = anchor+(sa*r+ca*curl)*spread;
            const float y = -.15f+(ca*r-sa*curl)*spread+.13f*pose.dive;
            point = local(origin,x,y,-.54f-r*back,pose.yaw);
            const float width = neon ? (k==8?.16f:k==7?.23f:k==6?.32f:.27f)
                                     : .19f+.26f*std::sin(PI*u*u);
            const float size = final ? width*.86f : width;
            const auto fin = k<=2 ? night : k<=4 ? blue : k==5 ? ice : k==6 ? night : k==7 ? accent : WHITE;
            const auto fur = k>=10 ? white : k==9 ? accent : k>=7 ? coat : k<=4 ? copper : final ? sun : honey;
            draw_block(point,{size,size,.30f},neon?fin:fur,pose.yaw-.32f);
            if (neon && k==6)
                draw_block(local(point,0,0,.16f,pose.yaw),{.16f,.17f,.07f},accent,pose.yaw);
            if (!neon && k>=7 && k<=9)
                draw_block(local(point,-.08f*side,.07f,.13f,pose.yaw),{.20f,.125f,.07f},
                           k==9 ? accent : final ? ice : glow,pose.yaw);
        }
        return local(point,.31f*sa*spread,.31f*ca*spread,-.31f*back,pose.yaw);
    }

    void draw(const PlotMotion& motion, Vector3 center, double now) const {
        torso();
        wings();
        if (level<1000) {
            plume(0,.91f,1.32f);
            plume(1,1.65f,1.25f);
            return;
        }
        struct Fan { unsigned count; float spread, length; };
        const Fan fan = level==Companion::max_level ? Fan{9,1.78f,2.19f} :
            level>=8000 ? Fan{7,1.69f,2.02f} : level>=5000 ? Fan{5,1.52f,1.88f} : Fan{3,1.26f,1.63f};
        for (unsigned i=0;i<fan.count;++i) {
            const float a = (2.f*i/(fan.count-1)-1)*fan.spread;
            const auto tip = plume(i,a,fan.length-.13f*std::abs(a));
            if (level!=Companion::max_level) continue;
            const auto star = pet_star_position(i,tip,motion,center,now,pose);
            const float size = .28f+.035f*std::sin(4*t+i)+.09f*pose.bounce;
            spark(star,size,i%2 ? white : sun);
            draw_block(star,{size*.57f,size*.57f,size*.28f},WHITE,front);
        }
    }
};

void draw_regalia(Vector3 p, unsigned level, float crown, float t, Color glow, Color white) {
    if (level >= 1000) {
        for (int i=0;i<12;++i) {
            const float a = i*tau/12+t*.54f;
            const auto q = local(p,.63f*std::cos(a),crown+.55f,.50f*std::sin(a));
            draw_block(q,{.12f,.07f,.18f},i%2 ? glow : white,front-a);
        }
    }
    // At 9,000 the escort sequence takes over. At 9,999 the stars live on
    // the actual plume tips and can fly out and return to the moving animal.
    if (level >= 500 && level < 9000) {
        for (int d : {-1,1}) {
            if (level>=1000) {
                spark(local(p,d*.70f*std::cos(t),crown+.55f,d*.50f*std::sin(t)),.23f,glow);
            } else {
                const float a = t*2+d;
                spark(local(p,d*(1.02f+.13f*std::cos(a)),1.04f+.16f*std::sin(a),-.1f),.25f,glow);
            }
        }
    }
}

} // namespace

static void draw_with_variant(const Companion& pet, const PlotMotion& motion, IslandStyle style,
                              Vector3 center, double now, unsigned variant, bool preview) {
    const bool neon = style == IslandStyle::neon;
    const float t = static_cast<float>(now);
    const auto pose = companion_pose(pet,motion,style,now,preview);
    const auto base = Vector3Add(center,nest);
    const auto p = Vector3Add(center,pose.position);
    const auto glow = variant ? pet_variants[variant].color : neon ? cyan : sun;
    const auto trim = neon ? pink : leaf;
    const auto white = neon ? ice : milk;
    const unsigned level = pet.form_level();
    // Keep the selected effect visible between tricks on the perch lights
    // and fireflies. The body keeps the player's chosen variant palette.
    const auto effect=pet.flourish_level();
    draw_perch(base,level,pet.lights(),neon,effect?pet_flourish_color(effect):glow,t);
    draw_pet_habitat(pet,motion,style,center,now,pose);

    // Keep one face and its earned accessories through every transformation.
    // The older pet stretches out and looks back towards the player.
    const bool grown = level >= 100;
    const float turn = level<1000 ? .48f : level<5000 ? .34f : .21f;
    const float yaw = grown ? pose.yaw-turn+.09f*pose.bank : pose.yaw;
    const auto head = grown ? local(p,-turn,-.13f*pose.rest-.14f*pose.dive,.37f,pose.yaw) : p;
    const auto part = [&](float x,float y,float z,float w,float h,float d,Color c,float pitch=0) {
        const float scale = grown ? 1.1f : 1.f;
        draw_block(local(head,x*scale,y*scale,z*scale,yaw),{w*scale,h*scale,d*scale},c,yaw,pitch);
    };
    const float since = static_cast<float>(now-pet.played);
    if (pet.upgraded && pet.stage == 1 && since >= 0 && since < .92f) {
        const float u = since/.92f;
        for (int side : {-1,1}) {
            const float size = 1-ramp((u-.48f)*2);
            const auto half = local(base,side*(.22f+u*1.02f),.62f+3.3f*u*(1-u),u*.38f);
            draw_block(half,{.29f*size,.56f*size,.64f*size},white,front+side*2.8f*u,side*u);
            draw_block(local(half,0,0,.04f),{.32f*size,.1f*size,.68f*size},glow,front+side*2.8f*u,side*u);
        }
    }
    if (!pet.stage) {
        // An incubator with a lit seam, or a speckled egg in a grassy nest.
        part(0,0,0,.69f,.62f,.65f,white);
        part(0,-.34f,0,.52f,.18f,.49f,white);
        part(0,.34f,0,.52f,.21f,.52f,white);
        part(0,.47f,0,.29f,.10f,.31f,white);
        if (neon) {
            part(0,0,0,.73f,.24f,.68f,night);
            part(0,0,.35f,.54f,.075f,.04f,pet.ready()?pink:cyan);
            part(0,.53f,0,.18f,.055f,.19f,pink);
        } else {
            part(-.16f,.09f,.33f,.17f,.17f,.04f,honey);
            part(.14f,-.13f,.33f,.13f,.12f,.04f,leaf);
            part(.09f,.36f,.27f,.14f,.11f,.03f,sun);
        }
    } else {
        const bool ascendant = level == Companion::max_level;
        const Color dusk = neon ? Color{69,97,214,255} : Color{205,71,78,255};
        const Color guardian = neon ? Color{156,171,255,255} : Color{255,182,110,255};
        const Color classic = ascendant ? white : level>=8000 ? guardian :
            level>=50 && !grown ? dusk : neon ? lilac : honey;
        const Color coats[] = {classic,
            {24,170,107,255}, {232,68,143,255}, {39,131,238,255}, {68,42,66,255}, {106,51,200,255}};
        static_assert(std::size(coats)==std::size(pet_variants));
        const auto coat = coats[variant];
        const auto ear = variant || neon ? glow : night;
        const bool blink = pose.rest>.52f || std::fmod(t,3.7f)<.13f;
        if (grown) {
            const FlightBody body{pose,p,level,t,neon,coat,glow,white};
            body.draw(motion,center,now);
        } else {
            part(0,-.28f,-.07f,.55f,.46f,.46f,coat);
            part(0,-.27f,.16f,.34f,.24f,.10f,white);
        }
        part(0,.13f,0,.81f,.62f,.61f,coat);
        part(0,.095f,.245f,.74f,.42f,.20f,neon?night:white);
        if (level>=12) {
            part(0,.44f,0,.17f,.035f,.61f,white);
            part(0,.38f,.31f,.17f,.14f,.035f,white);
        }
        if (level >= 10) {
            const auto scarf = ascendant ? sun : neon ? cyan : pink;
            part(0,-.215f,.015f,.66f,.13f,.54f,scarf);
            part(-.22f,-.33f,.29f,.16f,.27f,.11f,scarf);
            part(-.33f,-.42f+.045f*std::sin(5*t),.29f,.18f,.11f,.10f,scarf);
            if (level>=17) {
                for (int i=1;i<=3;++i)
                    part(-.33f-.13f*i,-.42f+.09f*std::sin(5*t-i*.76f),.29f,
                         .15f,.13f,.10f,i==2?white:scarf);
            }
            if (level>=22) {
                part(0,-.26f,.36f,.18f,.21f,.17f,sun);
                part(0,-.335f,.36f,.25f,.075f,.19f,sun);
                part(0,-.395f,.36f,.08f,.09f,.08f,wood);
            }
        }
        for (int d : {-1,1}) {
            const float twitch = .06f*std::sin(4*t+d)*(1-pose.rest)-.10f*pose.rest;
            part(.29f*d,.49f+twitch,0,.23f,.26f,.22f,coat);
            part(.33f*d,.66f+twitch,0,.14f,.13f,.17f,ear);
            part(.29f*d,.50f+twitch,.12f,.10f,.16f,.045f,pink);
            if (level>=6) {
                part(.43f*d,.56f+twitch,0,.15f,.27f,.16f,coat);
                part(.49f*d,.71f+twitch,0,.13f,.19f,.14f,white);
            }
            const bool bright = level>=5;
            const float eye_height = blink ? .04f : bright ? .20f : .155f;
            part(.18f*d,.14f,.36f,bright?.14f:.085f,eye_height,.05f,neon?glow:night);
            if (!blink) part(.18f*d,.18f,.39f,bright?.08f:.05f,bright?.08f:.052f,.02f,WHITE);
            part(.285f*d,.00f,.35f,.107f,.05f,.04f,pink);
            if (grown) continue;
            if (level>=11) {
                part(.18f*d,-.46f,.19f,.245f,.13f,.29f,coat);
                part(.18f*d,-.53f,.24f,.26f,.12f,.36f,glow);
            } else part(.18f*d,-.49f,.13f,.20f,.16f,.28f,white);
            if (level>=21 || (level>=14 && d==1)) {
                // A fox's plume becomes a thruster in Neon 2099.
                const float wag = .065f*std::sin(t*6+d)*(1-pose.rest);
                const float fold = pose.rest;
                part((.46f-.11f*fold)*d,-.41f,.17f*fold-.035f,.44f,.19f,.22f,coat);
                part((.75f-.44f*fold)*d,-.41f+wag,.34f*fold,.22f,.21f,.21f,neon?night:white);
                part((.89f-.75f*fold)*d,-.30f+wag-.12f*fold,.47f*fold,.17f,.17f,.17f,glow);
            }
            if (pet.stage >= 2) {
                const float f = .18f*std::sin((neon?7.f:13.f)*t+d*.12f)*(1-pose.rest)-.13f*pose.rest;
                for (int i=0;i<(level>=8?4:3);++i) {
                    const auto color = level>=18 && i==3 ? sun :
                        level>=13 && i>=2 ? (neon?pink:lilac) : i==1?glow:white;
                    part(d*(.36f+i*.139f),-.15f+i*.1f+f*i*.75f,-.115f,.158f,.28f-.044f*i,.36f,color,f*2);
                }
                if (level>=24) {
                    for (int i=0;i<3;++i)
                        part(d*(.47f+i*.13f),.15f+i*(.16f+.5f*f),-.24f,
                             .15f,.28f-.04f*i,.21f,i==1?glow:white,f);
                }
            }
        }
        draw_accessory(variant,t,part);
        part(0,.02f,.385f,.10f,.068f,.055f,neon?pink:wood);
        if (neon && !grown) {
            part(0,-.58f,-.06f,.26f,.11f,.25f,glow);
            if (pose.rest<.6f)
                part(0,-.70f,-.06f,.11f,.11f+.085f*std::sin(t*19),.095f,ice);
        } else if (level<14) {
            part(.38f,-.27f,-.21f,.43f,.23f,.26f,coat);
            part(.61f,-.14f+.08f*std::sin(t*6),-.21f,.20f,.22f,.22f,milk);
        }
        if (pet.stage == 3) {
            const float fall = pet.upgraded ? 1.f-ramp(since/.95f) : 0.f;
            const float y = (grown?.65f:.86f)+.05f*std::sin(t*4)+1.54f*fall;
            part(0,y,0,level>=9?.64f:.52f,.14f,.38f,sun);
            for (int i=-1;i<=1;++i) part(i*.20f,y+.112f,0,.12f,i?.135f:.24f,.32f,sun);
            if (level>=9) part(0,y+.06f,.215f,.20f,.22f,.11f,{245,48,88,255});
            else part(0,y,.20f,.13f,.12f,.04f,trim);
            if (level>=23) {
                for (int d : {-1,1}) part(.27f*d,y+.18f,0,.12f,.27f,.26f,sun);
                if (level<1000) spark(local(head,0,y+.37f,0),.30f,white);
            }
            draw_regalia(head,level,y,t,glow,white);
        }
    }
    if (effect && since>=0 && since<1.6f) {
        draw_pet_flourish(effect,p,since/1.6f);
    } else if (pet.ready() || pose.bounce>0) {
        for (int i=0;i<8;++i) {
            const float u = std::fmod(i*.375f+t*.83f,1.f);
            const float a = i*2.4f+t*(neon?1.f:.36f);
            const float r = .72f+.66f*pose.bounce;
            spark(local(p,r*std::cos(a),u*1.7f-.48f,r*std::sin(a)),
                  (.13f+.12f*pose.bounce)*std::sin(u*tau*.5f),i%2 ? glow : white);
        }
    }
    // Several workers can answer together. Draw each delivery independently.
    for (const auto& actor : motion.cast()) {
        const float age = static_cast<float>(now-actor.reply_at);
        if (age<0 || age>1.6f) continue;
        const auto origin = Vector3Add(center,hand_position(actor.pose,true));
        for (int i=0;i<5;++i) {
            const float u = (age-.052f*i)/1.35f;
            if (u<0 || u>1) continue;
            auto q = Vector3Lerp(origin,p,u);
            q.y += (neon?1.22f:1.68f)*4*u*(1-u);
            if (neon) {
                const float size = .19f-.027f*i;
                draw_block(q,{size,size,size},i%2 ? pink : cyan,5*t,.67f);
            } else spark(q,.27f-.042f*i,i%2 ? milk : sun);
        }
    }
}

void draw_companion(const Companion& pet, const PlotMotion& motion, IslandStyle style, Vector3 center, double now) {
    draw_with_variant(pet,motion,style,center,now,pet.equipped_variant(),false);
}

void draw_companion_preview(const Companion& pet, IslandStyle style, Vector3 center, double now, unsigned index) {
    // Preview locked looks without changing the pet's XP or earned rewards.
    static const PlotMotion idle;
    draw_with_variant(pet,idle,style,center,now,index < std::size(pet_variants) ? index : 0,true);
}

} // namespace agent_world
