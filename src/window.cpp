#include "window/window.hpp"

#ifdef AGENT_WORLD_SPARKLE
#include "apple/updater.hpp"
#include "apple/update_guard.hpp"
#endif
#include "arguments.hpp"
#include "desktop.hpp"
#include "game_ui.hpp"
#include "path_utf8.hpp"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <utility>
#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#endif

namespace agent_world::viewer {

#ifdef AGENT_WORLD_SPARKLE
bool Window::ready_for_restart() const {
    // The render roster hides projects and merges sessions. Check raw activity.
    const auto feed = feed_.update();
    return !panel_.busy_for_restart() && !gateway_.busy() && !wizard_.busy() && characters_.ready_for_restart() &&
           updates::hooks_idle(feed.snapshot.get(), feed.retrying, feed.checked_at, updates::Clock::now());
}
#endif

WindowLayout Window::layout(float width, float height) {
    const auto update = feed_.update();
    retrying_ = update.retrying;
    panel_.poll_command();
    const auto character_state = characters_.snapshot();
    const auto previous_selection = selected_;
    bool changed_projects = false;
    if (!visible_roster_ || update.snapshot != source_snapshot_ || character_state != character_state_ ||
        settings_.visibility.idle.due(now_ms())) {
        source_snapshot_ = update.snapshot;
        if (character_state != character_state_) visible_roster_.reset();
        character_state_ = character_state;
        changed_projects = rebuild();
    }
    const int count = selected_ ? static_cast<int>(islands_[*selected_].agents.size()) : 0;
    panel_.sync(characters_, *panel_state_);
    const auto place = make_window_layout(width, height, show_projects_, count);
    if (auto id = panel_.take_arrival(); !id.empty()) {
        const auto* c = find_character(*panel_state_, id);
        for (std::size_t i = 0; c && i < islands_.size(); ++i) {
            if (islands_[i].project->root != c->project) continue;
            select(i, place.map);
            const auto now = GetTime();
            scene_.arrive(std::move(id), now);
            active_until_ = now + 1.4;
            break;
        }
    }
    const float inset = panel_.docked(place.body, place.dock) ? width-place.dock.x : 0.f;
    const bool dock_changed = inset != right_inset_;
    right_inset_ = inset;
    scene_.right_inset(inset, std::max(1.f,height));
    if (!camera_moved_ && (dock_changed || changed_projects || place.map.width != last_map_.width ||
                           place.map.height != last_map_.height)) frame_scene(place.map);
    last_map_ = place.map;
    if (place.sidebar.width > 0) {
        scroll_sidebar(place.sidebar, {}, 0);
        if (changed_projects || previous_selection != selected_ ||
            place.sidebar.width != last_sidebar_.width || place.sidebar.height != last_sidebar_.height) {
            reveal_selected_project(place.sidebar);
        }
    }
    last_sidebar_ = place.sidebar;
    return place;
}

void Window::tick(FrameMode mode) {
    const bool live_resize = mode == FrameMode::live_resize;
    const float width = static_cast<float>(GetScreenWidth());
    const float height = static_cast<float>(GetScreenHeight());
    const float time = static_cast<float>(GetTime());
    const auto [focused, minimized] = desktop::state();
    const bool foreground = focused && !minimized;
    gateway_.poll(panel_);
    bool privacy_changed = false;
    if (time >= next_visibility_check_ || (foreground && !visibility_focused_)) {
        next_visibility_check_ = time + .25;
        privacy_changed = settings_.visibility.refresh();
        if (privacy_changed) {
            // Drop pointers, open panels and cached projections before this
            // frame can paint projects hidden from another window.
            panel_.cancel_pointer();
            panel_.close();
            gateway_.hide();
            collection_.close();
            if (settings_.active()) settings_.open();
            visible_roster_.reset();
            scene_.visibility_changed();
            character_selection_.reset();
            dragging_map_ = camera_moved_ = show_projects_ = false;
            focus_project_ = settings_.visibility.solo();
            agent_scroll_ = project_scroll_ = 0;
        }
    }
    visibility_focused_ = foreground;
    feed_.set_background(!focused || minimized);
    if (!focused || minimized) settings_.cover();

    if (minimized) {
        panel_.update_voice(false);
        panel_.cancel_pointer();
        dragging_map_ = false;
        if (!live_resize) {
            WaitTime(.16);
            PollInputEvents();
        }
        return;
    }

    if (wizard_.active() || sample_) {
        // No underlying roster, world input, or live project names in setup.
        panel_.update_voice(false);
        panel_.cancel_pointer();
        dragging_map_ = false;
        const int fps = focused ? 30 : 10;
        if (!live_resize && fps != target_fps_) SetTargetFPS(target_fps_ = fps);
        setup_frame(focused && !live_resize, live_resize, time);
        return;
    }

    const auto place = layout(width, height);
    if (privacy_changed) frame_scene(place.map);
    const auto mouse = GetMousePosition();
    const auto move = GetMouseDelta();
    const auto wheel = GetMouseWheelMove();
    const bool keyboard_input = panel_.visible() && GetKeyPressed() != 0;
    const bool input = std::abs(move.x) + std::abs(move.y) > .5f || wheel != 0 ||
                       IsMouseButtonPressed(MOUSE_BUTTON_LEFT) ||
                       IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsWindowResized() || keyboard_input ||
                       IsKeyPressed(KEY_HOME) || IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_ESCAPE) ||
                       IsKeyPressed(KEY_T);
    if (live_resize || (focused && input)) active_until_ = time + 1.4f;
    if (!live_resize) {
        const bool active = focused && (time < active_until_ || working_ > 0 || panel_.dictating());
        const int fps = active ? interacting_fps : resting_fps;
        if (fps != target_fps_) {
            target_fps_ = fps;
            SetTargetFPS(fps);
        }
        if (gateway_.visible()) {
            panel_.cancel_pointer();
            dragging_map_ = false;
        } else if (focused && !privacy_changed) {
            handle_input(place, mouse, move, wheel, time);
            if (wizard_.active()) {
                // Replace Settings immediately without forwarding its click.
                setup_frame(false, false, time);
                return;
            }
        } else {
            panel_.cancel_pointer();
            dragging_map_ = false;
        }
    }

