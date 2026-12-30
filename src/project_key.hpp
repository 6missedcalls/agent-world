#pragma once

#include <cstdint>
#include <string>

namespace agent_world {

// Use the same stable key for each full project root across all local preferences.
inline std::uint64_t island_key(const std::string& root) {
    std::uint64_t id=14695981039346656037ull;
    for (unsigned char byte : root) id=(id^byte)*1099511628211ull;
    return id;
}

}  // namespace agent_world
