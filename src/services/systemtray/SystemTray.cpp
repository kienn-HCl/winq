#include "SystemTray.h"

#include "WindowInfo.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QScreen>
#include <QSet>
#include <QTimer>

#include <map>
#include <vector>

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>

namespace winq {

namespace {

constexpr wchar_t kTrayClass[] = L"Shell_TrayWnd";
constexpr DWORD kTraySignature = 0x34753423;
constexpr ULONG_PTR kCopyDataTrayMessage = 1;
constexpr int kRaiseIntervalMs = 1000;
constexpr int kBroadcastDelayMs = 1500;
constexpr int kRetryDelayMs = 3000;

// NOTIFYICONDATAW as sent to the tray: handles are 32-bit even in 64-bit processes.
struct NotifyIconData32 {
    DWORD cbSize;
    DWORD hWnd;
    UINT uID;
    UINT uFlags;
    UINT uCallbackMessage;
    DWORD hIcon;
    WCHAR szTip[128];
    DWORD dwState;
    DWORD dwStateMask;
    WCHAR szInfo[256];
    UINT uVersion;  // union with uTimeout
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID guidItem;
    DWORD hBalloonIcon;
};

struct TrayMessage {
    DWORD signature;
    DWORD message;  // NIM_*
    NotifyIconData32 nid;
};

// SHAppBarMessage payload (WM_COPYDATA dwData 0) in its 64-bit-compatible layout. The APPBARDATA
// itself travels in a shared memory block created for the process owning the target window.
struct AppBarData64 {
    DWORD cbSize;
    DWORD hWnd;
    UINT uCallbackMessage;
    UINT uEdge;
    RECT rc;
    DWORD lParam;
    DWORD align;
};
struct AppBarMessage64 {
    AppBarData64 abd;
    DWORD dwMessage;
    DWORD align1;
    ULONGLONG hSharedMemory;
    DWORD dwSourceProcessId;
    DWORD align2;
};
static_assert(sizeof(AppBarData64) == 40 && sizeof(AppBarMessage64) == 64);
constexpr ULONG_PTR kCopyDataAppBarMessage = 0;

struct TrayIcon {
    QString key;
    HWND hwnd = nullptr;
    UINT uid = 0;
    UINT callbackMessage = 0;
    UINT version = 0;
    QString tooltip;
    QString iconUrl;
    QString exe;
    DWORD pid = 0;
    bool hidden = false;
    quint64 order = 0;
};

QString iconToDataUrl(HICON icon)
{
    const QImage image = QImage::fromHICON(icon);
    if (image.isNull())
        return {};
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
}

QString processExe(DWORD pid)
{
    QString exe;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH * 2];
        DWORD size = DWORD(std::size(path));
        if (QueryFullProcessImageNameW(p, 0, path, &size))
            exe = QFileInfo(QString::fromWCharArray(path, int(size))).fileName();
        CloseHandle(p);
    }
    return exe;
}

// The process-wide tray host.
class TrayHost : public QObject
{
    Q_OBJECT

public:
    static TrayHost *instance()
    {
        static TrayHost *host = new TrayHost(qApp);  // destroyed with the application
        return host;
    }

    QVariantList items() const
    {
        std::vector<const TrayIcon *> sorted;
        for (const auto &[key, icon] : m_icons) {
            if (!icon.hidden && !icon.iconUrl.isEmpty())
                sorted.push_back(&icon);
        }
        std::sort(sorted.begin(), sorted.end(), [](auto *a, auto *b) { return a->order < b->order; });
        QVariantList out;
        for (const TrayIcon *icon : sorted) {
            out.append(QVariantMap{{QStringLiteral("key"), icon->key},
                                   {QStringLiteral("tooltip"), icon->tooltip},
                                   {QStringLiteral("icon"), icon->iconUrl},
                                   {QStringLiteral("exe"), icon->exe}});
        }
        return out;
    }

