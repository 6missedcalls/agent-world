#pragma once

#include <functional>

namespace agent_world::updates {
// The normal frame loop owns the returned callback and the native menu.
std::function<void()> start(std::function<bool()> idle);
}  // namespace agent_world::updates
