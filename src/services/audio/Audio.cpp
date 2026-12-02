// COM / C++/WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/base.h>

#include <audiopolicy.h>
#include <endpointvolume.h>
// initguid + propkeydef: define PKEY_Device_FriendlyName here (WIN32_LEAN_AND_MEAN leaves them out).
#include <initguid.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>

#include "Audio.h"

#include "Threading.h"

#include <QPointer>
#include <QDebug>

namespace winq {

namespace {

QString deviceId(IMMDevice *device)
{
    LPWSTR id = nullptr;
    if (FAILED(device->GetId(&id)))
        return {};
    QString result = QString::fromWCharArray(id);
    CoTaskMemFree(id);
    return result;
}

QString deviceName(IMMDevice *device)
{
    winrt::com_ptr<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, store.put())))
        return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    QString result;
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR)
        result = QString::fromWCharArray(value.pwszVal);
    PropVariantClear(&value);
    return result;
}

// Volume/mute changes of one endpoint; called on an arbitrary COM thread.
struct VolumeCallback : winrt::implements<VolumeCallback, IAudioEndpointVolumeCallback> {
    explicit VolumeCallback(QPointer<AudioEndpoint> endpoint) : endpoint(std::move(endpoint)) {}

    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override
    {
        const qreal volume = data->fMasterVolume;
        const bool muted = data->bMuted != FALSE;
        postToGui(endpoint, [volume, muted](AudioEndpoint *e) { e->applyNotification(volume, muted); });
        return S_OK;
    }

    QPointer<AudioEndpoint> endpoint;
};

// Device add/remove/state and default device changes; called on an arbitrary COM thread.
struct DeviceCallback : winrt::implements<DeviceCallback, IMMNotificationClient> {
    explicit DeviceCallback(QPointer<Audio> audio) : audio(std::move(audio)) {}

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole role, LPCWSTR) override
    {
        if (role == eConsole)
            postToGui(audio, [](Audio *a) { a->refreshDefaults(); });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return devices(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return devices(); }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return devices(); }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

    HRESULT devices()
    {
        postToGui(audio, [](Audio *a) { a->refreshDevices(); });
        return S_OK;
    }

    QPointer<Audio> audio;
};

// New audio sessions on the default output; called on a COM thread.
struct SessionCreatedCallback : winrt::implements<SessionCreatedCallback, IAudioSessionNotification> {
    explicit SessionCreatedCallback(QPointer<Audio> audio) : audio(std::move(audio)) {}

    HRESULT STDMETHODCALLTYPE OnSessionCreated(IAudioSessionControl *session) override
    {
        winrt::com_ptr<IAudioSessionControl2> control;
        if (session && SUCCEEDED(session->QueryInterface(__uuidof(IAudioSessionControl2), control.put_void())))
            postToGui(audio, [control](Audio *a) { a->addSession(control.get()); });
        return S_OK;
    }

    QPointer<Audio> audio;
};

// Undocumented, but stable since Windows Vista and used by EarTrumpet, SoundSwitch and others.
// Only SetDefaultEndpoint is called; the methods before it just keep the vtable layout.
MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX **) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX **) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX *, WAVEFORMATEX *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole role) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
constexpr CLSID kPolicyConfigClient = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};

}  // namespace

struct AudioEndpointPrivate {
    winrt::com_ptr<IAudioEndpointVolume> volume;
    winrt::com_ptr<VolumeCallback> callback;
};

struct AudioPrivate {
    winrt::com_ptr<IMMDeviceEnumerator> enumerator;
    winrt::com_ptr<DeviceCallback> callback;
    winrt::com_ptr<IAudioSessionManager2> sessionManager;
    winrt::com_ptr<SessionCreatedCallback> sessionCallback;
};

AudioEndpoint::AudioEndpoint(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<AudioEndpointPrivate>())
{
}

AudioEndpoint::~AudioEndpoint()
{
    attach(nullptr);
}

