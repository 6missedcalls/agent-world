#include "setup/runtime.hpp"

#include "character_data.hpp"
#include "path_utf8.hpp"
#include "provider_io.hpp"
#include "providers/claude_hooks.hpp"
#include "providers/codex_hooks.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace agent_world::setup {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::string probe(const std::string& executable, const fs::path& directory,
                  const std::vector<std::string>& arguments, std::string input,
                  std::pair<std::string, std::string> profile) {
    provider::ProcessChannel channel;
    std::string bytes;
    channel.output = &bytes;
    channel.profile = std::move(profile);
    if (!input.empty()) {
        // An older relay may ignore --state-dir. Even its default world
        // must stay inside the temporary workspace.
        for (const auto* key : {"HOME", "USERPROFILE", "LOCALAPPDATA", "XDG_STATE_HOME",
                                "CODEX_HOME", "CLAUDE_CONFIG_DIR", "TMPDIR", "TEMP", "TMP"})
            channel.environment.emplace_back(key, path_utf8(directory));
    }
    channel.pending = std::move(input);
    channel.poll = [&] { channel.done = true; };
    const auto deadline = Clock::now() + std::chrono::seconds(4);
    const auto result = provider::run_process(executable.c_str(), path_utf8(directory), arguments,
        [deadline] { return Clock::now() >= deadline; }, [](provider::Record) {}, &channel);
    if (!result.ok) throw std::runtime_error("Could not complete the setup check.");
    return bytes;
}

fs::path bundled_relay() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) throw std::runtime_error("Could not locate Agent World.");
    path.resize(length);
    return fs::path(path).parent_path() / "agent-world.exe";
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> path(size);
    if (size == 0 || _NSGetExecutablePath(path.data(), &size) != 0)
        throw std::runtime_error("Could not locate Agent World.");
    auto dir = fs::canonical(path.data()).parent_path();
    if (dir.filename() == "MacOS" && dir.parent_path().filename() == "Contents")
        dir = dir.parent_path() / "Helpers";
    return dir / "agent-world";
#else
    return fs::read_symlink("/proc/self/exe").parent_path() / "agent-world";
#endif
}

fs::path relay_path(const fs::path& state) {
#ifdef _WIN32
    return state / "agent-world.exe";
#else
    return state / "agent-world";
#endif
}

namespace {

std::string quoted_path(const fs::path& path) {
    const auto value = path_utf8(path);
    if (value.find_first_of("\r\n") != std::string::npos) throw std::runtime_error("Invalid state path.");
#ifdef _WIN32
    // Both Windows registrations use PowerShell. Single-quoted strings
    // are literal, and two adjacent apostrophes represent one apostrophe.
    constexpr auto escape = "''";
#else
    // Match shlex.join in the existing source installer byte for byte.
    constexpr auto safe = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@%+=:,./-";
    if (value.find_first_not_of(safe) == value.npos) return value;
    constexpr auto escape = "'\"'\"'";
#endif
    std::string result = "'";
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto ch = value[i];
#ifdef _WIN32
        // PowerShell also recognizes U+2018 through U+201B as quote marks.
        if (value.compare(i, 2, "\xe2\x80") == 0 && i + 2 < value.size() &&
            static_cast<unsigned char>(value[i+2]) >= 0x98 && static_cast<unsigned char>(value[i+2]) <= 0x9b) {
            result.append(value, i, 3).append(value, i, 3);
            i += 2;
            continue;
        }
#endif
        if (ch == '\'') result += escape;
        else result += ch;
    }
    return result + "'";
}

