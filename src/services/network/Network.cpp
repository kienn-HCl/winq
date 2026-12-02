// WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Networking.Connectivity.h>

#include "Network.h"

#include "Threading.h"

#include <QDebug>
#include <QPointer>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <wlanapi.h>

#include <thread>

namespace winq {

namespace nc = winrt::Windows::Networking::Connectivity;
namespace radios = winrt::Windows::Devices::Radios;

namespace {

QString toQString(const winrt::hstring &s)
{
    return QString::fromWCharArray(s.c_str(), int(s.size()));
}

QString ssidString(const DOT11_SSID &ssid)
{
    return QString::fromUtf8(reinterpret_cast<const char *>(ssid.ucSSID), int(ssid.uSSIDLength));
}

QString sockaddrString(const SOCKADDR *addr)
{
    wchar_t buf[INET6_ADDRSTRLEN] = {};
    if (addr->sa_family == AF_INET)
        InetNtopW(AF_INET, &reinterpret_cast<const sockaddr_in *>(addr)->sin_addr, buf, std::size(buf));
    else if (addr->sa_family == AF_INET6)
        InetNtopW(AF_INET6, &reinterpret_cast<const sockaddr_in6 *>(addr)->sin6_addr, buf, std::size(buf));
    return QString::fromWCharArray(buf);
}

// Details of the adapter with the given id ("{GUID}") from GetAdaptersAddresses.
QVariantMap adapterDetails(const QString &adapterId)
{
    QVariantMap out;
    ULONG size = 16 * 1024;
    std::vector<char> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 3 && rc == ERROR_BUFFER_OVERFLOW; ++i) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST
                                                 | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()), &size);
    }
    if (rc != NO_ERROR)
        return out;
    for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()); a; a = a->Next) {
        if (QString::fromLatin1(a->AdapterName).compare(adapterId, Qt::CaseInsensitive) != 0)
            continue;
        out[QStringLiteral("adapter")] = QString::fromWCharArray(a->Description);
        QString ipv4, ipv6;
        for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
            const QString s = sockaddrString(u->Address.lpSockaddr);
            if (u->Address.lpSockaddr->sa_family == AF_INET && ipv4.isEmpty())
                ipv4 = s;
            // Prefer a global address over the link-local fe80:: one.
            else if (u->Address.lpSockaddr->sa_family == AF_INET6 && (ipv6.isEmpty() || ipv6.startsWith(QLatin1String("fe80"))))
                ipv6 = s;
        }
        out[QStringLiteral("ipv4")] = ipv4;
        out[QStringLiteral("ipv6")] = ipv6;
        for (auto *g = a->FirstGatewayAddress; g; g = g->Next) {
            if (g->Address.lpSockaddr->sa_family == AF_INET) {
                out[QStringLiteral("gateway")] = sockaddrString(g->Address.lpSockaddr);
                break;
            }
        }
        QStringList mac;
        for (ULONG i = 0; i < a->PhysicalAddressLength; ++i)
            mac << QStringLiteral("%1").arg(a->PhysicalAddress[i], 2, 16, QLatin1Char('0')).toUpper();
        out[QStringLiteral("mac")] = mac.join(QLatin1Char(':'));
        out[QStringLiteral("linkSpeed")] = qint64(qMax(a->TransmitLinkSpeed, a->ReceiveLinkSpeed) / 1000000);
        break;
    }
    return out;
}

QString xmlEscape(const QString &s)
{
    return s.toHtmlEscaped();
}

// Signal strength has no change event; poll it only while on Wi-Fi.
constexpr int kSignalPollMs = 30000;
constexpr int kSettleMs = 3000;
constexpr int kSettleTries = 20;

}  // namespace

struct NetworkPrivate {
    winrt::event_token statusToken{};
    HANDLE wlan = nullptr;
    GUID iface{};
    bool hasIface = false;
    QPointer<Network> *context = nullptr;  // for the WLAN callback
    radios::Radio radio{nullptr};
    winrt::event_token radioToken{};
};

