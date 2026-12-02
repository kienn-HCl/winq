#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "AudioSession.h"

namespace winq {

struct AudioEndpointPrivate;
struct AudioPrivate;

// One default audio endpoint (speakers or microphone).
class AudioEndpoint : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("AudioEndpoint is provided by Audio")
    Q_PROPERTY(bool available READ available NOTIFY deviceChanged)
    Q_PROPERTY(QString id READ id NOTIFY deviceChanged)
    Q_PROPERTY(QString name READ name NOTIFY deviceChanged)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)

public:
    explicit AudioEndpoint(QObject *parent = nullptr);
    ~AudioEndpoint() override;

    bool available() const;
    QString id() const { return m_id; }
    QString name() const { return m_name; }
    qreal volume() const { return m_volume; }  // 0.0 .. 1.0
    void setVolume(qreal volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);

    // Attach to a device (IMMDevice*), or detach with nullptr.
    void attach(void *device);
    void applyNotification(qreal volume, bool muted);

signals:
    void deviceChanged();
    void volumeChanged();

private:
    std::unique_ptr<AudioEndpointPrivate> d;
    QString m_id;
    QString m_name;
    qreal m_volume = 0;
    bool m_muted = false;
};

// Default output (sink) and input (source), the list of active devices, and per-application
// volume (sessions) on the default output.
class Audio : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(winq::AudioEndpoint *sink READ sink CONSTANT)
    Q_PROPERTY(winq::AudioEndpoint *source READ source CONSTANT)
    Q_PROPERTY(QVariantList sinks READ sinks NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY devicesChanged)
    // Per-application volume on the default output device (like the Windows volume mixer).
    Q_PROPERTY(QList<winq::AudioSession *> sessions READ sessions NOTIFY sessionsChanged)

public:
    explicit Audio(QObject *parent = nullptr);
    ~Audio() override;

    AudioEndpoint *sink() const { return m_sink; }
    AudioEndpoint *source() const { return m_source; }
    QVariantList sinks() const { return m_sinks; }
    QVariantList sources() const { return m_sources; }
    QList<AudioSession *> sessions() const { return m_sessions; }

    // Make a device (id from sinks / sources) the default for all roles. Uses the undocumented
    // IPolicyConfig interface (as EarTrumpet and SoundSwitch do); false if Windows refuses.
    Q_INVOKABLE bool setDefaultSink(const QString &id);
    Q_INVOKABLE bool setDefaultSource(const QString &id);

    void refreshDefaults();
    void refreshDevices();
    void addSession(void *control);  // IAudioSessionControl2*, GUI thread

signals:
    void devicesChanged();
    void sessionsChanged();

private:
    std::unique_ptr<AudioPrivate> d;
    AudioEndpoint *m_sink;
    AudioEndpoint *m_source;
    QVariantList m_sinks;
    QVariantList m_sources;
    QList<AudioSession *> m_sessions;
    QString m_sessionDeviceId;

    void refreshSessions(void *device);  // IMMDevice* of the default output, or nullptr
    void removeSession(AudioSession *session);
    bool setDefault(const QString &id);
};

}  // namespace winq
