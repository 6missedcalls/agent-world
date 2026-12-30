#include "setup/profiles.hpp"

#include "providers/claude_hooks.hpp"
#include "providers/codex_hooks.hpp"
#include "utf8.hpp"
#include "path_utf8.hpp"

#include <sqlite3.h>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace agent_world::setup {
namespace {
namespace fs = std::filesystem;
using Args = std::initializer_list<std::string_view>;

constexpr std::size_t max_bytes = 4 * 1024 * 1024;

[[noreturn]] void invalid() {
    throw std::runtime_error("Check the provider settings for invalid JSON, duplicate keys or incompatible hooks.");
}

[[noreturn]] void io_error() {
    throw std::runtime_error("Could not safely read or update the provider settings. Check file permissions.");
}

// Use the same SQLite library as the relay. No profile contents enter the
// world's database, logs or on-disk temporary tables.
class Query {
public:
    Query(sqlite3* db, const char* sql, Args args) {
        sqlite3_stmt* stmt = nullptr;
        const int result = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
        statement_.reset(stmt);
        if (result != SQLITE_OK)
            throw std::runtime_error("Hook setup requires SQLite with JSON support.");
        int i = 0;
        for (const auto value : args)
            if (sqlite3_bind_text(stmt, ++i, value.data(), static_cast<int>(value.size()),
                                  SQLITE_TRANSIENT) != SQLITE_OK) invalid();
    }

    bool next() {
        const int result = sqlite3_step(statement_.get());
        if (result == SQLITE_ROW) return true;
        if (result != SQLITE_DONE) invalid();
        return false;
    }

    std::string text(int index = 0) const {
        const auto* bytes = sqlite3_column_text(statement_.get(), index);
        if (!bytes) return {};
        return {reinterpret_cast<const char*>(bytes),
                static_cast<std::size_t>(sqlite3_column_bytes(statement_.get(), index))};
    }

private:
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement_{nullptr, sqlite3_finalize};
};

std::string scalar(sqlite3* db, const char* sql, Args args) {
    Query query(db, sql, args);
    if (!query.next()) invalid();
    return query.text();
}

void validate(sqlite3* db, const std::string& json) {
    if (!valid_utf8(json) || json.find('\0') != std::string::npos ||
        scalar(db, "SELECT json_valid(?1)", {json}) != "1" ||
        scalar(db, "SELECT json_type(?1)", {json}) != "object") invalid();
    // Older SQLite builds truncate keys and command values at escaped NULs.
    for (std::size_t i = 0; (i = json.find('\\', i)) != std::string::npos; i += 2)
        if (json.compare(i, 6, "\\u0000") == 0) invalid();
    Query duplicate(db, "SELECT 1 FROM json_tree(?1) WHERE typeof(key)='text' "
                        "GROUP BY parent,key HAVING count(*)>1 LIMIT 1", {json});
    if (duplicate.next()) invalid();
    const auto hooks = scalar(db, "SELECT json_type(?1,'$.hooks')", {json});
    if (!hooks.empty() && hooks != "object") invalid();
}

// Only match the exact command we generated. Descending indices keep the
// remaining paths stable when several handlers share an array or a group.
constexpr auto owned_handlers = R"sql(
    SELECT e.key, e.fullkey, g.key, h.key
    FROM json_each(?1,'$.hooks') e
    JOIN json_each(CASE e.type WHEN 'array' THEN e.value ELSE '[]' END) g
    JOIN json_each(CASE g.type WHEN 'object' THEN g.value ELSE '{}' END,'$.hooks') h
    WHERE typeof(h.key)='integer' AND CASE WHEN h.type='object' THEN
        json_extract(h.value,'$.type')='command' AND json_type(h.value,'$.command')='text'
        AND json_extract(h.value,'$.command')=?2 END
    ORDER BY e.key, g.key DESC, h.key DESC
)sql";

std::string remove_empty(sqlite3* db, const std::string& json, const std::string& path,
                         const std::string& array) {
    return scalar(db, "SELECT CASE WHEN json_array_length(?1,?2)=0 THEN json_remove(?1,?3) ELSE ?1 END",
                  {json, array, path});
}

