#pragma once

#include "plot_motion.hpp"

namespace agent_world {

// All styles interpret the same provider events and share station footprints.
// The style controls how each action looks without owning any job or queue.
enum class IslandStyle { meadow, neon };
struct SceneStyle {
    const char* name;
    void (*sky)(int width, int height, double time, Vector3 camera);
    void (*terrain)(Vector3 center, std::size_t index, bool selected, bool active, double time);
    void (*props)(const PlotMotion&, Vector3, const std::vector<const Agent*>&, double);
    MotionStyle animation;
};

const SceneStyle& scene_style(IslandStyle style);
const SceneStyle& neon_style();
constexpr IslandStyle alternate(IslandStyle style) {
    return style==IslandStyle::meadow ? IslandStyle::neon : IslandStyle::meadow;
}

} // namespace agent_world
