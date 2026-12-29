#include "character_wire.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#include <stdexcept>

namespace agent_world::wire {
namespace fs = std::filesystem;
namespace {

sockaddr_un address(const fs::path& directory) {
    sockaddr_un addr{};
    auto path = directory / "runner.sock";
    if (path.string().size() >= sizeof(addr.sun_path)) {
        // Deep custom state directories can exceed Darwin's sun_path limit.
        // Use the per-user macOS temporary directory with a stable directory ID.
        struct stat info{}, tmp{};
        fs::path base = value(NSTemporaryDirectory());
        if (stat(directory.c_str(), &info) || stat(base.c_str(), &tmp) ||
            tmp.st_uid != geteuid() || (tmp.st_mode & 0077))
            throw std::runtime_error("No private location for the runner socket.");
        path = base / ("aw-" + std::to_string(info.st_dev) + "-" + std::to_string(info.st_ino) + ".sock");
    }
    if (path.string().size() >= sizeof(addr.sun_path))
        throw std::runtime_error("Runner socket path is too long.");
    addr.sun_family = AF_UNIX;
    addr.sun_len = sizeof(addr);
    std::strcpy(addr.sun_path, path.c_str());
    return addr;
}

bool transfer(int fd, void* buffer, size_t bytes, bool sending, Deadline until) {
    auto* data = static_cast<char*>(buffer);
    while (bytes > 0) {
        // A trickle of bytes must not restart the timeout after each read.
        const auto left = until - std::chrono::steady_clock::now();
        if (left <= decltype(left)::zero()) return false;
        pollfd event{fd, static_cast<short>(sending ? POLLOUT : POLLIN), 0};
        const int ready = poll(&event, 1, static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(left).count()));
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) return false;
        const auto count = sending ? send(fd, data, bytes, MSG_DONTWAIT) : recv(fd, data, bytes, MSG_DONTWAIT);
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (count <= 0) return false;
        data += count;
        bytes -= count;
    }
    return true;
}

}  // namespace

bool prepare_peer(int fd) {
    uid_t uid;
    gid_t gid;
    int enabled = 1;
    timeval timeout{1, 0};
    return getpeereid(fd, &uid, &gid) == 0 && uid == geteuid() &&
        fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0;
}

int connect_runner(const fs::path& directory) {
    auto addr = address(directory);
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (!connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) && prepare_peer(fd)) return fd;
    close(fd);
    return -1;
}

// The runner holds runner.lock throughout socket creation and cleanup.
void remove_socket(const fs::path& directory) {
    auto addr = address(directory);
    struct stat st{};
    if (!lstat(addr.sun_path, &st) && S_ISSOCK(st.st_mode) && st.st_uid == geteuid())
        unlink(addr.sun_path);
}

int listen_for_windows(const fs::path& directory) {
    auto addr = address(directory);
    remove_socket(directory);
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (!fcntl(fd, F_SETFD, FD_CLOEXEC) &&
        !bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) &&
        !chmod(addr.sun_path, 0600) && !listen(fd, 8)) return fd;
    close(fd);
    return -1;
}

NSDictionary* receive(int fd, std::size_t max_bytes, Deadline until) {
    uint32_t size = 0;
    if (!transfer(fd, &size, sizeof(size), false, until) || !size || ntohl(size) > max_bytes) return nil;
    NSMutableData* data = [NSMutableData dataWithLength:ntohl(size)];
    if (!transfer(fd, data.mutableBytes, data.length, false, until)) return nil;
    id root = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    return [root isKindOfClass:NSDictionary.class] ? root : nil;
}

bool transmit(int fd, NSDictionary* message, Deadline until) {
    NSData* data = [NSJSONSerialization dataWithJSONObject:message options:0 error:nil];
    if (!data || data.length > UINT32_MAX) return false;
    uint32_t size = htonl(static_cast<uint32_t>(data.length));
    return transfer(fd, &size, sizeof(size), true, until) &&
        transfer(fd, const_cast<void*>(data.bytes), data.length, true, until);
}

}  // namespace agent_world::wire
