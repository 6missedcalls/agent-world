#pragma once

#include "path_utf8.hpp"
#include "world.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string_view>

namespace agent_world::references {

// One instance per scan or fresh hover. Never invoke a command, read project
// config or resolve gitdir pointers supplied by a project. An unreadable rule
// file or exhausted budget suppresses the result instead of revealing paths.
class GitIgnores {
    using Path = std::filesystem::path;
    struct Rule {
        std::string pattern;
        bool include, directory, anchored;
    };
    using Rules = std::vector<Rule>;
    Path base_;
    std::map<Path,Rules> cache_;
    Rules global_;
    std::size_t bytes_ = 256*1024, lines_ = 4096, work_ = 128*1024*1024;

    static auto status(const Path& path) {
        std::error_code error;
        auto result = std::filesystem::symlink_status(path,error);
        if (error && result.type()!=std::filesystem::file_type::not_found) throw Unavailable{};
        return result;
    }

    static unsigned char fold(unsigned char c) {
#if defined(_WIN32) || defined(__APPLE__)
        if (c>='A' && c<='Z') return c+'a'-'A';
#endif
        return c;
    }

    void load(const Path& path, Rules& rules) {
        const auto type = status(path);
        if (!std::filesystem::exists(type)) return;
        if (!std::filesystem::is_regular_file(type)) throw Unavailable{};
        std::ifstream input(path,std::ios::binary);
        if (!input) throw Unavailable{};
        std::string data(std::min<std::size_t>(65536,bytes_)+1,'\0');
        input.read(data.data(),static_cast<std::streamsize>(data.size()));
        if (!input.eof() || input.bad()) throw Unavailable{};
        data.resize(static_cast<std::size_t>(input.gcount()));
        bytes_ -= data.size();
        if (data.find('\0')!=data.npos) throw Unavailable{};
        std::string_view rest(data);
        if (rest.substr(0,3)=="\xef\xbb\xbf") rest.remove_prefix(3);
        while (!rest.empty()) {
            if (!lines_) throw Unavailable{};
            --lines_;
            const auto end = rest.find('\n');
            auto row = rest.substr(0,end);
            rest.remove_prefix(end==rest.npos ? rest.size() : end+1);
            if (!row.empty() && row.back()=='\r') row.remove_suffix(1);
            if (row.empty() || row.front()=='#') continue;
            while (!row.empty() && row.back()==' ') {
                auto i = row.size()-1;
                while (i && row[i-1]=='\\') --i;
                if ((row.size()-1-i)%2) break;
                row.remove_suffix(1);
            }
            if (row.empty()) continue;
            const bool include = row.front()=='!';
            if (include) row.remove_prefix(1);
            if (row.empty()) continue;
            const bool directory = row.back()=='/';
            if (directory) row.remove_suffix(1);
            const bool anchored = row.find('/')!=row.npos;
            if (!row.empty() && row.front()=='/') row.remove_prefix(1);
            if (!row.empty()) rules.push_back({std::string(row),include,directory,anchored});
        }
    }

    const Rules& rules_for(const Path& dir) {
        auto [it,fresh] = cache_.try_emplace(dir);
        auto& rules = it->second;
        if (fresh) {
            if (dir==base_) rules.swap(global_);
            const auto git = dir/".git";
            if (std::filesystem::is_directory(status(git))) {
                if (std::filesystem::is_symlink(status(git/"info"))) throw Unavailable{};
                load(git/"info/exclude",rules);
            }
            load(dir/".gitignore",rules);
        }
        return rules;
    }

    static unsigned char literal(std::string_view pattern, std::size_t& pos) {
        if (pattern[pos]=='\\' && ++pos==pattern.size()) throw Unavailable{};
        return fold(pattern[pos++]);
    }

    static std::bitset<256> bracket(std::string_view pattern, std::size_t& pos) {
        std::bitset<256> chars;
        bool invert = pos<pattern.size() && (pattern[pos]=='!' || pattern[pos]=='^');
        if (invert) ++pos;
        const auto first = pos;
        while (pos<pattern.size()) {
            if (pos!=first && pattern[pos]==']') {
                ++pos;
                return invert ? ~chars : chars;
            }
            if (pattern.substr(pos,2)=="[:") throw Unavailable{};
            auto low = literal(pattern,pos);
            auto high = low;
            if (pos+1<pattern.size() && pattern[pos]=='-' && pattern[pos+1]!=']') {
                ++pos;
                high = literal(pattern,pos);
            }
            for (unsigned n=low; n<=high; ++n) chars.set(n);
        }
        throw Unavailable{};
    }

