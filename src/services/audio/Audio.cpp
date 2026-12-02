// COM / C++/WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/base.h>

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

}  // namespace

struct AudioEndpointPrivate {
    winrt::com_ptr<IAudioEndpointVolume> volume;
    winrt::com_ptr<VolumeCallback> callback;
};

struct AudioPrivate {
    winrt::com_ptr<IMMDeviceEnumerator> enumerator;
    winrt::com_ptr<DeviceCallback> callback;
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
