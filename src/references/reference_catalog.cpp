#include "plugin_skills.hpp"
#include "git_ignores.hpp"
#include "path_utf8.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <tuple>

namespace agent_world::references {
namespace fs = std::filesystem;
namespace {

// Neither POSIX filenames nor the bytes in a SKILL.md header are necessarily
// valid UTF-8. Never insert control characters or incomplete scalars into a draft.
bool displayable(std::string_view value) {
    for (std::size_t i = 0; i < value.size();) {
        const auto c = static_cast<unsigned char>(value[i++]);
        if (c < 32 || c == 127) return false;
        if (c < 128) continue;
        if (c < 0xc2 || c > 0xf4) return false;
        const unsigned extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (i + extra > value.size()) return false;
        const auto second = static_cast<unsigned char>(value[i]);
        if ((c == 0xe0 && second < 0xa0) || (c == 0xed && second >= 0xa0) ||
            (c == 0xf0 && second < 0x90) || (c == 0xf4 && second >= 0x90)) return false;
        for (unsigned j = 0; j < extra; ++j)
            if ((value[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}

std::vector<fs::path> children(const fs::path& dir, std::size_t& budget) {
    std::error_code ec;
    std::vector<fs::path> paths;
    for (fs::directory_iterator it(dir,ec), end; !ec && it != end && budget; it.increment(ec)) {
        --budget;
        const auto& path = it->path();
        if (path.filename().native().front() != '.') paths.push_back(path);
    }
    std::sort(paths.begin(),paths.end());
    return paths;
}

bool generated(const std::string& dir) {
    return dir == "build" || dir.compare(0,6,"build-") == 0 || dir.compare(0,12,"cmake-build-") == 0 ||
           dir == "node_modules" || dir == "dist" || dir == "target" || dir == "out" ||
           dir == "vendor" || dir == "__pycache__" || dir == "venv" || dir == "coverage" ||
           dir == "CMakeFiles" || dir == "vcpkg_installed";
}

// Walk shallow directories first and only read ignore rules, never suggested files.
void project_files(const fs::path& root, std::vector<Entry>& files) {
    GitIgnores ignore(root);
    if (!ignore.allows_tree(root)) return;
    std::size_t budget = 20000;
    std::deque<fs::path> dirs{root};
    while (!dirs.empty() && budget) {
        const auto dir = dirs.front();
        dirs.pop_front();
        std::error_code ec;
        if (fs::canonical(dir,ec) != dir || ec) continue; // Also skip redirected directories.
        for (const auto& path : children(dir,budget)) {
            auto name = generic_path_utf8(path.lexically_relative(root));
            if (name.size() > 1024 || !displayable(name) || name.find_first_of("\"\\") != name.npos) continue;
            const auto leaf = path_utf8(path.filename());
            const auto status = fs::symlink_status(path,ec);
            if (fs::is_directory(status) && !generated(leaf) && name.size() < 1024 && ignore.allows(path,true)) {
                dirs.push_back(path);
                files.push_back({name + "/", dir == root ? "Project folder" :
                    "Folder in " + name.substr(0,name.size()-leaf.size())});
            } else if (fs::is_regular_file(status) && ignore.allows(path,false)) {
                files.push_back({name, dir == root ? "Project file" :
                    "File in " + name.substr(0,name.size()-leaf.size())});
            }
            if (files.size() == 10000) return;
        }
    }
}

std::string trim(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\r");
    if (start == text.npos) return {};
    return std::string(text.substr(start,text.find_last_not_of(" \t\r")-start+1));
}

std::string scalar(std::string value) {
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
        return value.substr(1,value.size()-2);
    return value;
}

void limit_description(std::string& detail) {
    if (detail.size() <= 240) return;
    auto end = std::size_t{237};
    while ((detail[end] & 0xc0) == 0x80) --end;
    detail.resize(end);
    detail += "...";
}

}  // namespace

// Extract only the display fields, never evaluating YAML tags or reading the
// Markdown body as instructions. A folded/literal description fits on one row.
Entry read_skill(const fs::path& file, Provider provider, const std::string& command, bool prefer_header) {
    std::ifstream input(file,std::ios::binary);
    std::string header(16384,'\0');
    input.read(header.data(),static_cast<std::streamsize>(header.size()));
    header.resize(static_cast<std::size_t>(input.gcount()));
    return read_skill_header(std::move(header),file,provider,command,prefer_header);
}

Entry read_skill_header(std::string header, const fs::path& file, Provider provider,
                        const std::string& command, bool prefer_header) {
    if (header.size() > 16384) header.resize(16384);
    if (header.empty()) return {};
    if (header.compare(0,3,"\xef\xbb\xbf") == 0) header.erase(0,3);
    Entry entry;
    bool description = false, closed = false;
    std::string_view rest(header);
    while (!rest.empty()) {
        const auto end = rest.find('\n');
        const auto line = rest.substr(0,end);
        const bool first = rest.data() == header.data();
        rest.remove_prefix(end == rest.npos ? rest.size() : end+1);
        if (first) {
            if (trim(line) == "---") continue;
            if (provider != Provider::claude) return {};
            closed = true; // Claude may use the directory name without metadata.
            break;
        }
        if (line.empty() || line.front() == '\r') continue;
        if (line.front() == ' ' || line.front() == '\t') {
            if (description) {
                if (!entry.detail.empty()) entry.detail += ' ';
                entry.detail += trim(line);
            }
            continue;
        }
        if (trim(line) == "---") { closed = true; break; }
        description = line.substr(0,12) == "description:";
        if (description) {
            entry.detail = trim(line.substr(12));
            if (entry.detail.find_first_of(">|") == 0) entry.detail.clear();
        } else if (line.substr(0,5) == "name:") {
            entry.name = scalar(trim(line.substr(5)));
        } else if (provider == Provider::claude && line.substr(0,15) == "user-invocable:") {
            auto flag = line.substr(15);
            auto value = scalar(trim(flag.substr(0,flag.find('#'))));
            for (auto& c : value) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (value == "false") return {};
        }
    }
    if (!closed) return {};
    // Local Claude entries use their installation name. Plugin components
    // can override the final segment of the command in their frontmatter.
    const auto valid = [](const std::string& name) {
        return !name.empty() && name.size() <= 128 &&
               name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-:") ==
                   std::string::npos;
    };
    if (!command.empty() && (!prefer_header || !valid(entry.name))) entry.name = command;
    else if (entry.name.empty()) entry.name = path_utf8(file.parent_path().filename());
    if (!valid(entry.name)) return {};
    entry.detail = scalar(std::move(entry.detail));
    limit_description(entry.detail);
    if (entry.detail.empty() || !displayable(entry.detail))
        entry.detail = file.filename() == "SKILL.md" ? entry.name + "/SKILL.md" : "Claude Code command";
    return entry;
}

namespace {

// Legacy Claude commands use the path for their name, even when the file
// contains a name field. commands/db/check.md is invoked as /db:check.
void commands_in(Catalog& catalog, const fs::path& root) {
    std::size_t budget = 512;
    std::deque<fs::path> dirs{root};
    while (!dirs.empty() && budget) {
        const auto dir = dirs.front();
        dirs.pop_front();
        std::error_code ec;
        if (fs::canonical(dir,ec) != dir || ec) continue;
        for (const auto& path : children(dir,budget)) {
            const auto status = fs::symlink_status(path,ec);
            if (fs::is_directory(status)) {
                dirs.push_back(path);
            } else if (fs::is_regular_file(status) && path.extension() == ".md") {
                auto name = generic_path_utf8(path.lexically_relative(root).replace_extension());
                std::replace(name.begin(),name.end(),'/',':');
                auto entry = read_skill(path,Provider::claude,name);
                if (!entry.name.empty()) catalog.skills.push_back(std::move(entry));
            }
        }
    }
}

bool inside(const fs::path& path, const fs::path& root) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != ".." && relative != ".";
}

void skills_in(Catalog& catalog, const fs::path& root, Provider provider,
               const fs::path& user_home = {}) {
    std::error_code ec;
    if (fs::canonical(root,ec) != root || ec) return;
    std::size_t budget = 512;
    for (const auto& dir : children(root,budget)) {
        const auto resolved = fs::canonical(dir,ec);
        if (ec) continue;
        // A personal installation may point into a local skills checkout.
        // Never follow project links or a personal link outside this home.
        if (resolved != dir && (user_home.empty() || !inside(resolved,user_home))) continue;
        const auto file = resolved / "SKILL.md";
        if (!fs::is_regular_file(fs::symlink_status(file,ec))) continue;
        auto entry = read_skill(file,provider,provider == Provider::claude ? path_utf8(dir.filename()) : "");
        if (!entry.name.empty()) catalog.skills.push_back(std::move(entry));
    }
}

}  // namespace

fs::path config_home(Provider provider, const fs::path& home) {
    const bool codex = provider == Provider::codex;
#ifdef _WIN32
    const auto value = _wgetenv(codex ? L"CODEX_HOME" : L"CLAUDE_CONFIG_DIR");
#else
    const auto value = std::getenv(codex ? "CODEX_HOME" : "CLAUDE_CONFIG_DIR");
#endif
    if (value && fs::path(value).is_absolute()) return fs::path(value);
    return home.empty() ? fs::path{} : home / (codex ? ".codex" : ".claude");
}

namespace {

std::string fold(std::string_view text) {
    std::string result(text);
    for (auto& c : result) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return result;
}

// Recheck the path at hover time: the catalog can outlive a rename or a
// symlink swap. Only a short prefix of a regular project file is eligible.
std::string excerpt(const fs::path& root, const std::string& name, unsigned line) {
    constexpr auto unavailable = "No text preview available";
    if (!root.is_absolute() || root == root.root_path()) return unavailable;
    const auto path = root / path_from_utf8(name);
    std::error_code error;
    if (!inside(path,root) || fs::canonical(path,error) != path || error ||
        !fs::is_regular_file(fs::symlink_status(path,error))) return unavailable;
    std::ifstream file(path,std::ios::binary);
    std::string bytes(4096,'\0');
    file.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    const bool truncated = !file.eof();
    bytes.resize(static_cast<std::size_t>(file.gcount()));
    if (bytes.empty() || bytes.find('\0') != bytes.npos) return unavailable;
    std::replace(bytes.begin(),bytes.end(),'\t',' ');
    std::string text;
    std::string_view rest(bytes);
    unsigned current = 0, shown = 0;
    while (!rest.empty() && shown < 3) {
        auto end = rest.find('\n');
        auto row = trim(rest.substr(0,end));
        rest.remove_prefix(end == rest.npos ? rest.size() : end+1);
        if (++current < line || row.empty()) continue;
        if (row.size() > 180 || (end == rest.npos && truncated)) {
            auto cut = std::min(row.size(),std::size_t{180});
            while (cut && cut < row.size() && (row[cut] & 0xc0) == 0x80) --cut;
            row.resize(cut);
            row += "...";
        }
        if (!displayable(row)) return unavailable;
        if (shown++) text += '\n';
        text += row;
    }
    return text.empty() ? unavailable : text;
}

}  // namespace

Entry skill_preview(const std::vector<Entry>& skills, const std::string& target, Provider provider, bool pending) {
    if (!target.empty() && target.front() == (provider == Provider::codex ? '$' : '/')) {
        for (const auto& skill : skills)
            if (target.compare(1,target.size(),skill.name) == 0) return {target,skill.detail};
        if (pending) return {target,"Checking installed plugins..."};
    }
    return {target,"No matching local skill or command for this provider"};
}

Entry preview(const Catalog& catalog, const Hover& hover, Provider provider) {
    const auto& target = hover.target;
    if (hover.kind == Kind::skill) return skill_preview(catalog.skills,target,provider);
    if (hover.kind != Kind::file || target.empty()) return {};
    auto find = [&](const std::string& path) {
        return std::find_if(catalog.files.begin(),catalog.files.end(),
                            [&](const Entry& item){ return item.name == path; });
    };
    unsigned line = 1;
    auto match = find(target);
    if (match == catalog.files.end()) {
        auto anchor = target.rfind("#L");
        const bool hash = anchor != target.npos;
        if (!hash) anchor = target.rfind(':');
        if (anchor != target.npos) {
            const auto start = target.data()+anchor+(hash ? 2 : 1);
            const auto result = std::from_chars(start,target.data()+target.size(),line);
            if (result.ec == std::errc{} && line && (result.ptr == target.data()+target.size() ||
                *result.ptr == '-' || *result.ptr == ':')) match = find(target.substr(0,anchor));
        }
    }
    if (match == catalog.files.end()) return {target,"Path not found in project suggestions"};
    // A snapshot can outlive a change to .gitignore. Recheck the exact path
    // and its ancestors before reading a file or revealing any child names.
    const Entry unavailable{target,"No text preview available"};
    try {
        const bool folder = match->name.back()=='/';
        const auto name = match->name.substr(0,match->name.size()-folder);
        const auto path = catalog.root/path_from_utf8(name);
        std::error_code ec;
        if (!inside(path,catalog.root) || fs::canonical(path,ec)!=path || ec) return unavailable;
        GitIgnores ignore(catalog.root);
        if (!ignore.allows_tree(path.parent_path()) || !ignore.allows(path,folder)) return unavailable;
        if (!folder) return {target,excerpt(catalog.root,match->name,line)};
        if (!fs::is_directory(path,ec)) return unavailable;
        std::string children;
        unsigned count = 0;
        for (const auto& file : catalog.files) {
            if (file.name.size()<=match->name.size() || file.name.compare(0,match->name.size(),match->name)!=0)
                continue;
            const auto child = file.name.substr(match->name.size());
            const bool subdir = child.back()=='/';
            const auto leaf = child.substr(0,child.size()-subdir);
            if (leaf.find('/')!=leaf.npos) continue;
            const auto entry = path/path_from_utf8(leaf);
            const auto status = fs::symlink_status(entry,ec);
            if ((subdir ? !fs::is_directory(status) : !fs::is_regular_file(status)) || !ignore.allows(entry,subdir))
                continue;
            if (++count>5) { children += "  ..."; break; }
            if (!children.empty()) children += "  ·  ";
            children += child;
        }
        return {target,children.empty() ? "No entries in this folder's suggestions" : children};
    } catch (const GitIgnores::Unavailable&) {
        return unavailable;
    }
}

Catalog discover(const fs::path& project, Provider provider) {
    Catalog result;
    std::error_code ec;
    if (!project.is_absolute()) return result;
    const auto root = fs::canonical(project,ec);
    if (ec || root == root.root_path() || !fs::is_directory(root,ec)) return result;
    const auto home = fs::canonical(home_directory(),ec);
    if (!home.empty() && root == home) return result;
    result.root = root;
    const bool codex = provider == Provider::codex;
    if (codex) skills_in(result,root / ".agents/skills",provider);
    skills_in(result,root / (codex ? ".codex/skills" : ".claude/skills"),provider);
    if (!codex) commands_in(result,root / ".claude/commands");
    const auto project_count = result.skills.size();
    if (codex && !home.empty()) skills_in(result,home / ".agents/skills",provider,home);
    const auto config = fs::canonical(config_home(provider,home),ec);
    if (!ec && config != config.root_path()) {
        skills_in(result,config / "skills",provider,home);
        if (codex) skills_in(result,config / "skills/.system",provider,home);
        else commands_in(result,config / "commands");
    }
    // Derive the leading label from discovery, never from frontmatter. Keep it
    // with the winning description in both the picker and the hover preview.
    for (std::size_t i = 0; i < result.skills.size(); ++i)
        result.skills[i].detail.insert(0,i < project_count ? "Project  ·  " : "Personal  ·  ");
    sort_skills(result.skills);
    try {
        project_files(root,result.files);
    } catch (const GitIgnores::Unavailable&) {
        result.files.clear(); // Keep independent skill discovery available.
    }
    return result;
}

void sort_skills(std::vector<Entry>& skills) {
    // First definition wins, in project, personal and then plugin order.
    std::stable_sort(skills.begin(),skills.end(),[](const Entry& a, const Entry& b) { return a.name < b.name; });
    skills.erase(std::unique(skills.begin(),skills.end(),[](const Entry& a, const Entry& b) {
        return a.name == b.name;
    }),skills.end());
}

std::vector<Entry> plugin_skills(const std::string& project, Provider provider,
                                 const std::function<bool()>& canceled) {
    const auto root = path_from_utf8(project);
    std::error_code ec;
    if (!root.is_absolute() || root == root.root_path() || !fs::is_directory(root,ec) ||
        fs::equivalent(root,home_directory(),ec) || canceled()) return {};
    const bool codex = provider == Provider::codex;
    auto skills = codex ? codex_plugin_skills(project,canceled) : claude_plugin_skills(project,canceled);
    if (canceled()) return {};
    // Only offer names that the composer can round-trip as one whole skill.
    skills.erase(std::remove_if(skills.begin(),skills.end(),[&](Entry& item) {
        if (item.name.empty() || item.name.size() > 128) return true;
        const auto spans = scan((codex ? '$' : '/') + item.name);
        if (spans.size() != 1 || spans[0].kind != Kind::skill || spans[0].target != item.name) return true;
        for (auto& c : item.detail) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        limit_description(item.detail);
        item.detail = !item.detail.empty() && displayable(item.detail)
            ? "Plugin  ·  " + item.detail : "Plugin skill";
        return false;
    }),skills.end());
    sort_skills(skills);
    return skills;
}

std::vector<Entry> matches(const std::vector<Entry>& entries, std::string_view query, std::size_t limit) {
    if (!limit || query.size() > 1024) return {};
    const auto needle = fold(query);
    using Match = std::tuple<int,std::size_t,std::string_view,std::size_t>;
    std::vector<Match> ranked;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto name = fold(entries[i].name);
        std::string_view path(name);
        if (!path.empty() && path.back() == '/') path.remove_suffix(1);
        // Match a plugin component by its short name as well as its namespace.
        const auto leaf = path.substr(path.find_last_of("/:")+1);
        int rank;
        if (needle.empty()) rank = path.size() == leaf.size() ? 0 : 1;
        else if (name == needle || path == needle) rank = 0;
        else if (leaf == needle) rank = 1;
        else if (name.find(needle) == 0) rank = 2;
        else if (leaf.find(needle) == 0) rank = 3;
        else if (leaf.find(needle) != leaf.npos) rank = 4;
        else if (name.find(needle) != name.npos) rank = 5;
        else {
            std::size_t n = 0;
            for (char c : name) if (c == needle[n] && ++n == needle.size()) break;
            if (n != needle.size()) continue;
            rank = 6;
        }
        ranked.emplace_back(rank,needle.empty() ? 0 : name.size(),entries[i].name,i);
    }
    limit = std::min(limit,ranked.size());
    std::partial_sort(ranked.begin(),ranked.begin()+limit,ranked.end());
    std::vector<Entry> result;
    for (std::size_t i = 0; i < limit; ++i) result.push_back(entries[std::get<3>(ranked[i])]);
    return result;
}

}  // namespace agent_world::references
