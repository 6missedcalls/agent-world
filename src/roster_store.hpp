#pragma once

#include "characters.hpp"

#include <filesystem>
#include <memory>
#include <system_error>

namespace agent_world { struct StateLock; }

namespace agent_world::roster {

// A second window may read the roster while a runner finishes. Only the
// lock owner may write it or recover interrupted jobs.
class Store {
public:
    explicit Store(const std::filesystem::path& directory);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    bool try_acquire();
    CharacterState read() const;
    bool save(const CharacterState& state) const;
    std::filesystem::file_time_type modified(std::error_code& error) const;

private:
    std::unique_ptr<StateLock> lock_;
    std::filesystem::path file_;
    bool writable_ = false;
};

}  // namespace agent_world::roster
