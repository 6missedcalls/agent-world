#include "plugin_skills.hpp"
#include "path_utf8.hpp"
#include "provider_io.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>

namespace agent_world::references {
namespace {
namespace fs = std::filesystem;
using provider::Record;

// Only read explicitly registered files. A changed symlink or a malformed
// settings file must not turn a disabled plugin back on.
bool metadata(const fs::path& file, const std::function<void(Record)>& visit, bool optional = false) {
    std::error_code ec;
    const auto status = fs::symlink_status(file,ec);
    if (status.type() == fs::file_type::not_found) return optional;
    if (!fs::is_regular_file(status) || fs::canonical(file,ec) != file || ec) return false;
    const auto size = fs::file_size(file,ec);
    if (ec || !size || size > 2*1024*1024) return false;
    std::string bytes(static_cast<std::size_t>(size),'\0');
    std::ifstream input(file,std::ios::binary);
    return input.read(bytes.data(),static_cast<std::streamsize>(size)) &&
           provider::parse_json(bytes,visit);
}

bool inside(const fs::path& root, const fs::path& path) {
    if (root.empty() || root == root.root_path() || !path.is_absolute()) return false;
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != ".." && relative != ".";
}

bool real_directory(const fs::path& path) {
    std::error_code ec;
    return !path.empty() && fs::canonical(path,ec) == path && !ec && fs::is_directory(path,ec);
}

fs::path component(const fs::path& root, const std::string& relative) {
    // Component paths are plugin-relative. Ignore traversal, hidden files,
    // symlinks (including intermediate directories), and absolute paths.
    if (relative.empty() || relative.size() > 1024 || relative.find('\0') != relative.npos) return {};
    const auto part = path_from_utf8(relative);
    if (part.has_root_path()) return {};
    auto path = root;
    for (const auto& name : part) {
        if (name.empty() || name == ".") continue;
        if (name.native().front() == '.') return {};
        path /= name;
    }
    std::error_code ec;
    if (fs::canonical(path,ec) != path || ec) return {};
    return path;
}

struct Install {
    fs::path path;
    int priority = 0;
};

using Installs = std::map<std::string,Install>;

// A marketplace ID selects the enabled install. The namespace, however,
// comes from its own manifest and may differ from the marketplace ID.
Installs installed(const fs::path& config, const fs::path& project) {
    std::set<std::string> enabled;
    auto merge = [&](Record settings) {
        const auto flags = settings.child("enabledPlugins");
        for (const auto& id : flags.keys()) {
            if (flags.flag(id.c_str())) enabled.insert(id);
            else enabled.erase(id);
        }
    };
    const auto plugins = config/"plugins";
    if (!metadata(config/"settings.json",merge,true) ||
        !metadata(project/".claude/settings.json",merge,true) ||
        !metadata(project/".claude/settings.local.json",merge,true)) return {};
    if (!metadata(plugins/"blocklist.json",[&](Record list) {
        list.rows("plugins",[&](Record row) { enabled.erase(row.text("plugin")); });
    },true) || enabled.empty()) return {};
    Installs installs;
    metadata(plugins/"installed_plugins.json",[&](Record inventory) {
        const auto entries = inventory.child("plugins");
        for (const auto& id : enabled) {
            if (installs.size() >= 256) break;
            if (id.size() > 256 || id.find('@') == id.npos) continue;
            entries.rows(id.c_str(),[&](Record row) {
                const auto scope = row.text("scope");
                const int rank = scope == "managed" ? 4 : scope == "local" ? 3 :
                                 scope == "project" ? 2 : scope == "user" ? 1 : 0;
                if (!rank) return;
                if (scope == "project" || scope == "local") {
                    std::error_code ec;
                    const auto path = path_from_utf8(row.text("projectPath"));
                    if (!path.is_absolute() || fs::canonical(path,ec) != project || ec) return;
                }
                auto& selected = installs[id];
                if (rank > selected.priority) selected = {path_from_utf8(row.text("installPath")),rank};
            });
        }
    });
    return installs;
}

// Directory marketplaces load local sources in place. Other marketplaces
// use the exact registered version, never the newest folder in the cache.
Installs resolve(const fs::path& config, const fs::path& home, const Installs& installs,
                 const std::function<bool()>& canceled) {
    const auto plugins = config/"plugins";
    std::set<std::string> markets;
    for (const auto& item : installs) markets.insert(item.first.substr(item.first.find('@')+1));
    Installs result;
    metadata(plugins/"known_marketplaces.json",[&](Record known) {
        for (const auto& market : markets) {
            if (canceled()) return;
            const auto row = known.child(market.c_str());
            const auto root = path_from_utf8(row.text("installLocation"));
            const auto source = row.child("source");
            const bool local = source.text("source") == "directory";
            if (!inside(plugins,root) && !(local && inside(home,root))) continue;
            const auto manifest = real_directory(root) ? root/".claude-plugin/marketplace.json" : root;
            metadata(manifest,[&](Record catalog) {
                catalog.rows("plugins",[&](Record entry) {
                    const auto id = entry.text("name") + "@" + market;
                    const auto found = installs.find(id);
                    if (found == installs.end() || canceled()) return;
                    auto install = found->second;
                    if (local && !entry.text("source").empty())
                        install.path = component(root,entry.text("source"));
                    else if (!inside(plugins/"cache",install.path)) return;
                    if (real_directory(install.path)) result.emplace(id,std::move(install));
                });
            });
        }
    });
    return result;
}

struct Components {
    struct Command { std::string name, source, content, description; };
    std::string name;
    std::vector<std::string> skills, commands;
    std::vector<Command> named;
    bool override_commands = false;