template<std::size_t N>
ProfileStatus edit(sqlite3* db, std::string& json, const provider::HookPolicy<N>& policy,
                   const std::string& command, ProfileAction action) {
    validate(db, json);
    ProfileStatus result;
    if (policy.provider == Provider::claude) {
        const auto flag = scalar(db, "SELECT json_type(?1,'$.disableAllHooks')", {json});
        result.blocked = !flag.empty() && flag != "false";
        if (result.blocked && action == ProfileAction::connect) action = ProfileAction::inspect;
    }
    std::set<std::string> found;
    Query handlers(db, owned_handlers, {json, command});
    unsigned removals = 0;
    while (handlers.next()) {
        found.insert(handlers.text());
        if (action != ProfileAction::disconnect) continue;
        // Bound repeated whole-document edits, even on corrupted profiles.
        if (++removals > 128) invalid();
        const std::string event = handlers.text(1);
        const auto group = event + "[" + handlers.text(2) + "]";
        const auto array = group + ".hooks";
        const auto handler = array + "[" + handlers.text(3) + "]";
        if (scalar(db, "SELECT json_extract(?1,?2)", {json, handler + ".command"}) != command) invalid();
        json = scalar(db, "SELECT json_remove(?1,?2)", {json, handler});
        json = remove_empty(db, json, group, array);
        json = remove_empty(db, json, event, event);
    }
    if (action == ProfileAction::disconnect) {
        result.changed = !found.empty();
        if (result.changed && scalar(db, "SELECT json_extract(?1,'$.hooks')", {json}) == "{}")
            json = scalar(db, "SELECT json_remove(?1,'$.hooks')", {json});
        return result;
    }

    std::string handler = scalar(db, "SELECT json_object('type','command','command',?1,'timeout',1)",
                                 {command});
#ifdef _WIN32
    if (policy.provider == Provider::claude)
        handler = scalar(db, "SELECT json_set(?1,'$.shell','powershell')", {handler});
#endif
    result.installed = true;
    for (const auto& rule : policy.rules) {
        const std::string name(rule.name);
        if (found.count(name)) continue;
        const std::string path = "$.hooks." + name;
        const auto type = scalar(db, "SELECT json_type(?1,?2)", {json, path});
        if (!type.empty() && type != "array") invalid();
        if (action == ProfileAction::inspect) {
            result.installed = false;
            continue;
        }
        // Create the array if needed, then append without changing any existing groups.
        json = scalar(db, "SELECT json_insert(json_insert(?1,?2,json_array()),?2||'[#]',"
                          "json_object('hooks',json_array(json(?3))))", {json, path, handler});
        result.changed = true;
    }
    result.partial = !result.installed && !found.empty();
    return result;
}

struct Original {
    std::string bytes;
    std::uint64_t device = 0;
    std::uint64_t inode = 0;
    unsigned mode = 0;
    bool exists = false;
};

struct Staging {
    fs::path path;
    ~Staging() {
        std::error_code ignored;
        if (!path.empty()) fs::remove(path, ignored);
    }
};

Original read_profile(const fs::path& path);

void check_unchanged(const fs::path& path, const Original& original) {
    const auto now = read_profile(path);
    if (now.exists != original.exists || now.device != original.device || now.inode != original.inode ||
        now.mode != original.mode || now.bytes != original.bytes)
        throw std::runtime_error("The provider settings changed during setup. Please try again.");
}

#ifndef _WIN32
struct File {
    int fd;
    ~File() { if (fd >= 0) ::close(fd); }
};

Original read_profile(const fs::path& path) {
    struct stat parent{};
    if (::lstat(path.parent_path().c_str(), &parent) != 0) {
        if (errno == ENOENT) return {};
        io_error();
    }
    if (!S_ISDIR(parent.st_mode) || parent.st_uid != ::geteuid()) io_error();
    File input{::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW)};
    if (input.fd < 0) {
        if (errno == ENOENT) return {};
        io_error();
    }
    struct stat info{};
    if (::fstat(input.fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != ::geteuid() ||
        info.st_size < 0 || static_cast<std::uint64_t>(info.st_size) > max_bytes) io_error();
    Original result;
    result.exists = true;
    result.device = info.st_dev;
    result.inode = info.st_ino;
    result.mode = info.st_mode & 0777;
    char buffer[8192];
    for (;;) {
        const auto count = ::read(input.fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) io_error();
        if (count == 0) break;
        result.bytes.append(buffer, static_cast<std::size_t>(count));
        if (result.bytes.size() > max_bytes) io_error();
    }
    return result;
}

