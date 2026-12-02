#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <windows.h>

namespace winq {

// The foreground window: title, executable, class. Follows focus changes and title changes
// (e.g. browser tabs) through WinEvent hooks, independent of any window manager.
class ActiveWindow : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString hwnd READ hwnd NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString exe READ exe NOTIFY changed)
    Q_PROPERTY(QString exePath READ exePath NOTIFY changed)
    Q_PROPERTY(QString className READ className NOTIFY changed)
    // A standard (Win32) popup menu is open somewhere, e.g. the context menu of a tray icon.
    Q_PROPERTY(bool menuOpen READ menuOpen NOTIFY changed)

public:
    explicit ActiveWindow(QObject *parent = nullptr);
    ~ActiveWindow() override;

    QString hwnd() const;
    QString title() const { return m_title; }
    QString exe() const;
    QString exePath() const { return m_exePath; }
    QString className() const { return m_className; }
    bool menuOpen() const { return m_menuDepth > 0; }

signals:
    void changed();

private:
    static void CALLBACK winEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG idObject, LONG idChild,
                                      DWORD thread, DWORD time);
    void update(HWND hwnd);
    void refreshTitle();

    HWINEVENTHOOK m_foregroundHook = nullptr;
    HWINEVENTHOOK m_nameHook = nullptr;
    HWINEVENTHOOK m_menuHook = nullptr;
    int m_menuDepth = 0;  // submenus nest
    HWND m_hwnd = nullptr;
    QString m_title;
    QString m_exePath;
    QString m_className;
};

}  // namespace winq
