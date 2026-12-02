#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>
#include <QtMath>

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
    // Battery details (from the battery driver; 0 / -1 when unknown). Capacities in mWh.
    Q_PROPERTY(int designCapacity READ designCapacity NOTIFY changed)
    Q_PROPERTY(int fullCapacity READ fullCapacity NOTIFY changed)
    Q_PROPERTY(int health READ health NOTIFY changed)          // fullCapacity / designCapacity, %
    Q_PROPERTY(int cycleCount READ cycleCount NOTIFY changed)
    Q_PROPERTY(qreal rate READ rate NOTIFY changed)            // W; negative while discharging
    // Windows power mode: "efficiency", "balanced", "performance" (or "" if unknown). Writable;
    // setting it uses PowerSetActiveOverlayScheme (undocumented, as the Settings app does).
    Q_PROPERTY(QString powerMode READ powerMode WRITE setPowerMode NOTIFY powerModeChanged)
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
    int designCapacity() const { return m_designCapacity; }
    int fullCapacity() const { return m_fullCapacity; }
    int health() const { return m_designCapacity > 0 ? qRound(100.0 * m_fullCapacity / m_designCapacity) : -1; }
    int cycleCount() const { return m_cycleCount; }
    qreal rate() const { return m_rate; }
    QString powerMode() const { return m_powerMode; }
    void setPowerMode(const QString &mode);
    void applyEffectiveMode(int mode);  // GUI thread

    // Re-read the status now (the charge rate has no change event; poll while showing it).
    Q_INVOKABLE void refresh();
    // Keep the display on and the PC from sleeping (a power request, as video players use).
    // Process-wide: survives reloads; released when winq exits.
    bool keepAwake() const;
    void setKeepAwake(bool on);

signals:
    void changed();
    void keepAwakeChanged();
    void powerModeChanged();

private:
    void refreshBatteryDetails();

    std::unique_ptr<HiddenWindow> m_window;
    HPOWERNOTIFY m_notifications[3] = {};
    bool m_hasBattery = false;
    int m_percent = -1;
    bool m_pluggedIn = false;
    bool m_charging = false;
    int m_secondsRemaining = -1;
    bool m_batterySaver = false;
    int m_designCapacity = 0;
    int m_fullCapacity = 0;
    int m_cycleCount = -1;
    qreal m_rate = 0;
    QString m_powerMode;
    void *m_modeHandle = nullptr;
    void *m_modeContext = nullptr;  // QPointer<Power>* for the mode callback
};

}  // namespace winq
