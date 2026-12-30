#include "hook_json.hpp"
#include "path_utf8.hpp"
#include "arguments.hpp"
#include "providers/claude_hooks.hpp"
#include "providers/codex_hooks.hpp"
#include "providers/observer_hooks.hpp"

#ifndef _WIN32
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <process.h>
#include <windows.h>
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace aw = agent_world;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t max_input = 1024 * 1024;

std::string read_input() {
    using namespace std::chrono;
#ifdef _WIN32
    // The parent may still be scheduling pipe writers when several hooks
    // start at once. Fast reads leave more time for admission to the writer.
    const auto deadline = steady_clock::now() + milliseconds(450);
    const auto handle = GetStdHandle(STD_INPUT_HANDLE);
    const auto type = GetFileType(handle);
    if (type != FILE_TYPE_PIPE && type != FILE_TYPE_DISK) return {};
#else
    const auto deadline = steady_clock::now() + milliseconds(150);
#endif
    std::string input;
    char buffer[8192];
    while (input.size() <= max_input) {
        const auto remaining = ceil<milliseconds>(deadline - steady_clock::now()).count();
#ifdef _WIN32
        DWORD count = sizeof(buffer), bytes = 0;
        if (type == FILE_TYPE_PIPE) {
            if (!PeekNamedPipe(handle, nullptr, 0, nullptr, &count, nullptr))
                return GetLastError() == ERROR_BROKEN_PIPE ? input : std::string{};
            if (!count) {
                // The parent can hold the pipe open after writing the entire
                // object. Only offer drained bytes to the full JSON parser.
                if (remaining <= 0) return input;
                std::this_thread::sleep_for(milliseconds(1));
                continue;
            }
            if (count > sizeof(buffer)) count = sizeof(buffer);
        }
        if (remaining <= 0) return {};
        if (!ReadFile(handle, buffer, count, &bytes, nullptr)) return {};
        if (!bytes) return input;
#else
        // A provider can flush a complete object and wait for our reply
        // before closing stdin. Let decode_hook reject incomplete input.
        pollfd stdin_poll{STDIN_FILENO, POLLIN, 0};
        const int ready = poll(&stdin_poll, 1, remaining > 0 ? static_cast<int>(remaining) : 0);
        if (!ready) return input;
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (!(stdin_poll.revents & (POLLIN | POLLHUP))) break;
        if (remaining <= 0 && (stdin_poll.revents & POLLIN)) break;
        const auto bytes = read(STDIN_FILENO, buffer, sizeof(buffer));
        if (bytes == 0) return input;
        if (bytes < 0) {
            if (errno == EINTR) continue;
            break;
        }
#endif
        input.append(buffer, static_cast<std::size_t>(bytes));
    }
    return {};
}

bool valid_id(std::string_view id) {
    return !id.empty() && id.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") == id.npos;
}

template<std::size_t N>
void run_hook(const aw::provider::HookPolicy<N>& policy, const fs::path& directory) {
    const auto started = std::chrono::steady_clock::now();
    const auto observed = aw::now_ms();
    auto input = read_input();
    if (input.empty()) return;

    auto object = aw::decode_hook(input);
    // Reject unbounded fields before any filesystem work.
    if (object.event.size() > 64) return;
    const auto rule = std::find_if(policy.rules.begin(), policy.rules.end(),
                                   [&](const auto& item) { return item.name == object.event; });
    if (rule == policy.rules.end()) return;
    if (rule->acknowledge_json) {
        std::puts("{}");
#ifdef _WIN32
        // Acknowledge the parsed event before waiting behind other writers.
        std::fflush(stdout);
#endif
    }
    if (object.session.size() > 256 || !valid_id(object.session) || object.cwd.size() > 4096 ||
        !aw::path_from_utf8(object.cwd).is_absolute()) return;

    using aw::provider::HookTarget;
    if (rule->target == HookTarget::parent) {
        object.agent.clear();
    } else {
        if (object.invalid_agent || object.agent.size() > 256) return;
        if (object.agent.empty() && rule->target == HookTarget::worker) return;
        if (!object.agent.empty() && !valid_id(object.agent)) return;
    }

    if (object.model.size() > 128 || !valid_id(object.model)) object.model.clear();
    aw::World world(directory, aw::World::Open::hook, started);
    world.enqueue({policy.provider, rule->kind, std::move(object.session), std::move(object.agent),
                   std::move(object.cwd), observed, std::move(object.model)});
}

