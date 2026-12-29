#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace agent_world {
#ifdef _WIN32
// Parse the Unicode command line, independent of the active ANSI code page.
std::vector<std::string> arguments(int argc, char** argv);
#else
inline std::vector<std::string> arguments(int argc, char** argv) {
    return {argv, argv + argc};
}
#endif
}  // namespace agent_world