    if (auto request = panel_.take_watch()) {
        team_watch_ = std::move(request);
        if (const auto* lead = find_character(*panel_state_,team_watch_->id)) {
            for (std::size_t i=0;i<islands_.size();++i) {
                if (islands_[i].project->root != lead->project) continue;
                right_inset_ = 0;
                scene_.right_inset(0,height);
                select(i,place.map);
                break;
            }
        }
    }

    // Poll after input so Enter on a final recognition frame can only stop, never send.
    panel_.update_voice(focused);
    render(place, mouse, time, focused, live_resize);
}

void Window::render(const WindowLayout& place, Vector2 mouse, float time, bool focused, bool live_resize) {
    const float width = place.map.width;
    const float height = place.map.height;
    const float pixel_scale = std::min(GetRenderWidth() / std::max(1.f, width),
                                       GetRenderHeight() / std::max(1.f, height));
    const auto* character = selected_agent();
    portraits_.begin_frame();
    BeginDrawing();
    ClearBackground(ui::well);
    const auto island = panel_.dragging() ? scene_.pick(mouse, place.map, islands_) : selected_;
    scene_.draw(place.map, islands_, island, character, type_.bold(), time, pixel_scale);
    if (islands_.empty()) draw_empty({0,0,place.map.width-right_inset_,place.map.height});
    if (!panel_.dragging()) {
        // A project or party click may have changed selection during this frame.
        const auto hud = make_window_layout(width, height, show_projects_,
            selected_ ? static_cast<int>(islands_[*selected_].agents.size()) : 0);
        const bool show_details = character && character->character_id.empty() && !panel_.visible() && !show_projects_;
        if (show_details)
            draw_character_details(hud.party, *character);
        const auto* watching = watched_lead();
        if (watching) draw_watch(hud.watch,mouse,*watching);
        if (focused && !settings_.active() && !collection_.active() && !show_projects_ && !dragging_map_ &&
            !(watching && CheckCollisionPointRec(mouse,hud.watch)))
            draw_nameplate(hud, mouse, show_details || watching, time);
        const bool covered = settings_.active() || collection_.active() ||
            (panel_.visible() && panel_.covers(hud.body,hud.dock,mouse));
        draw_hud(hud, covered ? Vector2{-1,-1} : mouse);
        if (show_projects_) draw_sidebar(hud, mouse);
    }
    panel_.draw(place.body, place.dock, mouse, *panel_state_, type_.regular(), type_.bold());
    if (settings_.active()) settings_.draw(place.body,mouse,type_,islands_,selected_);
    if (collection_.active()) {
        const auto& island=islands_[*selected_];
        collection_.draw(place.body,mouse,type_,island.companion,island.style,time);
    }
    if (gateway_.visible())
        gateway_.draw(place.body, type_, focused && !live_resize,
                      source_snapshot_.get(),settings_.visibility.restricted());
    else if (!panel_.visible() && !settings_.active() && !collection_.active() && !show_projects_)
        gateway_.badge(place.body, type_, mouse, settings_.visibility.restricted());
    if (live_resize) {
        // AppKit is already dispatching resize events. Present without polling again.
        rlDrawRenderBatchActive();
        SwapScreenBuffer();
    } else {
        EndDrawing();
    }
}

