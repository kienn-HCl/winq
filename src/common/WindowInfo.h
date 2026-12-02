#pragma once

// Small Win32 helpers for diagnostics and ownership checks (header-only).

#include <QFileInfo>
#include <QString>

#include <windows.h>

namespace winq {

inline bool isOwnWindow(HWND hwnd)
{
    DWORD pid = 0;
    if (!hwnd || !GetWindowThreadProcessId(hwnd, &pid))
        return false;
    return pid == GetCurrentProcessId();
}

// "exe:class:0xhwnd" for logs.
inline QString describeWindow(HWND hwnd)
{
    if (!hwnd)
        return QStringLiteral("(none)");
    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 128);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    QString exe;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH * 2];
        DWORD size = DWORD(std::size(path));
        if (QueryFullProcessImageNameW(p, 0, path, &size))
            exe = QFileInfo(QString::fromWCharArray(path, int(size))).fileName();
        CloseHandle(p);
    }
    return QStringLiteral("%1:%2:0x%3").arg(exe, QString::fromWCharArray(cls)).arg(quintptr(hwnd), 0, 16);
}

}  // namespace winq

#include <atomic>

namespace winq {

// Property set on the "Shell_TrayWnd" windows that winq creates for its SystemTray service.
inline constexpr wchar_t kWinqTrayProperty[] = L"WinqTrayWindow";

// Explorer's taskbar window. FindWindow(L"Shell_TrayWnd") is not enough once the SystemTray
// service registers its own window of that class (it has to be found first by apps).
inline HWND realTaskbarWindow()
{
    struct Search {
        HWND found = nullptr;
    } search;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            wchar_t cls[32] = {};
            // Skip tray windows of any winq instance (marked with the property), not just ours,
            // or two instances would forward messages to each other.
            if (GetClassNameW(hwnd, cls, 32) && wcscmp(cls, L"Shell_TrayWnd") == 0 && !isOwnWindow(hwnd)
                && !GetPropW(hwnd, kWinqTrayProperty)) {
                reinterpret_cast<Search *>(lp)->found = hwnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

// Set while winq itself broadcasts "TaskbarCreated" (to make apps re-add their tray icons),
// so that our own panels don't mistake it for an Explorer restart.
inline std::atomic<bool> g_ownTaskbarCreatedBroadcast{false};

}  // namespace winq

namespace winq {

// File name of the process owning a window, e.g. "SnippingTool.exe" (empty if unknown).
inline QString processNameOf(HWND hwnd)
{
    DWORD pid = 0;
    if (!hwnd || !GetWindowThreadProcessId(hwnd, &pid))
        return {};
    QString exe;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH * 2];
        DWORD size = DWORD(std::size(path));
        if (QueryFullProcessImageNameW(p, 0, path, &size))
            exe = QFileInfo(QString::fromWCharArray(path, int(size))).fileName();
        CloseHandle(p);
    }
    return exe;
}

}  // namespace winq
