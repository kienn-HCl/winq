// WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include "Media.h"

#include "Threading.h"

#include <QPointer>
#include <QDebug>

namespace winq {

namespace mc = winrt::Windows::Media::Control;
namespace ss = winrt::Windows::Storage::Streams;
using Status = mc::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

struct MediaPrivate {
    mc::GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    mc::GlobalSystemMediaTransportControlsSession session{nullptr};
    winrt::event_token currentChangedToken{};
    winrt::event_token sessionsChangedToken{};
    winrt::event_token propertiesToken{};
    winrt::event_token playbackToken{};
    winrt::event_token timelineToken{};
    quint64 metadataGeneration = 0;

    void unhookSession()
    {
        if (!session)
            return;
        session.MediaPropertiesChanged(propertiesToken);
        session.PlaybackInfoChanged(playbackToken);
        session.TimelinePropertiesChanged(timelineToken);
        session = nullptr;
    }
};

namespace {

QString toQString(const winrt::hstring &s)
{
    return QString::fromWCharArray(s.c_str(), int(s.size()));
}

double seconds(winrt::Windows::Foundation::TimeSpan span)
{
    return std::chrono::duration<double>(span).count();
}

// Everything that awaits runs on a background thread; results go back through postToGui.
winrt::fire_and_forget requestManager(QPointer<Media> self, MediaPrivate *d)
{
    co_await winrt::resume_background();
    try {
        auto manager = co_await mc::GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
        postToGui(self, [manager, d](Media *media) {
            d->manager = manager;
            media->onManagerReady();
        });
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Media: session manager unavailable:" << toQString(e.message());
    }
}

winrt::fire_and_forget loadMetadata(QPointer<Media> self, mc::GlobalSystemMediaTransportControlsSession session,
                                    quint64 generation)
{
    co_await winrt::resume_background();
    try {
        const auto props = co_await session.TryGetMediaPropertiesAsync();
        const QString title = toQString(props.Title());
        const QString artist = toQString(props.Artist());
        const QString album = toQString(props.AlbumTitle());

        QString artUrl;
        if (const auto thumb = props.Thumbnail()) {
            const auto stream = co_await thumb.OpenReadAsync();
            const auto size = static_cast<uint32_t>(stream.Size());
            if (size > 0) {
                ss::Buffer buffer(size);
                const auto filled = co_await stream.ReadAsync(buffer, size, ss::InputStreamOptions::None);
                const QByteArray bytes(reinterpret_cast<const char *>(filled.data()), qsizetype(filled.Length()));
                QString type = toQString(stream.ContentType());
                if (type.isEmpty())
                    type = QStringLiteral("image/png");
                artUrl = QStringLiteral("data:%1;base64,%2").arg(type, QString::fromLatin1(bytes.toBase64()));
            }
        }
        postToGui(self, [=](Media *media) { media->applyMetadata(generation, title, artist, album, artUrl); });
    } catch (const winrt::hresult_error &) {
        // The session went away while loading; the next session update will refresh.
    }
}

QString statusName(Status s)
{
    switch (s) {
    case Status::Playing: return QStringLiteral("playing");
    case Status::Paused: return QStringLiteral("paused");
    case Status::Stopped: return QStringLiteral("stopped");
    case Status::Changing: return QStringLiteral("changing");
    case Status::Opened: return QStringLiteral("opened");
    case Status::Closed: default: return QStringLiteral("closed");
    }
}

}  // namespace

Media::Media(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<MediaPrivate>())
{
    requestManager(QPointer<Media>(this), d.get());
}

Media::~Media()
{
    d->unhookSession();
    if (d->manager) {
        d->manager.CurrentSessionChanged(d->currentChangedToken);
        d->manager.SessionsChanged(d->sessionsChangedToken);
    }
}

void Media::onManagerReady()
{
    QPointer<Media> self(this);
    d->currentChangedToken = d->manager.CurrentSessionChanged(
        [self](auto &&, auto &&) { postToGui(self, [](Media *m) { m->updateSession(); }); });
    d->sessionsChangedToken = d->manager.SessionsChanged(
        [self](auto &&, auto &&) { postToGui(self, [](Media *m) { m->updateSession(); }); });
    updateSession();
}

void Media::updateSession()
{
    if (!d->manager)
        return;
    m_playerCount = int(d->manager.GetSessions().Size());

    const auto current = d->manager.GetCurrentSession();
    if (current != d->session) {
        d->unhookSession();
        d->session = current;
        if (current) {
            QPointer<Media> self(this);
            d->propertiesToken = current.MediaPropertiesChanged(
                [self](auto &&, auto &&) { postToGui(self, [](Media *m) { m->refreshMetadata(); }); });
            d->playbackToken = current.PlaybackInfoChanged(
                [self](auto &&, auto &&) { postToGui(self, [](Media *m) { m->refreshPlayback(); }); });
            d->timelineToken = current.TimelinePropertiesChanged(
                [self](auto &&, auto &&) { postToGui(self, [](Media *m) { m->refreshTimeline(); }); });
        }
        m_available = bool(current);
        m_appId = current ? toQString(current.SourceAppUserModelId()) : QString();
        refreshMetadata();
        refreshPlayback();
        refreshTimeline();
    }
    emit sessionChanged();
}

void Media::refreshMetadata()
{
    const quint64 generation = ++d->metadataGeneration;
    if (!d->session) {
        applyMetadata(generation, {}, {}, {}, {});
        return;
    }
    loadMetadata(QPointer<Media>(this), d->session, generation);
}

void Media::applyMetadata(quint64 generation, const QString &title, const QString &artist, const QString &album,
                          const QString &artUrl)
{
    if (generation != d->metadataGeneration)
        return;  // a newer request is in flight
    m_title = title;
    m_artist = artist;
    m_album = album;
    m_artUrl = artUrl;
    emit metadataChanged();
}

void Media::refreshPlayback()
{
    if (d->session) {
        const auto info = d->session.GetPlaybackInfo();
        const auto controls = info.Controls();
        m_status = statusName(info.PlaybackStatus());
        m_canPlay = controls.IsPlayEnabled();
        m_canPause = controls.IsPauseEnabled();
        m_canNext = controls.IsNextEnabled();
        m_canPrevious = controls.IsPreviousEnabled();
        m_canSeek = controls.IsPlaybackPositionEnabled();
    } else {
        m_status = QStringLiteral("closed");
        m_canPlay = m_canPause = m_canNext = m_canPrevious = m_canSeek = false;
    }
    emit playbackChanged();
}

void Media::refreshTimeline()
{
    if (d->session) {
        const auto t = d->session.GetTimelineProperties();
        const qreal length = seconds(t.EndTime() - t.StartTime());
        // Some apps (browsers) report an empty timeline (length and position 0) after a seek.
        // Ignore it while the track stays the same; seek() already moved the position.
        const QString track = m_title + QChar(0x1f) + m_artist;
        if (length <= 0 && m_length > 0 && track == m_lengthTrack)
            return;
        m_length = length;
        m_lengthTrack = track;
        m_position = seconds(t.Position() - t.StartTime());
        const auto updated = winrt::clock::to_sys(t.LastUpdatedTime());
        m_positionUpdatedAt = QDateTime::fromMSecsSinceEpoch(
            std::chrono::duration_cast<std::chrono::milliseconds>(updated.time_since_epoch()).count());
    } else {
        m_position = m_length = 0;
        m_lengthTrack.clear();
        m_positionUpdatedAt = {};
    }
    emit timelineChanged();
}

// Controls are fire-and-forget; the resulting state arrives through the change events.
void Media::playPause() { if (d->session) d->session.TryTogglePlayPauseAsync(); }
void Media::play() { if (d->session) d->session.TryPlayAsync(); }
void Media::pause() { if (d->session) d->session.TryPauseAsync(); }
void Media::next() { if (d->session) d->session.TrySkipNextAsync(); }
void Media::previous() { if (d->session) d->session.TrySkipPreviousAsync(); }

void Media::seek(qreal secondsFromStart)
{
    if (!d->session)
        return;
    const auto start = d->session.GetTimelineProperties().StartTime();
    const auto offset = std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
        std::chrono::duration<double>(secondsFromStart));
    d->session.TryChangePlaybackPositionAsync((start + offset).count());
    // Move the position now: some apps report the new one late, or only as an empty timeline.
    m_position = qBound(0.0, secondsFromStart, m_length > 0 ? m_length : secondsFromStart);
    m_positionUpdatedAt = QDateTime::currentDateTimeUtc();
    emit timelineChanged();
}

}  // namespace winq
