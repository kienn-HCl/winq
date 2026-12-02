#pragma once

#include <functional>

#include <windows.h>

namespace winq {

// Invisible top-level window that receives broadcast and registered messages
// (WM_SETTINGCHANGE, WM_POWERBROADCAST, ...). Message-only windows (HWND_MESSAGE) do not get
// broadcasts, so this is a real top-level window that is never shown.
// Lives on the thread that creates it; the handler runs on that thread.
class HiddenWindow
{
public:
    using Handler = std::function<void(UINT message, WPARAM wParam, LPARAM lParam)>;

    explicit HiddenWindow(Handler handler);
    ~HiddenWindow();
    HiddenWindow(const HiddenWindow &) = delete;
    HiddenWindow &operator=(const HiddenWindow &) = delete;

    HWND hwnd() const { return m_hwnd; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    Handler m_handler;
    HWND m_hwnd = nullptr;
};

}  // namespace winq
