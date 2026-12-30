#include "window/window.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <utility>

namespace agent_world::viewer {

void Window::handle_input(const WindowLayout& place, Vector2 mouse, Vector2 move, float wheel, float time) {
    if (!panel_.visible() && !settings_.active() && !collection_.active() && !show_projects_ &&
        (IsKeyPressed(KEY_G) || (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
                                CheckCollisionPointRec(mouse, GatewayPanel::button(place.body))))) {
        const bool restricted = settings_.visibility.restricted();
        gateway_.show(selected_ && !restricted ? islands_[*selected_].project->root : std::string{}, restricted);
        return;
    }
    if (collection_.active()) {
        collection_.input(place.body,mouse,wheel,IsMouseButtonPressed(MOUSE_BUTTON_LEFT),
                          IsKeyPressed(KEY_ESCAPE),islands_[*selected_].companion,styles_,
                          IsMouseButtonDown(MOUSE_BUTTON_LEFT));
    } else if (settings_.active()) {
        const int idle_minutes = settings_.visibility.idle_minutes();
        const bool adult_mode = settings_.visibility.adult_mode();
        const bool locked = settings_.visibility.locked();
        const bool changed = settings_.input(place.body,mouse,wheel,islands_);
        if (settings_.take_connections()) {
            wizard_.open();
            return;
        }
        if (changed) {
            // Rebuild before drawing this frame, including the map underneath the modal.
            if (!locked && (idle_minutes != settings_.visibility.idle_minutes() ||
                           adult_mode != settings_.visibility.adult_mode())) {
                rebuild();
            } else {
                visible_roster_.reset();
                scene_.visibility_changed();
                rebuild();
                character_selection_.reset();
                camera_moved_ = false;
                focus_project_ = settings_.visibility.solo();
                agent_scroll_ = project_scroll_ = 0;
                frame_scene(place.map);
            }
        }
    } else if (panel_.dragging()) update_character_drop(place, mouse, wheel);
    else if (dragging_map_) interact_map(place, mouse, move, wheel, time);
    else if (panel_.visible()) {
        const bool world_pointer = !panel_.covers(place.body, place.dock, mouse) &&
            (wheel != 0 || IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonReleased(MOUSE_BUTTON_LEFT));
        panel_.input(place.body, place.dock, mouse, wheel, characters_, *panel_state_,
                     type_.regular());
        if (auto id = panel_.take_idle_toggle()) {
            settings_.visibility.idle.toggle(*id);
            rebuild();
        }
        if (panel_.dragging()) {
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) update_character_drop(place, mouse, wheel);
        } else if (world_pointer) {
            interact(place, mouse, move, wheel, time);
        }
    } else {
        interact(place, mouse, move, wheel, time);
    }
}

Rectangle Window::project_list(Rectangle sidebar) const {
    const float count = static_cast<float>(std::max<std::size_t>(1, islands_.size()));
    const float wanted = 52.f * count;
    const float available = sidebar.height - 115.f;
    const float limit = std::clamp(std::min(available * .60f, available - 55.f), 52.f, 238.f);
    const float whole_rows = std::floor(limit / 52.f) * 52.f;
    return {sidebar.x + 1, sidebar.y + 47, sidebar.width - 2, std::min(wanted, whole_rows)};
}

Rectangle Window::agent_list(Rectangle sidebar) const {
    const auto projects = project_list(sidebar);
    const float top = projects.y + projects.height + 60;
    return {sidebar.x + 1, top, sidebar.width - 2,
            std::max(1.f, sidebar.y + sidebar.height - top - 8)};
}

Rectangle Window::project_row(Rectangle area, std::size_t i) const {
    return {area.x + 9, area.y - project_scroll_ + static_cast<float>(i) * 52.f,
            area.width - 18, 46};
}

float Window::scroll(float current, float wheel, float full, float height) {
    return std::clamp(current - wheel * 44, 0.f, std::max(0.f, full - height));
}

void Window::scroll_sidebar(Rectangle side, Vector2 mouse, float wheel) {
    const auto projects = project_list(side);
    const auto agents = agent_list(side);
    const std::size_t count = selected_ ? islands_[*selected_].agents.size() : 0;
    project_scroll_ = scroll(project_scroll_, CheckCollisionPointRec(mouse, projects) ? wheel : 0,
                             52.f * static_cast<float>(islands_.size()), projects.height);
    agent_scroll_ = scroll(agent_scroll_, CheckCollisionPointRec(mouse, agents) ? wheel : 0,
                           51.f * static_cast<float>(count), agents.height);
}

void Window::reveal_selected_project(Rectangle side) {
    if (!selected_) return;
    const auto projects = project_list(side);
    const float row = static_cast<float>(*selected_) * 52.f;
    project_scroll_ = std::clamp(project_scroll_, row + 46.f - projects.height, row);
}

