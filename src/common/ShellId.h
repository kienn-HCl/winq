#pragma once

// Shell identity shared by winq.exe and winqc.exe. Qt-free on purpose: winqc stays a tiny
// Win32 program because it is spawned on every key press.

#include <cstdint>
#include <cwchar>
#include <string>

#include <windows.h>

namespace winq {

// Absolute, long-form, lowercase path without a trailing separator.
inline std::wstring normalizeShellDirectory(const std::wstring &dir)
{
    wchar_t full[MAX_PATH * 4];
    DWORD n = GetFullPathNameW(dir.c_str(), DWORD(std::size(full)), full, nullptr);
    std::wstring path = (n > 0 && n < std::size(full)) ? std::wstring(full, n) : dir;

    wchar_t longPath[MAX_PATH * 4];
    n = GetLongPathNameW(path.c_str(), longPath, DWORD(std::size(longPath)));
    if (n > 0 && n < std::size(longPath))
        path.assign(longPath, n);

    for (auto &c : path) {
        if (c == L'/')
            c = L'\\';
    }
    while (path.size() > 3 && path.back() == L'\\')
        path.pop_back();
    if (!path.empty())
        CharLowerBuffW(path.data(), DWORD(path.size()));
    return path;
}

// "<readable directory name>-<hash>", e.g. "launcher-1a2b3c4d". Used for the IPC pipe name
// and the state directory, so that two shells never collide.
inline std::wstring shellIdForDirectory(const std::wstring &dir)
{
    const std::wstring path = normalizeShellDirectory(dir);

    uint64_t hash = 1469598103934665603ull;  // FNV-1a
    for (wchar_t c : path) {
        hash ^= uint64_t(c);
        hash *= 1099511628211ull;
    }

    std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
    std::wstring readable;
    for (wchar_t c : name) {
        if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_')
            readable += c;
        if (readable.size() >= 24)
            break;
    }
    if (readable.empty())
        readable = L"shell";

    wchar_t hex[9];
    swprintf(hex, std::size(hex), L"%08x", unsigned(hash ^ (hash >> 32)));
    return readable + L"-" + hex;
}

inline std::wstring pipeNameForShellId(const std::wstring &id)
{
    return L"\\\\.\\pipe\\winq-" + id;
}

}  // namespace winq
