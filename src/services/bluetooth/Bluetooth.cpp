// WinRT headers first: Qt's keyword macros must not leak into them.
#include <unknwn.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "Bluetooth.h"

#include "Threading.h"

#include <QDebug>
#include <QPointer>

#include <map>
#include <mutex>

#include <windows.h>
#include <shellapi.h>

namespace winq {

namespace de = winrt::Windows::Devices::Enumeration;
namespace dr = winrt::Windows::Devices::Radios;

namespace {

constexpr wchar_t kIsConnected[] = L"System.Devices.Aep.IsConnected";
constexpr wchar_t kProtocolId[] = L"System.Devices.Aep.ProtocolId";
// Association endpoint protocols: Bluetooth classic and Bluetooth LE.
constexpr wchar_t kClassicProtocol[] = L"{e0cbf06c-cd8b-4647-bb8a-263b43f0f974}";
constexpr wchar_t kLeProtocol[] = L"{bb7bb05e-5972-42b5-94fc-76eaa7084d49}";

QString toQString(const winrt::hstring &s)
{
    return QString::fromWCharArray(s.c_str(), int(s.size()));
}

bool boolProperty(const de::DeviceInformation &info, const wchar_t *key)
{
    const auto props = info.Properties();
    if (!props.HasKey(key))
        return false;
    const auto value = props.Lookup(key);
    return value ? winrt::unbox_value_or<bool>(value, false) : false;
}

QString protocolKind(const de::DeviceInformation &info)
{
    const auto props = info.Properties();
    if (!props.HasKey(kProtocolId))
        return QStringLiteral("classic");
    const auto id = winrt::unbox_value_or<winrt::guid>(props.Lookup(kProtocolId), winrt::guid{});
    return id == winrt::guid(kLeProtocol) ? QStringLiteral("le") : QStringLiteral("classic");
}

}  // namespace

struct BluetoothPrivate {
    dr::Radio radio{nullptr};
    winrt::event_token radioToken{};
    de::DeviceWatcher watcher{nullptr};
    std::mutex mutex;
    std::map<std::wstring, de::DeviceInformation> devices;  // guarded by mutex

    // Snapshot for QML; called on watcher threads.
    QVariantList snapshot()
    {
        std::lock_guard lock(mutex);
        QVariantList out;
        for (const auto &[id, info] : devices) {
            const QString name = toQString(info.Name());
            if (name.isEmpty())
                continue;
            out.append(QVariantMap{{QStringLiteral("id"), toQString(info.Id())},
                                   {QStringLiteral("name"), name},
                                   {QStringLiteral("connected"), boolProperty(info, kIsConnected)},
                                   {QStringLiteral("kind"), protocolKind(info)}});
        }
        std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
            const QVariantMap x = a.toMap(), y = b.toMap();
            if (x.value(QStringLiteral("connected")) != y.value(QStringLiteral("connected")))
                return x.value(QStringLiteral("connected")).toBool();
            return x.value(QStringLiteral("name")).toString().localeAwareCompare(y.value(QStringLiteral("name")).toString()) < 0;
        });
        return out;
    }
};

namespace {

winrt::fire_and_forget findRadio(QPointer<Bluetooth> self, BluetoothPrivate *d)
{
    co_await winrt::resume_background();
    try {
        // Desktop (unpackaged) apps read the radios directly; RequestAccessAsync is the consent
        // step for packaged apps and is not needed here.
        const auto radios = co_await dr::Radio::GetRadiosAsync();
        dr::Radio found{nullptr};
        for (const auto &r : radios) {
            if (r.Kind() == dr::RadioKind::Bluetooth) {
                found = r;
                break;
            }
        }
        if (!found)
            qInfo().noquote() << "Bluetooth: no Bluetooth radio found (radios:" << radios.Size() << ")";
        postToGui(self, [found, d](Bluetooth *bt) {
            d->radio = found;
            if (found) {
                QPointer<Bluetooth> weak(bt);
                d->radioToken = found.StateChanged([weak](const dr::Radio &radio, auto &&) {
                    const bool on = radio.State() == dr::RadioState::On;
                    postToGui(weak, [on](Bluetooth *b) { b->applyRadio(true, on); });
                });
            }
            bt->applyRadio(bool(found), found && found.State() == dr::RadioState::On);
        });
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Bluetooth: radio unavailable:" << toQString(e.message());
    }
}

}  // namespace

Bluetooth::Bluetooth(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<BluetoothPrivate>())
{
    QPointer<Bluetooth> self(this);
    findRadio(self, d.get());

    try {
        // Paired association endpoints of both Bluetooth flavours; IsConnected updates arrive
        // through Updated.
        const winrt::hstring aqs = winrt::hstring(L"(System.Devices.Aep.ProtocolId:=\"") + kClassicProtocol
                                   + L"\" OR System.Devices.Aep.ProtocolId:=\"" + kLeProtocol
                                   + L"\") AND System.Devices.Aep.IsPaired:=System.StructuredQueryType.Boolean#True";
        const std::vector<winrt::hstring> props{kIsConnected, kProtocolId};
        d->watcher = de::DeviceInformation::CreateWatcher(aqs, props, de::DeviceInformationKind::AssociationEndpoint);
        BluetoothPrivate *p = d.get();
        auto publish = [self, p] {
            const QVariantList list = p->snapshot();
            postToGui(self, [list](Bluetooth *bt) { bt->applyDevices(list); });
        };
        d->watcher.Added([p, publish](auto &&, const de::DeviceInformation &info) {
            {
                std::lock_guard lock(p->mutex);
                p->devices.insert_or_assign(std::wstring(info.Id()), info);
            }
            publish();
        });
        d->watcher.Updated([p, publish](auto &&, const de::DeviceInformationUpdate &update) {
            {
                std::lock_guard lock(p->mutex);
                const auto it = p->devices.find(std::wstring(update.Id()));
                if (it != p->devices.end())
                    it->second.Update(update);
            }
            publish();
        });
        d->watcher.Removed([p, publish](auto &&, const de::DeviceInformationUpdate &update) {
            {
                std::lock_guard lock(p->mutex);
                p->devices.erase(std::wstring(update.Id()));
            }
            publish();
        });
        d->watcher.Start();
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "Bluetooth: device watcher unavailable:" << toQString(e.message());
    }
}

Bluetooth::~Bluetooth()
{
    if (d->radio)
        d->radio.StateChanged(d->radioToken);
    if (d->watcher) {
        try {
            const auto status = d->watcher.Status();
            if (status == de::DeviceWatcherStatus::Started || status == de::DeviceWatcherStatus::EnumerationCompleted)
                d->watcher.Stop();
        } catch (const winrt::hresult_error &) {
        }
    }
}

int Bluetooth::connectedCount() const
{
    int n = 0;
    for (const QVariant &v : m_devices)
        n += v.toMap().value(QStringLiteral("connected")).toBool() ? 1 : 0;
    return n;
}

void Bluetooth::setEnabled(bool on)
{
    if (!d->radio || on == m_enabled)
        return;
    // The new state arrives through Radio.StateChanged.
    d->radio.SetStateAsync(on ? dr::RadioState::On : dr::RadioState::Off);
}

void Bluetooth::openSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL);
}

void Bluetooth::applyRadio(bool available, bool enabled)
{
    if (available == m_available && enabled == m_enabled)
        return;
    m_available = available;
    m_enabled = enabled;
    emit radioChanged();
}

void Bluetooth::applyDevices(const QVariantList &devices)
{
    if (devices == m_devices)
        return;
    m_devices = devices;
    emit devicesChanged();
}

}  // namespace winq