void Window::frame_scene(Rectangle map) {
    const auto hud = make_window_layout(map.width,map.height,false);
    map.width -= right_inset_;
    if (map.width <= 0) return;
    if (focus_project_ && selected_) {
        scene_.focus(islands_[*selected_].center, map, islands_[*selected_].style);
        return;
    }
    Rectangle card{};
    if (const auto* agent = selected_agent(); agent && agent->character_id.empty() && !panel_.visible())
        card = character_details_bounds(hud.party);
    else if (watched_lead()) card = hud.watch;
    scene_.fit(islands_,map,card);
}

void Window::select(std::size_t index, Rectangle map) {
    if (selected_ != index) agent_scroll_ = 0;
    selected_ = index;
    character_selection_.reset();
    focus_project_ = true;
    camera_moved_ = false;
    frame_scene(map);
}

const Agent* Window::selected_agent() const {
    if (!selected_ || !character_selection_) return nullptr;
    const auto& agents = islands_[*selected_].agents;
    const auto match = std::find_if(agents.begin(), agents.end(), [this](const Agent* agent) {
        return character_selection_->matches(*agent);
    });
    return match == agents.end() ? nullptr : *match;
}

void Window::select_agent(const Agent& agent, Rectangle sidebar, bool dictate) {
    const auto island = std::find_if(islands_.begin(), islands_.end(), [&](const auto& tile) {
        return tile.project->root == agent.project;
    });
    if (island == islands_.end()) return;
    selected_ = static_cast<std::size_t>(island - islands_.begin());
    character_selection_ = AgentSelection{agent.provider, agent.session_id, agent.agent_id};
    if (team_watch_ && team_watch_->id == agent.character_id) team_watch_.reset();
    if (!agent.character_id.empty()) {
        if (const auto* c = find_character(*panel_state_,agent.character_id)) panel_.conversation(*c, dictate);
    }
    else if (panel_.visible()) panel_.close();
    if (agent.provider == Provider::openclaw && agent.agent_id.empty()) gateway_.select(agent,panel_,dictate);
    if (sidebar.width <= 0) return;
    reveal_selected_project(sidebar);
    const auto area = agent_list(sidebar);
    const auto index = std::find(island->agents.begin(), island->agents.end(), &agent) - island->agents.begin();
    const float row = static_cast<float>(index) * 51.f;
    agent_scroll_ = std::clamp(agent_scroll_, row + std::min(46.f, area.height) - area.height, row);
}

std::optional<std::size_t> Window::project_at(Rectangle sidebar, Vector2 mouse) const {
    const auto list = project_list(sidebar);
    if (!CheckCollisionPointRec(mouse, list)) return {};
    const auto i = static_cast<std::size_t>((mouse.y - list.y + project_scroll_) / 52.f);
    if (i >= islands_.size() || !CheckCollisionPointRec(mouse, project_row(list, i))) return {};
    return i;
}

void Window::update_character_drop(const WindowLayout& place, Vector2 mouse, float wheel) {
    if (IsKeyPressed(KEY_ESCAPE) || (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
                                   !IsMouseButtonReleased(MOUSE_BUTTON_LEFT))) {
        panel_.cancel_pointer();
        return;
    }
    if (wheel != 0) {
        camera_moved_ = true;
        scene_.zoom(wheel);
    }
    if (!IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) return;
    const auto destination = scene_.pick(mouse, place.map, islands_);
    panel_.dropped(characters_, destination ? islands_[*destination].project->root : "");
}

const Character* Window::watched_lead() const {
    if (!team_watch_ || !selected_ || panel_.visible() || show_projects_ || character_selection_) return nullptr;
    const auto* lead = find_character(*panel_state_,team_watch_->id);
    return lead && lead->project == islands_[*selected_].project->root ? lead : nullptr;
}

bool Window::companion_visible() const {
    return selected_ && islands_[*selected_].companion.present && !panel_.visible() && !show_projects_;
}

void Window::play_companion(double time) {
    auto& island = islands_[*selected_];
    auto& pet = island.companion;
    if (time-pet.played < 1.6) return;
    if (!styles_.play(island.project->root,pet.ready(),time)) {
        pet_save_error_until_ = time+4;
        return;
    }
    const auto saved = styles_.pet(island.project->root);
    pet.stage = saved.stage;
    pet.upgraded = saved.upgraded;
    pet.played = saved.played;
    active_until_ = time+1.75;
    pet_save_error_until_ = 0;
}

