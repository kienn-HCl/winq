#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace winq {

struct BluetoothPrivate;

// Bluetooth radio and paired devices (FR-8 `Bluetooth`).
//   Bluetooth.available / enabled (writable: turns the radio on or off)
//   Bluetooth.devices  [{ id, name, connected, kind: "classic" | "le" }]   paired devices
//   Bluetooth.openSettings()
// Connecting or disconnecting a device has no public Windows API; use the Settings page.
class Bluetooth : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY radioChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY radioChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(int connectedCount READ connectedCount NOTIFY devicesChanged)

public:
    explicit Bluetooth(QObject *parent = nullptr);
    ~Bluetooth() override;

    bool available() const { return m_available; }
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QVariantList devices() const { return m_devices; }
    int connectedCount() const;

    Q_INVOKABLE void openSettings();

    // Internal (GUI thread).
    void applyRadio(bool available, bool enabled);
    void applyDevices(const QVariantList &devices);
    BluetoothPrivate *priv() const { return d.get(); }

signals:
    void radioChanged();
    void devicesChanged();

private:
    std::unique_ptr<BluetoothPrivate> d;
    bool m_available = false;
    bool m_enabled = false;
    QVariantList m_devices;
};

}  // namespace winq