bool AudioEndpoint::available() const
{
    return d->volume != nullptr;
}

void AudioEndpoint::setVolume(qreal volume)
{
    if (!d->volume)
        return;
    d->volume->SetMasterVolumeLevelScalar(float(qBound(0.0, volume, 1.0)), nullptr);
}

void AudioEndpoint::setMuted(bool muted)
{
    if (!d->volume)
        return;
    d->volume->SetMute(muted, nullptr);
}

void AudioEndpoint::attach(void *devicePtr)
{
    auto *device = static_cast<IMMDevice *>(devicePtr);
    if (d->volume && d->callback)
        d->volume->UnregisterControlChangeNotify(d->callback.get());
    d->volume = nullptr;
    d->callback = nullptr;

    m_id = device ? deviceId(device) : QString();
    m_name = device ? deviceName(device) : QString();
    if (device) {
        if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, d->volume.put_void()))) {
            d->callback = winrt::make_self<VolumeCallback>(QPointer<AudioEndpoint>(this));
            d->volume->RegisterControlChangeNotify(d->callback.get());
            float level = 0;
            BOOL mute = FALSE;
            d->volume->GetMasterVolumeLevelScalar(&level);
            d->volume->GetMute(&mute);
            m_volume = level;
            m_muted = mute != FALSE;
        }
    }
    if (!device) {
        m_volume = 0;
        m_muted = false;
    }
    emit deviceChanged();
    emit volumeChanged();
}

void AudioEndpoint::applyNotification(qreal volume, bool muted)
{
    if (qFuzzyCompare(m_volume + 1, volume + 1) && m_muted == muted)
        return;
    m_volume = volume;
    m_muted = muted;
    emit volumeChanged();
}

Audio::Audio(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<AudioPrivate>())
    , m_sink(new AudioEndpoint(this))
    , m_source(new AudioEndpoint(this))
{
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                d->enumerator.put_void()))) {
        qWarning() << "Audio: Core Audio is not available";
        return;
    }
    d->callback = winrt::make_self<DeviceCallback>(QPointer<Audio>(this));
    d->enumerator->RegisterEndpointNotificationCallback(d->callback.get());
    refreshDefaults();
    refreshDevices();
}

Audio::~Audio()
{
    refreshSessions(nullptr);
    if (d->enumerator && d->callback)
        d->enumerator->UnregisterEndpointNotificationCallback(d->callback.get());
}

void Audio::refreshDefaults()
{
    if (!d->enumerator)
        return;
    auto update = [&](EDataFlow flow, AudioEndpoint *endpoint) {
        winrt::com_ptr<IMMDevice> device;
        if (SUCCEEDED(d->enumerator->GetDefaultAudioEndpoint(flow, eConsole, device.put()))) {
            if (deviceId(device.get()) != endpoint->id())
                endpoint->attach(device.get());
        } else if (endpoint->available()) {
            endpoint->attach(nullptr);
        }
    };
    winrt::com_ptr<IMMDevice> render;
    if (SUCCEEDED(d->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, render.put())))
        refreshSessions(render.get());
    else
        refreshSessions(nullptr);
    update(eRender, m_sink);
    update(eCapture, m_source);
    refreshDevices();  // the "default" flags in the lists changed too
}

void Audio::refreshDevices()
{
    if (!d->enumerator)
        return;
    auto list = [&](EDataFlow flow, const QString &defaultId) {
        QVariantList out;
        winrt::com_ptr<IMMDeviceCollection> collection;
        if (FAILED(d->enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, collection.put())))
            return out;
        UINT count = 0;
        collection->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            winrt::com_ptr<IMMDevice> device;
            if (FAILED(collection->Item(i, device.put())))
                continue;
            const QString id = deviceId(device.get());
            out.append(QVariantMap{{QStringLiteral("id"), id},
                                   {QStringLiteral("name"), deviceName(device.get())},
                                   {QStringLiteral("isDefault"), id == defaultId}});
        }
        return out;
    };
    m_sinks = list(eRender, m_sink->id());
    m_sources = list(eCapture, m_source->id());
    emit devicesChanged();
}

}  // namespace winq

