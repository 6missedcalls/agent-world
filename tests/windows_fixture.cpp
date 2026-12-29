// Same executable, copied as codex.exe and claude.exe. Forward the raw argument
// tail unchanged to the offline Python fixture (no cmd.exe interpretation).
#include <windows.h>
#include <cstdlib>
#include <filesystem>
#include <string>

int main() {
    const auto python = _wgetenv(L"AW_FIXTURE_PYTHON");
    const auto script = _wgetenv(L"AW_FIXTURE_SCRIPT");
    if (!python || !script) return 2;
    const std::wstring line = GetCommandLineW();
    const bool quoted = line.front() == L'"';
    const auto end = line.find(quoted ? L'"' : L' ', 1);
    if (end == line.npos) return 2;
    const auto tool = std::filesystem::path(line.substr(quoted, end-quoted)).stem().wstring();
    std::wstring args = std::wstring(L"\"") + python + L"\" \"" + script + L"\" --fixture " + tool +
                        line.substr(end+quoted);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    for (auto handle : {startup.hStdInput, startup.hStdOutput, startup.hStdError})
        SetHandleInformation(handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(python, args.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) return 3;
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}
