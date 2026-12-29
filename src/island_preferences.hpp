#pragma once

#include "pets/companion.hpp"

#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace agent_world {

// Use the same stable key for each full project root across all local preferences.
inline std::uint64_t island_key(const std::string& root) {
    std::uint64_t id=14695981039346656037ull;
    for (unsigned char byte : root) id=(id^byte)*1099511628211ull;
    return id;
}

namespace island_storage {
// Always lock the same file across atomic replacements. Closing the
// descriptor releases the lock, including when a viewer exits unexpectedly.
class SaveLock {
    int fd = -1;
public:
    explicit SaveLock(const std::filesystem::path& file) {
        for (int i=0; i<4; ++i) {
            if (i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
#ifdef _WIN32
            const auto error = _wsopen_s(&fd,file.c_str(),_O_RDWR|_O_CREAT|_O_NOINHERIT,
                                         _SH_DENYRW,_S_IREAD|_S_IWRITE);
            if (error!=EACCES) return;
#else
            fd = ::open(file.c_str(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
            if (fd<0 || !::flock(fd,LOCK_EX|LOCK_NB)) return;
            ::close(fd);
            fd = -1;
#endif
        }
    }
    SaveLock(const SaveLock&) = delete;
    SaveLock& operator=(const SaveLock&) = delete;
    bool held() const { return fd>=0; }
    ~SaveLock() {
#ifdef _WIN32
        if (held()) _close(fd);
#else
        if (held()) ::close(fd);
#endif
    }
};

inline bool replace(const std::filesystem::path& file, const std::string& data,
                    std::filesystem::path temp = {}) {
    if (temp.empty()) {
        temp = file;
        temp += ".tmp";
    }
    std::error_code error;
    const auto status = std::filesystem::symlink_status(temp,error);
    if (status.type()!=std::filesystem::file_type::not_found &&
        !std::filesystem::is_regular_file(status)) return false;
    std::ofstream out(temp,std::ios::binary);
    out << data;
    out.close();
    if (out) {
        std::filesystem::rename(temp,file,error);
        if (!error) return true;
    }
    std::filesystem::remove(temp,error);
    return false;
}

} // namespace island_storage

// The runner and hooks don't need to know about cosmetic settings.
class IslandPreferences {
public:
    explicit IslandPreferences(const std::filesystem::path& directory) : directory_(directory) {}

    IslandStyle get(const std::string& root) {
        auto [it,first]=styles_.try_emplace(root,IslandStyle::meadow);
        if (first) {
            std::string token;
            std::ifstream in(path(root));
            if (in >> token && token=="neon") it->second=IslandStyle::neon;
        }
        return it->second;
    }

    bool set(const std::string& root,IslandStyle style) {
        styles_[root]=style;
        std::ofstream out(path(root));
        out << (style==IslandStyle::neon?"neon":"meadow") << '\n';
        out.close();
        return out.good();
    }

    struct Pet {
        unsigned stage = 0;
        double played = -10;
        bool upgraded = false;
    };

    Pet pet(const std::string& root) {
        auto [it,first] = pets_.try_emplace(root);
        if (first) {
            std::ifstream in(path(root).replace_extension(".companion"));
            unsigned stage;
            if (in >> stage && stage <= 3) it->second.stage = stage;
        }
        return it->second;
    }

    // Keep the existing style file compatible with older builds. No provider
    // or message data is stored in this cosmetic preference.
    bool play(const std::string& root, bool upgrade, double now) {
        auto current = pet(root);
        if (upgrade && current.stage < 3) {
            island_storage::SaveLock lock(directory_/"companions.lock");
            if (!lock.held()) return false;
            auto file = path(root);
            file.replace_extension(".companion");
            // A second window may already have crowned this pet.
            std::error_code error;
            const auto status = std::filesystem::symlink_status(file,error);
            unsigned stage = 0;
            if (status.type()!=std::filesystem::file_type::not_found &&
                (!std::filesystem::is_regular_file(status) || !(std::ifstream(file) >> stage) || stage>3))
                return false;
            if (stage > current.stage) current.stage = stage;
            else if (!island_storage::replace(file,std::to_string(++current.stage)+"\n")) return false;
        }
        current.played = now;
        current.upgraded = upgrade;
        pets_[root] = current;
        return true;
    }

    bool restore_collection(const std::string& root, Companion& pet) {
        return update(root,pet,Action::restore);
    }

    bool prestige(const std::string& root, Companion& pet) {
        return pet.can_prestige() && update(root,pet,Action::prestige);
    }

    bool equip_variant(const std::string& root, Companion& pet, unsigned index) {
        return pet.stage>0 && update(root,pet,Action::equip,index);
    }

    bool equip_flourish(const std::string& root, Companion& pet, unsigned level) {
        return pet.stage==3 && update(root,pet,Action::flourish,level);
    }

    bool equip_form(const std::string& root, Companion& pet, unsigned level) {
        return pet.stage==3 && update(root,pet,Action::form,level);
    }

private:
    struct Collection {
        std::uint64_t xp = 0;
        unsigned rank = 0, variant = 0, flourish = 0, form = 0;
        std::filesystem::file_time_type modified{};

        std::string encode() const {
            // Keep automatic evolution saves readable by earlier viewers.
            const auto fields=std::to_string(xp)+" "+std::to_string(rank)+" "+
                              std::to_string(variant)+" "+std::to_string(flourish);
            return form ? "AW2 "+fields+" "+std::to_string(form)+"\n" : "AW1 "+fields+"\n";
        }
        bool load(const std::filesystem::path& file) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(file,error);
            if (status.type()==std::filesystem::file_type::not_found) return true;
            if (!std::filesystem::is_regular_file(status)) return false;
            std::ifstream in(file,std::ios::binary);
            char bytes[64];
            in.read(bytes,sizeof bytes);
            if (!in.eof() || in.bad()) return false;
            std::istringstream row(std::string(bytes,static_cast<std::size_t>(in.gcount())));
            std::string header;
            // A strict round trip rejects truncated saves and signed numbers
            // that stream extraction would otherwise wrap to unsigned values.
            if (!(row >> header >> xp >> rank >> variant >> flourish) ||
                (header=="AW2" && !(row >> form)) || row.str()!=encode() ||
                rank>xp/Companion::max_xp || !variant_unlocked(variant,xp,rank)) return false;
            Companion saved{true};
            apply(saved);
            return saved.flourish_unlocked(flourish) && saved.form_unlocked(form);
        }
        void apply(Companion& pet) const {
            pet.replies = std::max(pet.lifetime_xp(),xp);
            pet.prestige = rank;
            pet.variant = variant;
            pet.flourish = flourish;
            pet.form = form;
        }
    };

    enum class Action { restore, prestige, equip, flourish, form };
    bool update(const std::string& root, Companion& pet, Action action, unsigned index=0) {
        if (root.empty() || !pet.present) return false;
        auto file = path(root);
        file.replace_extension(".collection");
        std::error_code error;
        // Snapshot rebuilds with no new replies need at most one stat call.
        // Keep the last verified unlocks visible even if the next read fails.
        const auto cached = collections_.find(root);
        if (action==Action::restore) {
            if (cached!=collections_.end()) {
                cached->second.apply(pet);
                if (pet.lifetime_xp()==cached->second.xp &&
                    std::filesystem::last_write_time(file,error)==cached->second.modified && !error) return true;
            } else if (!pet.lifetime_xp() &&
                       std::filesystem::symlink_status(file,error).type()==std::filesystem::file_type::not_found) {
                Collection{}.apply(pet);
                return true;
            }
        }

        island_storage::SaveLock lock(directory_/"companions.lock");
        Collection saved;
        if (!lock.held() || !saved.load(file)) return false;
        if (cached!=collections_.end() && (saved.xp<cached->second.xp || saved.rank<cached->second.rank))
            return false;
        const auto confirmed = pet.prestige;
        saved.apply(pet);
        // A rejected request can still observe newer unlocks from another window.
        collections_[root] = saved;
        auto next = saved;
        next.xp = pet.lifetime_xp();
        if (action==Action::prestige) {
            // A stale confirmation must never spend the next rank's XP.
            if (confirmed!=saved.rank || !pet.can_prestige()) return false;
            ++next.rank;
        } else if (action==Action::equip) {
            if (!variant_unlocked(index,next.xp,next.rank)) return false;
            next.variant = index;
        } else if (action==Action::flourish) {
            if (!pet.flourish_unlocked(index)) return false;
            next.flourish = index;
        } else if (action==Action::form) {
            if (!pet.form_unlocked(index)) return false;
            next.form = index;
        }
        const bool changed = next.xp!=saved.xp || next.rank!=saved.rank ||
                             next.variant!=saved.variant || next.flourish!=saved.flourish ||
                             next.form!=saved.form;
        if (changed && !island_storage::replace(file,next.encode())) return false;
        next.apply(pet);
        next.modified = std::filesystem::last_write_time(file,error);
        if (!error) collections_[root] = next;
        return true;
    }

    std::filesystem::path path(const std::string& root) const {
        return directory_/("island-"+std::to_string(island_key(root))+".style");
    }
    std::filesystem::path directory_;
    std::unordered_map<std::string,IslandStyle> styles_;
    std::unordered_map<std::string,Pet> pets_;
    std::unordered_map<std::string,Collection> collections_;
};

} // namespace agent_world
