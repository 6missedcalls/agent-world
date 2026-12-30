#include "setup/profiles.hpp"

#include "path_utf8.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace {
using namespace agent_world;
using namespace agent_world::setup;
namespace fs = std::filesystem;

void check(bool condition, const char* why) {
    if (!condition) throw std::runtime_error(why);
}

struct Sandbox {
    fs::path root = fs::temp_directory_path() / ("agent-world-profiles-" + std::to_string(std::random_device{}()));
    Sandbox() { check(fs::create_directory(root), "could not isolate test"); }
    ~Sandbox() { std::error_code ignored; fs::remove_all(root, ignored); }
};

std::string read(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    check(input.good(), "could not read fixture");
    return {std::istreambuf_iterator<char>(input), {}};
}

void write(const fs::path& file, const std::string& data) {
    std::ofstream output(file, std::ios::binary);
    output << data;
    output.close();
    check(output.good(), "could not prepare fixture");
}

std::size_t occurrences(const std::string& text, const std::string& key) {
    std::size_t count = 0;
    for (std::size_t pos = 0; (pos = text.find(key, pos)) != text.npos; pos += key.size()) ++count;
    return count;
}

void reject(const fs::path& file, const char* why) {
    try {
        profile(file, Provider::codex, "relay", ProfileAction::connect);
    } catch (const std::runtime_error& e) {
        check(std::string(e.what()).find("PROFILE_SECRET") == std::string::npos, "settings in diagnostic");
        return;
    }
    throw std::runtime_error(why);
}

void round_trip(const fs::path& root, Provider provider) {
    const bool codex = provider == Provider::codex;
    const auto file = root / path_from_utf8("user's 工作") / (codex ? "c/hooks.json" : "a/settings.json");
    const std::string command = R"("C:\user's 工作\agent-world" hook )" + std::string(codex ? "codex" : "claude");
    const auto apply = [&](ProfileAction action) { return profile(file, provider, command, action); };
    check(!apply(ProfileAction::inspect).installed, "detected nonexistent registration");
    check(!apply(ProfileAction::disconnect).changed && !fs::exists(file.parent_path()),
          "an inactive profile should not create a file or folder");
    const auto added = apply(ProfileAction::connect);
    check(added.changed && added.installed && !added.partial && !added.blocked, "did not add seven hooks");
    check(apply(ProfileAction::inspect).installed, "inspection missed the registration");
    const auto saved = read(file);
    check(occurrences(saved, "\"timeout\":1") == 7 && occurrences(saved, "工作") == 7, "wrong handler count");
    for (auto event : {"SessionStart", "UserPromptSubmit", "Stop", "SubagentStop", "SubagentStart", "SessionEnd"})
        check(occurrences(saved, std::string("\"") + event + "\"") == 1, "expected one entry per event");
    check((saved.find("\"Interrupt\"") != saved.npos) == codex &&
          (saved.find("\"StopFailure\"") != saved.npos) != codex, "wrong provider policy");
#ifdef _WIN32
    check(occurrences(saved, "\"shell\":\"powershell\"") == (codex ? 0u : 7u), "wrong Windows shell");
#else
    check(saved.find("\"shell\"") == saved.npos, "unexpected POSIX shell override");
    struct stat status{};
    check(!stat(file.c_str(), &status) && (status.st_mode & 0777) == 0600, "new profile is not private");
#endif
    const auto time = fs::last_write_time(file);
    check(!apply(ProfileAction::connect).changed && read(file) == saved && fs::last_write_time(file) == time,
          "idempotent install rewrote the profile");
    const auto removed = apply(ProfileAction::disconnect);
    check(!removed.installed && !removed.partial && removed.changed && read(file) == "{}\n", "disconnect failed");
    check(!apply(ProfileAction::disconnect).changed, "disconnect not idempotent");
}