namespace {

void WINAPI wlanCallback(PWLAN_NOTIFICATION_DATA data, PVOID ctx)
{
    auto *self = static_cast<QPointer<Network> *>(ctx);
    const int source = int(data->NotificationSource);
    const int code = int(data->NotificationCode);
    QString profile;
    int reason = 0;
    if (source == WLAN_NOTIFICATION_SOURCE_ACM
        && (code == wlan_notification_acm_connection_complete || code == wlan_notification_acm_connection_attempt_fail
            || code == wlan_notification_acm_disconnected)
        && data->dwDataSize >= sizeof(WLAN_CONNECTION_NOTIFICATION_DATA)) {
        const auto *c = static_cast<const WLAN_CONNECTION_NOTIFICATION_DATA *>(data->pData);
        profile = QString::fromWCharArray(c->strProfileName);
        reason = int(c->wlanReasonCode);
    }
    postToGui(*self, [=](Network *n) { n->onWlanNotification(source, code, profile, reason); });
}

}  // namespace

Network::Network(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<NetworkPrivate>())
{
    m_signalTimer.setInterval(kSignalPollMs);
    connect(&m_signalTimer, &QTimer::timeout, this, &Network::refresh);
    m_settleTimer.setSingleShot(true);
    m_settleTimer.setInterval(kSettleMs);
    connect(&m_settleTimer, &QTimer::timeout, this, &Network::refresh);

    QPointer<Network> self(this);
    try {
        d->statusToken = nc::NetworkInformation::NetworkStatusChanged(
            [self](auto &&) { postToGui(self, [](Network *n) { n->refresh(); }); });
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Network: status events unavailable:" << toQString(e.message());
    }

    // Native Wifi: the network list, connecting, and its events.
    DWORD version = 0;
    if (WlanOpenHandle(2, nullptr, &version, &d->wlan) == ERROR_SUCCESS) {
        WLAN_INTERFACE_INFO_LIST *list = nullptr;
        if (WlanEnumInterfaces(d->wlan, nullptr, &list) == ERROR_SUCCESS) {
            if (list->dwNumberOfItems > 0) {
                d->iface = list->InterfaceInfo[0].InterfaceGuid;
                d->hasIface = true;
            }
            WlanFreeMemory(list);
        }
        d->context = new QPointer<Network>(this);
        WlanRegisterNotification(d->wlan, WLAN_NOTIFICATION_SOURCE_ACM | WLAN_NOTIFICATION_SOURCE_MSM, TRUE, wlanCallback,
                                 d->context, nullptr, nullptr);
    } else {
        d->wlan = nullptr;
    }

    // The Wi-Fi radio (on/off), as the quick settings toggle uses it. Looked up off the GUI thread.
    std::thread([self] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            for (const auto &r : radios::Radio::GetRadiosAsync().get()) {
                if (r.Kind() != radios::RadioKind::WiFi)
                    continue;
                postToGui(self, [r](Network *n) {
                    n->d->radio = r;
                    QPointer<Network> weak(n);
                    n->d->radioToken = r.StateChanged([weak](auto &&, auto &&) {
                        postToGui(weak, [](Network *n) { n->syncRadioState(); });
                    });
                });
                break;
            }
        } catch (const winrt::hresult_error &e) {
            qWarning().noquote() << "Network: Wi-Fi radio unavailable:" << toQString(e.message());
        }
    }).detach();

    syncRadioState();
    refresh();
    refreshWifi();
}

Network::~Network()
{
    if (d->statusToken)
        nc::NetworkInformation::NetworkStatusChanged(d->statusToken);
    if (d->radio && d->radioToken)
        d->radio.StateChanged(d->radioToken);
    if (d->wlan) {
        // Closing waits for running callbacks; the context can go afterwards.
        WlanRegisterNotification(d->wlan, WLAN_NOTIFICATION_SOURCE_NONE, TRUE, nullptr, nullptr, nullptr, nullptr);
        WlanCloseHandle(d->wlan, nullptr);
    }
    delete d->context;
}

