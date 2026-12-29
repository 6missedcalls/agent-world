#include "references/plugin_skills.hpp"

#include <iostream>

using namespace agent_world;

int main(int argc, char** argv) {
    if (argc != 4 || std::string_view(argv[1]) != "--list") return 2;
    const std::string_view name = argv[2];
    if (name != "codex" && name != "claude") return 2;
    const auto provider = name == "codex" ? Provider::codex : Provider::claude;
    try {
        for (const auto& item : references::plugin_skills(argv[3],provider,[] { return false; })) {
            if ((item.detail != "Plugin skill" && item.detail.find("Plugin  ·  ") != 0) ||
                item.detail.find_first_of("\n\r\t") != item.detail.npos)
                return 3;
            std::cout << item.name << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
