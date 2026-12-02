#include "Taskbar.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <windows.h>
#include <shellapi.h>

namespace winq {

namespace {

QString stateFilePath()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir(base).absoluteFilePath(QStringLiteral("winq/taskbar-state.json"));
}

APPBARDATA taskbarData()
{
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    return abd;
}

UINT currentState()
{
    APPBARDATA abd = taskbarData();
    return static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &abd));
}

void setState(UINT state)
{
    APPBARDATA abd = taskbarData();
    abd.lParam = static_cast<LPARAM>(state);
    SHAppBarMessage(ABM_SETSTATE, &abd);
}

}  // namespace

TaskbarController &TaskbarController::instance()
{
    static TaskbarController controller;
    return controller;
}

void TaskbarController::acquireAutoHide()
{
    if (m_autoHideRequests++ > 0)
        return;

    const UINT state = currentState();
    if (state & ABS_AUTOHIDE)
        return;  // already auto-hidden by the user; nothing to restore later

    setState(ABS_AUTOHIDE | (state & ABS_ALWAYSONTOP));

    // Windows 11 only allows auto-hide while the taskbar is at the bottom; with the taskbar on
    // another edge ABM_SETSTATE is ignored (and ABM_GETSTATE reports 0). Nothing changed, so
    // there is nothing to restore.
    if (!(currentState() & ABS_AUTOHIDE)) {
        qWarning().noquote()
            << "winq: Windows did not auto-hide the taskbar."
            << "Windows 11 allows this only while the taskbar is at the bottom of the screen;"
            << "move it there or keep it visible.";
        return;
    }

    // Keep the first saved state if a previous run crashed before restoring.
    const QString path = stateFilePath();
    if (!QFile::exists(path)) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QJsonDocument(QJsonObject{{QStringLiteral("state"), int(state)}}).toJson());
    }
}

void TaskbarController::releaseAutoHide()
{
    if (m_autoHideRequests <= 0 || --m_autoHideRequests > 0)
        return;
    restoreSavedState();
}

bool TaskbarController::restoreSavedState()
{
    QFile f(stateFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if (obj.contains(QStringLiteral("state")))
        setState(static_cast<UINT>(obj.value(QStringLiteral("state")).toInt()));
    f.remove();
    return true;
}

Taskbar::Taskbar(QObject *parent)
    : QObject(parent)
{
}

Taskbar::~Taskbar()
{
    if (m_autoHide)
        TaskbarController::instance().releaseAutoHide();
}

void Taskbar::setAutoHide(bool autoHide)
{
    if (m_autoHide == autoHide)
        return;
    m_autoHide = autoHide;
    if (autoHide)
        TaskbarController::instance().acquireAutoHide();
    else
        TaskbarController::instance().releaseAutoHide();
    emit autoHideChanged();
}

}  // namespace winq
