// WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Networking.Connectivity.h>

#include "Network.h"

#include "Threading.h"

#include <QPointer>
#include <QDebug>

namespace winq {

namespace nc = winrt::Windows::Networking::Connectivity;

struct NetworkPrivate {
    winrt::event_token statusToken{};
};

namespace {

QString toQString(const winrt::hstring &s)
{
    return QString::fromWCharArray(s.c_str(), int(s.size()));
}

// Signal strength has no change event; poll it only while on Wi-Fi.
constexpr int kSignalPollMs = 30000;

}  // namespace

Network::Network(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<NetworkPrivate>())
{
    m_signalTimer.setInterval(kSignalPollMs);
    connect(&m_signalTimer, &QTimer::timeout, this, &Network::refresh);

    QPointer<Network> self(this);
    try {
        d->statusToken = nc::NetworkInformation::NetworkStatusChanged(
            [self](auto &&) { postToGui(self, [](Network *n) { n->refresh(); }); });
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Network: status events unavailable:" << toQString(e.message());
    }
    refresh();
}

Network::~Network()
{
    if (d->statusToken)
        nc::NetworkInformation::NetworkStatusChanged(d->statusToken);
}

void Network::refresh()
{
    QString connectivity = QStringLiteral("none");
    QString type = QStringLiteral("none");
    QString name;
    QString ssid;
    int bars = -1;

    try {
        if (const auto profile = nc::NetworkInformation::GetInternetConnectionProfile()) {
            switch (profile.GetNetworkConnectivityLevel()) {
            case nc::NetworkConnectivityLevel::None: connectivity = QStringLiteral("none"); break;
            case nc::NetworkConnectivityLevel::LocalAccess: connectivity = QStringLiteral("local"); break;
            case nc::NetworkConnectivityLevel::ConstrainedInternetAccess: connectivity = QStringLiteral("constrained"); break;
            case nc::NetworkConnectivityLevel::InternetAccess: connectivity = QStringLiteral("internet"); break;
            }
            name = toQString(profile.ProfileName());
            if (profile.IsWlanConnectionProfile()) {
                type = QStringLiteral("wifi");
                ssid = toQString(profile.WlanConnectionProfileDetails().GetConnectedSsid());
            } else if (profile.IsWwanConnectionProfile()) {
                type = QStringLiteral("cellular");
            } else if (const auto adapter = profile.NetworkAdapter();
                       adapter && adapter.IanaInterfaceType() == 6 /* ethernetCsmacd */) {
                type = QStringLiteral("ethernet");
            } else {
                type = QStringLiteral("other");
            }
            if (const auto signal = profile.GetSignalBars())
                bars = signal.Value();
        }
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Network: query failed:" << toQString(e.message());
    }

    if (type == QLatin1String("wifi"))
        m_signalTimer.start();
    else
        m_signalTimer.stop();

    if (connectivity == m_connectivity && type == m_type && name == m_name && ssid == m_ssid && bars == m_signalBars)
        return;
    m_connectivity = connectivity;
    m_type = type;
    m_name = name;
    m_ssid = ssid;
    m_signalBars = bars;
    emit changed();
}

}  // namespace winq
