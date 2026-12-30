#pragma once

#include "world.hpp"

#include <functional>

namespace agent_world::setup {

// Private per-provider preference. Never save a path to an executable.
std::filesystem::path remembered_profile(const std::filesystem::path& state, Provider which);
void remember_profile(const std::filesystem::path& state, Provider which,
                      const std::filesystem::path& directory);

enum class ProfileAction { inspect, connect, disconnect };

struct ProfileStatus {
    bool installed = false;
    bool partial = false;
    bool blocked = false;
    bool changed = false;
};

// Prepare before probing/upgrading the shared relay. Commit rechecks the
// exact file snapshot so a concurrent edit remains untouched.
struct ProfilePlan {
    ProfileStatus status;
    std::function<void()> commit = [] {};
};

ProfilePlan prepare_profile(const std::filesystem::path& file, Provider provider,
                            const std::string& command, ProfileAction action);

// Pass the exact, stable command used by the relay. The caller serializes
// changes with relay upgrades. Inspection never creates a file or directory.
ProfileStatus profile(const std::filesystem::path& file, Provider provider,
                      const std::string& command, ProfileAction action);

}  // namespace agent_world::setup