void Window::interact(const WindowLayout& place, Vector2 mouse, Vector2 move, float wheel, double time) {
    const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const auto on = [&](Rectangle r) { return CheckCollisionPointRec(mouse, r); };
    if (IsKeyPressed(KEY_ESCAPE)) {
        if (show_projects_) show_projects_ = false;
        else character_selection_.reset();
        return;
    }
    if (!panel_.visible() && pressed && (on(place.settings) || (show_projects_ && on(place.sidebar_settings())))) {
        show_projects_ = false;
        settings_.open();
        return;
    }
    if (settings_.visibility.locked()) return;
    // Home belongs to the map even when the pointer rests on a HUD control.
    // Keep Home in the text field while editing a character or prompt.
    if ((!panel_.visible() && IsKeyPressed(KEY_HOME)) || (pressed && on(place.reset))) {
        show_projects_ = false;
        camera_moved_ = false;
        focus_project_ = false;
        frame_scene(place.map);
        return;
    }
    if (IsKeyPressed(KEY_TAB) || (pressed && on(place.switch_view))) {
        if (panel_.visible()) panel_.close();
        show_projects_ = !show_projects_;
        return;
    }
    if (show_projects_ && on(place.sidebar)) {
        scroll_sidebar(place.sidebar, mouse, wheel);
        const auto agents = agent_list(place.sidebar);
        if (pressed && selected_ && on(agents)) {
            const auto index = static_cast<std::size_t>((mouse.y-agents.y+agent_scroll_) / 51.f);
            const auto& characters = islands_[*selected_].agents;
            if (index < characters.size()) {
                select_agent(*characters[index], place.sidebar);
                show_projects_ = false;
            }
        } else if (pressed) {
            if (const auto project = project_at(place.sidebar, mouse)) {
                select(*project, place.map);
                show_projects_ = false;
            }
        }
        return;
    }
    if (show_projects_ && pressed) {
        show_projects_ = false;
        return;
    }
    if (selected_ && !panel_.visible() && !show_projects_ &&
        (IsKeyPressed(KEY_T) || (pressed && on(place.style)))) {
        auto& island=islands_[*selected_];
        island.style=alternate(island.style);
        if (!camera_moved_ && (focus_project_ || islands_.size() == 1)) frame_scene(place.map);
        if (!styles_.set(island.project->root,island.style))
            std::cerr << "Could not save this island style. It will last until the window closes.\n";
        return;
    }
    if (selected_ && on(place.style)) return;
    if (const auto* lead = watched_lead(); lead && on(place.watch)) {
        if (pressed) {
            panel_.conversation(*lead);
            team_watch_.reset();
        }
        return;
    }
    if (companion_visible() && on(place.collection)) {
        auto& island=islands_[*selected_];
        if (pressed) collection_.open(island.project->root,island.companion,styles_);
        return;
    }
    if (companion_visible() && on(place.companion)) {
        if (pressed) play_companion(time);
        return;
    }
    // The pointer identifies the recipient. Never guess among several characters.
    if (!show_projects_ && !panel_.visible() && CharacterPanel::voice_shortcut()) {
        const Agent* target = nullptr;
        if (on(place.party)) {
            for (int i=0; i<place.slots; ++i)
                if (on(place.slot(i))) target = islands_[*selected_].agents[i];
        } else if (on(place.map) && !on(place.switch_view) && !on(place.zoom_in) &&
                   !on(place.zoom_out) && !on(place.reset)) {
            target = scene_.pick_agent(mouse, place.map, islands_, time);
        }
        if (target && (!target->character_id.empty() || target->provider==Provider::openclaw)) select_agent(*target, place.sidebar, true);
        return;
    }
    if (on(place.switch_view) || on(place.settings)) return;
    if (on(place.zoom_out) || on(place.zoom_in) || on(place.reset)) {
        if (pressed) {
            camera_moved_ = true;
            scene_.zoom(on(place.zoom_in) ? 2 : -2);
        }
        return;
    }
    if (!panel_.visible() && on(place.party)) {
        if (pressed) {
            if (on(place.create)) panel_.create();
            else if (on(place.characters)) panel_.roster();
            else for (int i=0; i<place.slots; ++i) {
                if (on(place.slot(i))) select_agent(*islands_[*selected_].agents[i], place.sidebar);
            }
        }
        return;
    }
    interact_map(place, mouse, move, wheel, time);
}

void Window::interact_map(const WindowLayout& place, Vector2 mouse, Vector2 move, float wheel, double time) {
    if (place.map.width <= 0 || IsKeyPressed(KEY_ESCAPE)) {
        dragging_map_ = false;
        return;
    }
    const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const bool released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !released) dragging_map_ = false;
    const bool in_map = CheckCollisionPointRec(mouse, place.map);
    if (in_map && wheel != 0) {
        camera_moved_ = true;
        scene_.zoom(wheel);
    }
    if (pressed && in_map) {
        mouse_down_ = mouse;
        dragging_map_ = true;
        moved_drag_ = false;
    }
    if (dragging_map_ && (IsMouseButtonDown(MOUSE_BUTTON_LEFT) || released)) {
        if (std::abs(mouse.x - mouse_down_.x) + std::abs(mouse.y - mouse_down_.y) > 5) moved_drag_ = true;
        if (moved_drag_) {
            camera_moved_ = true;
            scene_.pan({mouse.x - move.x, mouse.y - move.y}, mouse, place.map);
        }
    }
    if (released && dragging_map_) {
        if (!moved_drag_ && in_map) {
            if (companion_visible() && scene_.on_companion(mouse,place.map,islands_[*selected_],time)) {
                play_companion(time);
            } else if (const auto* agent = scene_.pick_agent(mouse, place.map, islands_, time)) {
                select_agent(*agent, place.sidebar);
            } else if (const auto island = scene_.pick(mouse, place.map, islands_)) {
                select(*island, place.map);
            } else {
                character_selection_.reset();
            }
        }
        dragging_map_ = false;
    }
}

}  // namespace agent_world::viewer
