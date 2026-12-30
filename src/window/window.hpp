#pragma once

#include "character_panel.hpp"
#include "island_settings.hpp"
#include "pets/pet_collection.hpp"
#include "setup/sample.hpp"
#include "setup/wizard.hpp"
#include "typography.hpp"
#include "window/feed.hpp"
#include "window/gateway_panel.hpp"
#include "window_layout.hpp"
#include "world_scene.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace agent_world::viewer {

inline constexpr int interacting_fps = 60;
inline constexpr int resting_fps = 30;

struct AgentSelection {
    Provider provider;
    std::string session;
    std::string child;

    bool matches(const Agent& agent) const {
        return provider == agent.provider && session == agent.session_id && child == agent.agent_id;
    }
};

enum class FrameMode { normal, live_resize };

class Window {
public:
    Window(const std::filesystem::path& dir, bool welcome)
        : characters_(dir), settings_(dir), gateway_(dir,portraits_), feed_(dir), styles_(dir), wizard_(dir, welcome) {}
    void tick(FrameMode mode = FrameMode::normal);
#ifdef AGENT_WORLD_SPARKLE
    bool ready_for_restart() const;
#endif

private:
    WindowLayout layout(float width, float height);
    void handle_input(const WindowLayout& place, Vector2 mouse, Vector2 move, float wheel, float time);
    void render(const WindowLayout& place, Vector2 mouse, float time, bool focused, bool live_resize);
    void setup_frame(bool interactive, bool live_resize, float time);
    void draw_sample(bool interactive, float time);
    bool rebuild();
    bool refresh(const std::shared_ptr<const Snapshot>& snapshot);

    Rectangle project_list(Rectangle sidebar) const;
    Rectangle agent_list(Rectangle sidebar) const;
    Rectangle project_row(Rectangle area, std::size_t i) const;
    static float scroll(float current, float wheel, float full, float height);
    void scroll_sidebar(Rectangle side, Vector2 mouse, float wheel);
    void reveal_selected_project(Rectangle side);
    void frame_scene(Rectangle map);
    void select(std::size_t index, Rectangle map);
    const Agent* selected_agent() const;
    void select_agent(const Agent& agent, Rectangle sidebar, bool dictate = false);
    std::optional<std::size_t> project_at(Rectangle sidebar, Vector2 mouse) const;
    void update_character_drop(const WindowLayout& place, Vector2 mouse, float wheel);
    const Character* watched_lead() const;
    bool companion_visible() const;
    void play_companion(double time);
    void interact(const WindowLayout& place, Vector2 mouse, Vector2 move, float wheel, double time);
    void interact_map(const WindowLayout& place, Vector2 mouse, Vector2 move, float wheel, double time);

    void draw_watch(Rectangle r, Vector2 mouse, const Character& lead) const;
    void draw_nameplate(const WindowLayout& layout, Vector2 mouse, bool show_details, double time);
    void draw_hud(const WindowLayout& layout, Vector2 mouse) const;
    void draw_empty(Rectangle map) const;
    void draw_character_details(Rectangle party, const Agent& agent) const;
    void draw_sidebar(const WindowLayout& place, Vector2 mouse) const;

    CharacterClient characters_;
    AvatarPortraits portraits_;
    IslandSettings settings_;
    GatewayPanel gateway_;
    CharacterPanel panel_{portraits_,settings_.labels,gateway_};
    WorldFeed feed_;
    Typography type_;
    WorldScene scene_;
    IslandPreferences styles_;
    setup::Wizard wizard_;
    std::unique_ptr<setup::Sample> sample_;
    PetCollection collection_;
    double pet_save_error_until_ = 0;
    double level_up_until_ = 0;
    std::string level_up_project_;
    std::optional<TeamWatch> team_watch_;
    std::shared_ptr<const Snapshot> snapshot_;
    std::shared_ptr<const Snapshot> source_snapshot_;
    std::shared_ptr<const CharacterState> character_state_, visible_roster_, panel_state_;
    std::vector<Island> islands_;
    const Agent* hovered_agent_ = nullptr;
    Routine hovered_routine_ = Routine::relax;
    Vector2 hover_point_{};
    double next_hover_pick_ = 0;
    double next_visibility_check_ = 0;
    bool visibility_focused_ = false;
    std::optional<std::size_t> selected_;
    std::optional<AgentSelection> character_selection_;
    std::size_t working_ = 0;
    Rectangle last_map_{};
    Rectangle last_sidebar_{};
    Vector2 mouse_down_{};
    float right_inset_ = 0;
    float project_scroll_ = 0;
    float agent_scroll_ = 0;
    float active_until_ = 0;
    int target_fps_ = interacting_fps;
    bool retrying_ = false;
    bool started_ = false;
    bool camera_moved_ = false;
    bool focus_project_ = false;
    bool show_projects_ = false;
    bool dragging_map_ = false;
    bool moved_drag_ = false;
};

}  // namespace agent_world::viewer