void save(const fs::path& file, const Original& original, const std::string& bytes) {
    const auto parent = file.parent_path();
    fs::create_directories(parent.parent_path());
    if (::mkdir(parent.c_str(), 0700) != 0 && errno != EEXIST) io_error();
    check_unchanged(file, original);
    auto name = (parent / ".agent-world-XXXXXX").string();
    File output{::mkstemp(name.data())};
    if (output.fd < 0) io_error();
    Staging temp{name};
    if (::fcntl(output.fd, F_SETFD, FD_CLOEXEC) < 0) io_error();
    std::size_t done = 0;
    while (done < bytes.size()) {
        const auto written = ::write(output.fd, bytes.data() + done, bytes.size() - done);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) io_error();
        done += static_cast<std::size_t>(written);
    }
    if (::fchmod(output.fd, original.exists ? original.mode : 0600) || ::fsync(output.fd)) io_error();
    check_unchanged(file, original);
    if (original.exists) {
        if (::rename(temp.path.c_str(), file.c_str())) io_error();
        temp.path.clear();
    } else if (::link(temp.path.c_str(), file.c_str())) io_error(); // Never overwrite a new profile.
}
#else
struct File {
    HANDLE handle;
    ~File() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};

struct User {
    alignas(TOKEN_USER) unsigned char storage[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    alignas(TOKEN_OWNER) unsigned char owner[sizeof(TOKEN_OWNER) + SECURITY_MAX_SID_SIZE]{};
    User() {
        HANDLE token;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) io_error();
        File session{token};
        DWORD size = 0;
        if (!GetTokenInformation(token, TokenUser, storage, sizeof(storage), &size) ||
            !GetTokenInformation(token, TokenOwner, owner, sizeof(owner), &size)) io_error();
    }
    PSID sid() { return reinterpret_cast<TOKEN_USER*>(storage)->User.Sid; }
    bool owns(PSID id) {
        // Elevated Windows processes can create files with their default group as owner.
        return id && (EqualSid(id, sid()) || EqualSid(id, reinterpret_cast<TOKEN_OWNER*>(owner)->Owner));
    }
};

Original read_profile(const fs::path& path) {
    const auto parent = GetFileAttributesW(path.parent_path().c_str());
    if (parent == INVALID_FILE_ATTRIBUTES) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return {};
        io_error();
    }
    if ((parent & FILE_ATTRIBUTE_REPARSE_POINT) || !(parent & FILE_ATTRIBUTE_DIRECTORY)) io_error();
    File input{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (input.handle == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return {};
        io_error();
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(input.handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(input.handle, &info) ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY) ||
        info.nFileSizeHigh || info.nFileSizeLow > max_bytes) io_error();
    User user;
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetSecurityInfo(input.handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr,
                        nullptr, nullptr, &descriptor) != ERROR_SUCCESS) io_error();
    const bool ours = user.owns(owner);
    LocalFree(descriptor);
    if (!ours) io_error();
    Original result;
    result.exists = true;
    result.device = info.dwVolumeSerialNumber;
    result.inode = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    result.mode = info.dwFileAttributes;
    result.bytes.resize(info.nFileSizeLow);
    DWORD count = 0;
    if (!ReadFile(input.handle, result.bytes.data(), info.nFileSizeLow, &count, nullptr) ||
        count != info.nFileSizeLow) io_error();
    return result;
}

