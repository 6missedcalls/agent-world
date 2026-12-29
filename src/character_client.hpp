#pragma once

#include "characters.hpp"
#include <future>

namespace agent_world {

#ifdef AGENT_WORLD_PORTABLE
// The portable viewer uses the same background roster workers directly.
using CharacterClient = Characters;
#else
// The window owns a connection, never an active provider turn.
class CharacterClient {
public:
    explicit CharacterClient(const std::filesystem::path& directory,
                             const std::filesystem::path& helper = {});
    ~CharacterClient();

    std::shared_ptr<const CharacterState> snapshot() const;
    bool ready_for_restart() const;
    void observe(std::string history_id);
    std::future<std::string> create(std::string name, const CharacterModel& model, bool orchestrator,
                       Appearance appearance);
    std::future<std::string> restyle(const std::string& id, Appearance appearance);
    std::future<std::string> add_project(const std::filesystem::path& path);
    std::future<std::string> place(const std::string& id, const std::string& project);
    std::future<std::string> assign(const std::string& id, const CharacterPlacement& expected,
                                    const std::string& recipient);
    std::future<std::string> linked_chat(const std::string& project) const;
    std::future<std::string> send(const std::string& id, const CharacterPlacement& expected,
                                  std::string prompt, bool delegate, bool roster = false);
    std::future<std::string> duplicate(const std::string& id);
    std::future<std::string> set_worker_limit(unsigned limit);
    std::future<std::string> report_latest(const std::string& id, const CharacterPlacement& expected);

private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
};

#endif
}  // namespace agent_world
