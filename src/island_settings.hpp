#pragma once

#include "island_visibility.hpp"
#include "world_scene.hpp"

namespace agent_world {

class Typography;

// Private names are reachable only from an explicit reveal, never by
// opening Settings, returning from Solo, or using the project switcher.
class IslandSettings {
public:
    explicit IslandSettings(const std::filesystem::path& dir) : visibility(dir) {}
    IslandVisibility visibility;
    ProjectLabels labels;
    std::vector<const Project*> hidden;
    bool active() const { return active_; }
    bool take_connections() {
        const bool pending = connections_;
        connections_ = false;
        return pending;
    }
    void open();
    void cover() {
        if (page_==Page::revealed) page_=Page::masked;
        else if (page_!=Page::masked && page_!=Page::idle) page_=Page::map;
    }
    bool input(Rectangle body, Vector2 mouse, float wheel, const std::vector<Island>& islands);
    void draw(Rectangle body, Vector2 mouse, const Typography& type, const std::vector<Island>& islands,
              std::optional<std::size_t> selected) const;
    void gear(Rectangle button, Vector2 mouse) const;

private:
    enum class Page { map, masked, revealed, confirm_exit, confirm_reset, idle };
    bool show_idle_control() const { return !visibility.locked() && page_!=Page::confirm_exit; }
    bool show_adult_control() const { return show_idle_control() && page_!=Page::idle; }
    Page page_ = Page::map;
    bool active_ = false;
    bool connections_ = false;
    bool failed_ = false;
    float scroll_ = 0;
    double changed_at_ = -1;
};

} // namespace agent_world
