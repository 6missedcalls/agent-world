#pragma once

#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace agent_world::provider {

// GUI launches often omit the directory containing both a CLI wrapper and
// its interpreter. Use the same ordered search for the CLI and its children.
// Empty and relative entries would resolve against the selected project.
struct ProviderPath {
    std::filesystem::path executable;
    std::string path;

    explicit ProviderPath(const char* name) {
        // The packaged relay is always supplied as an absolute path.
        if (name[0] == '/') executable = name;
        std::vector<std::string> directories;
        const auto add = [&](std::string dir) {
            if (dir.empty() || dir.front() != '/' || dir.find(':') != std::string::npos) return;
            if (std::find(directories.begin(), directories.end(), dir) == directories.end())
                directories.push_back(std::move(dir));
        };
        if (const char* search = std::getenv("PATH")) {
            std::istringstream dirs(search);
            std::string dir;
            while (std::getline(dirs, dir, ':')) add(dir);
        }
        if (const char* home = std::getenv("HOME"); home && home[0] == '/')
            add(std::string(home) + "/.local/bin");
#ifdef __APPLE__
        add("/opt/homebrew/bin");
#endif
        add("/usr/local/bin");
        add("/usr/bin");
        add("/bin");
        for (const auto& dir : directories) {
            if (!path.empty()) path += ':';
            path += dir;
            if (!executable.empty()) continue;
            const auto candidate = std::filesystem::path(dir) / name;
            std::error_code error;
            if (std::filesystem::is_regular_file(candidate, error) && access(candidate.c_str(), X_OK) == 0)
                executable = candidate;
        }
    }
};

}  // namespace agent_world::provider
