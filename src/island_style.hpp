#pragma once

#include "plot_motion.hpp"

#include <string_view>

namespace agent_world {

// All styles interpret the same provider events and share station footprints.
// The style controls how each action looks without owning any job or queue.
enum class IslandStyle { meadow, neon, cafe, tokyo };
inline constexpr IslandStyle island_styles[] = {
    IslandStyle::meadow, IslandStyle::neon, IslandStyle::cafe, IslandStyle::tokyo
};
constexpr const char* style_key(IslandStyle style) {
    switch (style) {
        case IslandStyle::neon: return "neon";
        case IslandStyle::cafe: return "cafe";
        case IslandStyle::tokyo: return "tokyo";
        default: return "meadow";
    }
}
constexpr IslandStyle parse_style(std::string_view token) {
    for (auto style : island_styles) if (token==style_key(style)) return style;
    return IslandStyle::meadow;
}
constexpr bool city_style(IslandStyle style) {
    return style==IslandStyle::neon || style==IslandStyle::tokyo;
}
struct SceneStyle {
    const char* name;
    void (*sky)(int width, int height, double time, Vector3 camera);
    void (*terrain)(Vector3 center, std::size_t index, bool selected, bool active, double time);
    void (*props)(const PlotMotion&, Vector3, const std::vector<const Agent*>&, double);
    MotionStyle animation;
};

const SceneStyle& scene_style(IslandStyle style);
const SceneStyle& neon_style();
const SceneStyle& cafe_style();
const SceneStyle& tokyo_style();
constexpr IslandStyle alternate(IslandStyle style) {
    for (std::size_t i=0; i+1<std::size(island_styles); ++i)
        if (style==island_styles[i]) return island_styles[i+1];
    return IslandStyle::meadow;
}

} // namespace agent_world
