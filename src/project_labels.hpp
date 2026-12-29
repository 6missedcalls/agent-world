#pragma once

#include "world.hpp"

#include <map>
#include <string>
#include <vector>

namespace agent_world {

// One set of screen-safe names for the map, settings and conversations.
// A project root remains the identity for every action.
class ProjectLabels {
public:
    void rebuild(const std::vector<Project>& projects);
    const std::string& get(const std::string& root) const { return names_.at(root); }

private:
    std::map<std::string, std::string> names_;
};

}  // namespace agent_world
