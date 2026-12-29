#pragma once

#include <filesystem>
#include <string>

namespace agent_world::portable_chat {

struct ProjectFile {
    std::filesystem::path path;
    unsigned line = 0;
    std::string read() const;
};

// Only regular files inside the assigned project qualify for a text preview.
// Call again at click time. Never pass a file link to the OS launch handler.
ProjectFile project_file(const std::string& project, std::string target);
void open_web_link(std::string url);

}  // namespace agent_world::portable_chat