    void click(const QString &key, const QString &button, int x, int y)
    {
        const auto it = m_icons.find(key);
        if (it == m_icons.end() || !IsWindow(it->second.hwnd))
            return;
        const TrayIcon &icon = it->second;
        if (!icon.callbackMessage) {
            // Not clickable yet: have the app register the icon again; the next click works.
            retryIconsWithoutCallback(key);
            return;
        }

        // Anchor for version-4 icons, in physical pixels.
        if (x < 0 || y < 0) {
            POINT pt;
            GetCursorPos(&pt);
            x = pt.x;
            y = pt.y;
        } else if (QScreen *screen = QGuiApplication::screenAt(QPoint(x, y))) {
            x = qRound(x * screen->devicePixelRatio());
            y = qRound(y * screen->devicePixelRatio());
        }

        // Let the app bring its menu or window to the front (we got the click, so we may).
        AllowSetForegroundWindow(icon.pid);
        auto post = [&](UINT message) {
            if (icon.version >= NOTIFYICON_VERSION_4)
                PostMessageW(icon.hwnd, icon.callbackMessage, MAKEWPARAM(x, y), MAKELPARAM(message, icon.uid));
            else
                PostMessageW(icon.hwnd, icon.callbackMessage, icon.uid, message);
        };
        if (button == QLatin1String("right")) {
            post(WM_RBUTTONDOWN);
            post(WM_RBUTTONUP);
            if (icon.version >= NOTIFYICON_VERSION_4)
                post(WM_CONTEXTMENU);
        } else if (button == QLatin1String("middle")) {
            post(WM_MBUTTONDOWN);
            post(WM_MBUTTONUP);
        } else if (button == QLatin1String("double")) {
            post(WM_LBUTTONDBLCLK);
            post(WM_LBUTTONUP);
        } else {
            post(WM_LBUTTONDOWN);
            post(WM_LBUTTONUP);
            if (icon.version >= NOTIFYICON_VERSION_4)
                post(NIN_SELECT);
        }
    }

signals:
    void changed();

private:
    explicit TrayHost(QObject *parent)
        : QObject(parent)
    {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &TrayHost::windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kTrayClass;
        RegisterClassExW(&wc);
        // Topmost so that FindWindow finds it before Explorer's taskbar; never shown.
        m_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kTrayClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                 nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!m_hwnd) {
            qWarning() << "SystemTray: could not create the tray window" << GetLastError();
            return;
        }
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetPropW(m_hwnd, kWinqTrayProperty, reinterpret_cast<HANDLE>(1));

