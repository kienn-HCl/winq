#include "PanelWindow.h"

#include <QDebug>
#include <QScreen>

#include "WindowInfo.h"
#include <QtGui/qscreen_platform.h>

#include <cmath>
#include <shellapi.h>

namespace winq {

namespace {

UINT taskbarCreatedMessage()
{
    static const UINT msg = RegisterWindowMessageW(L"TaskbarCreated");
    return msg;
}

HMONITOR monitorOf(QScreen *screen)
{
    if (auto *native = screen->nativeInterface<QNativeInterface::QWindowsScreen>())
        return native->handle();
    return nullptr;
}

}  // namespace

PanelWindow::PanelWindow(QObject *parent)
    : ShellWindow(parent)
    , m_anchors(new PanelAnchors(this))
    , m_margins(new PanelMargins(this))
{
    m_fullscreenCheck.setInterval(1000);
    connect(&m_fullscreenCheck, &QTimer::timeout, this, [this] {
        if (foregroundIsFullscreen())
            return;
        qInfo() << "winq: full-screen app no longer in front; showing the panel again";
        m_fullscreenCheck.stop();
        m_fullscreenActive = false;
        updateVisibility();
    });
    connect(m_anchors, &PanelAnchors::changed, this, &PanelWindow::scheduleRelayout);
    connect(m_margins, &PanelMargins::changed, this, &PanelWindow::scheduleRelayout);
}

PanelWindow::~PanelWindow()
{
    // Discarded generation: give the window and its AppBar back to the one we took them from.
    if (auto *prev = static_cast<PanelWindow *>(donor()))
        m_appBar.swap(prev->m_appBar);
    returnToDonor();
    // Release the reserved strip while the HWND still exists.
    m_appBar.remove();
}

bool PanelWindow::acceptsDonor(const ShellWindow *donor) const
{
    return static_cast<const PanelWindow *>(donor)->exclusiveEdge() == exclusiveEdge();
}

void PanelWindow::takeOverFrom(ShellWindow *donor)
{
    auto *prev = static_cast<PanelWindow *>(donor);
    m_appBar.swap(prev->m_appBar);
    m_fullscreenActive = prev->m_fullscreenActive;
    if (m_fullscreenActive)
        m_fullscreenCheck.start();
}

void PanelWindow::setExclusiveZone(int zone)
{
    if (m_exclusiveZone == zone)
        return;
    m_exclusiveZone = zone;
    emit exclusiveZoneChanged();
    scheduleRelayout();
}

void PanelWindow::setLayer(Layer layer)
{
    if (m_layer == layer)
        return;
    m_layer = layer;
    emit layerChanged();
    if (isComplete() && !isDonated())
        window()->setFlags(windowFlags());
}

void PanelWindow::setFullscreenIgnore(const QStringList &list)
{
    if (m_fullscreenIgnore == list)
        return;
    m_fullscreenIgnore = list;
    emit fullscreenIgnoreChanged();
}

void PanelWindow::setHideOnFullscreen(bool hide)
{
    if (m_hideOnFullscreen == hide)
        return;
    m_hideOnFullscreen = hide;
    emit hideOnFullscreenChanged();
    updateVisibility();
}

Qt::WindowFlags PanelWindow::windowFlags() const
{
    // Panels never take keyboard focus away from applications.
    Qt::WindowFlags flags = ShellWindow::windowFlags() | Qt::WindowDoesNotAcceptFocus;
    if (m_layer == Top)
        flags |= Qt::WindowStaysOnTopHint;
    else if (m_layer == Bottom)
        flags |= Qt::WindowStaysOnBottomHint;
    return flags;
}

bool PanelWindow::foregroundIsFullscreen() const
{
    const HWND fg = GetForegroundWindow();
    if (!fg || isOwnWindow(fg))
        return false;
    wchar_t cls[64] = {};
    GetClassNameW(fg, cls, 64);
    // The desktop and the shell cover the monitor too, but are not full-screen apps.
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd"))
        return false;
    RECT r{};
    if (!GetWindowRect(fg, &r))
        return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    const HWND self = hwnd();
    if (!self || !GetMonitorInfoW(MonitorFromWindow(self, MONITOR_DEFAULTTONEAREST), &mi))
        return false;
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right
           && r.bottom >= mi.rcMonitor.bottom;
}

bool PanelWindow::shouldShow() const
{
    return isVisible() && !(m_hideOnFullscreen && m_fullscreenActive);
}

int PanelWindow::exclusiveEdge() const
{
    const bool t = m_anchors->top(), b = m_anchors->bottom(), l = m_anchors->left(), r = m_anchors->right();
    if (t && !b)
        return (l == r) || (l && r) ? AppBar::Top : -1;
    if (b && !t)
        return (l == r) || (l && r) ? AppBar::Bottom : -1;
    if (l && !r)
        return (t == b) ? AppBar::Left : -1;
    if (r && !l)
        return (t == b) ? AppBar::Right : -1;
    return -1;
}

void PanelWindow::relayout()
{
    if (!isComplete() || isDonated())
        return;

    QScreen *screen = targetScreen();
    if (!screen)
        return;
    QQuickWindow *win = window();
    if (win->screen() != screen)
        win->setScreen(screen);

    // Geometry in logical pixels, relative to the whole monitor (not the work area).
    const QRect sg = screen->geometry();
    const PanelMargins &m = *m_margins;
    const bool spanH = m_anchors->left() && m_anchors->right();
    const bool spanV = m_anchors->top() && m_anchors->bottom();

    const int w = spanH ? sg.width() - m.left() - m.right() : qMax(1, qRound(implicitWidth()));
    const int h = spanV ? sg.height() - m.top() - m.bottom() : qMax(1, qRound(implicitHeight()));

    int x = sg.x() + (sg.width() - w) / 2;
    if (m_anchors->left())
        x = sg.x() + m.left();
    else if (m_anchors->right())
        x = sg.right() + 1 - m.right() - w;

    int y = sg.y() + (sg.height() - h) / 2;
    if (m_anchors->top())
        y = sg.y() + m.top();
    else if (m_anchors->bottom())
        y = sg.bottom() + 1 - m.bottom() - h;

    QRect rect(x, y, w, h);

    const int edge = exclusiveEdge();
    HWND h_wnd = hwnd();
    HMONITOR monitor = monitorOf(screen);
    if (m_exclusiveZone > 0 && edge >= 0 && h_wnd && monitor && shouldShow()) {
        // The reserved strip covers the margin on that edge plus the exclusive zone.
        int edgeMargin = 0;
        switch (edge) {
        case AppBar::Top: edgeMargin = m.top(); break;
        case AppBar::Bottom: edgeMargin = m.bottom(); break;
        case AppBar::Left: edgeMargin = m.left(); break;
        case AppBar::Right: edgeMargin = m.right(); break;
        }
        const qreal dpr = screen->devicePixelRatio();
        const int thicknessPx = int(std::ceil((edgeMargin + m_exclusiveZone) * dpr));
        const QPoint shiftPx = m_appBar.reserve(h_wnd, monitor, static_cast<AppBar::Edge>(edge), thicknessPx);
        // Other AppBars on the same edge push us inward; follow them.
        rect.translate(qRound(shiftPx.x() / dpr), qRound(shiftPx.y() / dpr));
    } else {
        m_appBar.remove();
    }

    if (win->geometry() != rect)
        win->setGeometry(rect);
}

bool PanelWindow::handleNativeMessage(MSG *msg, qintptr *result)
{
    if (msg->message == AppBar::kCallbackMessage) {
        switch (msg->wParam) {
        case ABN_POSCHANGED:
            scheduleRelayout();
            break;
        case ABN_FULLSCREENAPP: {
            bool active = msg->lParam != 0;
            const HWND foreground = GetForegroundWindow();
            // Our own full-screen overlay (a launcher) counts as a full-screen app to Explorer;
            // the bar must not hide for it.
            if (active && isOwnWindow(foreground)) {
                qInfo().noquote() << "winq: ignoring full-screen notification for our own window" << describeWindow(foreground);
                active = false;
            } else if (active && m_fullscreenIgnore.contains(processNameOf(foreground), Qt::CaseInsensitive)) {
                qInfo().noquote() << "winq: ignoring full-screen overlay" << describeWindow(foreground);
                active = false;
            } else {
                qInfo().noquote() << "winq: full-screen app" << (active ? "started:" : "ended") << (active ? describeWindow(foreground) : QString());
            }
            if (active != m_fullscreenActive) {
                m_fullscreenActive = active;
                updateVisibility();
            }
            // Explorer does not always report the end (seen with the Snipping Tool overlay); check
            // for ourselves while hidden.
            if (m_fullscreenActive)
                m_fullscreenCheck.start();
            break;
        }
        default:
            break;
        }
        return true;
    }
    if (msg->message == taskbarCreatedMessage() && !g_ownTaskbarCreatedBroadcast) {
        // Explorer restarted and dropped every AppBar; register again.
        m_appBar.forget();
        scheduleRelayout();
        return false;
    }
    switch (msg->message) {
    case WM_ACTIVATE:
        m_appBar.notifyActivate();
        break;
    case WM_WINDOWPOSCHANGED:
        m_appBar.notifyWindowPosChanged();
        break;
    default:
        break;
    }
    return ShellWindow::handleNativeMessage(msg, result);
}

}  // namespace winq