namespace winq {

void Audio::refreshSessions(void *devicePtr)
{
    auto *device = static_cast<IMMDevice *>(devicePtr);
    const QString id = device ? deviceId(device) : QString();
    if (id == m_sessionDeviceId && (d->sessionManager || !device))
        return;

    if (d->sessionManager && d->sessionCallback)
        d->sessionManager->UnregisterSessionNotification(d->sessionCallback.get());
    d->sessionManager = nullptr;
    qDeleteAll(m_sessions);
    m_sessions.clear();
    m_sessionDeviceId = id;

    if (device && SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                             d->sessionManager.put_void()))) {
        if (!d->sessionCallback)
            d->sessionCallback = winrt::make_self<SessionCreatedCallback>(QPointer<Audio>(this));
        d->sessionManager->RegisterSessionNotification(d->sessionCallback.get());
        // Enumerating is also what makes Windows start sending the notifications.
        winrt::com_ptr<IAudioSessionEnumerator> sessions;
        if (SUCCEEDED(d->sessionManager->GetSessionEnumerator(sessions.put()))) {
            int count = 0;
            sessions->GetCount(&count);
            for (int i = 0; i < count; ++i) {
                winrt::com_ptr<IAudioSessionControl> session;
                winrt::com_ptr<IAudioSessionControl2> control;
                if (SUCCEEDED(sessions->GetSession(i, session.put()))
                    && SUCCEEDED(session->QueryInterface(__uuidof(IAudioSessionControl2), control.put_void())))
                    addSession(control.get());
            }
        }
    }
    emit sessionsChanged();
}

void Audio::addSession(void *controlPtr)
{
    auto *control = static_cast<IAudioSessionControl2 *>(controlPtr);
    AudioSessionState state = AudioSessionStateInactive;
    if (!control || FAILED(control->GetState(&state)) || state == AudioSessionStateExpired)
        return;
    LPWSTR instance = nullptr;
    QString id;
    if (SUCCEEDED(control->GetSessionInstanceIdentifier(&instance))) {
        id = QString::fromWCharArray(instance);
        CoTaskMemFree(instance);
    }
    for (AudioSession *s : std::as_const(m_sessions)) {
        if (s->id() == id)
            return;
    }
    auto *session = new AudioSession(control, this);
    connect(session, &AudioSession::expired, this, [this, session] { removeSession(session); });
    // Applications first, the system sounds last.
    m_sessions.append(session);
    std::stable_sort(m_sessions.begin(), m_sessions.end(), [](AudioSession *a, AudioSession *b) {
        return !a->isSystem() && b->isSystem();
    });
    emit sessionsChanged();
}

void Audio::removeSession(AudioSession *session)
{
    if (!m_sessions.removeOne(session))
        return;
    session->deleteLater();
    emit sessionsChanged();
}

bool Audio::setDefault(const QString &id)
{
    winrt::com_ptr<IPolicyConfig> policy;
    if (FAILED(CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, __uuidof(IPolicyConfig), policy.put_void()))) {
        qWarning() << "Audio: cannot switch the default device (IPolicyConfig unavailable)";
        return false;
    }
    const std::wstring wid = id.toStdWString();
    bool ok = true;
    for (ERole role : {eConsole, eMultimedia, eCommunications})
        ok = SUCCEEDED(policy->SetDefaultEndpoint(wid.c_str(), role)) && ok;
    if (!ok)
        qWarning().noquote() << "Audio: could not make" << id << "the default device";
    return ok;  // the change arrives through OnDefaultDeviceChanged
}

bool Audio::setDefaultSink(const QString &id)
{
    return setDefault(id);
}

bool Audio::setDefaultSource(const QString &id)
{
    return setDefault(id);
}

}  // namespace winq
