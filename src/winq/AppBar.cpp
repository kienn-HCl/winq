#include "AppBar.h"

#include <shellapi.h>

namespace winq {

namespace {

APPBARDATA makeData(HWND hwnd)
{
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd;
    return abd;
}

// Keep the strip `thickness` thick, measured from its (possibly shifted) monitor-side edge.
void fitThickness(RECT &rc, AppBar::Edge edge, int thickness)
{
    switch (edge) {
    case AppBar::Top: rc.bottom = rc.top + thickness; break;
    case AppBar::Bottom: rc.top = rc.bottom - thickness; break;
    case AppBar::Left: rc.right = rc.left + thickness; break;
    case AppBar::Right: rc.left = rc.right - thickness; break;
    }
}

}  // namespace

AppBar::~AppBar()
{
    remove();
}

QPoint AppBar::reserve(HWND hwnd, HMONITOR monitor, Edge edge, int thicknessPx)
{
    if (m_hwnd && m_hwnd != hwnd)
        remove();

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor, &mi))
        return {};
    const RECT mon = mi.rcMonitor;

    if (!m_hwnd) {
        APPBARDATA abd = makeData(hwnd);
        abd.uCallbackMessage = kCallbackMessage;
        // FALSE also means "already registered": after a "TaskbarCreated" that was not an
        // Explorer restart (another program broadcast it), the registration is still alive.
        SHAppBarMessage(ABM_NEW, &abd);
        m_hwnd = hwnd;
        m_lastRect = {};
    }

    APPBARDATA abd = makeData(hwnd);
    abd.uEdge = static_cast<UINT>(edge);
    abd.rc = mon;
    fitThickness(abd.rc, edge, thicknessPx);
    SHAppBarMessage(ABM_QUERYPOS, &abd);
    fitThickness(abd.rc, edge, thicknessPx);

    // ABM_SETPOS notifies every AppBar (including us) with ABN_POSCHANGED; skip it when nothing
    // changed so that notifications don't loop.
    if (!EqualRect(&abd.rc, &m_lastRect) || m_lastEdge != edge) {
        SHAppBarMessage(ABM_SETPOS, &abd);
        m_lastRect = abd.rc;
        m_lastEdge = edge;
    }

    switch (edge) {
    case Top: return {0, int(m_lastRect.top - mon.top)};
    case Bottom: return {0, int(m_lastRect.bottom - mon.bottom)};
    case Left: return {int(m_lastRect.left - mon.left), 0};
    case Right: return {int(m_lastRect.right - mon.right), 0};
    }
    return {};
}

void AppBar::remove()
{
    if (!m_hwnd)
        return;
    APPBARDATA abd = makeData(m_hwnd);
    SHAppBarMessage(ABM_REMOVE, &abd);
    m_hwnd = nullptr;
    m_lastRect = {};
}

void AppBar::forget()
{
    m_hwnd = nullptr;
    m_lastRect = {};
}

void AppBar::notifyActivate()
{
    if (!m_hwnd)
        return;
    APPBARDATA abd = makeData(m_hwnd);
    SHAppBarMessage(ABM_ACTIVATE, &abd);
}

void AppBar::notifyWindowPosChanged()
{
    if (!m_hwnd)
        return;
    APPBARDATA abd = makeData(m_hwnd);
    SHAppBarMessage(ABM_WINDOWPOSCHANGED, &abd);
}

}  // namespace winq
