#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <thread>

#include <windows.h>

namespace winq {

// emakiWM state over its named pipe (\\.\pipe\emakiwm, `subscribe`), plus command sending.
// Reconnects automatically when emakiWM starts or restarts.
class EmakiWM : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged)
    Q_PROPERTY(QVariantList monitors READ monitors NOTIFY stateChanged)
    Q_PROPERTY(int activeMonitor READ activeMonitor NOTIFY stateChanged)
    Q_PROPERTY(QString focusedWindow READ focusedWindow NOTIFY stateChanged)
    Q_PROPERTY(bool overview READ overview NOTIFY stateChanged)
    Q_PROPERTY(QString version READ version NOTIFY stateChanged)

public:
    explicit EmakiWM(QObject *parent = nullptr);
    ~EmakiWM() override;

    bool connected() const { return m_connected; }
    QVariantMap state() const { return m_state; }
    QVariantList monitors() const { return m_monitors; }
    int activeMonitor() const { return m_state.value(QStringLiteral("active_monitor")).toInt(); }
    QString focusedWindow() const;
    bool overview() const { return m_state.value(QStringLiteral("overview")).toBool(); }
    QString version() const { return m_state.value(QStringLiteral("version")).toString(); }

    // One-shot lookup of the monitor entry for a ShellScreen (or a device name like "\\.\DISPLAY1").
    // In bindings use EmakiWMMonitor instead: a function call is not re-evaluated on state changes.
    // Each entry has: name, active, activeWorkspace, workspaces[{index, active, empty, windows[{hwnd, title}]}], work.
    Q_INVOKABLE QVariantMap monitorFor(const QVariant &screen) const;
    // Send a command with the same syntax as `emakiwmc` (e.g. "workspace down").
    // The reply arrives through commandFinished.
    Q_INVOKABLE void send(const QString &command);
    Q_INVOKABLE void focusWindow(const QString &hwnd);

signals:
    void connectedChanged();
    void stateChanged();
    void commandFinished(const QString &command, const QVariant &reply);

private:
    void subscribeLoop();
    void handleLine(const QByteArray &line);
    void setConnected(bool connected);

    std::thread m_thread;
    HANDLE m_stopEvent = nullptr;
    QVariantMap m_state;
    QVariantList m_monitors;
    bool m_connected = false;
};

}  // namespace winq

#include <QPointer>
#include <QQmlParserStatus>

namespace winq {

// Declarative view of one emakiWM monitor; updates whenever emakiWM's state changes.
//   EmakiWMMonitor { id: wm; screen: modelData }   // ShellScreen or device name
//   Repeater { model: wm.workspaces ... }
class EmakiWMMonitor : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QVariant screen READ screen WRITE setScreen NOTIFY screenChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY changed)
    Q_PROPERTY(int index READ index NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(int activeWorkspace READ activeWorkspace NOTIFY changed)
    Q_PROPERTY(QVariantList workspaces READ workspaces NOTIFY changed)

public:
    explicit EmakiWMMonitor(QObject *parent = nullptr);

    QVariant screen() const { return m_screen; }
    void setScreen(const QVariant &screen);
    bool valid() const { return !m_data.isEmpty(); }
    int index() const { return m_data.value(QStringLiteral("index"), -1).toInt(); }
    bool active() const { return m_data.value(QStringLiteral("active")).toBool(); }
    int activeWorkspace() const { return m_data.value(QStringLiteral("activeWorkspace"), -1).toInt(); }
    QVariantList workspaces() const { return m_data.value(QStringLiteral("workspaces")).toList(); }

    void classBegin() override {}
    void componentComplete() override;

signals:
    void screenChanged();
    void changed();

private:
    void update();

    QPointer<EmakiWM> m_wm;
    QVariant m_screen;
    QVariantMap m_data;
};

}  // namespace winq