void run_consumer(std::string_view command, const fs::path& directory) {
    aw::World world(directory);
    if (command == "init") return;

    if (command == "simulate") {
        char id[64];
#ifdef _WIN32
        const auto pid = _getpid();
#else
        const auto pid = getpid();
#endif
        std::snprintf(id, sizeof(id), "demo-%lld-%d", static_cast<long long>(aw::now_ms()), pid);
        const auto cwd = aw::path_utf8(fs::current_path());
        const auto when = aw::now_ms();
        using Provider = aw::Provider;
        using Kind = aw::EventKind;
        const aw::Event events[] = {
            {Provider::codex, Kind::turn_start, id, "", cwd, when},
            {Provider::codex, Kind::subagent_start, id, "demo-child", cwd, when},
            {Provider::claude, Kind::session_start, id, "", cwd, when},
            {Provider::claude, Kind::turn_stop, id, "", cwd, when},
        };
        for (const auto& event : events) {
            if (!world.enqueue(event)) throw std::runtime_error("Event queue is full");
        }
    }

    std::string previous;
    std::int64_t last_revision = -1;
    auto next_refresh = std::chrono::steady_clock::now();
    do {
        {
            std::size_t drained = 0;
            while (const auto batch = world.drain()) {
                drained += batch;
                if (drained >= 4096) break;
            }
            const auto now = std::chrono::steady_clock::now();
            // Another viewer can drain the inbox first. The revision belongs
            // to the snapshot we actually read, including concurrent commits.
            if (drained != 0 || now >= next_refresh || world.revision() != last_revision) {
                const auto snapshot = world.snapshot();
                last_revision = snapshot.revision;
                auto json = aw::encode_snapshot(snapshot);
                if (json != previous) {
                    std::cout << json << std::endl;
                    previous = std::move(json);
                }
                next_refresh = now + std::chrono::seconds(5);
            }
        }
        if (command == "watch") std::this_thread::sleep_for(std::chrono::milliseconds(250));
    } while (command == "watch");
}

int run(const std::vector<std::string>& argv) {
    const int argc = static_cast<int>(argv.size());
    const std::string_view command = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
    if (command.empty() || command == "--help") {
        std::cout << "Usage: agent-world [init|snapshot|watch|simulate] [--state-dir PATH]\n";
        return 0;
    }

    const bool hook = command == "hook";
    int next = hook ? 3 : 2;
    if (argc < next || (argc != next &&
        (argc != next + 2 || std::string_view(argv[next]) != "--state-dir"))) {
        throw std::runtime_error("Invalid arguments. See --help.");
    }
    const auto directory = argc == next ? aw::default_state_path() : aw::path_from_utf8(argv[next + 1]);

    if (hook) {
        const std::string_view provider = argv[2];
        if (provider == "codex") run_hook(aw::provider::codex_hooks, directory);
        if (provider == "claude") run_hook(aw::provider::claude_hooks, directory);
        if (provider == "hermes") run_hook(aw::provider::observer_hooks(aw::Provider::hermes), directory);
        if (provider == "openclaw") run_hook(aw::provider::observer_hooks(aw::Provider::openclaw), directory);
    } else if (command == "init" || command == "snapshot" || command == "watch" ||
               command == "simulate") {
        run_consumer(command, directory);
    } else {
        throw std::runtime_error("Unknown command. See --help.");
    }
    return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
#ifndef _WIN32
    umask(0077);
#endif
    const bool hook = argc > 1 && std::string_view(argv[1]) == "hook";
    try {
        return run(aw::arguments(argc, argv));
    } catch (const std::exception& error) {
        if (hook) return 0;
        std::cerr << "Agent World: " << error.what() << '\n';
        return 1;
    }
}
