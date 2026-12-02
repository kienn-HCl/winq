#include "Power.h"

#include "HiddenWindow.h"

#include <initguid.h>  // define the GUID_* power setting constants in this translation unit
#include <powrprof.h>

namespace winq {

Power::Power(QObject *parent)
    : QObject(parent)
{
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
