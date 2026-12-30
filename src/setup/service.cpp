#include "setup/service.hpp"

#include "setup/profiles.hpp"
#include "setup/runtime.hpp"
#include "state_lock.hpp"
#include "provider_path.hpp"
#include "utf8.hpp"

#include <charconv>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace agent_world::setup {
namespace {
namespace fs = std::filesystem;

bool valid_path(const fs::path& path) {
    const auto text = path_utf8(path);
    if (!path.is_absolute() || path == path.root_path() || !valid_utf8(text) ||
        text.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
#ifdef _WIN32
    // Do not probe network shares, device paths or alternate streams.
    if (path.root_name().native().size()!=2 || text.find(':',2)!=std::string::npos) return false;
#endif
    for (const auto& part : path) if (part=="..") return false;
    return true;
}

void resolve_settings(const fs::path& state, Tool& tool, const Location& location) {
    const bool codex = tool.provider == Provider::codex;
    const auto filename = codex ? "hooks.json" : "settings.json";
    const auto standard = home_directory() / (codex ? ".codex" : ".claude");
#ifdef _WIN32
    const auto custom = _wgetenv(codex ? L"CODEX_HOME" : L"CLAUDE_CONFIG_DIR");
#else
    const auto custom = std::getenv(codex ? "CODEX_HOME" : "CLAUDE_CONFIG_DIR");
#endif
    fs::path saved;
    try {
        saved = remembered_profile(state,tool.provider);
    } catch (const std::exception&) {
        if (location.profile.empty() && !(custom && *custom)) throw;
    }
    const auto preferred = custom && *custom ? fs::path(custom) : saved.empty() ? standard : saved;
    auto dir = preferred;
    if (!location.profile.empty()) {
        dir = location.profile;
        if (dir.filename()==filename) dir = dir.parent_path();
        if (!valid_path(dir) || (dir!=preferred && dir!=standard && !fs::is_directory(dir)))
            throw std::runtime_error("Invalid profile.");
    }
    if (!valid_path(dir)) throw std::runtime_error("Invalid provider home.");
    tool.settings = dir / filename;
    const auto other = preferred!=dir ? preferred : !saved.empty() && saved!=dir ? saved : standard;
    if (valid_path(other) && dir!=other && (fs::exists(other / filename) ||
            (codex && fs::exists(other / "config.toml")))) {
        tool.alternative = other;
        tool.choose_profile = location.profile.empty() && dir != saved;
    }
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

void inspect_tool(Tool& tool, const Location& location) {
    const auto dir = home_directory();
    if (dir.empty()) { tool.message = "Check the account home folder."; return; }
    const auto program = name(tool.provider);
    try {
        if (!location.executable.empty()) {
            std::string expected = program;
#ifdef _WIN32
            expected += ".exe";
#endif
            if (!valid_path(location.executable) || location.executable.filename()!=expected ||
                !fs::is_regular_file(location.executable)) {
                tool.message = "Choose the trusted " + expected + " executable.";
                return;
            }
            tool.executable = location.executable;
        } else {
            const provider::ProviderPath found(program);
            tool.executable = found.script.empty() ? found.executable : found.script;
            if (tool.executable.empty()) {
                tool.message = "Tool not found. Choose Paths, then Executable to locate it.";
                return;
            }
        }
        const auto check = [&](const std::vector<std::string>& arguments) {
            const auto key = tool.provider == Provider::codex ? "CODEX_HOME" : "CLAUDE_CONFIG_DIR";
            return probe(location.executable.empty() ? program : path_utf8(tool.executable), dir, arguments, {},
                         {key,path_utf8(tool.settings.parent_path())});
        };
        if (!supported_version(tool, check({"--version"}))) {
            tool.message = tool.provider == Provider::codex ? "Needs stable Codex 0.169.0 or newer."
                                                         : "Needs stable Claude Code 2.1.326 or newer.";
            return;
        }
        if (tool.provider == Provider::codex && !enabled_hooks(check({"features", "list"}))) {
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

ProfilePlan plan_for(const fs::path& state, const Tool& tool, ProfileAction operation) {
    return prepare_profile(tool.settings, tool.provider, hook_command(state, tool.provider), operation);
}

// Never hold the installer lock during discovery. The candidate runs between
// preparation and commit, so every writer must recheck its original profile.
void apply_changes(const fs::path& state, Action action, const Selection& selected, Report& result,
                   const Locations& locations) {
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
            plans[i] = plan_for(state, tool, op);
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
                if (action==Action::connect) result[i].connected_ms = now_ms();
            } catch (const std::exception&) {
                fail(result[i], "Settings changed or could not be saved. Retry.");
                success = false;
            }
        }
        return success;
    };
    if (action == Action::connect) deploy_relay(state, bundled_relay(), commit);
    else commit();

    // A local preference is separate from the installed hooks. A write error
    // here must not interrupt replacement of the verified relay.
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto& tool = result[i];
        if (!selected[i] || tool.failed) continue;
        try {
            const auto dir = tool.settings.parent_path();
            if (action==Action::connect && !locations[i].profile.empty())
                remember_profile(state,tool.provider,dir);
            if (action==Action::disconnect && remembered_profile(state,tool.provider)==dir)
                remember_profile(state,tool.provider,{});
        } catch (const std::exception&) {
            fail(tool, "Hooks changed. Select the profile again next time.");
        }
    }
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

Report configure(const fs::path& state, Action action, Selection selected, Locations locations) {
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
        auto& tool = result[i];
        tool.relay = relay_path(state);
        try {
            resolve_settings(state, tool, locations[i]);
        } catch (const std::exception&) {
            fail(tool,"Choose a valid settings folder.");
            continue;
        }
        if (action == Action::inspect || !selected[i]) continue;
        if (action == Action::connect) {
            inspect_tool(tool,locations[i]);
            if (!tool.available) tool.failed = true;
        }
        if (tool.choose_profile) fail(tool,"Choose which settings folder to use.");
        change |= !tool.failed;
    }
    if (change) {
        try {
            apply_changes(state, action, selected, result, locations);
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
        if (tool.settings.empty()) continue;
        const auto failure = tool.message;
        if (action != Action::connect || !selected[i]) inspect_tool(tool,locations[i]);
        try {
            const auto profile = plan_for(state, tool, ProfileAction::inspect);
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
