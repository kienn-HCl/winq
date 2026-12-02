#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include <windows.h>

namespace winq {

class HiddenWindow;

// Battery and power source. Event driven through power setting notifications.
class Power : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(bool pluggedIn READ pluggedIn NOTIFY changed)
    Q_PROPERTY(bool charging READ charging NOTIFY changed)
    Q_PROPERTY(int secondsRemaining READ secondsRemaining NOTIFY changed)
    Q_PROPERTY(bool batterySaver READ batterySaver NOTIFY changed)
    Q_PROPERTY(bool keepAwake READ keepAwake WRITE setKeepAwake NOTIFY keepAwakeChanged)

public:
    explicit Power(QObject *parent = nullptr);
    ~Power() override;

    bool hasBattery() const { return m_hasBattery; }
    int percent() const { return m_percent; }  // -1 if unknown
    bool pluggedIn() const { return m_pluggedIn; }
    bool charging() const { return m_charging; }
    int secondsRemaining() const { return m_secondsRemaining; }  // -1 if unknown or plugged in
    bool batterySaver() const { return m_batterySaver; }
    // Keep the display on and the PC from sleeping (a power request, as video players use).
    // Process-wide: survives reloads; released when winq exits.
    bool keepAwake() const;
    void setKeepAwake(bool on);

signals:
    void changed();
    void keepAwakeChanged();

private:
    void refresh();

    std::unique_ptr<HiddenWindow> m_window;
    HPOWERNOTIFY m_notifications[3] = {};
    bool m_hasBattery = false;
    int m_percent = -1;
    bool m_pluggedIn = false;
    bool m_charging = false;
    int m_secondsRemaining = -1;
    bool m_batterySaver = false;
};

}  // namespace winq
