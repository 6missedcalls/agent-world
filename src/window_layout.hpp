#pragma once

#include "raylib.h"

#include <algorithm>
#include <cmath>

namespace agent_world {

constexpr int minimum_window_width = 440;
constexpr int minimum_window_height = 380;

inline Rectangle character_details_bounds(Rectangle party) {
    return {party.x+(party.width-276)/2, party.y-74, 276, 64};
}

struct WindowLayout {
    Rectangle body, map, sidebar, dock;
    Rectangle switch_view, settings, style, reset, zoom_in, zoom_out, companion, collection;
    Rectangle party, characters, create, watch;
    int slots;

    Rectangle slot(int i) const { return {party.x+9+52*i, party.y+8, 48, 48}; }
    Rectangle sidebar_settings() const { return {sidebar.x+sidebar.width-105,sidebar.y+7,92,28}; }
    Rectangle companion_details() const {
        return {companion.x,companion.y+companion.height+8,std::min(332.f,body.width),102};
    }
};

inline WindowLayout make_window_layout(float width, float height, bool show_projects, int agents = 0) {
    const float margin = width < 700 || height < 500 ? 10.f : 22.f;
    WindowLayout r{};
    r.map = {0, 0, width, height};
    r.body = {margin, margin, width-2*margin, height-2*margin};
    const float right = width-margin;
    const float style_width = width >= 700 ? 149.f : 43.f;
    r.switch_view = {margin, margin, std::min(286.f, r.body.width-201-style_width), 64};
    r.settings = {right-191-style_width, margin, 43, 43};
    r.companion = {margin, margin+70, std::min(r.switch_view.width,margin==10 ? 196.f : 220.f), 58};
    r.collection = {margin+r.companion.width+6,r.companion.y,60,r.companion.height};
    r.style = {right-144-style_width, margin, style_width, 43};
    r.reset = {right-43, margin, 43, 43};
    r.zoom_in = {right-90, margin, 43, 43};
    r.zoom_out = {right-137, margin, 43, 43};
    if (show_projects) {
        r.sidebar = {margin, margin+70, std::min(r.body.width, 334.f), std::min(r.body.height-70, 500.f)};
    }
    const float dock_width = std::clamp(width*.32f, 354.f, 440.f);
    r.dock = {right-dock_width, margin, dock_width, r.body.height};
    r.slots = std::min({agents, 8, std::max(0, static_cast<int>((r.body.width-222)/52))});
    const float length = 222 + 52*r.slots;
    r.party = {std::floor((width-length)*.5f), height-margin-64, length, 64};
    const float watch_width = std::min(392.f,r.body.width);
    r.watch = {std::floor((width-watch_width)*.5f),r.party.y-50,watch_width,42};
    r.create = {r.party.x+length-56, r.party.y+8, 47, 48};
    r.characters = {r.create.x-157, r.create.y, 151, 48};
    return r;
}

}  // namespace agent_world