        // Explorer re-asserts its own z-order (e.g. when the taskbar shows or auto-hides), and
        // while its window is in front apps talk to it directly and we miss their updates. Take
        // the front back as soon as the z-order changes, and as a fallback every second.
        s_instance = this;
        m_reorderHook = SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, nullptr, &TrayHost::onReorder, 0, 0,
                                        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            ensureInFront();
            pruneDeadIcons();
        });
        m_timer.start(kRaiseIntervalMs);
        ensureInFront();

        // Ask running apps to add their icons again (they do on "TaskbarCreated"). Wait a moment
        // first: a shell that also auto-hides the taskbar makes Explorer re-assert its z-order
        // right now, and the apps' follow-up messages would go to Explorer instead of us.
        QTimer::singleShot(kBroadcastDelayMs, this, [this] {
            ensureInFront();
            g_ownTaskbarCreatedBroadcast = true;
            SendNotifyMessageW(HWND_BROADCAST, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
            g_ownTaskbarCreatedBroadcast = false;
            // Some re-registrations still slip past us to Explorer (it reclaims the z-order for a
            // moment). Ask again, once, those apps whose icons we cannot click yet.
            QTimer::singleShot(kRetryDelayMs, this, [this] { retryIconsWithoutCallback(); });
        });
    }

    // Icons adopted from a bare NIM_MODIFY have no callback message (we cannot route clicks).
    // Send "TaskbarCreated" to just their windows so the apps register them again in full.
    void retryIconsWithoutCallback(const QString &onlyKey = {})
    {
        const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        for (auto &[key, icon] : m_icons) {
            if (icon.callbackMessage || !IsWindow(icon.hwnd) || (!onlyKey.isEmpty() && key != onlyKey))
                continue;
            if (icon.exe.compare(QLatin1String("explorer.exe"), Qt::CaseInsensitive) == 0)
                continue;  // Explorer's own icons never re-register; don't poke the shell
            m_askedReAdd.remove(key);
            PostMessageW(icon.hwnd, taskbarCreated, 0, 0);
            if (m_debug)
                qInfo().noquote() << "SystemTray: asking" << icon.exe << "to register" << key << "again";
        }
    }

    void ensureInFront()
    {
        if (m_hwnd && FindWindowW(kTrayClass, nullptr) != m_hwnd)
            SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    static void CALLBACK onReorder(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
    {
        if (s_instance)
            s_instance->ensureInFront();
    }

    ~TrayHost() override
    {
        s_instance = nullptr;
        if (m_reorderHook)
            UnhookWinEvent(m_reorderHook);
        if (m_hwnd) {
            SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
            RemovePropW(m_hwnd, kWinqTrayProperty);
            DestroyWindow(m_hwnd);  // apps talk to Explorer directly again
        }
    }

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto *self = reinterpret_cast<TrayHost *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && message == WM_COPYDATA)
            return self->onCopyData(wParam, reinterpret_cast<COPYDATASTRUCT *>(lParam));
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    LRESULT onCopyData(WPARAM wParam, COPYDATASTRUCT *cds)
    {
        // Everything (tray icons, AppBar messages, icon position queries) goes on to Explorer;
        // its answer is the answer.
        LRESULT result = TRUE;
        if (const HWND real = realTaskbarWindow()) {
            if (cds && cds->dwData == kCopyDataAppBarMessage && cds->cbData == sizeof(AppBarMessage64))
                result = forwardAppBarMessage(real, wParam, *static_cast<const AppBarMessage64 *>(cds->lpData));
            else if (isTrayAdd(cds))
                result = forwardTrayAdd(real, wParam, cds);
            else
                result = send(real, wParam, cds);
        }
        if (cds && cds->dwData == kCopyDataTrayMessage && cds->cbData >= offsetof(TrayMessage, nid) + sizeof(DWORD) * 6) {
            // We adopted an icon from a bare modify and cannot route clicks to it (no callback
            // message). Explorer did apply the modify, but tell the app it failed: the usual
            // reaction is to add the icon again, with everything we need. Asked once per icon.
            if (onTrayMessage(*static_cast<const TrayMessage *>(cds->lpData), cds->cbData) && result)
                return FALSE;
        }
        return result;
    }

    static bool isTrayAdd(const COPYDATASTRUCT *cds)
    {
        return cds && cds->dwData == kCopyDataTrayMessage && cds->cbData >= offsetof(TrayMessage, nid)
               && static_cast<const TrayMessage *>(cds->lpData)->signature == kTraySignature
               && static_cast<const TrayMessage *>(cds->lpData)->message == NIM_ADD;
    }

    // After our "TaskbarCreated" apps re-add icons Explorer still has (it did not restart), and
    // Explorer rejects the duplicate. Some apps (e.g. WireGuard) then abandon setting up the
    // icon. Make the add idempotent: if Explorer refuses it, apply it as a modify instead.
    static LRESULT forwardTrayAdd(HWND real, WPARAM wParam, COPYDATASTRUCT *cds)
    {
        const LRESULT added = send(real, wParam, cds);
        if (added)
            return added;
        std::vector<char> copy(static_cast<const char *>(cds->lpData), static_cast<const char *>(cds->lpData) + cds->cbData);
        reinterpret_cast<TrayMessage *>(copy.data())->message = NIM_MODIFY;
        COPYDATASTRUCT modify{cds->dwData, cds->cbData, copy.data()};
        return send(real, wParam, &modify);
    }

    static LRESULT send(HWND real, WPARAM wParam, COPYDATASTRUCT *cds)
    {
        DWORD_PTR r = 0;
        if (!SendMessageTimeoutW(real, WM_COPYDATA, wParam, reinterpret_cast<LPARAM>(cds), SMTO_ABORTIFHUNG, 2000, &r)) {
            qWarning() << "SystemTray: forwarding to the taskbar failed" << GetLastError();
            return TRUE;
        }
        return LRESULT(r);
    }

    // The sender made the shared block for *our* process (we are the window it found). Explorer
    // cannot open that handle, so re-create the block for Explorer, forward, and copy Explorer's
    // answer (e.g. the adjusted rectangle of ABM_QUERYPOS) back into the sender's block.
    static LRESULT forwardAppBarMessage(HWND real, WPARAM wParam, AppBarMessage64 msg)
    {
        DWORD explorerPid = 0;
        GetWindowThreadProcessId(real, &explorerPid);
        const HANDLE ours = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(msg.hSharedMemory));
        void *data = ours ? SHLockShared(ours, GetCurrentProcessId()) : nullptr;
        HANDLE theirs = data ? SHAllocShared(data, sizeof(AppBarData64), explorerPid) : nullptr;
        msg.hSharedMemory = reinterpret_cast<ULONG_PTR>(theirs);

        COPYDATASTRUCT forward{kCopyDataAppBarMessage, sizeof(msg), &msg};
        const LRESULT result = send(real, wParam, &forward);

        if (theirs) {
            if (void *answer = SHLockShared(theirs, explorerPid)) {
                memcpy(data, answer, sizeof(AppBarData64));
                SHUnlockShared(answer);
            }
            SHFreeShared(theirs, explorerPid);
        }
        if (data)
            SHUnlockShared(data);
        return result;
    }

    // Returns true when the app should be asked to add the icon again (see onCopyData).
    bool onTrayMessage(const TrayMessage &msg, DWORD size)
    {
        if (msg.signature != kTraySignature)
            return false;
        bool askReAdd = false;
        const NotifyIconData32 &nid = msg.nid;
        const DWORD nidSize = qMin<DWORD>(nid.cbSize, size - DWORD(offsetof(TrayMessage, nid)));
        auto has = [&](size_t fieldEnd) { return nidSize >= fieldEnd; };

        const HWND hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(nid.hWnd));
        const bool hasGuid = (nid.uFlags & NIF_GUID) && has(offsetof(NotifyIconData32, guidItem) + sizeof(GUID));
        QString key;
        if (hasGuid) {
            wchar_t buf[64];
            StringFromGUID2(nid.guidItem, buf, 64);
            key = QString::fromWCharArray(buf);
        } else {
            key = QStringLiteral("%1:%2").arg(quintptr(hwnd), 0, 16).arg(nid.uID);
        }

        if (m_debug) {
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            qInfo().noquote() << "SystemTray: NIM" << msg.message << "from" << processExe(pid) << "key" << key << "flags" << Qt::hex << nid.uFlags
                              << "state" << nid.dwState << "/" << nid.dwStateMask << "icon" << nid.hIcon << Qt::dec << "size" << nidSize;
        }

        bool changedSomething = false;
        switch (msg.message) {
        case NIM_ADD:
        case NIM_MODIFY: {
            auto it = m_icons.find(key);
            if (it == m_icons.end()) {
                // A modify for an icon we never saw added still describes a live icon: it was added
                // before winq started and the app did not re-add it on "TaskbarCreated" (elevated
                // apps don't receive our broadcast). Adopt it, if it carries an icon.
                if (msg.message == NIM_MODIFY && !((nid.uFlags & NIF_ICON) && nid.hIcon))
                    break;
                if (msg.message == NIM_MODIFY && !(nid.uFlags & NIF_MESSAGE) && !m_askedReAdd.contains(key)) {
                    m_askedReAdd.insert(key);
                    askReAdd = true;
                }
                TrayIcon icon;
                icon.key = key;
                icon.order = ++m_order;
                DWORD pid = 0;
                GetWindowThreadProcessId(hwnd, &pid);
                icon.pid = pid;
                icon.exe = processExe(pid);
                it = m_icons.emplace(key, icon).first;
            }
            TrayIcon &icon = it->second;
            icon.hwnd = hwnd;
            icon.uid = nid.uID;
            if (nid.uFlags & NIF_MESSAGE)
                icon.callbackMessage = nid.uCallbackMessage;
            if ((nid.uFlags & NIF_ICON) && nid.hIcon)
                icon.iconUrl = iconToDataUrl(reinterpret_cast<HICON>(static_cast<ULONG_PTR>(nid.hIcon)));
            if ((nid.uFlags & NIF_TIP) && has(offsetof(NotifyIconData32, szTip) + sizeof(nid.szTip)))
                icon.tooltip = QString::fromWCharArray(nid.szTip, int(wcsnlen(nid.szTip, 128)));
            if ((nid.uFlags & NIF_STATE) && has(offsetof(NotifyIconData32, dwStateMask) + sizeof(DWORD))
                && (nid.dwStateMask & NIS_HIDDEN))
                icon.hidden = (nid.dwState & NIS_HIDDEN) != 0;
            changedSomething = true;
            break;
        }
        case NIM_DELETE:
            changedSomething = m_icons.erase(key) > 0;
            break;
        case NIM_SETVERSION: {
            auto it = m_icons.find(key);
            if (it != m_icons.end() && has(offsetof(NotifyIconData32, uVersion) + sizeof(UINT)))
                it->second.version = nid.uVersion;
            break;
        }
        default:
            break;
        }
        if (changedSomething)
            emit changed();
        return askReAdd;
    }

    void pruneDeadIcons()
    {
        bool removed = false;
        for (auto it = m_icons.begin(); it != m_icons.end();) {
            if (!IsWindow(it->second.hwnd)) {
                it = m_icons.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
        if (removed)
            emit changed();
    }

    static inline TrayHost *s_instance = nullptr;
    HWINEVENTHOOK m_reorderHook = nullptr;
    bool m_debug = qEnvironmentVariableIsSet("WINQ_TRAY_DEBUG");
    HWND m_hwnd = nullptr;
    QTimer m_timer;
    std::map<QString, TrayIcon> m_icons;
    QSet<QString> m_askedReAdd;
    quint64 m_order = 0;
};

}  // namespace

SystemTray::SystemTray(QObject *parent)
    : QObject(parent)
{
    connect(TrayHost::instance(), &TrayHost::changed, this, &SystemTray::itemsChanged);
}

QVariantList SystemTray::items() const
{
    return TrayHost::instance()->items();
}

void SystemTray::click(const QString &key, const QString &button, int x, int y)
{
    TrayHost::instance()->click(key, button, x, y);
}

}  // namespace winq

#include "SystemTray.moc"
