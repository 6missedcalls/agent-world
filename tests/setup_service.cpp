#include "setup/service.hpp"
#include "setup/observer_commands.hpp"
#include "setup/profiles.hpp"
#include "setup/runtime.hpp"
#include "setup/sample.hpp"
#include "arguments.hpp"
#include "path_utf8.hpp"
#include "provider_path.hpp"

#include <fstream>
#include <iostream>
#include <stdexcept>

namespace aw = agent_world;
namespace setup = aw::setup;
namespace fs = std::filesystem;

#include <cstdlib>
#include <string>

namespace {

std::string option(const char* key, const char* fallback) {
    const auto value = std::getenv(key);
    return value ? value : fallback;
}

void check(bool result) {
    if (!result) throw std::runtime_error("Unexpected sample island state.");
}

void sample() {
    setup::Sample scene(100.);
    const auto& map = scene.islands();
    check(map.size() == 1 && map.front().agents.size() == 3 && map.front().agents.front()->orchestrator);
    check(!scene.advance(104.) && map.front().working == 1 && scene.exchanges().empty());
    check(scene.advance(105.) && map.front().working == 2 && scene.exchanges().size() == 1);
    const auto handoff = scene.exchanges().front();
    check(scene.advance(110.) && map.front().working == 3 && scene.exchanges().empty());
    check(scene.advance(115.) && map.front().working == 2 && scene.exchanges().size() == 1);
    check(std::string(scene.caption()).find("reports") != std::string::npos);
    const auto& report = scene.exchanges().front();
    check(!handoff.report && report.report && report.from == handoff.to && report.to == handoff.from &&
          report.id != handoff.id);
    check(scene.advance(120.) && map.front().working == 1 && scene.exchanges().empty());
}

int run(const std::vector<std::string>& args) {
    const auto tool = aw::path_from_utf8(args.at(0)).stem();
    const auto& action = args.at(1);
    // Reuse this binary as a pair of inert, native CLI fixtures. No scripts,
    // shell shims, live accounts or real provider settings are involved.
    if (tool == "codex" || tool == "claude") {
        if (action == "--version") {
            if (tool=="codex" && !option("AW_PROFILE_MATCH","").empty() &&
                option("CODEX_HOME","")!=option("AW_PROFILE_MATCH","")) return 1;
            if (tool=="claude" && !option("AW_CLAUDE_PROFILE","").empty() &&
                option("CLAUDE_CONFIG_DIR","")!=option("AW_CLAUDE_PROFILE","")) return 1;
            const auto version = tool == "codex" ? option("AW_CODEX", "codex-cli 0.169.0") :
                                                   option("AW_CLAUDE", "2.1.326 (Claude Code)");
            if (version == "missing") return 1;
            std::cout << version << '\n';
            return 0;
        }
        if (tool == "codex" && action == "features" && args.at(2) == "list") {
            std::cout << option("AW_FEATURES", "other stable false\nhooks  stable  true") << '\n';
            return 0;
        }
        return 2;
    }
    if (action == "hook") {
        // Simulate a legacy candidate ignoring --state-dir. Its fallback
        // must be inside the disposable workspace, never in the live home.
        const auto fallback = aw::default_state_path();
        fs::create_directories(fallback);
        std::ofstream(fallback / "legacy-probe") << "wrong world";
        std::string input;
        std::getline(std::cin, input);
        if (args.at(2) == "codex" && input.find("Stop") != std::string::npos) std::cout << "{}\n";
        return 0;
    }
    if (action == "sample") { sample(); return 0; }
    if (action == "home") {
        const auto home = aw::home_directory();
        if (!home.is_absolute() || home == fs::current_path())
            throw std::runtime_error("Native home resolution failed or used the working directory.");
        const auto state = aw::default_state_path();
        if (!state.is_absolute() || state.parent_path() == fs::current_path())
            throw std::runtime_error("Native state resolution failed or used the working directory.");
        return 0;
    }
    if (action == "discover") {
        const aw::provider::ProviderPath found("aw-location-fixture");
        check(found.executable == aw::path_from_utf8(args.at(2)));
        return 0;
    }
#ifdef _WIN32
    if (action == "npm") {
        const aw::provider::ProviderPath found(args.at(2).c_str());
        check(found.executable == aw::path_from_utf8(args.at(3)));
        check(found.script == aw::path_from_utf8(args.at(4)));
        return 0;
    }
#endif
    const auto state = aw::default_state_path();
    if (action == "hermes-command") {
        std::cout << setup::hermes_command(aw::path_from_utf8(args.at(2)), setup::bundled_relay(),
                                          state, aw::path_from_utf8(args.at(3)));
        return 0;
    }
    if (action == "targets") {
        aw::World world(state);
        world.drain();
        const auto snapshot = world.viewer_snapshot();
        for (const auto& target : snapshot.hook_targets) {
            using Scope = aw::ProjectScope;
            switch (target.scope) {
                case Scope::unknown: std::cout << "unknown "; break;
                case Scope::home: std::cout << "home "; break;
                case Scope::filesystem: std::cout << "root "; break;
                case Scope::workspace: std::cout << "workspace "; break;
                case Scope::eligible: std::cout << "eligible "; break;
                default: throw std::runtime_error("Unexpected project scope.");
            }
        }
        return 0;
    }
    if (action == "conflict") {
        // A second editor changes a settings file while the candidate runs.
        const auto file = state / "concurrent.json";
        std::ofstream(file) << "{}";
        auto plan = setup::prepare_profile(file, aw::Provider::codex, "fixture", setup::ProfileAction::connect);
        bool reached_commit = false;
        try {
            setup::deploy_relay(state, setup::bundled_relay(), [&] {
                reached_commit = true;
                std::ofstream(file) << R"({"keep":true})";
                try { plan.commit(); }
                catch (const std::exception&) { return false; }
                return true;
            });
        } catch (const std::exception&) {
            if (reached_commit) return 0;
            throw;
        }
        throw std::runtime_error("Profile conflict did not block an upgrade.");
    }
    if (action == "receipts") {
        aw::World world(state);
        const auto snapshot = world.viewer_snapshot();
        std::cout << snapshot.hook_activity_ms[0] << ' ' << snapshot.hook_activity_ms[1] << '\n';
        return 0;
    }
    const auto which = args.at(2);
    setup::Locations locations{};
    auto& location = locations[which=="claude" ? 1 : 0];
    if (args.size()>3) location.executable=aw::path_from_utf8(args.at(3));
    if (args.size()>4) location.profile=aw::path_from_utf8(args.at(4));
    const auto report = setup::configure(action == "custom" ? state / "other" : state,
        action == "inspect" ? setup::Action::inspect :
        action == "disconnect" ? setup::Action::disconnect : setup::Action::connect,
        {which != "claude", which != "codex"}, locations);
    for (const auto& t : report)
        std::cout << aw::name(t.provider) << ' ' << t.available << t.installed << t.partial << t.failed
                  << (t.update_available ? " update " : " current ") << t.version << ' ' << t.message << '\n';
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(aw::arguments(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
