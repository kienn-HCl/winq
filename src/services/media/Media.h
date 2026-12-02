#pragma once

#include <QDateTime>
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace winq {

struct MediaPrivate;

// The current media session (what the media keys control), through
// GlobalSystemMediaTransportControlsSessionManager — the Windows counterpart of MPRIS.
class Media : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY sessionChanged)
    Q_PROPERTY(QString appId READ appId NOTIFY sessionChanged)
    Q_PROPERTY(int playerCount READ playerCount NOTIFY sessionChanged)
    Q_PROPERTY(QString title READ title NOTIFY metadataChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY metadataChanged)
    Q_PROPERTY(QString album READ album NOTIFY metadataChanged)
    Q_PROPERTY(QString artUrl READ artUrl NOTIFY metadataChanged)
    Q_PROPERTY(QString status READ status NOTIFY playbackChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playbackChanged)
    Q_PROPERTY(bool canPlay READ canPlay NOTIFY playbackChanged)
    Q_PROPERTY(bool canPause READ canPause NOTIFY playbackChanged)
    Q_PROPERTY(bool canNext READ canNext NOTIFY playbackChanged)
    Q_PROPERTY(bool canPrevious READ canPrevious NOTIFY playbackChanged)
    Q_PROPERTY(bool canSeek READ canSeek NOTIFY playbackChanged)
    Q_PROPERTY(qreal position READ position NOTIFY timelineChanged)
    Q_PROPERTY(qreal length READ length NOTIFY timelineChanged)
    Q_PROPERTY(QDateTime positionUpdatedAt READ positionUpdatedAt NOTIFY timelineChanged)

public:
    explicit Media(QObject *parent = nullptr);
    ~Media() override;

    bool available() const { return m_available; }
    QString appId() const { return m_appId; }
    int playerCount() const { return m_playerCount; }
    QString title() const { return m_title; }
    QString artist() const { return m_artist; }
    QString album() const { return m_album; }
    QString artUrl() const { return m_artUrl; }  // data: URL, usable as Image.source
    QString status() const { return m_status; }  // "playing", "paused", "stopped", "changing", "closed", "opened"
    bool playing() const { return m_status == QLatin1String("playing"); }
    bool canPlay() const { return m_canPlay; }
    bool canPause() const { return m_canPause; }
    bool canNext() const { return m_canNext; }
    bool canPrevious() const { return m_canPrevious; }
    bool canSeek() const { return m_canSeek; }
    // Seconds. The OS only reports the position now and then; interpolate from
    // positionUpdatedAt while playing.
    qreal position() const { return m_position; }
    qreal length() const { return m_length; }
    QDateTime positionUpdatedAt() const { return m_positionUpdatedAt; }

    Q_INVOKABLE void playPause();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seek(qreal seconds);

    // Internal: called on the GUI thread.
    void onManagerReady();
    void updateSession();
    void refreshMetadata();
    void refreshPlayback();
    void refreshTimeline();
    void applyMetadata(quint64 generation, const QString &title, const QString &artist, const QString &album,
                       const QString &artUrl);

signals:
    void sessionChanged();
    void metadataChanged();
    void playbackChanged();
    void timelineChanged();

private:
    std::unique_ptr<MediaPrivate> d;
    bool m_available = false;
    QString m_appId;
    int m_playerCount = 0;
    QString m_title, m_artist, m_album, m_artUrl;
    QString m_status = QStringLiteral("closed");
    bool m_canPlay = false, m_canPause = false, m_canNext = false, m_canPrevious = false, m_canSeek = false;
    qreal m_position = 0, m_length = 0;
    QString m_lengthTrack;  // title + artist the length belongs to
    QDateTime m_positionUpdatedAt;
};

}  // namespace winq
