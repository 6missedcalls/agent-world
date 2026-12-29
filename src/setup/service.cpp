#include "setup/service.hpp"

#include "setup/profiles.hpp"
#include "setup/runtime.hpp"
#include "state_lock.hpp"

#include <charconv>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace agent_world::setup {
namespace {
namespace fs = std::filesystem;

fs::path settings_file(Provider which) {
    const bool codex = which == Provider::codex;
#ifdef _WIN32
    const auto custom = _wgetenv(codex ? L"CODEX_HOME" : L"CLAUDE_CONFIG_DIR");
#else
    const auto custom = std::getenv(codex ? "CODEX_HOME" : "CLAUDE_CONFIG_DIR");
#endif
    const auto root = custom && *custom ? fs::path(custom) :
                      home_directory() / (codex ? ".codex" : ".claude");
    if (!root.is_absolute()) throw std::runtime_error("Invalid provider home.");
    return root / (codex ? "hooks.json" : "settings.json");
}

// Keep the same release floors and stable-channel requirement as script/hooks.
// Display only the parsed numeric triple, never raw stdout or stderr.
bool supported_version(Tool& tool, std::string_view raw) {
    using Version = std::array<unsigned, 3>;
    const auto first = raw.find_first_of("0123456789");
    if (first == raw.npos) return false;
    raw.remove_prefix(first);
    auto position = raw.data();
    const auto end = position + raw.size();
    Version version{};
    for (unsigned i = 0; i < version.size(); ++i) {
        if (i && (position == end || *position++ != '.')) return false;
        const auto part = std::from_chars(position, end, version[i]);
        if (part.ec != std::errc{}) return false;
        position = part.ptr;
    }
    tool.version.assign(raw.data(), static_cast<std::size_t>(position - raw.data()));
    if (position != end && std::string_view(" \r\n\t+").find(*position) == raw.npos) return false;
    return version >= (tool.provider == Provider::codex ? Version{0,169,0} : Version{2,1,326});
}

bool enabled_hooks(const std::string& features) {
    std::istringstream lines(features);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream row(line);
        std::string key, stage, enabled, extra;
        if ((row >> key >> stage >> enabled) && key == "hooks")
            return enabled == "true" && !(row >> extra);
    }
    return false;
}

void inspect_tool(Tool& tool) {
    // Never run discovery in the currently selected project.
    const auto dir = home_directory();
    if (dir.empty()) { tool.message = "Check the account home folder."; return; }
    const auto program = name(tool.provider);
    try {
        if (!supported_version(tool, probe(program, dir, {"--version"}))) {
            tool.message = tool.provider == Provider::codex ? "Needs stable Codex 0.169.0 or newer."
                                                         : "Needs stable Claude Code 2.1.326 or newer.";
            return;
        }
        if (tool.provider == Provider::codex && !enabled_hooks(probe(program, dir, {"features", "list"}))) {
            tool.message = "Hooks are off in Codex.";
            return;
        }
        tool.available = true;
    } catch (const std::exception&) {
        tool.message = tool.version.empty() ? "Not found or could not start." : "Could not check hook support.";
    }
}

void registration(Tool& tool, const ProfileStatus& status, bool present, bool current) {
    tool.installed = status.installed && present;
    tool.partial = status.partial || (status.installed && !present);
    tool.update_available = tool.installed && !current;
    if (status.blocked) {
        tool.available = false;
        tool.message = "Hooks are off in Claude Code.";
    } else if (tool.available) {
        tool.message = tool.partial ? "Repair the connection." : "";
    }
}

void fail(Tool& tool, const std::string& message) {
    tool.failed = true;
    tool.message = message;
}

ProfilePlan plan_for(const fs::path& state, Provider provider, ProfileAction operation) {
    return prepare_profile(settings_file(provider), provider, hook_command(state, provider), operation);
}

// Never hold the installer lock during discovery. The candidate runs between
// preparation and commit, so every writer must recheck its original profile.
void apply_changes(const fs::path& state, Action action, const Selection& selected, Report& result) {
    StateLock lock(state, "installer.lock");
    if (!lock.acquire()) {
        for (std::size_t i = 0; i < result.size(); ++i)
            if (selected[i]) fail(result[i], "Another setup is running. Try again shortly.");
        return;
    }
    const auto op = action == Action::connect ? ProfileAction::connect : ProfileAction::disconnect;
    std::array<ProfilePlan, 2> plans;
    bool ready = false;
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto& tool = result[i];
        if (!selected[i] || tool.failed) continue;
        try {
            plans[i] = plan_for(state, tool.provider, op);
            if (action == Action::connect && plans[i].status.blocked)
                fail(tool, "Hooks are off in Claude Code.");
            else ready = true;
        } catch (const std::exception&) {
            fail(tool, "Check the settings file and permissions.");
        }
    }
    if (!ready) return;
    const auto commit = [&] {
        bool success = true;
        for (std::size_t i = 0; i < result.size(); ++i) {
            if (!selected[i] || result[i].failed) continue;
            try {
                plans[i].commit();
            } catch (const std::exception&) {
                fail(result[i], "Settings changed or could not be saved. Retry.");
                success = false;
            }
        }
        return success;
    };
    if (action == Action::connect) deploy_relay(state, bundled_relay(), commit);
    else commit();
}

bool current_relay(const fs::path& state) {
    try {
        return relay_matches(state, bundled_relay());
    } catch (const std::exception&) {
        // A broken bundle must not prevent recognition or disconnection.
        return false;
    }
}
}  // namespace

Report configure(const fs::path& state, Action action, Selection selected) {
    Report result{};
    result[1].provider = Provider::claude;
    if (state != default_state_path()) {
        for (auto& tool : result) fail(tool, "Open the default world to change connections.");
        return result;
    }

    // Removal uses only the exact stored command. Even a missing or stalled
    // provider must not delay the change. Refresh its UI status afterwards.
    bool change = false;
    for (std::size_t i = 0; i < result.size(); ++i) {
        if (action == Action::inspect || !selected[i]) continue;
        auto& tool = result[i];
        if (action == Action::connect) {
            inspect_tool(tool);
            if (!tool.available) tool.failed = true;
        }
        change |= !tool.failed;
    }
    if (change) {
        try {
            apply_changes(state, action, selected, result);
        } catch (const std::exception&) {
            for (std::size_t i = 0; i < result.size(); ++i)
                if (selected[i] && !result[i].failed)
                    fail(result[i], "Check the app and local storage, then retry.");
        }
    }

    // Always report both actual profiles. Either can survive a partial failure.
    const bool present = installed_relay(state);
    const bool current = present && current_relay(state);
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto& tool = result[i];
        const auto failure = tool.message;
        if (action != Action::connect || !selected[i]) inspect_tool(tool);
        try {
            const auto profile = plan_for(state, tool.provider, ProfileAction::inspect);
            registration(tool, profile.status, present, current);
            if (tool.failed) tool.message = failure;
        } catch (const std::exception&) {
            tool.available = false;
            fail(tool, "Check the settings file and permissions.");
        }
    }
    return result;
}

}  // namespace agent_world::setup
