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
