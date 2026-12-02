#include "Power.h"

#include "HiddenWindow.h"

#include <QDebug>
#include <QList>

#include <initguid.h>  // define the GUID_* power setting constants in this translation unit
#include <powrprof.h>

namespace winq {

namespace {

// One power request for the whole process, shared by every generation's Power singleton.
HANDLE g_powerRequest = nullptr;
QList<Power *> g_powerInstances;

}  // namespace

bool Power::keepAwake() const
{
    return g_powerRequest != nullptr;
}

void Power::setKeepAwake(bool on)
{
    if (on == keepAwake())
        return;
    if (on) {
        REASON_CONTEXT reason{};
        reason.Version = POWER_REQUEST_CONTEXT_VERSION;
        reason.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
        wchar_t text[] = L"winq: keep awake";
        reason.Reason.SimpleReasonString = text;
        HANDLE request = PowerCreateRequest(&reason);
        if (request == INVALID_HANDLE_VALUE) {
            qWarning() << "Power: PowerCreateRequest failed" << GetLastError();
            return;
        }
        if (!PowerSetRequest(request, PowerRequestDisplayRequired) || !PowerSetRequest(request, PowerRequestSystemRequired)) {
            qWarning() << "Power: PowerSetRequest failed" << GetLastError();
            CloseHandle(request);
            return;
        }
        g_powerRequest = request;
    } else {
        PowerClearRequest(g_powerRequest, PowerRequestDisplayRequired);
        PowerClearRequest(g_powerRequest, PowerRequestSystemRequired);
        CloseHandle(g_powerRequest);
        g_powerRequest = nullptr;
    }
    qInfo().noquote() << "winq: keep awake" << (on ? "on" : "off");
    for (Power *p : std::as_const(g_powerInstances))
        emit p->keepAwakeChanged();
}

Power::Power(QObject *parent)
    : QObject(parent)
{
    g_powerInstances.append(this);
    m_window = std::make_unique<HiddenWindow>([this](UINT message, WPARAM, LPARAM) {
        if (message == WM_POWERBROADCAST)
            refresh();
    });
    const GUID settings[] = {GUID_ACDC_POWER_SOURCE, GUID_BATTERY_PERCENTAGE_REMAINING, GUID_POWER_SAVING_STATUS};
    for (int i = 0; i < 3; ++i)
        m_notifications[i] = RegisterPowerSettingNotification(m_window->hwnd(), &settings[i], DEVICE_NOTIFY_WINDOW_HANDLE);
    refresh();
}

Power::~Power()
{
    g_powerInstances.removeAll(this);
    for (HPOWERNOTIFY n : m_notifications) {
        if (n)
            UnregisterPowerSettingNotification(n);
    }
}

void Power::refresh()
{
    SYSTEM_POWER_STATUS s{};
    if (!GetSystemPowerStatus(&s))
        return;
    // BatteryFlag: 128 = no system battery, 255 = unknown.
    m_hasBattery = s.BatteryFlag != 128 && s.BatteryFlag != 255;
    m_percent = s.BatteryLifePercent == 255 ? -1 : s.BatteryLifePercent;
    m_pluggedIn = s.ACLineStatus == 1;
    m_charging = (s.BatteryFlag & 8) != 0;
    m_secondsRemaining = s.BatteryLifeTime == DWORD(-1) ? -1 : int(s.BatteryLifeTime);
    m_batterySaver = s.SystemStatusFlag == 1;
    emit changed();
}

}  // namespace winq