bool Window::rebuild() {
    auto with_characters = std::make_shared<Snapshot>(source_snapshot_ ? *source_snapshot_ : Snapshot{});
    add_characters_to_world(*with_characters, *character_state_);
    // Hook-only updates can reuse the filtered transcripts.
    if (!visible_roster_) visible_roster_ = settings_.visibility.roster(character_state_);
    const auto& character_state = visible_roster_;
    // Keep the roster and conversation in sync with the exact session
    // used for the island. Never change the saved model selection.
    std::shared_ptr<CharacterState> resolved;
    for (const auto& agent : with_characters->agents) {
        if (agent.character_id.empty() || agent.model.empty()) continue;
        const auto* c = find_character(*character_state,agent.character_id);
        if (!c || agent.model == (c->reported_model.empty() ? c->model : c->reported_model)) continue;
        if (!resolved) resolved = std::make_shared<CharacterState>(*character_state);
        resolved->characters[c-character_state->characters.data()].reported_model = agent.model;
    }
    panel_state_ = resolved ? resolved : character_state;
    panel_.solo_mode(settings_.visibility.solo());
    settings_.visibility.idle.update(*with_characters,settings_.visibility.idle_minutes(),now_ms());
    panel_.idle_characters(settings_.visibility.idle);
    if (team_watch_ && !find_character(*panel_state_,team_watch_->id)) team_watch_.reset();
    return refresh(with_characters);
}