void Network::refresh()
{
    QString connectivity = QStringLiteral("none");
    QString type = QStringLiteral("none");
    QString name;
    QString ssid;
    int bars = -1;
    QVariantMap details;

    try {
        if (const auto profile = nc::NetworkInformation::GetInternetConnectionProfile()) {
            switch (profile.GetNetworkConnectivityLevel()) {
            case nc::NetworkConnectivityLevel::None: connectivity = QStringLiteral("none"); break;
            case nc::NetworkConnectivityLevel::LocalAccess: connectivity = QStringLiteral("local"); break;
            case nc::NetworkConnectivityLevel::ConstrainedInternetAccess: connectivity = QStringLiteral("constrained"); break;
            case nc::NetworkConnectivityLevel::InternetAccess: connectivity = QStringLiteral("internet"); break;
            }
            name = toQString(profile.ProfileName());
            const auto adapter = profile.NetworkAdapter();
            if (profile.IsWlanConnectionProfile()) {
                type = QStringLiteral("wifi");
                ssid = toQString(profile.WlanConnectionProfileDetails().GetConnectedSsid());
            } else if (profile.IsWwanConnectionProfile()) {
                type = QStringLiteral("cellular");
            } else if (adapter && adapter.IanaInterfaceType() == 6 /* ethernetCsmacd */) {
                type = QStringLiteral("ethernet");
            } else {
                type = QStringLiteral("other");
            }
            if (const auto signal = profile.GetSignalBars())
                bars = signal.Value();
            if (adapter) {
                const winrt::guid id = adapter.NetworkAdapterId();
                wchar_t text[64] = {};
                StringFromGUID2(reinterpret_cast<const GUID &>(id), text, int(std::size(text)));
                details = adapterDetails(QString::fromWCharArray(text));
            }
        }
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Network: query failed:" << toQString(e.message());
    }

    if (type == QLatin1String("wifi"))
        m_signalTimer.start();
    else
        m_signalTimer.stop();

    // Right after connecting, Windows is still probing for internet access (constrained /
    // local) and does not always report the outcome; check again for a while.
    if (type != QLatin1String("none") && connectivity != QLatin1String("internet")) {
        if (m_settleTries < kSettleTries) {
            ++m_settleTries;
            m_settleTimer.start();
        }
    } else {
        m_settleTries = 0;
    }

    if (connectivity == m_connectivity && type == m_type && name == m_name && ssid == m_ssid && bars == m_signalBars
        && details == m_details)
        return;
    m_connectivity = connectivity;
    m_type = type;
    m_name = name;
    m_ssid = ssid;
    m_signalBars = bars;
    m_details = details;
    emit changed();
}

// The adapter's radio as Native Wifi reports it (Radio.State can stay stale in desktop apps).
// Returns -1 if unknown.
int Network::readRadioState() const
{
    if (!d->wlan || !d->hasIface)
        return -1;
    DWORD size = 0;
    WLAN_RADIO_STATE *state = nullptr;
    if (WlanQueryInterface(d->wlan, &d->iface, wlan_intf_opcode_radio_state, nullptr, &size,
                           reinterpret_cast<PVOID *>(&state), nullptr) != ERROR_SUCCESS || !state)
        return -1;
    bool on = false;
    for (DWORD i = 0; i < state->dwNumberOfPhys; ++i) {
        const auto &phy = state->PhyRadioState[i];
        on = on || (phy.dot11SoftwareRadioState == dot11_radio_state_on && phy.dot11HardwareRadioState == dot11_radio_state_on);
    }
    WlanFreeMemory(state);
    return on ? 1 : 0;
}

void Network::syncRadioState()
{
    if (const int s = readRadioState(); s >= 0)
        applyRadioState(s == 1);
}

bool Network::wifiAvailable() const
{
    return d->hasIface;
}

void Network::applyRadioState(bool on)
{
    if (on == m_wifiEnabled)
        return;
    qInfo() << "Network: Wi-Fi radio" << (on ? "on" : "off");
    m_wifiEnabled = on;
    if (on)
        scan();
    refreshWifi();
    // refreshWifi only signals when the list changed, which may already have happened.
    emit wifiChanged();
}

void Network::setWifiEnabled(bool on)
{
    if (!d->radio) {
        qWarning() << "Network: no Wi-Fi radio to switch";
        return;
    }
    QPointer<Network> self(this);
    radios::Radio radio = d->radio;
    std::thread([self, radio, on] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            radios::Radio::RequestAccessAsync().get();
            const auto result = radio.SetStateAsync(on ? radios::RadioState::On : radios::RadioState::Off).get();
            if (result != radios::RadioAccessStatus::Allowed)
                qWarning() << "Network: switching Wi-Fi was refused:" << int(result);
            // StateChanged does not always arrive; read the result back.
            postToGui(self, [](Network *n) { n->syncRadioState(); });
        } catch (const winrt::hresult_error &e) {
            qWarning().noquote() << "Network: switching Wi-Fi failed:" << toQString(e.message());
        }
    }).detach();
}

void Network::scan()
{
    if (d->wlan && d->hasIface)
        WlanScan(d->wlan, &d->iface, nullptr, nullptr, nullptr);
}

