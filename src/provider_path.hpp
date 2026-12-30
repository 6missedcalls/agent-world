#pragma once

#include "path_utf8.hpp"
#include "world.hpp"

#ifndef _WIN32
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace agent_world::provider {

// Resolve the provider before changing directories. Never search "." or
// interpret a project-local shell shim. Probes and real launches share this.
struct ProviderPath {
    using Path = std::filesystem::path;
    Path executable;
    Path script; // Windows npm entry point, passed directly to node.exe.
    std::string path;

    explicit ProviderPath(const char* name) {
        namespace fs = std::filesystem;
        const Path requested = path_from_utf8(name);
        const Path home = home_directory();
        std::vector<Path> dirs;
        const auto add = [&](const Path& dir) {
            if (!dir.is_absolute()) return;
#ifndef _WIN32
            if (dir.native().find(':') != std::string::npos) return;
#endif
            if (std::find(dirs.begin(), dirs.end(), dir) == dirs.end()) dirs.push_back(dir);
        };
        if (requested.is_absolute()) {
            executable = requested;
            add(requested.parent_path());
        } else if (requested.has_parent_path()) return;
#ifdef _WIN32
        const auto search = _wgetenv(L"PATH");
        std::wistringstream input(search ? search : L"");
        std::wstring item;
        while (std::getline(input, item, L';')) {
            if (item.size() >= 2 && item.front() == '"' && item.back() == '"') item = item.substr(1, item.size()-2);
            add(item);
        }
        const auto folder = [](const wchar_t* key, Path fallback = {}) {
            const auto value = _wgetenv(key);
            return value && Path(value).is_absolute() ? Path(value) : fallback;
        };
        const auto local = folder(L"LOCALAPPDATA",home / "AppData/Local");
        add(home / ".local/bin");
        add(folder(L"APPDATA",home / "AppData/Roaming") / "npm");
        add(local / "Microsoft/WinGet/Links");
        add(folder(L"SCOOP",home / "scoop") / "shims");
        add(folder(L"VOLTA_HOME",local / "Volta") / "bin");
        add(folder(L"PNPM_HOME",local / "pnpm"));
        add(folder(L"NVM_SYMLINK"));
        add(local / "Programs/nodejs");
        add(local / "nodejs");
        add(folder(L"ProgramFiles") / "nodejs");
        for (const auto& dir : dirs) {
            if (!executable.empty()) break;
            std::error_code ec;
            const auto exe = dir / (std::string(name) + ".exe");
            if (fs::is_regular_file(exe,ec)) { executable = exe; break; }
            if (requested != "codex" && requested != "claude") continue;
            const auto js = dir / "node_modules" /
                (requested == "codex" ? "@openai/codex/bin/codex.js" : "@anthropic-ai/claude-code/cli.js");
            if (fs::is_regular_file(js,ec)) {
                auto node = ProviderPath("node").executable;
                if (!node.empty()) { executable = std::move(node); script = js; break; }
            }
        }
#else
        if (const char* search = std::getenv("PATH")) {
            std::istringstream input(search);
            std::string dir;
            while (std::getline(input, dir, ':')) add(dir);
        }
        const auto folder = [](const char* key, Path fallback = {}) {
            const auto value = std::getenv(key);
            return value && value[0]=='/' ? Path(value) : fallback;
        };
        add(home / ".local/bin");
#ifdef __APPLE__
        add("/opt/homebrew/bin");
#endif
        add("/usr/local/bin");
        add("/usr/bin");
        add("/bin");
        add(folder("NVM_BIN"));
        add(folder("NPM_CONFIG_PREFIX", home / ".npm-global") / "bin");
        add(folder("VOLTA_HOME",home / ".volta") / "bin");
        add(folder("BUN_INSTALL",home / ".bun") / "bin");
        const auto data = folder("XDG_DATA_HOME",home / ".local/share");
        add(folder("PNPM_HOME",data / "pnpm"));
#ifdef __APPLE__
        add(home / "Library/pnpm");
#endif
        const auto mise = folder("MISE_DATA_DIR",data / "mise");
        add(mise / "shims");
        const auto resolve = [&](std::size_t start) {
            for (auto i=start; i<dirs.size() && executable.empty(); ++i) {
                const auto candidate = dirs[i] / requested;
                if (runnable(candidate)) executable = candidate;
            }
        };
        resolve(0);
        if (executable.empty()) {
            // No shell startup files or recursive scans. Only inspect direct
            // version folders below known per-user Node installations.
            const auto start = dirs.size();
            add(version_bin(folder("NVM_DIR",home / ".nvm") / "versions/node", requested));
            if (dirs.size() == start) add(version_bin(mise / "installs/node", requested));
            resolve(start);
        }
        for (const auto& dir : dirs) {
            if (!path.empty()) path += ':';
            path += dir.native();
        }
#endif
    }

#ifndef _WIN32
private:
    static bool runnable(const Path& file) {
        std::error_code error;
        return std::filesystem::is_regular_file(file,error) && access(file.c_str(),X_OK)==0;
    }

    static Path version_bin(const Path& base, const Path& tool) {
        if (!base.is_absolute()) return {};
        std::error_code error;
        Path result;
        std::array<unsigned,3> newest{};
        std::filesystem::directory_iterator it(base,error), end;
        for (int limit=128; !error && it!=end && limit>0; it.increment(error), --limit) {
            const auto folder = it->path().filename().string();
            std::string_view version(folder);
            if (!version.empty() && version.front()=='v') version.remove_prefix(1);
            std::array<unsigned,3> parts{};
            bool valid = true;
            for (std::size_t i=0; i<parts.size(); ++i) {
                if (i) {
                    if (version.empty() || version.front()!='.') { valid = false; break; }
                    version.remove_prefix(1);
                }
                const auto parsed = std::from_chars(version.data(),version.data()+version.size(),parts[i]);
                if (parsed.ec != std::errc{}) { valid = false; break; }
                version.remove_prefix(parsed.ptr-version.data());
            }
            if (!valid || !version.empty() || parts<=newest) continue;
            const auto bin = it->path() / "bin";
            if (runnable(bin/tool)) { newest=parts; result=bin; }
        }
        return result;
    }
#endif
};

}  // namespace agent_world::provider