bool regular_file(const fs::path& file, bool installed) {
#ifdef _WIN32
    const auto flags = GetFileAttributesW(file.c_str());
    (void)installed;
    return flags != INVALID_FILE_ATTRIBUTES &&
           !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
#else
    struct stat info{};
    return lstat(file.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
           (installed ? info.st_uid == geteuid() && (info.st_mode & 07777) == 0700
                      : access(file.c_str(), X_OK) == 0);
#endif
}

// Compare in chunks without mapping an entire executable or trusting mtime.
bool equal_files(const fs::path& left, const fs::path& right) {
    if (fs::file_size(left) != fs::file_size(right)) return false;
    std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
    char x[16384], y[16384];
    do {
        a.read(x, sizeof(x));
        b.read(y, sizeof(y));
        if (a.gcount() != b.gcount() || !std::equal(x, x + a.gcount(), y)) return false;
    } while (a && b);
    return a.eof() && b.eof() && !a.bad() && !b.bad();
}

struct Workspace {
    fs::path root;
    explicit Workspace(const fs::path& state) : root(state / (".agent-world-setup-" + roster::new_id())) {
        if (!fs::create_directory(root)) throw std::runtime_error("Cannot stage the relay.");
    }
    ~Workspace() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};

// Independently exercise both registrations before changing their shared
// executable. A zero exit status alone is normal even for a dropped hook.
void check_delivery(const fs::path& candidate, const fs::path& scratch) {
    const auto deadline = Clock::now() + std::chrono::seconds(12);
    World world(scratch);
    const auto exe = path_utf8(candidate);
    const auto directory = path_utf8(scratch);
    const auto cwd = provider::quote(directory);
    std::size_t count = 0;
    const auto send = [&](const auto& policy) {
        for (const auto& rule : policy.rules) {
            if (Clock::now() >= deadline) throw std::runtime_error("Relay check timed out.");
            const auto event = std::string(rule.name);
            auto json = "{\"hook_event_name\":\"" + event + "\",\"session_id\":\"" + event +
                        "\",\"cwd\":" + cwd;
            if (rule.target == provider::HookTarget::worker) json += ",\"agent_id\":\"worker\"";
            const auto output = probe(exe, scratch, {"hook", name(policy.provider), "--state-dir", directory},
                                      json + "}");
            if (rule.acknowledge_json ? (output != "{}\n" && output != "{}\r\n") : !output.empty())
                throw std::runtime_error("Unexpected relay response.");
            ++count;
        }
    };
    send(provider::codex_hooks);
    send(provider::claude_hooks);
    if (world.drain() != count) throw std::runtime_error("Relay dropped an event.");
    const auto snapshot = world.snapshot();
    const auto verify = [&](const auto& policy) {
        for (const auto& rule : policy.rules) {
            const bool worker = rule.target == provider::HookTarget::worker;
            const auto match = [&](const Agent& agent) {
                return agent.provider == policy.provider && agent.session_id == rule.name &&
                       agent.agent_id == (worker ? "worker" : "") && agent.last_event == rule.kind;
            };
            if (std::none_of(snapshot.agents.begin(), snapshot.agents.end(), match))
                throw std::runtime_error("Relay could not verify hook activity.");
        }
    };
    verify(provider::codex_hooks);
    verify(provider::claude_hooks);
}
}  // namespace

std::string hook_command(const fs::path& state, Provider which) {
#ifdef _WIN32
    const std::string prefix = "& ";
#else
    const std::string prefix;
#endif
    return prefix + quoted_path(relay_path(state)) + " hook " + name(which) + " --state-dir " + quoted_path(state);
}

bool installed_relay(const fs::path& state) {
    return regular_file(relay_path(state), true);
}

bool relay_matches(const fs::path& state, const fs::path& source) {
    const auto target = relay_path(state);
    return regular_file(source, false) && regular_file(target, true) && equal_files(source, target);
}

void deploy_relay(const fs::path& state, const fs::path& source,
                  const std::function<bool()>& commit_profiles) {
    if (!regular_file(source, false)) throw std::runtime_error("Missing packaged relay.");
    const auto target = relay_path(state);
    const auto exists = fs::exists(fs::symlink_status(target));
    if (exists && !regular_file(target, true)) throw std::runtime_error("Unsafe relay destination.");
    Workspace work(state);
    const auto staged = relay_path(work.root);
    fs::copy_file(source, staged);
#ifndef _WIN32
    fs::permissions(staged, fs::perms::owner_all);
#endif
    if (!relay_matches(work.root, source)) throw std::runtime_error("Incomplete relay copy.");
    check_delivery(staged, work.root / "probe");
    // Never point a new hook at a missing executable. On upgrades keep
    // the previous relay if a selected profile changed during the probe.
    if (!exists) fs::rename(staged, target);
    if (!commit_profiles()) throw std::runtime_error("Settings changed during setup.");
    if (exists && !equal_files(staged, target)) fs::rename(staged, target);
}

}  // namespace agent_world::setup
