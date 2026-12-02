#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace winq {

struct AudioSessionPrivate;

// One application's audio on the default output device (a WASAPI audio session), with its own
// volume and mute as shown in the Windows volume mixer.
class AudioSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("AudioSession is provided by Audio.sessions")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString displayName READ displayName NOTIFY changed)
    Q_PROPERTY(qint64 processId READ processId CONSTANT)
    Q_PROPERTY(QString exePath READ exePath CONSTANT)
    Q_PROPERTY(QString icon READ icon CONSTANT)
    Q_PROPERTY(bool system READ isSystem CONSTANT)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)

public:
    // `control` is an IAudioSessionControl2*.
    AudioSession(void *control, QObject *parent);
    ~AudioSession() override;

    QString id() const { return m_id; }
    QString name() const;  // display name, else the program's description, else its file name
    QString displayName() const { return m_displayName; }
    qint64 processId() const { return m_processId; }
    QString exePath() const { return m_exePath; }
    QString icon() const;  // image://icon/file/... (empty for the system sounds session)
    bool isSystem() const { return m_system; }
    bool active() const { return m_active; }
    qreal volume() const { return m_volume; }
    void setVolume(qreal volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);

    // Called on the GUI thread from session events.
    void applyVolume(qreal volume, bool muted);
    void applyState(int state);
    void applyDisplayName(const QString &name);

signals:
    void changed();
    void expired();  // the session ended; Audio drops it

private:
    std::unique_ptr<AudioSessionPrivate> d;
    QString m_id;
    QString m_displayName;
    QString m_description;
    QString m_exePath;
    qint64 m_processId = 0;
    bool m_system = false;
    bool m_active = false;
    qreal m_volume = 1;
    bool m_muted = false;
};

}  // namespace winq
