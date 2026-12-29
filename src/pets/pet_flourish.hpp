#pragma once

#include "voxel_character.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

namespace agent_world {
namespace flourish {

struct Palette {
    const char* name;
    Color main, accent;
};

// Each palette pairs a bright foreground with a second color that also
// stands out on the grass or against the Neon skyline.
inline constexpr Palette palettes[] = {
    {"Dawn",  {255,176, 63,255}, {255, 99,119,255}},
    {"Ice",   {184,244,255,255}, { 93,166,251,255}},
    {"Mint",  { 93,249,188,255}, {247,252,159,255}},
    {"Rose",  {255,131,200,255}, {255,227,202,255}},
    {"Sky",   { 63,201,255,255}, {255,248,230,255}},
    {"Amber", {255,212, 74,255}, {255,137, 28,255}},
    {"Iris",  {173,131,255,255}, {229,233,255,255}},
    {"Jade",  { 29,237,162,255}, { 52,189,245,255}},
    {"Peach", {255,177,136,255}, {255,241,161,255}},
    {"Ruby",  {254, 75, 96,255}, {255,209,218,255}},
    {"Plum",  {205, 90,254,255}, {255,195, 95,255}},
    {"Coral", {255,104, 67,255}, { 92,238,227,255}},
    {"Opal",  {228,216,255,255}, {102,254,212,255}},
    {"Lime",  {211,255, 64,255}, {255,164, 77,255}},
    {"Moss",  {163,231, 84,255}, { 82,239,214,255}},
    {"Pearl", {255,252,222,255}, {255,149,206,255}},
    {"Dusk",  {151,140,255,255}, {255,115,148,255}},
    {"Honey", {255,226,131,255}, {255,252,236,255}},
    {"Azure", { 72,155,255,255}, {255,217, 80,255}},
    {"Neon",  { 61,251,245,255}, {255, 64,200,255}}
};
inline constexpr const char* glyphs[] = {
    "Star","Heart","Note","Bolt","Drop","Bud","Paw","Moon","Ring","Kite"
};
inline constexpr const char* paths[] = {
    "Burst","Rain","Tide","Spin","Lift","Fan","Dash","Loop","Knot","Skip"
};

inline constexpr bool valid(unsigned level) {
    return level>=30 && level<=9995 && level%5==0;
}

// Rotate the ones, tens and hundreds of the unlock index so adjacent
// milestones change all three traits, including at every 50th level.
struct Design { unsigned path, glyph, palette; };
inline constexpr Design design(unsigned level) {
    const unsigned n=(level-30)/5;
    const unsigned path=(n+n/10+3*(n/100))%10;
    const unsigned glyph=(n/10+3*path)%10;
    return {path,glyph,(n/100+5*path+2*glyph)%20};
}
static_assert(std::size(paths)==10 && std::size(glyphs)==10 && std::size(palettes)==20);

// One trail is mirrored on both sides of the pet, leaving the face clear.
// Use a camera-facing plane with a little depth behind the wings.
inline Vector2 track(unsigned path, unsigned i, float t) {
    constexpr float tau=6.2831853f;
    const float s=i*.25f;
    const float a=tau*(i*.2f+t);
    switch (path) {
    case 0: { // Firework with a ballistic fall.
        const float angle=-.74f+2.10f*s;
        const float spread=1-(1-t)*(1-t)*(1-t);
        return {.86f+spread*(.12f+1.20f*std::cos(angle)),
                2.68f*t*(1-t)+1.13f*spread*std::sin(angle)};
    }
    case 1: return {.97f+1.08f*s+.075f*std::sin(a),1.59f-2*t+.23f*std::sin(a*2)};
    case 2: return {.93f+1.21f*s,.19f+.61f*std::sin(7*s-8*t)};
    case 3: return {1.46f+(.22f+.43f*s)*std::cos(a),-.34f+1.76f*s+.14f*std::sin(a)};
    case 4: return {1.52f+.48f*std::sin(t*tau-i*1.45f),-.54f+1.45f*s+.94f*t};
    case 5: {
        const float angle=.09f+1.26f*s*(.37f+2.52f*t*(1-t));
        return {.78f+1.36f*std::cos(angle),-.33f+1.69f*std::sin(angle)};
    }
    case 6: { // A comet with a delayed tail.
        const float u=t-.31f*s;
        return {1.02f+1.13f*std::sin(u*3.14f),-.34f+2.14f*u};
    }
    case 7: return {1.53f+.57f*std::cos(a),.43f+.74f*std::sin(a)};
    case 8: return {1.53f+.58f*std::sin(a),.53f+.72f*std::sin(2*a)};
    default: return {.94f+1.19f*s,-.36f+1.25f*std::abs(std::sin(7*t-2.9f*s))};
    }
}

// Small, solid voxel silhouettes stay legible even when the pet spins.
template<class Block>
inline void stamp(unsigned glyph, const Block& block) {
    switch (glyph) {
    case 0: block(0,0,7,2); block(0,0,2,7); break;
    case 1:
        block(-2,2,3,2); block(2,2,3,2); block(0,0,7,2); block(0,-2,3,2); break;
    case 2: block(-1,-2,4,3); block(.5f,1,1,5); block(2,2.5f,3,2); break;
    case 3: block(1,2,3,3); block(0,0,6,2); block(-1,-2,3,3); break;
    case 4: block(0,-1,6,4); block(0,1.5f,4,2); block(0,3,2,2); break;
    case 5: block(0,1,3,5); block(-2,0,2,4); block(2,0,2,4); block(0,-2,2,3); break;
    case 6: block(0,-1.5f,5,3); block(-3,1,2,2); block(0,2.5f,2,2); block(3,1,2,2); break;
    case 7: block(-2,0,2,5); block(.5f,2.5f,5,2); block(.5f,-2.5f,5,2); break;
    case 8: block(-3,0,2,5); block(3,0,2,5); block(0,3,5,2); block(0,-3,5,2); break;
    case 9: block(0,1,7,2); block(0,1,3,5); block(0,-3,2,2); break;
    }
}

template<class Draw>
inline void render(unsigned level, Vector3 p, float phase, const Draw& draw) {
    if (!valid(level) || !(phase>0 && phase<1)) return;
    constexpr float yaw=.714f, c=.75575f, s=.65486f;
    const Design d=design(level);
    const auto& colors=palettes[d.palette];
    const float pulse=4*phase*(1-phase);
    for (unsigned i=0; i<5; ++i) {
        const auto point=track(d.path,i,phase);
        const float depth=-.46f+.16f*std::sin(6.28f*phase+i);
        const float size=d.path==6 ? (1.18f-.17f*i)*std::min(1.f,12*(phase-.0775f*i)) :
            1+.12f*std::cos(8*phase+2*i);
        const float unit=.048f*pulse*size;
        if (unit<=0) continue;
        const Color color=i%2 ? colors.accent : colors.main;
        for (int side : {-1,1}) {
            stamp(d.glyph,[&](float x, float y, float width, float height) {
                const float dx=side*point.x+x*unit;
                const Vector3 q{p.x+c*dx+s*depth,p.y+point.y+1.1f*y*unit,p.z-s*dx+c*depth};
                draw(q,Vector3{width*unit,1.1f*height*unit,2*unit},color,yaw);
            });
        }
    }
}

} // namespace flourish

inline std::string pet_flourish_name(unsigned level) {
    if (!flourish::valid(level)) return "None";
    const auto d=flourish::design(level);
    return std::string(flourish::palettes[d.palette].name)+" "+flourish::glyphs[d.glyph]+" "+flourish::paths[d.path];
}

inline Color pet_flourish_color(unsigned level) {
    if (!flourish::valid(level)) return {198,192,231,255};
    return flourish::palettes[flourish::design(level).palette].main;
}

inline void draw_pet_flourish(unsigned level, Vector3 position, float phase) {
    flourish::render(level,position,phase,[](Vector3 q, Vector3 size, Color color, float yaw) {
        draw_block(q,size,color,yaw);
    });
}

} // namespace agent_world