void Network::refreshWifi()
{
    QVariantList networks;
    QString error;
    if (d->wlan && d->hasIface && m_wifiEnabled) {
        WLAN_AVAILABLE_NETWORK_LIST *list = nullptr;
        const DWORD rc = WlanGetAvailableNetworkList(d->wlan, &d->iface, 0, nullptr, &list);
        if (rc == ERROR_ACCESS_DENIED) {
            error = QStringLiteral("location");
        } else if (rc == ERROR_SUCCESS) {
            // One entry per SSID: the list repeats an SSID for its saved profile and the raw network.
            QHash<QString, QVariantMap> bySsid;
            for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
                const WLAN_AVAILABLE_NETWORK &n = list->Network[i];
                const QString ssid = ssidString(n.dot11Ssid);
                if (ssid.isEmpty())
                    continue;  // hidden network
                QVariantMap &e = bySsid[ssid];
                e[QStringLiteral("ssid")] = ssid;
                e[QStringLiteral("signal")] = qMax(e.value(QStringLiteral("signal"), 0).toInt(), int(n.wlanSignalQuality));
                e[QStringLiteral("secured")] = e.value(QStringLiteral("secured")).toBool() || n.bSecurityEnabled;
                e[QStringLiteral("connected")] = e.value(QStringLiteral("connected")).toBool() || (n.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED);
                if (n.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) {
                    e[QStringLiteral("known")] = true;
                    e[QStringLiteral("profile")] = QString::fromWCharArray(n.strProfileName);
                } else if (!e.contains(QStringLiteral("known"))) {
                    e[QStringLiteral("known")] = false;
                }
                // How to build a profile for a new network.
                if (!e.contains(QStringLiteral("auth"))) {
                    QString auth;
                    switch (n.dot11DefaultAuthAlgorithm) {
                    case DOT11_AUTH_ALGO_80211_OPEN: auth = n.bSecurityEnabled ? QString() : QStringLiteral("open"); break;
                    case DOT11_AUTH_ALGO_RSNA_PSK: auth = QStringLiteral("WPA2PSK"); break;
                    case DOT11_AUTH_ALGO_WPA_PSK: auth = QStringLiteral("WPAPSK"); break;
                    case DOT11_AUTH_ALGO_WPA3_SAE: auth = QStringLiteral("WPA3SAE"); break;
                    default: break;  // enterprise and others: use the Windows settings
                    }
                    e[QStringLiteral("auth")] = auth;
                }
            }
            WlanFreeMemory(list);
            for (const QVariantMap &e : std::as_const(bySsid))
                networks.append(e);
            std::sort(networks.begin(), networks.end(), [](const QVariant &a, const QVariant &b) {
                const QVariantMap x = a.toMap(), y = b.toMap();
                if (x[QStringLiteral("connected")].toBool() != y[QStringLiteral("connected")].toBool())
                    return x[QStringLiteral("connected")].toBool();
                return x[QStringLiteral("signal")].toInt() > y[QStringLiteral("signal")].toInt();
            });
        }
    }
    if (networks == m_wifiNetworks && error == m_wifiError)
        return;
    m_wifiNetworks = networks;
    m_wifiError = error;
    emit wifiChanged();
}

