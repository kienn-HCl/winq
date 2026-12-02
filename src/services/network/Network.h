#pragma once

#include <QObject>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace winq {

struct NetworkPrivate;

// Internet connection: connectivity, connection type, Wi-Fi SSID and signal.
class Network : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(QString connectivity READ connectivity NOTIFY changed)
    Q_PROPERTY(QString type READ type NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString ssid READ ssid NOTIFY changed)
    Q_PROPERTY(int signalBars READ signalBars NOTIFY changed)
    // Adapter of the internet connection: { adapter, ipv4, ipv6, gateway, mac, linkSpeed (Mbps) }.
    Q_PROPERTY(QVariantMap details READ details NOTIFY changed)

    // Wi-Fi (first wireless adapter).
    Q_PROPERTY(bool wifiAvailable READ wifiAvailable NOTIFY wifiChanged)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled WRITE setWifiEnabled NOTIFY wifiChanged)
    // Networks in range, strongest first: { ssid, signal (0..100), secured, connected, known }.
    Q_PROPERTY(QVariantList wifiNetworks READ wifiNetworks NOTIFY wifiChanged)
    // Why the list is unavailable: "" or "location" (Windows 11 24H2+ needs location access).
    Q_PROPERTY(QString wifiError READ wifiError NOTIFY wifiChanged)
    Q_PROPERTY(QString connectingTo READ connectingTo NOTIFY wifiChanged)

public:
    explicit Network(QObject *parent = nullptr);
    ~Network() override;

    bool connected() const { return m_connectivity == QLatin1String("internet"); }
    QString connectivity() const { return m_connectivity; }  // "none", "local", "constrained", "internet"
    QString type() const { return m_type; }  // "none", "wifi", "ethernet", "cellular", "other"
    QString name() const { return m_name; }  // connection profile name
    QString ssid() const { return m_ssid; }  // may be empty if location access is off (Windows 11 24H2+)
    int signalBars() const { return m_signalBars; }  // 0..5, -1 if not applicable

    QVariantMap details() const { return m_details; }
    bool wifiAvailable() const;
    bool wifiEnabled() const { return m_wifiEnabled; }
    void setWifiEnabled(bool on);
    QVariantList wifiNetworks() const { return m_wifiNetworks; }
    QString wifiError() const { return m_wifiError; }
    QString connectingTo() const { return m_connectingTo; }

    // Ask the adapter to scan (Windows may throttle this); the list updates when done.
    Q_INVOKABLE void scan();
    // Connect to a network from wifiNetworks. Known and open networks need no password; for a
    // new WPA2/WPA3 personal network pass it (a profile is saved, and removed again if the
    // connection fails). Returns false if it could not start; the result comes as
    // wifiConnected / wifiConnectFailed.
    Q_INVOKABLE bool connectWifi(const QString &ssid, const QString &password = QString());
    Q_INVOKABLE void disconnectWifi();

    void refresh();
    void refreshWifi();
    void onWlanNotification(int source, int code, const QString &profile, int reason);
    void applyRadioState(bool on);
    void syncRadioState();
    int readRadioState() const;

signals:
    void changed();
    void wifiChanged();
    void wifiConnected(const QString &ssid);
    void wifiConnectFailed(const QString &ssid, const QString &reason);

private:
    std::unique_ptr<NetworkPrivate> d;
    QTimer m_signalTimer;
    QTimer m_settleTimer;
    int m_settleTries = 0;
    QString m_connectivity = QStringLiteral("none");
    QString m_type = QStringLiteral("none");
    QString m_name;
    QString m_ssid;
    int m_signalBars = -1;
    QVariantMap m_details;
    bool m_wifiEnabled = false;
    QVariantList m_wifiNetworks;
    QString m_wifiError;
    QString m_connectingTo;
    QString m_tempProfile;  // profile created by connectWifi, deleted if the connection fails
};

}  // namespace winq
