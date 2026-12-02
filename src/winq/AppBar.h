#pragma once

#include <QPoint>

#include <utility>

#include <windows.h>
#include <shellapi.h>

namespace winq {

// Win32 AppBar registration for one window: reserves a strip along a monitor edge so that
// maximized windows and work-area-aware WMs (emakiWM etc.) stay clear of it.
class AppBar
{
public:
    enum Edge { Left = ABE_LEFT, Top = ABE_TOP, Right = ABE_RIGHT, Bottom = ABE_BOTTOM };

    // Window message used for AppBar notifications (ABN_*).
    static constexpr UINT kCallbackMessage = WM_APP + 0x51;

    AppBar() = default;
    ~AppBar();
    AppBar(const AppBar &) = delete;
    AppBar &operator=(const AppBar &) = delete;

    bool isRegistered() const { return m_hwnd != nullptr; }

    // Reserve `thicknessPx` physical pixels along `edge` of `monitor`.
    // Returns how far (physical pixels) Windows pushed the strip away from the monitor edge
    // because other AppBars already occupy it.
    QPoint reserve(HWND hwnd, HMONITOR monitor, Edge edge, int thicknessPx);
    void remove();
    // Explorer restarted: the registration is gone without ABM_REMOVE.
    void forget();
    // Hand the registration to another owner (the window it belongs to moved too).
    void swap(AppBar &other)
    {
        std::swap(m_hwnd, other.m_hwnd);
        std::swap(m_lastRect, other.m_lastRect);
        std::swap(m_lastEdge, other.m_lastEdge);
    }

    // Forward WM_ACTIVATE / WM_WINDOWPOSCHANGED as the AppBar protocol requires.
    void notifyActivate();
    void notifyWindowPosChanged();

private:
    HWND m_hwnd = nullptr;
    RECT m_lastRect{};
    Edge m_lastEdge = Top;
};

}  // namespace winq
