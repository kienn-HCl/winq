#pragma once

#include <QObject>
#include <QTimer>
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

public:
    explicit Network(QObject *parent = nullptr);
    ~Network() override;

    bool connected() const { return m_connectivity == QLatin1String("internet"); }
    QString connectivity() const { return m_connectivity; }  // "none", "local", "constrained", "internet"
    QString type() const { return m_type; }  // "none", "wifi", "ethernet", "cellular", "other"
    QString name() const { return m_name; }  // connection profile name
    QString ssid() const { return m_ssid; }  // may be empty if location access is off (Windows 11 24H2+)
    int signalBars() const { return m_signalBars; }  // 0..5, -1 if not applicable

    void refresh();

signals:
    void changed();

private:
    std::unique_ptr<NetworkPrivate> d;
    QTimer m_signalTimer;
    QString m_connectivity = QStringLiteral("none");
    QString m_type = QStringLiteral("none");
    QString m_name;
    QString m_ssid;
    int m_signalBars = -1;
};

}  // namespace winq