bool Network::connectWifi(const QString &ssid, const QString &password)
{
    if (!d->wlan || !d->hasIface)
        return false;
    QVariantMap net;
    for (const QVariant &v : std::as_const(m_wifiNetworks)) {
        if (v.toMap().value(QStringLiteral("ssid")).toString() == ssid)
            net = v.toMap();
    }
    if (net.isEmpty())
        return false;

    QString profile = net.value(QStringLiteral("profile")).toString();
    m_tempProfile.clear();
    if (!net.value(QStringLiteral("known")).toBool() || !password.isEmpty()) {
        const QString auth = net.value(QStringLiteral("auth")).toString();
        if (auth.isEmpty()) {
            qWarning().noquote() << "Network: unsupported security for" << ssid << "(use the Windows settings)";
            return false;
        }
        const bool open = auth == QLatin1String("open");
        if (!open && password.isEmpty())
            return false;
        // Profile names are the SSID for networks Windows saves itself; reuse that.
        profile = ssid;
        const QString hex = QString::fromLatin1(ssid.toUtf8().toHex().toUpper());
        QString security = open
            ? QStringLiteral("<authEncryption><authentication>open</authentication><encryption>none</encryption><useOneX>false</useOneX></authEncryption>")
            : QStringLiteral("<authEncryption><authentication>%1</authentication><encryption>%2</encryption><useOneX>false</useOneX></authEncryption>"
                             "<sharedKey><keyType>passPhrase</keyType><protected>false</protected><keyMaterial>%3</keyMaterial></sharedKey>")
                  .arg(auth, auth == QLatin1String("WPAPSK") ? QStringLiteral("TKIP") : QStringLiteral("AES"), xmlEscape(password));
        const QString xml = QStringLiteral(
            "<?xml version=\"1.0\"?>"
            "<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"
            "<name>%1</name><SSIDConfig><SSID><hex>%2</hex><name>%1</name></SSID></SSIDConfig>"
            "<connectionType>ESS</connectionType><connectionMode>auto</connectionMode>"
            "<MSM><security>%3</security></MSM></WLANProfile>")
            .arg(xmlEscape(ssid), hex, security);
        DWORD reason = 0;
        const DWORD rc = WlanSetProfile(d->wlan, &d->iface, 0, reinterpret_cast<LPCWSTR>(xml.utf16()), nullptr, TRUE,
                                        nullptr, &reason);
        if (rc != ERROR_SUCCESS) {
            qWarning() << "Network: could not save the Wi-Fi profile, error" << rc << "reason" << reason;
            return false;
        }
        if (!net.value(QStringLiteral("known")).toBool())
            m_tempProfile = profile;
    }

    const std::wstring wprofile = profile.toStdWString();
    WLAN_CONNECTION_PARAMETERS params{};
    params.wlanConnectionMode = wlan_connection_mode_profile;
    params.strProfile = wprofile.c_str();
    params.dot11BssType = dot11_BSS_type_any;
    const DWORD rc = WlanConnect(d->wlan, &d->iface, &params, nullptr);
    if (rc != ERROR_SUCCESS) {
        qWarning() << "Network: WlanConnect failed, error" << rc;
        return false;
    }
    m_connectingTo = ssid;
    emit wifiChanged();
    return true;
}

void Network::disconnectWifi()
{
    if (d->wlan && d->hasIface)
        WlanDisconnect(d->wlan, &d->iface, nullptr);
}

void Network::onWlanNotification(int source, int code, const QString &profile, int reason)
{
    // Radio changes (also from the quick settings or a hardware switch) show up here as well
    // (wlan_notification_msm_radio_state_change and friends).
    syncRadioState();
    if (source == WLAN_NOTIFICATION_SOURCE_ACM
        && (code == wlan_notification_acm_connection_complete || code == wlan_notification_acm_disconnected))
        refresh();
    if (source == WLAN_NOTIFICATION_SOURCE_ACM) {
        switch (code) {
        case wlan_notification_acm_interface_arrival:
        case wlan_notification_acm_interface_removal: {
            WLAN_INTERFACE_INFO_LIST *list = nullptr;
            d->hasIface = false;
            if (WlanEnumInterfaces(d->wlan, nullptr, &list) == ERROR_SUCCESS) {
                if (list->dwNumberOfItems > 0) {
                    d->iface = list->InterfaceInfo[0].InterfaceGuid;
                    d->hasIface = true;
                }
                WlanFreeMemory(list);
            }
            emit wifiChanged();
            break;
        }
        case wlan_notification_acm_connection_complete:
        case wlan_notification_acm_connection_attempt_fail:
            if (!m_connectingTo.isEmpty()) {
                const QString ssid = m_connectingTo;
                m_connectingTo.clear();
                if (code == wlan_notification_acm_connection_complete && reason == WLAN_REASON_CODE_SUCCESS) {
                    m_tempProfile.clear();
                    emit wifiConnected(ssid);
                } else {
                    wchar_t text[256] = {};
                    WlanReasonCodeToString(DWORD(reason), DWORD(std::size(text)), text, nullptr);
                    if (!m_tempProfile.isEmpty()) {
                        WlanDeleteProfile(d->wlan, &d->iface, reinterpret_cast<LPCWSTR>(m_tempProfile.utf16()), nullptr);
                        m_tempProfile.clear();
                    }
                    emit wifiConnectFailed(ssid, QString::fromWCharArray(text));
                }
                emit wifiChanged();
            }
            break;
        default:
            break;
        }
    }
    Q_UNUSED(profile);
    refreshWifi();
}

}  // namespace winq