bool Window::refresh(const std::shared_ptr<const Snapshot>& snapshot) {
    next_hover_pick_ = 0;
    hovered_agent_ = nullptr;
    const std::string previous = selected_ ? islands_[*selected_].project->root : "";
    const unsigned previous_level = selected_ && islands_[*selected_].companion.present
        ? islands_[*selected_].companion.level() : 0;
    const auto previous_count = islands_.size();
    islands_ = make_islands(*snapshot,settings_.visibility,settings_.hidden,settings_.labels);
    bool collection_saved=true;
    for (auto& island : islands_) {
        island.style=styles_.get(island.project->root);
        if (island.companion.present) {
            const auto pet = styles_.pet(island.project->root);
            island.companion.stage = pet.stage;
            island.companion.played = pet.played;
            island.companion.upgraded = pet.upgraded;
            const bool saved=styles_.restore_collection(island.project->root,island.companion);
            if (island.project->root==previous) collection_saved=saved;
        }
    }
    snapshot_ = snapshot;
    scene_.sync(islands_,panel_state_->exchanges,!panel_state_->content_version.empty(), GetTime(),
                bool(source_snapshot_));
    selected_.reset();
    working_ = 0;
    const auto newest = std::max_element(islands_.begin(), islands_.end(), [](const auto& a, const auto& b) {
        if ((a.working != 0) != (b.working != 0)) return a.working == 0;
        if (a.agents.empty()!=b.agents.empty()) return a.agents.empty();
        return a.project->last_seen_ms < b.project->last_seen_ms;
    });
    for (std::size_t i = 0; i < islands_.size(); ++i) {
        const auto& tile = islands_[i];
        working_ += tile.working;
        if (tile.project->root == previous) selected_ = i;
    }
    if (previous_level && selected_ && islands_[*selected_].companion.level()>previous_level) {
        level_up_project_=previous;
        level_up_until_=GetTime()+2.5;
    }
    if (!selected_ && newest != islands_.end()) {
        selected_ = static_cast<std::size_t>(newest - islands_.begin());
    }
    if (character_selection_ && !selected_agent()) character_selection_.reset();
    const bool start=!started_ && newest!=islands_.end() && !newest->agents.empty() && !camera_moved_;
    if (start) {
        started_=true;
        focus_project_=true;
        selected_=static_cast<std::size_t>(newest-islands_.begin());
    }
    if (collection_.active()) {
        if (!companion_visible()) collection_.close();
        else {
            const auto& tile=islands_[*selected_];
            collection_.sync(tile.project->root,tile.companion,collection_saved);
        }
    }
    return start || previous_count != islands_.size();
}

}  // namespace agent_world::viewer

namespace aw = agent_world;
namespace {
constexpr int window_width = 1200;
constexpr int window_height = 780;
}  // namespace

int main(int argc, char** raw) {
#ifndef _WIN32
    umask(0077);
#ifdef AGENT_WORLD_PORTABLE
    // If a provider exits while we are still writing, handle EPIPE in the
    // worker instead of letting a broken stdin pipe terminate the game.
    std::signal(SIGPIPE, SIG_IGN);
#endif
#endif
    try {
        const auto argv = aw::arguments(argc, raw);
        std::filesystem::path directory;
        if (argv.size() == 1) directory = aw::default_state_path();
        else if (argv.size() == 3 && argv[1] == "--state-dir") directory = aw::path_from_utf8(argv[2]);
        else throw std::runtime_error("Usage: Agent World [--state-dir PATH]");
        if (!directory.is_absolute()) throw std::runtime_error("State path must be absolute");

        SetTraceLogLevel(LOG_WARNING);
        // Keep polling focus while minimized so the mic cannot remain open
        // inside GLFW's wait-for-input loop. tick() sleeps and skips drawing.
        SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_WINDOW_ALWAYS_RUN);
        InitWindow(window_width, window_height, "Agent World");
        if (!IsWindowReady()) throw std::runtime_error("Could not open the window");
        SetWindowMinSize(aw::minimum_window_width, aw::minimum_window_height);
        SetExitKey(KEY_NULL);
        SetTargetFPS(aw::viewer::interacting_fps);
        {
            aw::viewer::Window window(directory, argv.size() == 1);
#ifdef AGENT_WORLD_SPARKLE
            auto updater = argv.size() == 1 ? aw::updates::start([&] { return window.ready_for_restart(); })
                                            : std::function<void()>{};
#endif
            aw::desktop::run([&](bool resizing) {
                window.tick(resizing ? aw::viewer::FrameMode::live_resize : aw::viewer::FrameMode::normal);
#ifdef AGENT_WORLD_SPARKLE
                if (updater && !resizing) updater();
#endif
            }, aw::viewer::interacting_fps);
        }
        CloseWindow();
    } catch (const std::exception& error) {
        if (IsWindowReady()) CloseWindow();
        std::cerr << "Agent World: " << error.what() << '\n';
        return 1;
    }
}
