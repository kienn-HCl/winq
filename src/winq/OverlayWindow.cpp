#include "OverlayWindow.h"

#include <QCursor>
#include <QDebug>

#include "WindowInfo.h"
#include <QGuiApplication>
#include <QTimer>

#include <imm.h>

namespace winq {

namespace {

// Windows only lets the process that received the last input (or a hotkey) take the
// foreground. Calls arriving over IPC never qualify, so try harder, in increasing order of
// intrusiveness: plain call, then a zero-length mouse move to become "the last input", then
// attaching to the foreground thread's input queue (same approach as emakiWM).
bool forceForeground(HWND hwnd)
{
    if (SetForegroundWindow(hwnd) && GetForegroundWindow() == hwnd) {
        qInfo() << "winq: overlay took the foreground directly";
        return true;
    }

    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_MOVE;  // dx = dy = 0: nothing visible happens
    SendInput(1, &input, sizeof(input));
    if (SetForegroundWindow(hwnd) && GetForegroundWindow() == hwnd) {
        qInfo() << "winq: overlay took the foreground after a synthetic input";
        return true;
    }

    const HWND foreground = GetForegroundWindow();
    const DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD thisThread = GetCurrentThreadId();
    if (foregroundThread && foregroundThread != thisThread && AttachThreadInput(thisThread, foregroundThread, TRUE)) {
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        AttachThreadInput(thisThread, foregroundThread, FALSE);  // always detach
        qInfo() << "winq: overlay used AttachThreadInput; foreground is ours:" << (GetForegroundWindow() == hwnd);
    }
    return GetForegroundWindow() == hwnd;
}

}  // namespace

OverlayWindow::OverlayWindow(QObject *parent)
    : ShellWindow(parent)
{
    // Hidden until activate().
    setVisible(false);
}

void OverlayWindow::connectWindow()
{
    ShellWindow::connectWindow();
    trackWindowConnection(connect(window(), &QWindow::activeChanged, this, [this] {
        emit activeChanged();
        if (!window()->isActive() && window()->isVisible()) {
            qInfo().noquote() << "winq: overlay lost focus to" << describeWindow(GetForegroundWindow());
            emit deactivated();
        }
    }));
    // Qt re-enables the IME whenever a text field gets focus; re-apply our choice after it.
    trackWindowConnection(connect(window(), &QWindow::focusObjectChanged, this, [this] {
        if (!m_imeEnabled)
            QTimer::singleShot(0, this, &OverlayWindow::applyIme);
    }));
}

void OverlayWindow::setFill(bool fill)
{
    if (m_fill == fill)
        return;
    m_fill = fill;
    emit fillChanged();
    scheduleRelayout();
}

void OverlayWindow::setScreenFromCursor(bool on)
{
    if (m_screenFromCursor == on)
        return;
    m_screenFromCursor = on;
    emit screenFromCursorChanged();
}

void OverlayWindow::setImeEnabled(bool enabled)
{
    if (m_imeEnabled == enabled)
        return;
    m_imeEnabled = enabled;
    emit imeEnabledChanged();
    applyIme();
}

void OverlayWindow::setClickThrough(bool on)
{
    if (m_clickThrough == on)
        return;
    m_clickThrough = on;
    emit clickThroughChanged();
    if (isComplete() && !isDonated())
        window()->setFlags(windowFlags());
}

bool OverlayWindow::isActive() const
{
    return window()->isActive();
}

Qt::WindowFlags OverlayWindow::windowFlags() const
{
    Qt::WindowFlags flags = ShellWindow::windowFlags() | Qt::WindowStaysOnTopHint;
    if (m_clickThrough)
        flags |= Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus;
    return flags;
}

QScreen *OverlayWindow::targetScreen() const
{
    if (m_screenFromCursor && m_cursorScreen)
        return m_cursorScreen;
    return ShellWindow::targetScreen();
}

void OverlayWindow::relayout()
{
    if (!isComplete() || isDonated())
        return;
    QScreen *screen = targetScreen();
    if (!screen)
        return;
    QQuickWindow *win = window();
    if (win->screen() != screen)
        win->setScreen(screen);

    const QRect sg = screen->geometry();
    QRect rect = sg;
    if (!m_fill) {
        const int w = qMax(1, qRound(implicitWidth()));
        const int h = qMax(1, qRound(implicitHeight()));
        rect = QRect(sg.x() + (sg.width() - w) / 2, sg.y() + (sg.height() - h) / 2, w, h);
    }
    if (win->geometry() != rect)
        win->setGeometry(rect);
}

void OverlayWindow::activate()
{
    if (m_screenFromCursor)
        m_cursorScreen = QGuiApplication::screenAt(QCursor::pos());
    setVisible(true);  // shows and places the window (ShellWindow::updateVisibility)
    relayout();
    if (!m_clickThrough) {
        if (HWND h = hwnd(); h && !forceForeground(h))
            qInfo().noquote() << "winq: overlay could not take the foreground from" << describeWindow(GetForegroundWindow());
        window()->requestActivate();
        applyIme();
    }
}

void OverlayWindow::hide()
{
    setVisible(false);
}

void OverlayWindow::toggle()
{
    if (isVisible())
        hide();
    else
        activate();
}

void OverlayWindow::applyIme()
{
    HWND h = hwnd();
    if (!h)
        return;
    // Detaching the input context turns the IME off for this window (romaji typed as is).
    ImmAssociateContextEx(h, nullptr, m_imeEnabled ? IACE_DEFAULT : 0);
}

}  // namespace winq