    void load(Record manifest) {
        if (!manifest.text("name").empty()) name = manifest.text("name");
        const auto paths = [&](const char* key) {
            const auto one = manifest.text(key);
            auto values = one.empty() ? manifest.strings(key) : std::vector<std::string>{one};
            if (values.size() > 256) values.resize(256);
            return values;
        };
        skills = paths("skills");
        commands = paths("commands");
        const auto keys = manifest.keys();
        override_commands = std::find(keys.begin(),keys.end(),"commands") != keys.end();
        const auto map = manifest.child("commands");
        for (const auto& key : map.keys()) {
            if (named.size() >= 256) break;
            if (key.empty() || key.size() > 128 || key.front() == '.') continue;
            const auto item = map.child(key.c_str());
            const auto source = item.text("source"), content = item.text("content");
            if (source.empty() != content.empty())
                named.push_back({key,source,content.substr(0,16384),item.text("description")});
        }
    }
};

struct Scanner {
    const std::function<bool()>& canceled;
    std::vector<Entry> entries;
    std::size_t budget = 4096;

    void include(Entry entry, const std::string& prefix) {
        if (entry.name.empty()) return;
        if (entry.name.compare(0,prefix.size(),prefix) != 0) entry.name = prefix + entry.name;
        if (entry.name.size() <= 128) entries.push_back(std::move(entry));
    }

    void add(const fs::path& file, const std::string& prefix, const std::string& fallback) {
        std::error_code ec;
        if (!fs::is_regular_file(fs::symlink_status(file,ec))) return;
        include(read_skill(file,Provider::claude,fallback,true),prefix);
    }

    void scan(const fs::path& path, const std::string& prefix, bool skills) {
        if (!budget || canceled() || path.empty() || prefix.size() >= 128) return;
        --budget;
        std::error_code ec;
        if (!skills && path.extension() == ".md" && fs::is_regular_file(path,ec)) {
            add(path,prefix,path_utf8(path.stem()));
            return;
        }
        if (!real_directory(path)) return;
        if (skills && fs::is_regular_file(fs::symlink_status(path/"SKILL.md",ec))) {
            add(path/"SKILL.md",prefix,path_utf8(path.filename()));
            return;
        }
        for (fs::directory_iterator it(path,ec), end; !ec && it != end && budget; it.increment(ec)) {
            if (canceled()) return;
            --budget;
            const auto& file = it->path();
            const auto leaf = path_utf8(file.filename());
            if (leaf.empty() || leaf.front() == '.') continue;
            const auto status = fs::symlink_status(file,ec);
            if (fs::is_directory(status)) {
                if (skills) add(file/"SKILL.md",prefix,leaf);
                else scan(file,prefix + leaf + ":",false);
            } else if (!skills && fs::is_regular_file(status) && file.extension() == ".md")
                add(file,prefix,path_utf8(file.stem()));
        }
    }
};

} // namespace

std::vector<Entry> claude_plugin_skills(const std::string& project,
                                        const std::function<bool()>& canceled) {
    std::error_code ec;
    const auto root = fs::canonical(path_from_utf8(project),ec);
    if (ec || root == root.root_path() || !real_directory(root) || canceled()) return {};
    const auto home = fs::canonical(home_directory(),ec);
    const auto config = fs::canonical(config_home(Provider::claude,home),ec);
    if (ec || config == config.root_path() || root == home) return {};
    const auto installs = installed(config,root);
    if (installs.empty() || canceled()) return {};
    Scanner scanner{canceled,{}};
    for (const auto& [id,install] : resolve(config,home,installs,canceled)) {
        if (canceled() || !scanner.budget) break;
        const auto& path = install.path;
        Components plugin;
        plugin.name = id.substr(0,id.find('@'));
        if (!metadata(path/".claude-plugin/plugin.json",[&](Record m) { plugin.load(m); },true)) continue;
        if (plugin.name.empty() || plugin.name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != std::string::npos) continue;
        const auto prefix = plugin.name + ":";
        scanner.scan(path/"skills",prefix,true);
        if (plugin.skills.empty() && !fs::exists(path/"skills",ec))
            scanner.add(path/"SKILL.md",prefix,path_utf8(path.filename()));
        if (!plugin.override_commands) scanner.scan(path/"commands",prefix,false);
        for (const auto& extra : plugin.skills) {
            if (!scanner.budget || canceled()) break;
            const auto dir = component(path,extra);
            if (dir != path/"skills") scanner.scan(dir,prefix,true);
        }
        for (const auto& extra : plugin.commands) {
            if (!scanner.budget || canceled()) break;
            scanner.scan(component(path,extra),prefix,false);
        }
        for (const auto& command : plugin.named) {
            if (!scanner.budget || canceled()) break;
            --scanner.budget;
            if (!command.source.empty()) {
                const auto file = component(path,command.source);
                if (file.extension() == ".md") scanner.add(file,prefix,command.name);
            } else {
                auto item = read_skill_header(command.content,"command.md",Provider::claude,command.name,true);
                if (!command.description.empty()) item.detail = command.description;
                scanner.include(std::move(item),prefix);
            }
        }
    }
    return std::move(scanner.entries);
}

} // namespace agent_world::references