    // Dynamic programming over prefixes avoids recursive wildcard backtracking.
    // A whole **/ component consumes zero or more complete directories.
    bool matches(std::string_view pattern, std::string_view name) {
        if (name.size()>4096 || (pattern.size()+1)*(name.size()+1)>work_) throw Unavailable{};
        work_ -= (pattern.size()+1)*(name.size()+1);
        if (pattern.find_first_of("*?[\\")==pattern.npos)
            return pattern.size()==name.size() && std::equal(name.begin(),name.end(),pattern.begin(),
                [](char a,char b) { return fold(a)==fold(b); });
        std::array<bool,4097> matched;
        matched[0]=true;
        std::fill_n(matched.begin()+1,name.size(),false);
        for (std::size_t pos=0; pos<pattern.size();) {
            const auto start = pos;
            if (pattern[pos]=='*') {
                while (pos<pattern.size() && pattern[pos]=='*') ++pos;
                const bool deep = pos-start>=2 && (!start || pattern[start-1]=='/') &&
                                  (pos==pattern.size() || pattern[pos]=='/');
                if (deep && pos<pattern.size()) {
                    ++pos;
                    bool prior = false;
                    for (std::size_t i=0; i<name.size(); ++i) {
                        prior = prior || matched[i];
                        if (name[i]=='/' && prior) matched[i+1]=true;
                    }
                } else {
                    for (std::size_t i=0; i<name.size(); ++i)
                        if (matched[i] && (deep || name[i]!='/')) matched[i+1]=true;
                }
            } else {
                std::bitset<256> chars;
                if (pattern[pos]=='?') { ++pos; chars.set(); chars.reset('/'); }
                else if (pattern[pos]=='[') { ++pos; chars=bracket(pattern,pos); chars.reset('/'); }
                else chars.set(literal(pattern,pos));
                for (auto i=name.size(); i>0; --i)
                    matched[i]=matched[i-1] && chars[fold(name[i-1])];
                matched[0]=false;
            }
        }
        return matched[name.size()];
    }

public:
    struct Unavailable {};

    explicit GitIgnores(const Path& root) : base_(root) {
        for (auto dir=root; !dir.empty(); dir=dir.parent_path()) {
            if (std::filesystem::exists(status(dir/".git"))) { base_=dir; break; }
            if (dir==dir.root_path()) break;
        }
#ifdef _WIN32
        const auto xdg = _wgetenv(L"XDG_CONFIG_HOME");
#else
        const auto xdg = std::getenv("XDG_CONFIG_HOME");
#endif
        auto config = xdg ? Path(xdg) : Path{};
        if (!config.is_absolute()) config=home_directory()/".config";
        if (config.is_absolute()) load(config/"git/ignore",global_);
    }

    // Parents are checked before descending. Excluded folders cannot be
    // reopened by an exception for a file somewhere underneath them.
    bool allows(const Path& path, bool directory) {
        const auto leaf = path_utf8(path.filename());
        std::string relative = leaf;
        for (auto dir=path.parent_path(); ; dir=dir.parent_path()) {
            const auto& rules = rules_for(dir);
            for (auto rule=rules.rbegin(); rule!=rules.rend(); ++rule) {
                if ((!rule->directory || directory) && matches(rule->pattern,rule->anchored ? relative : leaf))
                    return rule->include;
            }
            if (dir==base_) return true;
            if (dir.empty() || dir==dir.root_path()) return false;
            relative = path_utf8(dir.filename()) + "/" + relative;
        }
    }

    bool allows_tree(Path dir) {
        while (dir!=base_) {
            if (dir.empty() || dir==dir.root_path() || !allows(dir,true)) return false;
            dir=dir.parent_path();
        }
        return true;
    }
};

}  // namespace agent_world::references
