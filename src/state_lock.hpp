#pragma once

#include "world.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <stdexcept>

namespace agent_world {

// State files have separate process locks. Verify the private directory before opening a lock.
struct StateLock {
    explicit StateLock(const std::filesystem::path& directory, const char* file) {
        World state_directory(directory);
        const auto path = directory / file;
#ifdef _WIN32
        handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
#else
        fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0)
#endif
            throw std::runtime_error("Cannot open the state lock.");
    }
    StateLock(const StateLock&) = delete;
    StateLock& operator=(const StateLock&) = delete;
    ~StateLock() {
#ifdef _WIN32
        CloseHandle(handle);
#else
        close(fd);
#endif
    }
    bool acquire() {
#ifdef _WIN32
        OVERLAPPED offset{};
        if (LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &offset)) return true;
        if (GetLastError() == ERROR_LOCK_VIOLATION) return false;
#else
        if (flock(fd, LOCK_EX | LOCK_NB) == 0) return true;
        if (errno == EWOULDBLOCK) return false;
#endif
        throw std::runtime_error("Cannot lock local state.");
    }
private:
#ifdef _WIN32
    HANDLE handle;
#else
    int fd;
#endif
};

}  // namespace agent_world
