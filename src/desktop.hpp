#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace agent_world::desktop {

struct WindowState { bool focused, minimized; };
WindowState state();
void run(const std::function<void(bool resizing)>& tick, int fps);
std::filesystem::path regular_font();
std::filesystem::path title_font();

#ifndef AGENT_WORLD_PORTABLE
std::filesystem::path choose_project(bool mapping = false);
void open_thread(const std::string& chat);
#endif

}  // namespace agent_world::desktop
