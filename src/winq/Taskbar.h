#pragma once

#include <QObject>


#include <thread>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Process-wide control of the Explorer taskbar. Auto-hide stays on while at least one
// `Taskbar { autoHide: true }` exists, so hot reloads (new generation created before the old
// one is destroyed) don't make the taskbar flicker.
//
// ABM_SETSTATE changes a persisted user setting, so the original state is saved to
// %LOCALAPPDATA%\winq\taskbar-state.json and restored on exit or with `winq --restore-taskbar`.
class TaskbarController
{
public:
    static TaskbarController &instance();

    void acquireAutoHide();
    void releaseAutoHide();
    // At exit: wait for a pending change, then restore. Blocking on purpose.
    void shutdown();
    // Restore the saved state (if any). Safe to call repeatedly.
    static bool restoreSavedState();

private:
    TaskbarController() = default;
    ~TaskbarController() { joinWorker(); }
    static void applyAutoHide();
    void joinWorker();

    std::thread m_worker;
    int m_autoHideRequests = 0;
};

class Taskbar : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool autoHide READ autoHide WRITE setAutoHide NOTIFY autoHideChanged)

public:
    explicit Taskbar(QObject *parent = nullptr);
    ~Taskbar() override;

    bool autoHide() const { return m_autoHide; }
    void setAutoHide(bool autoHide);

signals:
    void autoHideChanged();

private:
    bool m_autoHide = false;
};

}  // namespace winq
