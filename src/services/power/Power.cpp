#include "Power.h"

#include "HiddenWindow.h"

#include <QDebug>
#include <QList>

#include <initguid.h>  // define the GUID_* power setting constants in this translation unit
#include <powrprof.h>
#include <powersetting.h>
#include <winioctl.h>
#include <setupapi.h>
#include <devguid.h>
#include <batclass.h>

#include "Threading.h"

#include <QPointer>

namespace winq {

namespace {

// One power request for the whole process, shared by every generation's Power singleton.
HANDLE g_powerRequest = nullptr;
QList<Power *> g_powerInstances;

// Power mode overlays (Settings > System > Power > Power mode).
constexpr GUID kOverlayEfficiency = {0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}};
constexpr GUID kOverlayBalanced = {0x00000000, 0x0000, 0x0000, {0, 0, 0, 0, 0, 0, 0, 0}};
constexpr GUID kOverlayPerformance = {0xded574b5, 0x45a0, 0x4f42, {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38}};

using SetOverlayFn = DWORD(WINAPI *)(GUID);

void CALLBACK effectiveModeChanged(EFFECTIVE_POWER_MODE mode, void *context)
{
    auto *self = static_cast<QPointer<Power> *>(context);
    postToGui(*self, [mode](Power *p) { p->applyEffectiveMode(int(mode)); });
}

// First battery's capacities and status through the battery class driver.
struct BatteryDetails {
    int design = 0, full = 0, cycles = -1;
    qreal rateW = 0;
};

BatteryDetails queryBattery()
{
    BatteryDetails out;
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_DEVCLASS_BATTERY, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE)
        return out;
    SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
    if (SetupDiEnumDeviceInterfaces(devs, nullptr, &GUID_DEVCLASS_BATTERY, 0, &iface)) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(devs, &iface, nullptr, 0, &size, nullptr);
        std::vector<char> buf(size);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buf.data());
        detail->cbSize = sizeof(*detail);
        if (size && SetupDiGetDeviceInterfaceDetailW(devs, &iface, detail, size, nullptr, nullptr)) {
            HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                DWORD wait = 0, got = 0;
                BATTERY_QUERY_INFORMATION bqi{};
                if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof(wait), &bqi.BatteryTag, sizeof(bqi.BatteryTag), &got, nullptr)
                    && bqi.BatteryTag) {
                    BATTERY_INFORMATION info{};
                    bqi.InformationLevel = BatteryInformation;
                    if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &bqi, sizeof(bqi), &info, sizeof(info), &got, nullptr)) {
                        out.design = int(info.DesignedCapacity);
                        out.full = int(info.FullChargedCapacity);
                        out.cycles = int(info.CycleCount);
                    }
                    BATTERY_WAIT_STATUS ws{};
                    ws.BatteryTag = bqi.BatteryTag;
                    BATTERY_STATUS status{};
                    if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_STATUS, &ws, sizeof(ws), &status, sizeof(status), &got, nullptr)
                        && status.Rate != BATTERY_UNKNOWN_RATE)
                        out.rateW = LONG(status.Rate) / 1000.0;  // mW, signed
                }
                CloseHandle(h);
            }
        }
    }
    SetupDiDestroyDeviceInfoList(devs);
    return out;
}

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
    m_modeContext = new QPointer<Power>(this);
    if (FAILED(PowerRegisterForEffectivePowerModeNotifications(EFFECTIVE_POWER_MODE_V2, effectiveModeChanged,
                                                               m_modeContext, &m_modeHandle)))
        m_modeHandle = nullptr;
    const GUID settings[] = {GUID_ACDC_POWER_SOURCE, GUID_BATTERY_PERCENTAGE_REMAINING, GUID_POWER_SAVING_STATUS};
    for (int i = 0; i < 3; ++i)
        m_notifications[i] = RegisterPowerSettingNotification(m_window->hwnd(), &settings[i], DEVICE_NOTIFY_WINDOW_HANDLE);
    refresh();
}

Power::~Power()
{
    g_powerInstances.removeAll(this);
    if (m_modeHandle)
        PowerUnregisterFromEffectivePowerModeNotifications(m_modeHandle);
    // Unregistering waits for running callbacks, so the context can go now.
    delete static_cast<QPointer<Power> *>(m_modeContext);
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
    if (m_hasBattery)
        refreshBatteryDetails();
    emit changed();
}

}  // namespace winq

namespace winq {

void Power::refreshBatteryDetails()
{
    const BatteryDetails b = queryBattery();
    m_designCapacity = b.design;
    m_fullCapacity = b.full;
    m_cycleCount = b.cycles;
    m_rate = b.rateW;
}

void Power::applyEffectiveMode(int mode)
{
    QString name;
    switch (EFFECTIVE_POWER_MODE(mode)) {
    case EffectivePowerModeBatterySaver:
    case EffectivePowerModeBetterBattery: name = QStringLiteral("efficiency"); break;
    case EffectivePowerModeBalanced: name = QStringLiteral("balanced"); break;
    case EffectivePowerModeHighPerformance:
    case EffectivePowerModeMaxPerformance: name = QStringLiteral("performance"); break;
    default: break;  // game mode, mixed reality: overlays on top of the user's choice
    }
    if (name.isEmpty() || name == m_powerMode)
        return;
    m_powerMode = name;
    emit powerModeChanged();
}

void Power::setPowerMode(const QString &mode)
{
    const GUID *overlay = mode == QLatin1String("efficiency") ? &kOverlayEfficiency
                          : mode == QLatin1String("balanced") ? &kOverlayBalanced
                          : mode == QLatin1String("performance") ? &kOverlayPerformance
                                                                 : nullptr;
    if (!overlay) {
        qWarning().noquote() << "Power: unknown power mode" << mode;
        return;
    }
    static const auto setOverlay = reinterpret_cast<SetOverlayFn>(
        GetProcAddress(GetModuleHandleW(L"powrprof.dll"), "PowerSetActiveOverlayScheme"));
    if (!setOverlay) {
        qWarning() << "Power: PowerSetActiveOverlayScheme is not available";
        return;
    }
    if (const DWORD err = setOverlay(*overlay))
        qWarning() << "Power: could not set the power mode, error" << err;
    // The new mode arrives through the effective power mode notification.
}

}  // namespace winq
