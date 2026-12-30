// Keep windows.h out of raylib translation units (Rectangle, DrawText, CloseWindow).
#include "arguments.hpp"
#include "path_utf8.hpp"
#include "desktop.hpp"
#include "world.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <userenv.h>
#include <aclapi.h>
#include <sddl.h>
#include <chrono>
#include <stdexcept>

namespace agent_world {
namespace fs = std::filesystem;

fs::path windows_account_folder(bool local) {
    PWSTR value = nullptr;
    const auto result = SHGetKnownFolderPath(local ? FOLDERID_LocalAppData : FOLDERID_Profile,
                                             KF_FLAG_DONT_VERIFY, nullptr, &value);
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> memory(value, CoTaskMemFree);
    if (SUCCEEDED(result) && value && fs::path(value).is_absolute()) return value;

    // Known folders can contain an unexpandable %USERPROFILE% when a GUI
    // launcher omits the environment. Ask Windows for this account's profile
    // independently of the shell. Prefer redirected known folders above.
    std::wstring profile(32768, L'\0');
    DWORD size = static_cast<DWORD>(profile.size());
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    const BOOL ok = GetUserProfileDirectoryW(token, profile.data(), &size);
    CloseHandle(token);
    if (!ok) return {};
    const fs::path root(profile.c_str());
    if (!root.is_absolute() || root == root.root_path()) return {};
    return local ? root / L"AppData" / L"Local" : root;
}

fs::path desktop::title_font() {
    // Preserve Unicode when the staged game lives outside the ANSI code page.
    std::wstring module(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    if (!length || length >= module.size()) return {};
    module.resize(length);
    return fs::path(module).parent_path() / "Jersey10-Regular.ttf";
}

std::vector<std::string> arguments(int argc, char**) {
    auto wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!wide) throw std::runtime_error("Could not read command line.");
    std::vector<std::string> result;
    for (int i = 0; i < argc; ++i) result.push_back(path_utf8(fs::path(wide[i])));
    LocalFree(wide);
    return result;
}

namespace {
struct User {
    alignas(TOKEN_USER) unsigned char bytes[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    User() {
        HANDLE token;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            throw std::runtime_error("Could not identify current user.");
        DWORD size = 0;
        const bool ok = GetTokenInformation(token, TokenUser, bytes, sizeof(bytes), &size);
        CloseHandle(token);
        if (!ok) throw std::runtime_error("Could not identify user SID.");
    }
    PSID sid() { return reinterpret_cast<TOKEN_USER*>(bytes)->User.Sid; }
};

bool private_path(const fs::path& path, bool directory, PSID user) {
    const auto flags = GetFileAttributesW(path.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(flags & FILE_ATTRIBUTE_DIRECTORY) != directory) return false;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    PSID owner = nullptr;
    PACL acl = nullptr;
    if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                              &owner, nullptr, &acl, nullptr, &descriptor) != ERROR_SUCCESS) return false;
    const auto trusted = [user](PSID id) {
        return id && (EqualSid(id, user) || IsWellKnownSid(id, WinLocalSystemSid) ||
                      IsWellKnownSid(id, WinBuiltinAdministratorsSid));
    };
    bool ok = trusted(owner) && acl;
    for (DWORD i = 0; ok && i < acl->AceCount; ++i) {
        void* entry = nullptr;
        if (!GetAce(acl, i, &entry)) { ok = false; break; }
        const auto ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
        if (ace->Header.AceType == ACCESS_DENIED_ACE_TYPE) continue;
        ok = ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && trusted(&ace->SidStart);
    }
    LocalFree(descriptor);
    return ok;
}
}  // namespace

void* windows_acquire_hook(const fs::path& file, std::chrono::steady_clock::time_point deadline) {
    // Use the already validated database's identity, so different path spellings
    // for the same local world share a gate without exposing the user's path.
    const auto handle = CreateFileW(file.c_str(), FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not identify world.sqlite3.");
    BY_HANDLE_FILE_INFORMATION info{};
    const bool found = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!found || (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
        throw std::runtime_error("Expected a local world.sqlite3 file.");

    const auto name = L"Local\\AgentWorld.Hook." + std::to_wstring(info.dwVolumeSerialNumber) +
                      L"." + std::to_wstring(info.nFileIndexHigh) + L"." + std::to_wstring(info.nFileIndexLow);
    const auto gate = CreateMutexW(nullptr, FALSE, name.c_str());
    if (!gate) throw std::runtime_error("Could not open hook writer mutex.");
    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    const auto result = WaitForSingleObject(gate, remaining.count() > 0 ? static_cast<DWORD>(remaining.count()) : 0);
    // Both results transfer ownership. SQLite handles recovery if the previous
    // writer died, and there is no other shared state protected by this gate.
    if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) return gate;
    CloseHandle(gate);
    throw std::runtime_error("Hook writer mutex unavailable.");
}

void windows_release_hook(void* gate) noexcept {
    ReleaseMutex(gate);
    CloseHandle(gate);
}

fs::path windows_database(const fs::path& state, bool create) {
    User user;
    if (create) {
        fs::create_directories(state.parent_path());
        LPWSTR sid = nullptr;
        if (!ConvertSidToStringSidW(user.sid(), &sid)) throw std::runtime_error("Could not convert SID.");
        const auto policy = std::wstring(L"D:P(A;OICI;FA;;;") + sid + L")";
        LocalFree(sid);
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(policy.c_str(), SDDL_REVISION_1,
                                                                  &descriptor, nullptr))
            throw std::runtime_error("Could not create private state permissions.");
        SECURITY_ATTRIBUTES access{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
        const bool made = CreateDirectoryW(state.c_str(), &access) || GetLastError() == ERROR_ALREADY_EXISTS;
        LocalFree(descriptor);
        if (!made) throw std::runtime_error("Could not create the state directory.");
    }
    if (!private_path(state, true, user.sid())) throw std::runtime_error("Choose a private local state folder.");
    const auto file = state / "world.sqlite3";
    if (create) {
        const auto handle = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        else if (GetLastError() != ERROR_FILE_EXISTS) throw std::runtime_error("Could not create world.sqlite3");
    }
    if (!private_path(file, false, user.sid())) throw std::runtime_error("Expected a private world.sqlite3.");
    return file;
}
}  // namespace agent_world