void save(const fs::path& file, const Original& original, const std::string& bytes) {
    User user;
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(user.sid(), &sid)) io_error();
    const auto acl = std::wstring(L"D:P(A;OICI;FA;;;") + sid + L")";
    LocalFree(sid);
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(), SDDL_REVISION_1,
                                                               &descriptor, nullptr)) io_error();
    std::unique_ptr<void, decltype(&LocalFree)> guard(descriptor, LocalFree);
    SECURITY_ATTRIBUTES access{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    const fs::path parent = file.parent_path();
    fs::create_directories(parent.parent_path());
    if (!CreateDirectoryW(parent.c_str(), &access) && GetLastError() != ERROR_ALREADY_EXISTS) io_error();
    check_unchanged(file, original);
    std::uint64_t nonce = 0;
    sqlite3_randomness(sizeof(nonce), &nonce);
    const auto name = parent / (L".agent-world-" + std::to_wstring(nonce));
    Staging temp{};
    {
        File output{CreateFileW(name.c_str(), GENERIC_WRITE, 0, &access, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr)};
        if (output.handle == INVALID_HANDLE_VALUE) io_error();
        temp.path = name;
        DWORD count = 0;
        if (!WriteFile(output.handle, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) ||
            count != bytes.size() || !FlushFileBuffers(output.handle)) io_error();
    }
    check_unchanged(file, original);
    // ReplaceFile preserves the existing owner's ACL. First install never replaces a raced file.
    if (original.exists ? !ReplaceFileW(file.c_str(), name.c_str(), nullptr, 0, nullptr, nullptr)
                        : !MoveFileExW(name.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH)) io_error();
    temp.path.clear();
}
#endif
}  // namespace

fs::path remembered_profile(const fs::path& state, Provider which) {
    const auto saved = read_profile(state / (std::string(name(which)) + "-profile"));
    if (saved.bytes.empty()) return {};
    if (!valid_utf8(saved.bytes) || saved.bytes.find_first_of("\r\n\0",0,3) != std::string::npos)
        io_error();
    const auto directory = path_from_utf8(saved.bytes);
    if (!directory.is_absolute() || directory == directory.root_path()) io_error();
    return directory;
}

void remember_profile(const fs::path& state, Provider which, const fs::path& directory) {
    const auto file = state / (std::string(name(which)) + "-profile");
    const auto original = read_profile(file);
    const auto bytes = path_utf8(directory);
    if (original.bytes != bytes) save(file,original,bytes);
}

ProfilePlan prepare_profile(const fs::path& file, Provider which, const std::string& command,
                            ProfileAction action) {
    if (which != Provider::codex && which != Provider::claude)
        throw std::runtime_error("This provider uses its own hook installer.");
    if (!file.is_absolute() || file.filename().empty() || command.empty() || command.size() > 65536 ||
        !valid_utf8(command) || command.find('\0') != std::string::npos) io_error();
    auto original = read_profile(file);
    if (!original.exists && action != ProfileAction::connect) return {};
    const bool bom = original.bytes.compare(0, 3, "\xef\xbb\xbf") == 0;
    auto json = original.exists ? original.bytes.substr(bom ? 3 : 0) : std::string("{}");
    sqlite3* connection = nullptr;
    const int opened = sqlite3_open(":memory:", &connection);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(connection, sqlite3_close);
    if (opened != SQLITE_OK ||
        sqlite3_exec(connection, "PRAGMA temp_store=MEMORY", nullptr, nullptr, nullptr) != SQLITE_OK)
        throw std::runtime_error("Could not prepare the provider settings check.");
    const auto apply = [&](ProfileAction operation) {
        return which == Provider::codex ? edit(connection, json, provider::codex_hooks, command, operation)
                                        : edit(connection, json, provider::claude_hooks, command, operation);
    };
    const auto result = apply(action);
    if (action == ProfileAction::inspect || (action == ProfileAction::connect && result.blocked))
        return {result};
    if (result.changed) {
        // Reject any ambiguous edits (e.g. an unsupported key escape on an older SQLite).
        const auto actual = apply(ProfileAction::inspect);
        if (actual.installed != result.installed || actual.partial) invalid();
        if (bom) json.insert(0, "\xef\xbb\xbf");
        json += '\n';
        if (json.size() > max_bytes) io_error();
    }
    return {result, [file, original = std::move(original), json = std::move(json), changed = result.changed] {
        try {
            if (changed) save(file, original, json);
            else check_unchanged(file, original);
        } catch (const fs::filesystem_error&) {
            io_error();
        }
    }};
}

ProfileStatus profile(const fs::path& file, Provider which, const std::string& command,
                      ProfileAction action) {
    auto plan = prepare_profile(file, which, command, action);
    plan.commit();
    return plan.status;
}

}  // namespace agent_world::setup
