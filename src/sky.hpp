#pragma once

#include "game_ui.hpp"

namespace agent_world {

// All scenery is drawn in a low-resolution pixel grid. Only the cloud offsets,
// star brightness and distant silhouettes move. No background textures to load.
inline void evening_sky(int width, int height, double time, Vector3 camera) {
    const float unit = std::max(2.f, std::round(height/205.f));
    const float w = width/unit, h = height/unit;
    const auto rect = [&](float x, float y, float dx, float dy, Color c) {
        DrawRectangleRec({std::round(x)*unit, std::round(y)*unit, std::round(dx)*unit, std::round(dy)*unit}, c);
    };
    const Color zenith{38, 34, 87, 255}, violet{110, 90, 166, 255}, horizon{247, 154, 144, 255};
    const int high = height*.37f, low = height*.65f;
    DrawRectangleGradientV(0, 0, width, high, zenith, violet);
    DrawRectangleGradientV(0, high, width, low-high, violet, horizon);
    DrawRectangleGradientV(0, low, width, height-low, horizon, {93, 77, 150, 255});
    const float offset = std::fmod(camera.z-camera.x, 20.f);
    for (int i=0; i<82; ++i) {
        const float x = std::fmod((i*179+17)*.71f + offset*.13f+w, w);
        const float y = (i*i*73+i*59+17)%113/113.f*h*.49f;
        const auto color = ColorAlpha(ui::cream, .52f+.35f*std::sin(time*1.7+i*3.2));
        if (i%9 == 0) ui::star(std::round(x)*unit, std::round(y)*unit, unit*.72f, color);
        else rect(x, y, 1, 1, color);
    }
    const float moon = w*.785f+offset*.16f, level = std::max(h*.19f, 43.f);
    for (int layer = 3; layer > 0; --layer) {
        const float r = unit*(10+layer*4);
        DrawCircleV({moon*unit, level*unit}, r, {255, 211, 172, 11});
    }
    for (int y = -9; y <= 9; ++y) {
        const int r = static_cast<int>(std::sqrt(90-y*y));
        const int shadow = 81-(y+3)*(y+3);
        const int right = shadow <= 0 ? r : std::min(r, 5-static_cast<int>(std::sqrt(shadow)));
        if (right >= -r) rect(moon-r, level+y, r+right+1, 1, {255, 235, 177, 255});
    }

    const auto cloud = [&](float x, float y, float scale, Color crest, Color shade) {
        // Layer flat shelves under three uneven tufts.
        const auto band = [&](int left, int right, int top, int bottom, Color c) {
            rect(x+left*scale, y+top*scale, (right-left)*scale, (bottom-top)*scale, c);
        };
        band(0,64,0,2,crest); band(6,56,-2,1,crest); band(10,22,-4,1,crest);
        band(20,43,-6,1,crest); band(24,39,-9,0,crest); band(28,35,-11,-8,crest);
        band(41,49,-4,0,crest); band(8,59,1,3,shade); band(15,47,-1,2,shade);
        band(23,39,-4,1,shade); band(30,36,-6,-3,shade); band(20,50,3,4,shade);
        band(57,68,4,5,crest); band(-6,3,3,4,crest);
    };
    const float drift = 4*std::sin(time*.09)+offset*.4f;
    constexpr Color blush{249, 167, 171, 255}, dusk{184, 125, 176, 255};
    cloud(w*.06f+drift, h*.32f, .69f, {182,138,192,255}, {143,108,176,255});
    cloud(w*.89f+drift, h*.38f, 1.05f, blush, dusk);
    cloud(-19+drift, h*.53f, 1.24f, blush, dusk);
    cloud(w*.55f+drift, h*.57f, .85f, blush, dusk);
    const auto distant = [&](float x, float y, float s) {
        constexpr Color stone{99, 80, 148, 255};
        const auto block = [&](int a,int b,int l,int d) { rect(x+a*s,y+b*s,l*s,d*s,stone); };
        block(-14,0,28,2); block(-11,2,21,3); block(-7,5,13,3); block(-4,8,8,3); block(-1,11,3,2);
        for (int t : {-8,-4,7}) {
            const int top = t == -4 ? -13 : -8;
            block(t, top, 1, -top);
            block(t-1, top+2, 3, 3);
            block(t-2, top+4, 5, 2);
            if (top == -13) block(t-3, top+7, 7, 3);
        }
        rect(x-13*s,y-1,26*s,1,{142, 110, 169, 255});
    };
    if (w > 190) {
        distant(w*.115f+offset*.6f,h*.58f,1.14f);
        distant(w*.9f+offset*.6f,h*.47f,.74f);
    }

    // A rolling sea of clouds. The lighter edges face the horizon.
    for (int layer=0; layer<3; ++layer) {
        constexpr Color body[] = {{182,125,174,255}, {122,94,163,255}, {70,60,128,255}};
        constexpr Color rim[] = {{255,184,161,255}, {210,141,178,255}, {148,104,170,255}};
        for (int i=0; i*3 < w+3; ++i) {
            const float phase = i*.22f+layer*3.7f+drift*.09f;
            const float edge = std::abs(6*i/w-1);
            const float y = h*(.735f+layer*.118f-edge*edge*.086f)+4*std::sin(phase)+
                            2*std::cos(phase*2.34f)+3*std::sin(phase*.61f);
            rect(i*3,y,3,2,rim[layer]);
            rect(i*3,y+2,3,h,body[layer]);
        }
    }
}

}  // namespace agent_world
