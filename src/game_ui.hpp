#pragma once

#include "raylib.h"

#include <algorithm>
#include <cmath>

namespace agent_world::ui {

constexpr Color edge{22, 18, 46, 255};
constexpr Color panel{41, 38, 75, 255};
constexpr Color well{29, 26, 58, 255};
constexpr Color tile{59, 57, 100, 255};
constexpr Color hover{82, 76, 130, 255};
constexpr Color line{105, 98, 152, 255};
constexpr Color gold{255, 198, 97, 255};
constexpr Color bronze{174, 108, 62, 255};
constexpr Color cream{255, 244, 210, 255};
constexpr Color lilac{198, 192, 231, 255};
constexpr Color green{127, 245, 184, 255};

// Use the same moving glyph on avatars, portraits, and the working count.
inline void work_signal(float x, float y, float unit, float t, bool neon) {
    const auto pixel=[&](float dx,float dy,float w,float h,Color color) {
        DrawRectangleRec({std::round(x+dx*unit),std::round(y+dy*unit),w*unit,h*unit},color);
    };
    const Color light=neon?Color{49,255,231,255}:Color{136,255,161,255};
    pixel(-5,-3,10,7,edge);
    pixel(-4,-4,8,8,edge);
    pixel(-1,4,2,1,edge);
    for (int j=-1;j<=1;++j) {
        const float h=3.f+std::round(2.f*std::sin(t*6.6f-j*1.72f));
        pixel(3*j-1,3-h,2,h,light);
        pixel(3*j-1,2-h,2,1,WHITE);
    }
}

inline Rectangle inset(Rectangle r, float d) {
    return {r.x+d, r.y+d, r.width-2*d, r.height-2*d};
}

inline void cut(Rectangle r, Color color, float c = 4) {
    if (r.width <= 0 || r.height <= 0) return;
    c = std::min({c, r.width/2, r.height/2});
    DrawRectangleRec({r.x+c, r.y, r.width-2*c, r.height}, color);
    DrawRectangleRec({r.x, r.y+c, c, r.height-2*c}, color);
    DrawRectangleRec({r.x+r.width-c, r.y+c, c, r.height-2*c}, color);
}

inline void plate(Rectangle r, Color fill = panel, Color trim = line, bool raised = true) {
    r = {std::round(r.x), std::round(r.y), std::round(r.width), std::round(r.height)};
    const float c = r.height > 49 ? 7 : 4;
    if (raised) cut({r.x, r.y+3, r.width, r.height}, {18, 12, 40, 160}, c);
    cut(r, edge, c);
    cut(inset(r, 2), trim, c-1);
    cut(inset(r, 4), fill, c-2);
    if (raised) {
        DrawRectangleRec({r.x+c+2, r.y+4, r.width-2*c-4, 2}, {255, 245, 218, 55});
        DrawRectangleRec({r.x+c+2, r.y+r.height-7, r.width-2*c-4, 3}, {45, 19, 48, 66});
    }
}

inline void star(float x, float y, float u, Color tint) {
    DrawRectangleRec({x-u*.5f, y-u*2.5f, u, u*5}, tint);
    DrawRectangleRec({x-u*2.5f, y-u*.5f, u*5, u}, tint);
    DrawRectangleRec({x-u, y-u, u*2, u*2}, tint);
}

inline void arrow(float x, float y, int dir, Color color) {
    for (int i=-2; i<=2; ++i)
        DrawRectangleRec({x + dir*(2-std::abs(i)*2)-2, y+2*i-1, 4, 2}, color);
}

inline void gem(float x, float y, Color color) {
    cut({x-6, y-6, 12, 12}, edge, 3);
    cut({x-4, y-4, 8, 8}, color, 2);
    DrawRectangleRec({x-2, y-3, 3, 2}, cream);
}

}  // namespace agent_world::ui
