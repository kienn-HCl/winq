// winqc / winqcw: talk to a running winq over its named pipe (FR-6.3).
// winqcw is built from this file without a console (WINQC_NO_CONSOLE) for key bindings.
// Plain Win32 without Qt so that it starts instantly: it is spawned on every key press
// (e.g. emakiWM `spawn winqcw ipc call launcher toggle`).

#include "ShellId.h"

#include <cstdio>
#include <string>
#include <vector>

#include <windows.h>

namespace {

constexpr wchar_t kUsage[] =
    L"usage: winqc [-c <name> | -p <path>] <command>\n"
    L"\n"
    L"commands:\n"
    L"  ipc call <target> <function> [args...]  call a function of an IpcHandler\n"
    L"  ipc list                                list IpcHandler targets and functions\n"
    L"  reload                                  reload the shell\n"
    L"  quit                                    quit winq\n"
    L"  shells                                  list running shells\n"
    L"\n"
    L"Without -c/-p the only running shell is used.\n";

void writeOut(HANDLE h, const std::wstring &text)
{
#ifdef WINQC_NO_CONSOLE
    (void)h;
    (void)text;
    return;
#endif
    DWORD mode = 0;
    DWORD written = 0;
    if (GetConsoleMode(h, &mode)) {
        WriteConsoleW(h, text.c_str(), DWORD(text.size()), &written, nullptr);
        return;
    }
    // Redirected: UTF-8.
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), utf8.data(), n, nullptr, nullptr);
    WriteFile(h, utf8.data(), DWORD(utf8.size()), &written, nullptr);
}

void out(const std::wstring &text) { writeOut(GetStdHandle(STD_OUTPUT_HANDLE), text); }
void err(const std::wstring &text) { writeOut(GetStdHandle(STD_ERROR_HANDLE), text); }

std::string toUtf8(const std::wstring &s)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string r(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), int(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}

std::wstring fromUtf8(const std::string &s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring r(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), r.data(), n);
    return r;
}

std::string jsonString(const std::wstring &s)
{
    std::string r = "\"";
    for (unsigned char c : toUtf8(s)) {
        switch (c) {
        case '"': r += "\\\""; break;
        case '\\': r += "\\\\"; break;
        case '\n': r += "\\n"; break;
        case '\r': r += "\\r"; break;
        case '\t': r += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                snprintf(buf, sizeof(buf), "\\u%04x", c);
                r += buf;
            } else {
                r += char(c);
            }
        }
    }
    return r + "\"";
}

// Running winq shells, from the pipe namespace.
std::vector<std::wstring> runningShells()
{
    std::vector<std::wstring> ids;
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW(L"\\\\.\\pipe\\*", &fd);
    if (find == INVALID_HANDLE_VALUE)
        return ids;
    do {
        const std::wstring name = fd.cFileName;
        if (name.rfind(L"winq-", 0) == 0)
            ids.push_back(name.substr(5));
    } while (FindNextFileW(find, &fd));
    FindClose(find);
    return ids;
}

std::wstring configDirectory(const std::wstring &name)
{
    wchar_t profile[MAX_PATH] = {};
    GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
    return std::wstring(profile) + L"\\.config\\winq\\" + name;
}

std::wstring shellDirectoryFromPath(const std::wstring &path)
{
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? L"." : path.substr(0, slash);
    }
    return path;
}

int send(const std::wstring &shellId, const std::string &request)
{
    const std::wstring pipeName = winq::pipeNameForShellId(shellId);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 5; ++attempt) {
        pipe = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY)
            break;
        WaitNamedPipeW(pipeName.c_str(), 1000);
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        err(L"winqc: shell \"" + shellId + L"\" is not running\n");
        return 3;
    }

    const std::string line = request + "\n";
    DWORD n = 0;
    WriteFile(pipe, line.data(), DWORD(line.size()), &n, nullptr);
    std::string response;
    char buf[4096];
    while (ReadFile(pipe, buf, sizeof(buf), &n, nullptr) && n > 0)
        response.append(buf, n);
    CloseHandle(pipe);

    const size_t nl = response.find('\n');
    const std::string status = response.substr(0, nl);
    const std::wstring body = nl == std::string::npos ? L"" : fromUtf8(response.substr(nl + 1));
    if (status == "OK") {
        if (!body.empty())
            out(body + L"\n");
        return 0;
    }
    err(L"winqc: " + (body.empty() ? std::wstring(L"no response") : body) + L"\n");
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t *argv[])
{
    // Let winq take the foreground if we were allowed to (e.g. spawned from a hotkey handler).
    AllowSetForegroundWindow(ASFW_ANY);

    std::vector<std::wstring> args(argv + 1, argv + argc);
    std::wstring shellDir;
    size_t i = 0;
    for (; i < args.size(); ++i) {
        if ((args[i] == L"-c" || args[i] == L"--config") && i + 1 < args.size())
            shellDir = configDirectory(args[++i]);
        else if ((args[i] == L"-p" || args[i] == L"--path") && i + 1 < args.size())
            shellDir = shellDirectoryFromPath(args[++i]);
        else
            break;
    }
    std::vector<std::wstring> cmd(args.begin() + std::ptrdiff_t(i), args.end());
    if (cmd.empty() || cmd[0] == L"-h" || cmd[0] == L"--help") {
        out(kUsage);
        return cmd.empty() ? 2 : 0;
    }

    if (cmd[0] == L"shells") {
        for (const auto &id : runningShells())
            out(id + L"\n");
        return 0;
    }

    std::wstring shellId;
    if (!shellDir.empty()) {
        shellId = winq::shellIdForDirectory(shellDir);
    } else {
        const auto shells = runningShells();
        if (shells.empty()) {
            err(L"winqc: no winq is running\n");
            return 3;
        }
        if (shells.size() > 1) {
            err(L"winqc: several shells are running; pick one with -c or -p:\n");
            for (const auto &id : shells)
                err(L"  " + id + L"\n");
            return 2;
        }
        shellId = shells.front();
    }

    std::string request;
    if (cmd[0] == L"ipc" && cmd.size() >= 4 && cmd[1] == L"call") {
        request = "{\"cmd\":\"call\",\"target\":" + jsonString(cmd[2]) + ",\"function\":" + jsonString(cmd[3]) + ",\"args\":[";
        for (size_t a = 4; a < cmd.size(); ++a)
            request += (a > 4 ? "," : "") + jsonString(cmd[a]);
        request += "]}";
    } else if (cmd[0] == L"ipc" && cmd.size() == 2 && cmd[1] == L"list") {
        request = "{\"cmd\":\"list\"}";
    } else if (cmd[0] == L"reload" && cmd.size() == 1) {
        request = "{\"cmd\":\"reload\"}";
    } else if (cmd[0] == L"quit" && cmd.size() == 1) {
        request = "{\"cmd\":\"quit\"}";
    } else {
        err(kUsage);
        return 2;
    }
    return send(shellId, request);
}
