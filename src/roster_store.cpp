#include "roster_store.hpp"
#include "state_lock.hpp"

#include "character_data.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <fstream>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace agent_world::roster {
namespace fs = std::filesystem;

Store::Store(const fs::path& directory)
    : lock_(std::make_unique<StateLock>(directory, "characters.lock")), file_(directory / "characters.json") {}

Store::~Store() = default;

bool Store::try_acquire() {
    if (!writable_) writable_ = lock_->acquire();
    return writable_;
}

fs::file_time_type Store::modified(std::error_code& error) const {
    return fs::last_write_time(file_, error);
}

bool Store::save(const CharacterState& state) const {
    if (!writable_) return false;
    const auto json = encode_roster(state);
    if (json.empty()) return false;
#ifdef _WIN32
    auto temporary = file_;
    temporary += "." + new_id();
    const auto handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool complete = json.size() <= MAXDWORD &&
        WriteFile(handle, json.data(), static_cast<DWORD>(json.size()), &written, nullptr) && written == json.size();
    const bool saved = CloseHandle(handle) && complete &&
        MoveFileExW(temporary.c_str(), file_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!saved) DeleteFileW(temporary.c_str());
    return saved;
#else
    std::string temporary = file_.string() + ".XXXXXX";
    const int fd = mkstemp(temporary.data());
    if (fd < 0) return false;
    const auto* bytes = json.data();
    std::size_t written = 0;
    while (written < json.size()) {
        const auto count = write(fd, bytes + written, json.size() - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        written += static_cast<std::size_t>(count);
    }
    const bool closed = close(fd) == 0;
    const bool saved = closed && written == json.size() && rename(temporary.c_str(), file_.c_str()) == 0;
    if (!saved) unlink(temporary.c_str());
    return saved;
#endif
}

CharacterState Store::read() const {
    if (!fs::exists(file_)) return {};
    // Size the opened file, not its path. An observer can race an atomic
    // replacement. Read into one allocation even for multi-project rosters.
    std::ifstream input(file_, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Could not open the saved roster.");
    const std::streamoff length = input.tellg();
    std::string bytes;
    if (length < 0 || static_cast<std::uintmax_t>(length) > bytes.max_size() ||
        length > (std::numeric_limits<std::streamsize>::max)())
        throw std::runtime_error("Invalid saved roster size.");
    bytes.resize(static_cast<std::size_t>(length));
    if (!input.seekg(0).read(bytes.data(), static_cast<std::streamsize>(length)))
        throw std::runtime_error("Could not read the saved roster.");
    input.close();  // Allow atomic replacement during recovery on Windows.
    auto state = decode_roster(bytes);
    if (!writable_) return state;

    // Holding the writer lock proves that no previous runner owns these jobs.
    // Don't repeat a prompt that may already have changed the project.
    bool recovered = false;
    for (auto& character : state.characters) {
        if (!character.queued) continue;
        character.queued = false;
        tell(character, "Agent World", "The previous run was interrupted. Review the work before continuing.");
        recovered = true;
    }
    if (recovered && !save(state)) {
        state.save_pending = true;
        state.storage_error = "Could not save the recovered roster. Retrying automatically.";
    }
    return state;
}

}  // namespace agent_world::roster