void preserve(const fs::path& root) {
    const auto file = root / "shared.json";
    const std::string prefix = "\xef\xbb\xbf";
    const std::string before =
        R"({"value":123456789012345678901234,"opt":[true,null,false],"hooks":{)"
        R"("Stop":[{"matcher":"x","hooks":[{"type":"command","command":"relay"},)"
        R"({"type":"command","command":"relay-other"},{"type":"command","command":"relay"}]},)"
        R"({"hooks":[{"type":"command","command":"relay"}]}],)"
        R"("Old.Event":[{"hooks":[{"type":"command","command":"relay"}]}],)"
        R"("Legacy":[{"hooks":[{"type":"prompt","command":"relay"}]}]}})";
    write(file, prefix + before);
#ifndef _WIN32
    check(!chmod(file.c_str(), 0640), "chmod test fixture");
#endif
    const auto apply = [&](ProfileAction action) { return profile(file, Provider::codex, "relay", action); };
    const auto partial = apply(ProfileAction::inspect);
    check(!partial.installed && partial.partial && !partial.changed, "incomplete hook set not detected");
    check(read(file) == prefix + before, "inspection changed a file");
    check(apply(ProfileAction::connect).installed && occurrences(read(file), "\"timeout\":1") == 6,
          "repair should only append missing events");
    check(apply(ProfileAction::disconnect).changed, "did not remove handlers");
    const std::string after =
        R"({"value":123456789012345678901234,"opt":[true,null,false],"hooks":{)"
        R"("Stop":[{"matcher":"x","hooks":[{"type":"command","command":"relay-other"}]}],)"
        R"("Legacy":[{"hooks":[{"type":"prompt","command":"relay"}]}]}})";
    check(read(file) == prefix + after + "\n", "lost unrelated settings, matcher, or neighboring handler");
#ifndef _WIN32
    struct stat status{};
    check(!stat(file.c_str(), &status) && (status.st_mode & 0777) == 0640, "changed original user permissions");
#endif

    const std::string blocked =
        R"({"disableAllHooks":true,"hooks":{"Stale":[{"hooks":[{"type":"command","command":"relay"}]}]}})";
    write(file, blocked);
    const auto denied = profile(file, Provider::claude, "relay", ProfileAction::connect);
    check(denied.blocked && denied.partial && !denied.changed && read(file) == blocked, "changed a disabled profile");
    check(profile(file, Provider::claude, "relay", ProfileAction::disconnect).changed &&
          read(file) == "{\"disableAllHooks\":true}\n", "could not remove stale disabled hooks");
    check(apply(ProfileAction::connect).installed, "applied Claude setting to Codex");

    // A literal backslash (for example, inside a Windows path) can precede u0000.
    write(file, R"({"location":"C:\\u0000\\work","disableAllHooks":false})");
    check(profile(file, Provider::claude, "relay", ProfileAction::connect).installed,
          "mistook an escaped backslash for a NUL");
    check(profile(file, Provider::claude, "relay", ProfileAction::disconnect).changed &&
          read(file) == R"({"location":"C:\\u0000\\work","disableAllHooks":false})" "\n",
          "did not preserve a literal backslash");
}

void malformed(const fs::path& root) {
    const auto file = root / "invalid.json";
    for (const auto* bad : {"", "[]", R"({"a":"PROFILE_SECRET",})", R"({"hooks":null})",
                            R"({"hooks":{"Stop":23}})", R"({"x":{"a":1,"a":2}})",
                            R"({"hooks":{},"hooks":{}})", R"({"x":"\u0000tail"})", "{\"x\":\"\xff\"}"}) {
        write(file, bad);
        reject(file, "accepted a malformed profile");
        check(read(file) == bad, "overwrote malformed input");
    }
    reject(root, "replaced a directory");
    write(file, std::string(4 * 1024 * 1024, ' ') + "{}");
    reject(file, "read an oversized profile");
    check(fs::file_size(file) == 4 * 1024 * 1024 + 2, "overwrote an oversized profile");
    std::error_code error;
    fs::create_symlink(file, root / "alias", error);
    if (!error) {
        write(file, "{}");
        reject(root / "alias", "followed a symlink");
        check(read(file) == "{}", "modified a symlink target");
        fs::create_directory_symlink(root, root / "alias-dir");
        reject(root / "alias-dir" / "new.json", "followed a linked profile directory");
        check(!fs::exists(root / "new.json"), "wrote under a linked directory");
    }
#ifndef _WIN32
    check(!error, "could not create a test symlink");
    check(!mkfifo((root / "fifo").c_str(), 0600), "mkfifo fixture");
    reject(root / "fifo", "followed a FIFO");
#endif
}

void concurrent_change(const fs::path& root) {
    const auto expect_conflict = [](const ProfilePlan& plan) {
        try {
            plan.commit();
        } catch (const std::runtime_error&) {
            return;
        }
        throw std::runtime_error("overwrote a concurrent update");
    };
    const auto file = root / "edited.json";
    const auto prepare = [&] {
        return prepare_profile(file, Provider::codex, "relay", ProfileAction::connect);
    };
    const auto missing = prepare();
    check(!fs::exists(file), "a preview must not create settings");
    write(file, "{}");
    expect_conflict(missing);

    const auto stale = prepare();
    write(file, R"({"edited":true})");
    expect_conflict(stale);
    check(read(file) == R"({"edited":true})", "discarded an in-place edit");

    const auto moved = prepare();
    fs::rename(file, root / "original.json");
    write(file, R"({"edited":true})");
    expect_conflict(moved);
    prepare().commit();
    const auto unchanged = prepare();
    check(!unchanged.status.changed, "reconnecting made a second change");
    write(file, "{}");
    expect_conflict(unchanged);
}
}  // namespace

int main() {
    try {
        Sandbox scratch;
        for (const auto observer : {Provider::hermes, Provider::openclaw}) {
            const auto file = scratch.root / "observer.json";
            bool rejected = false;
            try {
                profile(file, observer, "relay", ProfileAction::connect);
            } catch (const std::runtime_error&) {
                rejected = true;
            }
            check(rejected && !fs::exists(file), "An observer registered Claude hooks");
        }
        round_trip(scratch.root, Provider::codex);
        round_trip(scratch.root, Provider::claude);
        preserve(scratch.root);
        malformed(scratch.root);
        concurrent_change(scratch.root);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
