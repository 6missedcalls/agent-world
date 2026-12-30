#include "window/window.hpp"

#include "game_ui.hpp"
#include "nameplate.hpp"
#include "pets/companion_hud.hpp"
#include "voice_ui.hpp"

#include <algorithm>
#include <cmath>

namespace agent_world::viewer {
namespace {

constexpr auto border = ui::line;
constexpr auto foreground = ui::cream;
constexpr auto muted = ui::lilac;
constexpr auto quiet = ui::line;
constexpr auto live = ui::green;

void card(Rectangle area) {
    ui::plate(area, ui::panel, ui::gold);
}

std::string count_label(std::size_t size, const char* singular, const char* plural) {
    return std::to_string(size) + " " + (size == 1 ? singular : plural);
}

std::string short_agent_id(const Agent& agent) {
    const auto& id = agent.agent_id.empty() ? agent.session_id : agent.agent_id;
    const auto length = std::min<std::size_t>(6, id.size());
    return id.substr(id.size() - length);
}

std::string agent_hint(const Agent& agent) {
    return std::string(agent.agent_id.empty() ? "Session  " : "Subagent  ") + short_agent_id(agent);
}

Rectangle nameplate_bounds(const WindowLayout& layout, Vector2 mouse, float text_width,
                          bool panel_open, bool show_details) {
    // Reserve the HUD bands, the open conversation dock and the selected-session card.
    const auto body = layout.body;
    const float right = panel_open ? layout.dock.x - 8 : body.x + body.width;
    const float top = layout.switch_view.y + layout.switch_view.height + 8;
    const float bottom = panel_open ? body.y + body.height :
        (show_details ? character_details_bounds(layout.party).y : layout.party.y) - 8;
    constexpr float height = 45, gap = 14;
    const float width = std::min({232.f, right - body.x, std::ceil(text_width) + 22});
    if (width <= 22 || bottom - top < height) return {};
    const float above = mouse.y - height - gap;
    return {std::clamp(mouse.x - width/2, body.x, right - width),
            std::clamp(above >= top ? above : mouse.y + gap, top, bottom - height), width, height};
}

void draw_scrollbar(Rectangle area, float scroll, float content) {
    if (content <= area.height) return;
    const float thumb = std::max(13.f, area.height * area.height / content);
    const float top = area.y + scroll / (content - area.height) * (area.height - thumb);
    DrawRectangleRec({area.x + area.width - 4, top, 2, thumb}, border);
}

}  // namespace

void Window::draw_watch(Rectangle r, Vector2 mouse, const Character& lead) const {
    using namespace ui;
    std::size_t children = 0;
    for (const auto* a : islands_[*selected_].agents) {
        if (a->character_id == lead.id) children = a->native_children;
    }
    const auto status = team_watch_->status(lead,children);
    const bool over = CheckCollisionPointRec(mouse,r);
    const auto tint = status.failed ? gold : status.finished ? green : lilac;
    plate(r,over ? tile : panel,over ? gold : tint);
    portraits_.draw({r.x+6,r.y+3,36,36},lead.appearance,lead.orchestrator || children,0);
    const float title = std::min(r.width*.27f,type_.width(lead.name,20,true)+6);
    type_.text(lead.name,{r.x+46,r.y+9},20,cream,true,title);
    type_.text(status.text,{r.x+52+title,r.y+13},13,tint,false,r.width-title-145);
    const Rectangle action{r.x+r.width-89,r.y+6,82,30};
    plate(action,over ? gold : well,over ? bronze : line,false);
    type_.text(status.finished && !status.failed ? "View reply" : "Open chat",
               {action.x+8,action.y+4},19,over ? well : cream,true,action.width-12);
}

void Window::draw_nameplate(const WindowLayout& layout, Vector2 mouse, bool show_details, double time) {
    const auto on = [&](Rectangle r) { return CheckCollisionPointRec(mouse, r); };
    const bool panel_open = panel_.visible();
    if (islands_.empty() || !on(layout.map) || on(layout.switch_view) || on(layout.reset) ||
        on(layout.settings) || on(layout.zoom_in) || on(layout.zoom_out) || (selected_ && !panel_open && on(layout.style)) ||
        (companion_visible() && (on(layout.companion) || on(layout.collection) ||
            scene_.on_companion(mouse,layout.map,islands_[*selected_],time))) ||
        (!panel_open && on(layout.party)) || (show_details && on(character_details_bounds(layout.party))) ||
        (panel_open && panel_.covers(layout.body, layout.dock, mouse))) return;

    // Recheck a stationary pointer as the characters move underneath it.
    if (time >= next_hover_pick_ || mouse.x != hover_point_.x || mouse.y != hover_point_.y) {
        hovered_agent_ = scene_.pick_agent(mouse, layout.map, islands_, time, &hovered_routine_);
        hover_point_ = mouse;
        next_hover_pick_ = time + .10;
    }
    if (!hovered_agent_) return;
    const auto& agent = *hovered_agent_;
    const auto title = agent.character_name.empty() ?
        std::string(provider_label(agent.provider)) + "  " + short_agent_id(agent) : agent.character_name;
    std::string detail;
    if (!agent.agent_id.empty()) detail = "Subagent  ·  ";
    else if (agent.orchestrator) detail = "Lead  ·  ";
    detail += ui::nameplate_activity(agent, hovered_routine_);
    const float text_width = std::max(type_.width(title,20,true), type_.width(detail,14));
    const auto r = nameplate_bounds(layout, mouse, text_width, panel_open, show_details);
    if (r.width == 0) return;
    ui::plate(r, ui::panel, provider_color(agent.provider), false);
    type_.text(title, {r.x+11,r.y+4}, 20, foreground, true, r.width-22);
    type_.text(detail, {r.x+11,r.y+25}, 14, agent.status == Status::working ? live : muted,
               false, r.width-22);
}

void Window::draw_hud(const WindowLayout& layout, Vector2 mouse) const {
    using namespace ui;
    const auto nav = layout.switch_view;
    const auto on = [&](Rectangle r) { return CheckCollisionPointRec(mouse, r); };
    plate(nav, on(nav) ? tile : panel, on(nav) || show_projects_ ? gold : line);
    const auto* island = selected_ ? &islands_[*selected_] : nullptr;
    const bool neon = island && city_style(island->style);
    constexpr Color aqua{78,238,245,255}, rose{255,97,187,255};
    // Match the tiny island on the selector to the selected project.
    const auto mark = [&](float x, float y, float w, float h, Color c) {
        DrawRectangleRec({nav.x+x, nav.y+y, w, h}, c);
    };
    if (neon) {
        mark(19,36,27,6,line); mark(15,31,35,5,aqua);
        mark(20,42,6,4,rose); mark(39,42,6,4,rose);
        for (int i=0;i<3;++i) {
            const int y=i==1?10:18;
            mark(20+9*i,y,8,31-y,line);
            for (int j=y+1;j<30;j+=5) mark(21+9*i,j,5,2,i==1?aqua:rose);
        }
    } else {
        mark(20,35,25,8,{169,100,83,255}); mark(25,43,15,4,{125,80,93,255});
        mark(29,47,8,4,{97,71,98,255}); mark(15,30,35,6,{92,168,115,255});
        mark(18,27,29,5,{171,227,125,255}); mark(30,18,4,12,bronze);
        mark(23,17,17,7,{75,174,142,255}); mark(26,13,11,7,green);
        mark(39,23,4,5,gold);
    }
    type_.text(island ? island->label : "Projects", {nav.x+61,nav.y+6}, 26, cream, true, nav.width-94);
    if (retrying_ || !island) {
        type_.text(retrying_ ? "Reconnecting" : "No islands", {nav.x+61,nav.y+36}, 14, lilac,false,nav.width-86);
    } else {
        const auto count=count_label(island->agents.size(),"agent","agents");
        const auto busy=std::to_string(island->working)+" working";
        const float size=type_.width(count,14)+type_.width(busy,14)+25>nav.width-87?12:14;
        const bool compact=type_.width(count,size)+type_.width(busy,size)+25>nav.width-82;
        if (!compact) type_.text(count,{nav.x+61,nav.y+36},size,lilac);
        const float x=nav.x+61+(compact?5:type_.width(count,size)+14);
        if (island->working) work_signal(x,nav.y+44,1,GetTime(),neon);
        else gem(x,nav.y+44,lilac);
        type_.text(busy,{x+10,nav.y+36},size,island->working?cream:lilac);
    }
    for (int i=-2; i<=2; ++i)
        mark(nav.width-24+i*3, 29+(show_projects_ ? 1 : -1)*(std::abs(i)*3-3), 4, 4, gold);

    if (island && !panel_.visible()) {
        const auto r=layout.style;
        plate(r,on(r)?hover:panel,on(r)?gold:line);
        const float x=r.x+21,y=r.y+21;
        DrawRectangleRec({x-10,y-6,20,13},neon?aqua:green);
        DrawRectangleRec({x-6,y-10,12,21},neon?aqua:green);
        DrawRectangleRec({x-6,y-7,7,4},cream);
        for (int i=-3;i<=3;++i)
            DrawRectangleRec({x+4*i-2,y-2*i,5,4},neon?rose:gold);
        if (r.width>50) {
            const auto name = scene_style(island->style).name;
            const auto span = r.width-46;
            const auto label = std::min(span,type_.width(name,21,true));
            type_.text(name,{r.x+41+(span-label)*.5f,r.y+(r.height-21)*.5f},21,cream,true,span);
        }
    }
    for (const auto& r : {layout.zoom_out,layout.zoom_in,layout.reset}) {
        const float x=r.x+21, y=r.y+21;
        plate(r, on(r) ? hover : panel, on(r) ? gold : line);
        if (r.x == layout.reset.x) {
            for (int dx : {-1,1}) for (int dy : {-1,1}) {
                DrawRectangleRec({x+dx*9-1,y+dy*6-4,3,9},cream);
                DrawRectangleRec({x+dx*6-4,y+dy*9-1,9,3},cream);
            }
            DrawRectangleRec({x-2,y-2,5,5},gold);
        } else {
            DrawRectangleRec({x-8,y-1,18,4},cream);
            if (r.x == layout.zoom_in.x) DrawRectangleRec({x-1,y-8,4,18},cream);
        }
    }

    if (panel_.visible()) return;
    settings_.gear(layout.settings,mouse);
    if (settings_.visibility.locked()) return;
    plate(layout.party, panel, line);
    for (int i=0; i<layout.slots; ++i) {
        const auto& agent = *island->agents[i];
        const bool selected = character_selection_ && character_selection_->matches(agent);
        const auto r = layout.slot(i);
        const bool working = agent.status == Status::working;
        plate(r, on(r) ? hover : well, selected || on(r) ? gold : line, false);
        portraits_.draw({r.x-2,r.y-2,52,52}, agent.appearance, agent.orchestrator,
                        on(r) ? 4 : working ? 1.7f*std::sin(GetTime()*6) : 0);
        if (working) work_signal(r.x+r.width-8,r.y+r.height-8,1,GetTime()+i,neon);
        else gem(r.x+r.width-6,r.y+r.height-6,lilac);
    }
    const auto book = layout.characters;
    plate(book, on(book) ? hover : tile, on(book) ? gold : line);
    const auto icon = [&](float x,float y,float w,float h,Color color) {
        DrawRectangleRec({book.x+x, book.y+y, w, h}, color);
    };
    icon(14,13,21,24,edge); icon(16,11,19,23,bronze); icon(18,14,15,20,gold);
    icon(20,14,3,19,{214,134,66,255}); icon(17,31,17,3,cream);
    icon(25,17,6,6,edge); icon(24,24,8,3,edge);
    type_.text("Characters", {book.x+44,book.y+10}, 24, cream, true, book.width-49);
    const auto plus = layout.create;
    plate(plus,on(plus) ? cream : gold,bronze);
    DrawRectangleRec({plus.x+13,plus.y+21,21,5},edge);
    DrawRectangleRec({plus.x+21,plus.y+13,5,21},edge);
    const auto tooltip = [&](Rectangle button, const std::string& description, bool above) {
        const float w = std::min(std::ceil(type_.width(description,19,true))+30, layout.body.width);
        const float x = std::clamp(button.x+button.width/2-w/2,layout.body.x,layout.body.x+layout.body.width-w);
        const float y = above ? button.y-48 : button.y+button.height+9;
        plate({x,y,w,32},panel,line);
        type_.text(description,{x+14,y+5},19,cream,true,w-28);
    };
    if (show_projects_) return;
    if (companion_visible()) {
        const auto& pet = island->companion;
        const bool chest = on(layout.collection);
        ui::collection_button(type_,layout.collection,chest,pet);
        const bool pointed = on(layout.companion) ||
            scene_.on_companion(mouse,layout.map,*island,GetTime());
        const bool level_up = GetTime()<level_up_until_ && island->project->root==level_up_project_;
        ui::companion_button(type_,layout.companion,pet,neon,pointed,level_up,GetTime());
        if (chest) tooltip(layout.collection,"Pet collection",false);
        else if (GetTime() < pet_save_error_until_)
            tooltip(layout.companion,"Could not save upgrade. Try again.",false);
        else if (pointed) {
            ui::companion_details(type_,layout.companion_details(),pet);
            return;
        }
    }
    if (on(layout.settings)) tooltip(layout.settings,settings_.visibility.solo()?"Island settings  /  Solo":"Island settings",false);
    else if (on(plus)) tooltip(plus, "Create character", true);
    else if (island && on(layout.style))
        tooltip(layout.style,std::string("Switch to ")+scene_style(alternate(island->style)).name+"  [T]",false);
    else if (on(layout.reset)) tooltip(layout.reset, "World view", false);
    else if (on(layout.switch_view) && !show_projects_) tooltip(layout.switch_view, "Projects", false);
    for (int i=0; i<layout.slots; ++i) {
        if (!on(layout.slot(i))) continue;
        const auto& a = *island->agents[i];
        if (a.native_children) {
            const std::string owner=a.character_name.empty()?provider_label(a.provider):a.character_name;
            tooltip(layout.slot(i),owner+" leads "+count_label(a.native_children,"subagent","subagents"),true);
            continue;
        }
        tooltip(layout.slot(i),a.character_name.empty() ?
            std::string(provider_label(a.provider))+"  "+agent_hint(a) :
            a.character_name+"  /  "+voice_ui::shortcut+" for Voice", true);
    }
}

void Window::draw_empty(Rectangle map) const {
    const bool covered = settings_.visibility.locked() || settings_.visibility.solo() || !settings_.hidden.empty();
    const auto title = covered ? "No islands on display" : retrying_ ? "Reconnecting" : "Your first island";
    const float w = std::min(426.f, map.width-34.f);
    const float x = map.width*.5f, y = map.height*.5f;
    card({x-w*.5f,y-55,w,110});
    type_.text(title, {x-type_.width(title,31,true)*.5f,y-40}, 31, ui::gold, true);
    const auto hint = covered ? "Open the settings gear to manage visibility." :
        retrying_ ? "Waiting for local activity" : wizard_.empty_hint(source_snapshot_.get());
    const auto line = [&](const char* text, float top, Color color) {
        const float limit = std::max(0.f,w-18.f);
        type_.text(text, {x-std::min(limit,type_.width(text,14))*.5f,top},14,color,false,limit);
    };
    line(hint, y+4, foreground);
    if (!covered && !retrying_) line("Need help? Open Settings > Connections.", y+24, ui::green);
}

void Window::draw_character_details(Rectangle party, const Agent& agent) const {
    const auto details = character_details_bounds(party);
    card(details);
    const char* provider = agent.provider == Provider::codex ? "OpenAI" :
                           agent.provider == Provider::claude ? "Anthropic" : provider_label(agent.provider);
    const auto title = std::string(provider) + "  /  " + (agent.native_children ?
        "Leading " + count_label(agent.native_children,"subagent","subagents") : agent_hint(agent));
    type_.text(title, {details.x + 12, details.y + 8}, 19, foreground, true, details.width - 24);
    const auto& id = agent.agent_id.empty() ? agent.session_id : agent.agent_id;
    const auto model = id.substr(0,8) + "  ·  " + (agent.model.empty() ? "Model unavailable" : agent.model);
    type_.text(model, {details.x + 12, details.y + 34}, 14, provider_color(agent.provider),
               false, details.width - 24);
}

void Window::draw_sidebar(const WindowLayout& place, Vector2 mouse) const {
    const auto side = place.sidebar;
    const auto projects = project_list(side);
    const auto agents = agent_list(side);
    card(side);
    type_.text("Projects", {side.x + 16, side.y + 10}, 24, foreground, true);
    const auto n = std::to_string(islands_.size());
    type_.text(n,{side.x+104,side.y+16},14,muted);
    const auto gear=place.sidebar_settings();
    ui::plate(gear,CheckCollisionPointRec(mouse,gear)?ui::hover:ui::tile);
    type_.text("Settings",{gear.x+15,gear.y+3},20,foreground,true);
    DrawLine(static_cast<int>(side.x + 14), static_cast<int>(projects.y - 9),
             static_cast<int>(side.x + side.width - 14), static_cast<int>(projects.y - 9), border);
    if (islands_.empty()) {
        type_.text("No projects yet", {side.x + 16, projects.y + 14}, 14, muted);
    }
    BeginScissorMode(static_cast<int>(projects.x), static_cast<int>(projects.y),
                     static_cast<int>(projects.width), static_cast<int>(projects.height));
    const auto first_project = static_cast<std::size_t>(project_scroll_ / 52.f);
    const auto last_project = static_cast<std::size_t>(std::ceil((project_scroll_ + projects.height) / 52.f));
    for (std::size_t i = first_project; i < std::min(islands_.size(), last_project); ++i) {
        const auto row = project_row(projects, i);
        const auto& tile = islands_[i];
        const bool current = selected_ == i;
        if (current || CheckCollisionPointRec(mouse, row)) {
            ui::cut(row, current ? ui::hover : ui::tile);
        }
        if (current) DrawRectangle(static_cast<int>(row.x), static_cast<int>(row.y + 9), 2, 28, live);
        DrawCircleV({row.x + 15, row.y + 15}, 4, tile.working ? live : quiet);
        float label_width = row.width - 39;
        if (tile.companion.present) {
            const unsigned level = tile.companion.level();
            const auto badge = ui::pet_rank(tile.companion);
            const float x = row.x+row.width-12-type_.width(badge,19,true);
            type_.text(badge,{x,row.y+4},19,level==Companion::max_level || tile.companion.prestige ? ui::gold : muted,true);
            label_width -= row.x+row.width-x;
        }
        type_.text(tile.label, {row.x + 27, row.y + 2}, 21, foreground, true, label_width);
        auto details = count_label(tile.agents.size(), "agent", "agents");
        if (tile.working) details += "  /  " + std::to_string(tile.working) + " working";
        type_.text(details, {row.x + 27, row.y + 26}, 12, tile.working ? live : muted);
    }
    EndScissorMode();
    draw_scrollbar(projects, project_scroll_, static_cast<float>(islands_.size()) * 52.f);

    const float line = projects.y + projects.height + 9;
    DrawLine(static_cast<int>(side.x + 14), static_cast<int>(line),
             static_cast<int>(side.x + side.width - 14), static_cast<int>(line), border);
    type_.text("Agents", {side.x + 16, line + 10}, 24, foreground, true);
    if (!selected_) {
        type_.text("Select a project to see its agents.", {side.x + 16, line + 39}, 13, muted);
        return;
    }
    const auto& tile = islands_[*selected_];
    const float label_x = side.x + 88;
    type_.text(tile.label, {label_x, line + 17}, 13, muted, false, side.width - 105);
    if (tile.agents.empty()) {
        type_.text("No live agents", {side.x + 16, agents.y + 10}, 13, muted);
        return;
    }
    BeginScissorMode(static_cast<int>(agents.x), static_cast<int>(agents.y),
                     static_cast<int>(agents.width), static_cast<int>(agents.height));
    const auto first_agent = static_cast<std::size_t>(agent_scroll_ / 51.f);
    const auto last_agent = static_cast<std::size_t>(std::ceil((agent_scroll_ + agents.height) / 51.f));
    for (std::size_t i = first_agent; i < std::min(tile.agents.size(), last_agent); ++i) {
        const float y = agents.y - agent_scroll_ + static_cast<float>(i) * 51.f;
        const auto& agent = *tile.agents[i];
        const Rectangle row{agents.x + 9, y + 1, agents.width - 18, 46};
        const bool highlighted = character_selection_ && character_selection_->matches(agent);
        if (highlighted || CheckCollisionPointRec(mouse, row)) {
            ui::cut(row, highlighted ? ui::hover : ui::tile);
        }
        const bool working = agent.status == Status::working;
        const char* status = agent.native_children ? "Leading" : working ? "Working" :
                             agent.activity==Activity::waiting ? "Waiting" :
                             agent.activity==Activity::queued ? "Queued" : "Idle";
        const float right = side.x + side.width - 16;
        const float status_x = right - type_.width(status, 17, true);
        portraits_.draw({side.x + 14, y + 3, 36, 36}, agent.appearance,
                       agent.orchestrator);
        const auto name = agent.character_name.empty() ?
            std::string(provider_label(agent.provider)) + (agent.agent_id.empty() ? "" : " subagent") :
            agent.character_name;
        type_.text(name, {side.x + 56, y + 2}, 20, foreground, true, status_x - side.x - 65);
        const auto model = agent.model.empty() ? std::string("Model unavailable") : agent.model;
        const auto& id = agent.agent_id.empty() ? agent.session_id : agent.agent_id;
        const auto detail = agent.character_id.empty() ? id.substr(0,8) + "  ·  " + model : model;
        type_.text(detail, {side.x + 56, y + 24},
                   12, highlighted ? foreground : muted, side.width - 72);
        type_.text(status, {status_x, y + 11}, 17, working ? live : muted, true);
        DrawLine(static_cast<int>(side.x + 16), static_cast<int>(y + 46),
                 static_cast<int>(right), static_cast<int>(y + 46), border);
    }
    EndScissorMode();
    draw_scrollbar(agents, agent_scroll_, static_cast<float>(tile.agents.size()) * 51.f);
}

}  // namespace agent_world::viewer
