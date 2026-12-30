#pragma once

#include "path_utf8.hpp"

#include <stdexcept>

namespace agent_world::setup {

inline std::string observer_path(const std::filesystem::path& path) {
    const auto value = path_utf8(path);
    if (!path.is_absolute() || value.find_first_of("\r\n") != value.npos) throw std::runtime_error("Path");
#ifdef _WIN32
    if (value.find_first_of("\"%!\x60$") != value.npos) throw std::runtime_error("Path");
    return "\"" + value + "\"";
#else
    std::string quoted = "'";
    for (char ch : value) quoted += ch == '\'' ? "'\"'\"'" : std::string(1,ch);
    return quoted + "'";
#endif
}

// A shared Hermes Gateway can report its own working directory for every
// session. Pin only profiles whose owner supplied a project explicitly.
inline std::string hermes_command(const std::filesystem::path& adapter,
                                  const std::filesystem::path& relay,
                                  const std::filesystem::path& state,
                                  const std::filesystem::path& project) {
#ifdef _WIN32
    const auto python = "python -I ";
#else
    const auto python = "python3 -I ";
#endif
    auto command = python + observer_path(adapter) + " " + observer_path(relay) + " " + observer_path(state);
    if (!project.empty()) command += " " + observer_path(project);
    return command;
}

}  // namespace agent_world::setup
