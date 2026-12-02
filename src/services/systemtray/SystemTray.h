#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Notification area icons of other applications, for showing them in a bar (FR-8 `SystemTray`).
//   SystemTray.items   [{ key, tooltip, icon, exe }]   icon: data: URL usable as Image.source
//   SystemTray.click(key, "left" | "right" | "middle" | "double", globalX, globalY)
//
// How: apps send their icons (Shell_NotifyIcon) to the first window of class "Shell_TrayWnd".
// winq registers such a window, keeps it above Explorer's, records the icons and forwards every
// message to Explorer unchanged, so the real taskbar keeps working. On start it broadcasts
// "TaskbarCreated" so running apps re-add their icons. Process-wide: survives reloads.
class SystemTray : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)

public:
    explicit SystemTray(QObject *parent = nullptr);

    QVariantList items() const;
    // x, y: where the click happened, in global logical coordinates (for menus that open there).
    Q_INVOKABLE void click(const QString &key, const QString &button, int x = -1, int y = -1);

signals:
    void itemsChanged();
};

}  // namespace winq
