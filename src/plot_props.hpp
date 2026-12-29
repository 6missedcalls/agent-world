#pragma once

#include "plot_motion.hpp"

namespace agent_world {

void draw_plot_props(const PlotMotion& motion, Vector3 center, const std::vector<const Agent*>& agents, double time);

}
