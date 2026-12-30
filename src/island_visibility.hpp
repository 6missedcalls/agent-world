#pragma once

#include "characters.hpp"
#include "island_preferences.hpp"

#include <algorithm>
#include <fstream>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace agent_world {

// Manual visibility belongs to one idle spell in this window. A new turn
// (even if completed between frames) or a move clears the override.
class IdleCharacters {
public:
    void update(const Snapshot& snapshot, int minutes, std::int64_t now) {
        if (minutes != minutes_) {
            entries_.clear();
            minutes_ = minutes;
        }
        if (!opened_) opened_ = now;
        now_ = now;
        next_ = 0;
        decltype(entries_) entries;
        for (const auto& a : snapshot.agents) {
            if (!eligible(a)) continue;
            const auto since = a.last_event_ms > 0 ? std::min(a.last_event_ms,now) : opened_;
            if (!a.character_id.empty()) {
                auto& entry = entries[a.character_id];
                entry.project = a.project;
                entry.event = a.last_event_ms;
                const auto previous = entries_.find(a.character_id);
                if (previous != entries_.end() && previous->second.project == entry.project &&
                    previous->second.event == entry.event) entry.manual = previous->second.manual;
                entry.hidden = entry.manual.value_or(expired(since));
                if (entry.manual) continue;
            }
            if (minutes_ > 0 && !expired(since)) {
                const auto deadline = since + minutes_ * 60000;
                if (!next_ || deadline < next_) next_ = deadline;
            }
        }
        entries_.swap(entries);
    }

    bool due(std::int64_t now) const { return next_ && now >= next_; }
    std::optional<bool> hidden(const std::string& id) const {
        const auto it = entries_.find(id);
        if (it == entries_.end()) return {};
        return it->second.hidden;
    }
    bool hidden(const Agent& a) const {
        if (!eligible(a)) return false;
        if (!a.character_id.empty()) return hidden(a.character_id).value_or(false);
        return expired(a.last_event_ms > 0 ? a.last_event_ms : opened_);
    }
    void toggle(const std::string& id) {
        const auto it = entries_.find(id);
        if (it == entries_.end()) return;
        auto& entry = it->second;
        entry.hidden = !entry.hidden;
        entry.manual = entry.hidden;
    }

private:
    static bool eligible(const Agent& a) {
        return a.status == Status::idle && a.activity == Activity::ordinary && !a.native_children;
    }
    bool expired(std::int64_t since) const {
        return minutes_ == 0 || (minutes_ > 0 && now_ - since >= minutes_ * 60000);
    }
    struct Entry {
        std::string project;
        std::int64_t event = 0;
        std::optional<bool> manual;
        bool hidden = false;
    };
    std::unordered_map<std::string,Entry> entries_;
    int minutes_ = -1;
    std::int64_t opened_ = 0, now_ = 0, next_ = 0;
};

// Window-only preferences. Hooks, sessions, jobs and project files stay untouched.
class IslandVisibility {
public:
    explicit IslandVisibility(const std::filesystem::path& directory)
        : IslandVisibility(directory / "island-visibility", PrivacyOnly{}) {
        std::ifstream idle_file(directory / "idle-characters");
        int minutes;
        if (idle_file >> minutes && valid_minutes(minutes) && (idle_file >> std::ws).eof())
            idle_minutes_ = minutes;
        // Only an explicit saved opt-in enables adult animations. A corrupt
        // preference must not disturb project privacy or the idle timeout.
        std::ifstream adult_file(directory / "adult-mode");
        std::string value;
        adult_file.width(3);
        adult_mode_ = adult_file >> value && value == "on" &&
                      (adult_file >> std::ws).eof() && !adult_file.bad();
    }

    // A second window may have started Solo, hidden a project or repaired
    // a broken preferences file. Preserve the local idle overrides.
    bool refresh() {
        IslandVisibility next(file_, PrivacyOnly{});
        if (same_map(next)) return false;
        // Narrowing is always safe. A different Solo, a removed file or
        // any newly visible island must be approved in this window first.
        review_ = !next.locked_ && (locked() || !permits(next));
        hidden_ = std::move(next.hidden_);
        solo_ = next.solo_;
        locked_ = next.locked_;
        return true;
    }

    bool locked() const { return locked_ || review_; }
    bool restricted() const { return locked() || solo() || !hidden_.empty(); }
    bool solo() const { return !locked() && solo_.has_value(); }
    bool needs_review() const { return review_; }
    bool accept_change() {
        if (!review_) return false;
        island_storage::SaveLock lock(file_.parent_path()/"island-visibility.lock");
        if (!lock.held() || !same_map(IslandVisibility(file_, PrivacyOnly{}))) return false;
        review_ = false;
        return true;
    }

    IdleCharacters idle;
    int idle_minutes() const { return idle_minutes_; }
    bool set_idle_minutes(int minutes) {
        if (locked() || !valid_minutes(minutes) ||
            !save_option("idle-characters",std::to_string(minutes))) return false;
        idle_minutes_ = minutes;
        return true;
    }

