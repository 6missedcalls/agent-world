#pragma once

#import <Foundation/Foundation.h>
#include "characters.hpp"
#include <sys/socket.h>
#include <chrono>
#include <sys/un.h>

namespace agent_world::wire {

// Saved rosters contain a recovery marker. Only the runner can attest to
// which turns are actually queued or running.
// The live viewer only needs one bounded page (the selected character's
// rolling history). On disk all histories are always retained.
NSDictionary* encode(const CharacterState& state, bool live, const std::string& history_id = {});
inline constexpr int protocol = 2;
using Deadline = std::chrono::steady_clock::time_point;
inline Deadline deadline() { return std::chrono::steady_clock::now() + std::chrono::seconds(1); }
CharacterState decode(NSDictionary* root, bool live);

NSDictionary* appearance(Appearance look);
Appearance appearance(NSDictionary* fields);
NSString* ns(const std::string& str);
std::string value(id item);

int connect_runner(const std::filesystem::path& directory);
int listen_for_windows(const std::filesystem::path& directory);
void remove_socket(const std::filesystem::path& directory);
bool prepare_peer(int fd);
NSDictionary* receive(int fd, std::size_t max_bytes, Deadline until = deadline());
bool transmit(int fd, NSDictionary* message, Deadline until = deadline());

// Capture the mapped executable, even if a rebuild has since replaced the
// file on disk. Only an explicit desktop verification requests these fields.
inline NSDictionary* peer_identity(int fd) {
    pid_t pid{};
    uuid_t uuid{};
    socklen_t pid_size = sizeof(pid), uuid_size = sizeof(uuid);
    if (getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &pid, &pid_size) ||
        getsockopt(fd, SOL_LOCAL, LOCAL_PEERUUID, uuid, &uuid_size) ||
        pid_size != sizeof(pid) || uuid_size != sizeof(uuid) || pid <= 0) return nil;
    return @{@"pid":@(pid), @"uuid":[[NSUUID alloc] initWithUUIDBytes:uuid].UUIDString};
}

}  // namespace agent_world::wire
