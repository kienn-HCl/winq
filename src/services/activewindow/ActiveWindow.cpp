#include "ActiveWindow.h"

#include <QFileInfo>
#include <QList>

namespace winq {

namespace {

// WinEvent callbacks carry no user data; route them to every live instance (one per generation).
QList<ActiveWindow *> &instances()
{
    static QList<ActiveWindow *> list;
    return list;
}

QString windowText(HWND hwnd)
{
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0)
        return {};
    std::wstring buf(size_t(len) + 1, L'\0');
    const int got = GetWindowTextW(hwnd, buf.data(), len + 1);
    return QString::fromWCharArray(buf.data(), got);
}

QString processPath(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    wchar_t path[MAX_PATH * 2];
    DWORD size = DWORD(std::size(path));
    QString result;
    if (QueryFullProcessImageNameW(process, 0, path, &size))
        result = QString::fromWCharArray(path, int(size));
    CloseHandle(process);
    return result;
}

}  // namespace

ActiveWindow::ActiveWindow(QObject *parent)
    : QObject(parent)
{
    instances().append(this);
    // Out-of-context hooks are delivered on this (GUI) thread through its message loop.
    m_foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                       &ActiveWindow::winEventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    m_nameHook = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, nullptr,
                                 &ActiveWindow::winEventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    m_menuHook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPEND, nullptr,
                                 &ActiveWindow::winEventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    update(GetForegroundWindow());
}

ActiveWindow::~ActiveWindow()
{
    if (m_foregroundHook)
        UnhookWinEvent(m_foregroundHook);
    if (m_nameHook)
        UnhookWinEvent(m_nameHook);
    if (m_menuHook)
        UnhookWinEvent(m_menuHook);
    instances().removeAll(this);
}

QString ActiveWindow::hwnd() const
{
    return m_hwnd ? QStringLiteral("0x%1").arg(quintptr(m_hwnd), 0, 16) : QString();
}

QString ActiveWindow::exe() const
{
    return QFileInfo(m_exePath).fileName();
}

void CALLBACK ActiveWindow::winEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG idChild, DWORD,
                                         DWORD)
{
    if (event == EVENT_SYSTEM_MENUPOPUPSTART || event == EVENT_SYSTEM_MENUPOPUPEND) {
        for (ActiveWindow *w : std::as_const(instances())) {
            w->m_menuDepth = qMax(0, w->m_menuDepth + (event == EVENT_SYSTEM_MENUPOPUPSTART ? 1 : -1));
            emit w->changed();
        }
        return;
    }
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd)
        return;
    for (ActiveWindow *w : std::as_const(instances())) {
        if (event == EVENT_SYSTEM_FOREGROUND)
            w->update(hwnd);
        else if (event == EVENT_OBJECT_NAMECHANGE && hwnd == w->m_hwnd)
            w->refreshTitle();
    }
}

void ActiveWindow::update(HWND hwnd)
{
    m_hwnd = hwnd;
    m_title = hwnd ? windowText(hwnd) : QString();
    m_exePath = hwnd ? processPath(hwnd) : QString();
    wchar_t cls[256] = {};
    m_className = hwnd && GetClassNameW(hwnd, cls, int(std::size(cls))) ? QString::fromWCharArray(cls) : QString();
    emit changed();
}

void ActiveWindow::refreshTitle()
{
    const QString title = windowText(m_hwnd);
    if (title == m_title)
        return;
    m_title = title;
    emit changed();
}

}  // namespace winq