    bool adult_mode() const { return !locked() && adult_mode_; }
    bool set_adult_mode(bool enabled) {
        if (locked() || enabled == adult_mode_ ||
            !save_option("adult-mode",enabled ? "on" : "off")) return false;
        adult_mode_ = enabled;
        return true;
    }

    bool visible(const std::string& root) const {
        if (locked()) return false;
        if (root.empty()) return true; // New characters must be draggable before placement.
        const auto key = island_key(root);
        return solo_ ? *solo_ == key : !hidden_.count(key);
    }

    bool set_hidden(const std::string& root, bool hide) {
        if (locked() || solo_ || root.empty()) return false;
        auto next = hidden_;
        if (hide) next.insert(island_key(root));
        else next.erase(island_key(root));
        return save(next, {});
    }

    bool start_solo(const std::string& root) {
        return !root.empty() && visible(root) && save(hidden_,island_key(root));
    }
    bool end_solo() { return solo() && save(hidden_,{}); }
    bool reset() { return locked_ && save({},{}); }

    // Project the roster as well as the map so a hidden portrait cannot be
    // clicked, dragged, reached via reporting or reopened from the watch bar.
    std::shared_ptr<const CharacterState> roster(std::shared_ptr<const CharacterState> source) const {
        if (!locked() && !solo_ && hidden_.empty()) return source;
        auto out = std::make_shared<CharacterState>();
        out->worker_limit = source->worker_limit;
        out->content_version = source->content_version;
        out->storage_error = source->storage_error;
        std::unordered_set<std::string> ids;
        for (const auto& p : source->projects)
            if (visible(p.root)) out->projects.push_back(p);
        for (const auto& c : source->characters) {
            if (!visible(c.project)) continue;
            out->characters.push_back(c);
            ids.insert(c.id);
        }
        for (const auto& e : source->exchanges)
            if (ids.count(e.from) && ids.count(e.to)) out->exchanges.push_back(e);
        return out;
    }

private:
    struct PrivacyOnly {};
    IslandVisibility(const std::filesystem::path& file, PrivacyOnly) : file_(file) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(file_,error);
        if (status.type()==std::filesystem::file_type::not_found) return;
        // A corrupt or unreadable preference must never expose the whole map.
        locked_ = true;
        if (!std::filesystem::is_regular_file(status)) return;
        std::ifstream in(file_);
        std::string header, mode, end;
        std::uint64_t key;
        std::size_t count;
        if (!(in >> header >> mode) || header != "AW1") return;
        if (mode == "solo") {
            if (!(in >> key)) return;
            solo_ = key;
        } else if (mode != "map") return;
        if (!(in >> count)) return;
        for (std::size_t i = 0; i < count; ++i) {
            if (!(in >> key) || !hidden_.insert(key).second || solo_ == key) return;
        }
        if (!(in >> end) || end != "end" || !(in >> std::ws).eof() || in.bad()) return;
        locked_ = false;
    }

    bool same_map(const IslandVisibility& other) const {
        return locked_ == other.locked_ && solo_ == other.solo_ && hidden_ == other.hidden_;
    }
    bool permits(const IslandVisibility& next) const {
        if (solo_) return next.solo_ == solo_;
        if (next.solo_) return !hidden_.count(*next.solo_);
        return std::includes(next.hidden_.begin(),next.hidden_.end(),hidden_.begin(),hidden_.end());
    }

    bool save_option(const char* name, const std::string& value) const {
        island_storage::SaveLock lock(file_.parent_path()/"island-visibility.lock");
        return lock.held() && island_storage::replace(file_.parent_path()/name, value+"\n");
    }
    static bool valid_minutes(int n) {
        return n == -1 || n == 0 || n == 1 || n == 5 || n == 15 || n == 30;
    }
    int idle_minutes_ = 5;
    bool adult_mode_ = false;
    using Keys = std::set<std::uint64_t>;
    bool save(const Keys& hidden, std::optional<std::uint64_t> solo) {
        // Never overwrite another window's decision with a stale full map.
        // Compare and atomically replace under the same cross-process lock.
        island_storage::SaveLock lock(file_.parent_path()/"island-visibility.lock");
        if (!lock.held() || !same_map(IslandVisibility(file_, PrivacyOnly{}))) return false;
        std::ostringstream out;
        out << "AW1 " << (solo ? "solo " + std::to_string(*solo) : "map") << '\n';
        out << hidden.size() << '\n';
        for (const auto key : hidden) out << key << '\n';
        out << "end\n";
        // Older viewers do not take the lock. Never share their staging file.
        auto temp = file_;
        temp += ".tmp." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        if (!out || !island_storage::replace(file_,out.str(),temp)) return false;
        hidden_ = hidden;
        solo_ = solo;
        locked_ = false;
        return true;
    }

    std::filesystem::path file_;
    Keys hidden_;
    std::optional<std::uint64_t> solo_;
    bool locked_ = false;
    bool review_ = false;
};

} // namespace agent_world
