// Keep platform headers separate from raylib types. Pass one URL argument
// to the default browser without invoking a shell or a project-local launcher.
#include "chat_files.hpp"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include "path_utf8.hpp"
#else
#include <cerrno>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char** environ;
#endif

namespace agent_world::portable_chat {
void open_web_link(std::string url) {
#ifdef _WIN32
    const auto wide = path_from_utf8(url);
    ShellExecuteW(nullptr,L"open",wide.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
#else
#ifdef __APPLE__
    char tool[] = "/usr/bin/open";
#else
    char tool[] = "/usr/bin/xdg-open";
#endif
    char* args[] = {tool,url.data(),nullptr};
    pid_t pid;
    if (posix_spawn(&pid,tool,nullptr,nullptr,args,environ) == 0) {
        std::thread([pid] {
            while (waitpid(pid,nullptr,0) < 0 && errno == EINTR) {}
        }).detach();
    }
#endif
}
}  // namespace agent_world::portable_chat
