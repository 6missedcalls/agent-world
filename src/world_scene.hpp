#pragma once

#include "pets/companion.hpp"
#include "project_labels.hpp"
#include <unordered_map>
#include "raylib.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace agent_world {

struct Island {
    const Project* project;
    std::string label;
    Vector3 center;
    std::vector<const Agent*> agents;
    std::size_t working = 0;
    std::vector<const Agent*> stopped{};
    IslandStyle style = IslandStyle::meadow;
    Companion companion{};
    bool adult_mode = false;
};

class IslandVisibility;
std::vector<Island> make_islands(const Snapshot& snapshot, const IslandVisibility& visibility,
                                 std::vector<const Project*>& hidden, ProjectLabels& labels);
Color provider_color(Provider provider);
const char* provider_label(Provider provider);

class WorldScene {
public:
    WorldScene() = default;
    ~WorldScene();
    WorldScene(const WorldScene&) = delete;
    WorldScene& operator=(const WorldScene&) = delete;

    void sync(const std::vector<Island>& islands, const std::vector<Exchange>& exchanges,
              bool connected, double time, bool roster_ready = true);
    // Restoring an island must not replay old assignments as new reports.
    void visibility_changed() { connected_ = false; last_exchange_.clear(); roster_ready_ = false; }
    void fit(const std::vector<Island>& islands, Rectangle viewport, Rectangle card = {});
    void focus(Vector3 position, Rectangle viewport, IslandStyle style = IslandStyle::meadow);
    Camera3D camera() const;
    void zoom(float scroll);
    void right_inset(float width, float height) { center_shift_ = width / (2 * height); }
    void pan(Vector2 from, Vector2 to, Rectangle viewport);
    void arrive(std::string character, double time);
    std::optional<std::size_t> pick(Vector2 mouse, Rectangle viewport,
                                    const std::vector<Island>& islands) const;
    bool on_companion(Vector2 mouse, Rectangle viewport, const Island& island, double time) const;
    const Agent* pick_agent(Vector2 mouse, Rectangle viewport,
                            const std::vector<Island>& islands, double time, Routine* routine = nullptr) const;
    void draw(Rectangle viewport, const std::vector<Island>& islands,
              std::optional<std::size_t> selected, const Agent* selected_agent,
              Font font, double time, float pixel_scale);

private:
    Ray ray_at(Vector2 point, Rectangle viewport) const;
    void resize(Rectangle viewport, float pixel_scale);

    std::unordered_map<std::string,PlotMotion> plots_;
    std::unordered_map<std::string, double> child_arrivals_;
    bool roster_ready_ = false;
    std::string last_exchange_;
    bool connected_ = false;
    RenderTexture2D texture_{};
    Vector3 target_{};
    Vector3 destination_{};
    double last_draw_ = -1;
    float zoom_ = 12.0f;
    float center_shift_ = 0;
    std::string arriving_;
    double arrival_time_ = 0;
};

}  // namespace agent_world
