// COM / C++/WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/base.h>

#include <audiopolicy.h>

#include "AudioSession.h"

#include "Threading.h"

#include <QDebug>
#include <QFileInfo>
#include <QPointer>
#include <QUrl>

#include <windows.h>

namespace winq {

namespace {

QString processPath(DWORD pid)
{
    QString path;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH * 2];
        DWORD size = DWORD(std::size(buf));
        if (QueryFullProcessImageNameW(p, 0, buf, &size))
            path = QString::fromWCharArray(buf, int(size));
        CloseHandle(p);
    }
    return path;
}

// "Firefox" rather than "firefox.exe": the FileDescription from the version resource.
QString fileDescription(const QString &path)
{
    const std::wstring wpath = path.toStdWString();
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(wpath.c_str(), &handle);
    if (!size)
        return {};
    std::vector<char> data(size);
    if (!GetFileVersionInfoW(wpath.c_str(), 0, size, data.data()))
        return {};
    struct Translation { WORD language; WORD codePage; } *translations = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void **>(&translations), &bytes) || bytes < sizeof(Translation))
        return {};
    wchar_t key[64];
    swprintf(key, std::size(key), L"\\StringFileInfo\\%04x%04x\\FileDescription", translations[0].language, translations[0].codePage);
    wchar_t *value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void **>(&value), &length) || !length)
        return {};
    return QString::fromWCharArray(value).trimmed();
}

QString toQString(LPWSTR s)
{
    if (!s)
        return {};
    QString r = QString::fromWCharArray(s);
    CoTaskMemFree(s);
    return r;
}

// Session events arrive on COM threads; forward them to the GUI thread.
struct SessionEvents : winrt::implements<SessionEvents, IAudioSessionEvents> {
    explicit SessionEvents(QPointer<AudioSession> session) : session(std::move(session)) {}

    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR name, LPCGUID) override
    {
        const QString n = QString::fromWCharArray(name);
        postToGui(session, [n](AudioSession *s) { s->applyDisplayName(n); });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float volume, BOOL mute, LPCGUID) override
    {
        const bool m = mute != FALSE;
        postToGui(session, [volume, m](AudioSession *s) { s->applyVolume(volume, m); });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float *, DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState state) override
    {
        postToGui(session, [state](AudioSession *s) { s->applyState(int(state)); });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override
    {
        postToGui(session, [](AudioSession *s) { s->applyState(int(AudioSessionStateExpired)); });
        return S_OK;
    }

    QPointer<AudioSession> session;
};

}  // namespace

struct AudioSessionPrivate {
    winrt::com_ptr<IAudioSessionControl2> control;
    winrt::com_ptr<ISimpleAudioVolume> simple;
    winrt::com_ptr<SessionEvents> events;
};

AudioSession::AudioSession(void *controlPtr, QObject *parent)
    : QObject(parent)
    , d(std::make_unique<AudioSessionPrivate>())
{
    d->control.copy_from(static_cast<IAudioSessionControl2 *>(controlPtr));
    d->simple = d->control.try_as<ISimpleAudioVolume>();

    LPWSTR text = nullptr;
    if (SUCCEEDED(d->control->GetSessionInstanceIdentifier(&text)))
        m_id = toQString(text);
    if (SUCCEEDED(d->control->GetDisplayName(&text)))
        m_displayName = toQString(text);
    // "@%SystemRoot%\..." style names are resource references, not text to show.
    if (m_displayName.startsWith(QLatin1Char('@')))
        m_displayName.clear();
    m_system = d->control->IsSystemSoundsSession() == S_OK;

    DWORD pid = 0;
    if (SUCCEEDED(d->control->GetProcessId(&pid)) && pid) {
        m_processId = pid;
        m_exePath = processPath(pid);
        m_description = fileDescription(m_exePath);
    }

    AudioSessionState state = AudioSessionStateInactive;
    if (SUCCEEDED(d->control->GetState(&state)))
        m_active = state == AudioSessionStateActive;
    if (d->simple) {
        float level = 1;
        BOOL mute = FALSE;
        d->simple->GetMasterVolume(&level);
        d->simple->GetMute(&mute);
        m_volume = level;
        m_muted = mute != FALSE;
    }

    d->events = winrt::make_self<SessionEvents>(QPointer<AudioSession>(this));
    d->control->RegisterAudioSessionNotification(d->events.get());
}

AudioSession::~AudioSession()
{
    if (d->control && d->events)
        d->control->UnregisterAudioSessionNotification(d->events.get());
}

QString AudioSession::name() const
{
    if (!m_displayName.isEmpty())
        return m_displayName;
    if (m_system)
        return QStringLiteral("System Sounds");
    if (!m_description.isEmpty())
        return m_description;
    return QFileInfo(m_exePath).completeBaseName();
}

QString AudioSession::icon() const
{
    if (m_exePath.isEmpty())
        return {};
    return QStringLiteral("image://icon/file/") + QString::fromLatin1(QUrl::toPercentEncoding(m_exePath));
}

void AudioSession::setVolume(qreal volume)
{
    if (d->simple)
        d->simple->SetMasterVolume(float(qBound(0.0, volume, 1.0)), nullptr);
}

void AudioSession::setMuted(bool muted)
{
    if (d->simple)
        d->simple->SetMute(muted, nullptr);
}

void AudioSession::applyVolume(qreal volume, bool muted)
{
    if (qFuzzyCompare(m_volume + 1, volume + 1) && m_muted == muted)
        return;
    m_volume = volume;
    m_muted = muted;
    emit changed();
}

void AudioSession::applyState(int state)
{
    if (state == AudioSessionStateExpired) {
        emit expired();
        return;
    }
    const bool active = state == AudioSessionStateActive;
    if (active == m_active)
        return;
    m_active = active;
    emit changed();
}

void AudioSession::applyDisplayName(const QString &name)
{
    const QString n = name.startsWith(QLatin1Char('@')) ? QString() : name;
    if (n == m_displayName)
        return;
    m_displayName = n;
    emit changed();
}

}  // namespace winq
