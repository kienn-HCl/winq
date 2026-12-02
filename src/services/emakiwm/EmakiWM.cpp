#include "EmakiWM.h"

#include "Threading.h"

#include <QJsonDocument>
#include <QDebug>
#include <QPointer>

namespace winq {

namespace {

constexpr wchar_t kPipeName[] = L"\\\\.\\pipe\\emakiwm";
constexpr DWORD kRetryMs = 2000;

// Device name ("\\.\DISPLAY1", same as QScreen::name()) of the monitor containing a work area
// given in physical pixels.
QString deviceNameForWorkArea(const QVariantMap &work)
{
    const POINT center{LONG(work.value(QStringLiteral("x")).toInt() + work.value(QStringLiteral("w")).toInt() / 2),
                       LONG(work.value(QStringLiteral("y")).toInt() + work.value(QStringLiteral("h")).toInt() / 2)};
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST), &mi))
        return {};
    return QString::fromWCharArray(mi.szDevice);
}

QString hwndString(const QVariant &v)
{
    if (!v.isValid() || v.isNull())
        return {};
    return QStringLiteral("0x%1").arg(v.toULongLong(), 0, 16);
}

// Blocking request/response on a fresh pipe connection (used off the GUI thread).
QByteArray request(const QByteArray &command)
{
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 3; ++attempt) {
        pipe = CreateFileW(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY)
            break;
        WaitNamedPipeW(kPipeName, 500);
    }
    if (pipe == INVALID_HANDLE_VALUE)
        return R"({"error":"emakiWM is not running"})";

    DWORD written = 0;
    WriteFile(pipe, command.constData(), DWORD(command.size()), &written, nullptr);
    QByteArray reply;
    char buf[4096];
    DWORD read = 0;
    while (ReadFile(pipe, buf, sizeof(buf), &read, nullptr) && read > 0)
        reply.append(buf, read);
    CloseHandle(pipe);
    return reply.trimmed();
}

}  // namespace

EmakiWM::EmakiWM(QObject *parent)
    : QObject(parent)
    , m_stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr))
{
    m_thread = std::thread([this] { subscribeLoop(); });
}

EmakiWM::~EmakiWM()
{
    SetEvent(m_stopEvent);
    if (m_thread.joinable())
        m_thread.join();
    CloseHandle(m_stopEvent);
}

QString EmakiWM::focusedWindow() const
{
    return hwndString(m_state.value(QStringLiteral("focused")));
}

QVariantMap EmakiWM::monitorFor(const QVariant &screen) const
{
    QString name;
    if (auto *obj = screen.value<QObject *>())
        name = obj->property("name").toString();
    else
        name = screen.toString();
    for (const QVariant &m : m_monitors) {
        const QVariantMap map = m.toMap();
        if (map.value(QStringLiteral("name")).toString() == name)
            return map;
    }
    return {};
}

void EmakiWM::send(const QString &command)
{
    QPointer<EmakiWM> self(this);
    const QByteArray cmd = command.toUtf8();
    std::thread([self, cmd, command] {
        const QByteArray reply = request(cmd);
        postToGui(self, [command, reply](EmakiWM *wm) {
            emit wm->commandFinished(command, QJsonDocument::fromJson(reply).toVariant());
        });
    }).detach();
}

void EmakiWM::focusWindow(const QString &hwnd)
{
    send(QStringLiteral("focus-window ") + hwnd);
}

void EmakiWM::setConnected(bool connected)
{
    if (m_connected == connected)
        return;
    m_connected = connected;
    if (!connected) {
        m_state.clear();
        m_monitors.clear();
        emit stateChanged();
    }
    emit connectedChanged();
}

void EmakiWM::handleLine(const QByteArray &line)
{
    QJsonParseError err{};
    const QVariantMap state = QJsonDocument::fromJson(line, &err).toVariant().toMap();
    if (err.error != QJsonParseError::NoError || state.contains(QStringLiteral("error")))
        return;

    // Reshape monitors into what bars need, keeping the raw state available as `state`.
    QVariantList monitors;
    const int activeMonitor = state.value(QStringLiteral("active_monitor")).toInt();
    const QVariantList rawMonitors = state.value(QStringLiteral("monitors")).toList();
    for (int mi = 0; mi < rawMonitors.size(); ++mi) {
        const QVariantMap raw = rawMonitors[mi].toMap();
        const int activeWs = raw.value(QStringLiteral("active_workspace")).toInt();
        QVariantList workspaces;
        const QVariantList rawWs = raw.value(QStringLiteral("workspaces")).toList();
        for (int wi = 0; wi < rawWs.size(); ++wi) {
            QVariantList windows;
            for (const QVariant &col : rawWs[wi].toMap().value(QStringLiteral("columns")).toList()) {
                for (const QVariant &tile : col.toMap().value(QStringLiteral("tiles")).toList()) {
                    const QVariantMap t = tile.toMap();
                    windows.append(QVariantMap{{QStringLiteral("hwnd"), hwndString(t.value(QStringLiteral("hwnd")))},
                                               {QStringLiteral("title"), t.value(QStringLiteral("title"))}});
                }
            }
            workspaces.append(QVariantMap{{QStringLiteral("index"), wi},
                                          {QStringLiteral("active"), wi == activeWs},
                                          {QStringLiteral("empty"), windows.isEmpty()},
                                          {QStringLiteral("windows"), windows}});
        }
        const QVariantMap work = raw.value(QStringLiteral("work")).toMap();
        monitors.append(QVariantMap{{QStringLiteral("index"), mi},
                                    {QStringLiteral("name"), deviceNameForWorkArea(work)},
                                    {QStringLiteral("active"), mi == activeMonitor},
                                    {QStringLiteral("activeWorkspace"), activeWs},
                                    {QStringLiteral("workspaces"), workspaces},
                                    {QStringLiteral("work"), work}});
    }

    m_state = state;
    m_monitors = monitors;
    emit stateChanged();
}

void EmakiWM::subscribeLoop()
{
    QPointer<EmakiWM> self(this);
    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    while (WaitForSingleObject(m_stopEvent, 0) != WAIT_OBJECT_0) {
        HANDLE pipe = CreateFileW(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_PIPE_BUSY)
                WaitNamedPipeW(kPipeName, 500);
            else
                WaitForSingleObject(m_stopEvent, kRetryMs);
            continue;
        }

        // Overlapped I/O so that shutdown (m_stopEvent) can interrupt a pending read.
        auto waitIo = [&](OVERLAPPED &ov, DWORD *bytes) -> bool {
            HANDLE handles[] = {ov.hEvent, m_stopEvent};
            if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &ov);
                GetOverlappedResult(pipe, &ov, bytes, TRUE);
                return false;
            }
            return GetOverlappedResult(pipe, &ov, bytes, FALSE) != FALSE;
        };

        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        ResetEvent(ioEvent);
        static const char kSubscribe[] = "subscribe\n";
        DWORD bytes = 0;
        bool ok = WriteFile(pipe, kSubscribe, DWORD(sizeof(kSubscribe) - 1), nullptr, &ov) || GetLastError() == ERROR_IO_PENDING;
        ok = ok && waitIo(ov, &bytes);

        if (ok)
            postToGui(self, [](EmakiWM *wm) { wm->setConnected(true); });

        QByteArray buffer;
        char chunk[16384];
        while (ok) {
            ov = {};
            ov.hEvent = ioEvent;
            ResetEvent(ioEvent);
            if (!ReadFile(pipe, chunk, sizeof(chunk), nullptr, &ov) && GetLastError() != ERROR_IO_PENDING)
                break;
            if (!waitIo(ov, &bytes) || bytes == 0)
                break;
            buffer.append(chunk, bytes);
            qsizetype nl;
            while ((nl = buffer.indexOf('\n')) >= 0) {
                const QByteArray line = buffer.left(nl);
                buffer.remove(0, nl + 1);
                postToGui(self, [line](EmakiWM *wm) { wm->handleLine(line); });
            }
        }

        CloseHandle(pipe);
        postToGui(self, [](EmakiWM *wm) { wm->setConnected(false); });
        WaitForSingleObject(m_stopEvent, kRetryMs);
    }
    CloseHandle(ioEvent);
}

}  // namespace winq

#include <QQmlEngine>

namespace winq {

EmakiWMMonitor::EmakiWMMonitor(QObject *parent)
    : QObject(parent)
{
}

void EmakiWMMonitor::setScreen(const QVariant &screen)
{
    m_screen = screen;
    emit screenChanged();
    update();
}

void EmakiWMMonitor::componentComplete()
{
    // Share the singleton of this engine (one per shell generation).
    if (QQmlEngine *engine = qmlEngine(this))
        m_wm = engine->singletonInstance<EmakiWM *>("Winq.Services.EmakiWM", "EmakiWM");
    if (m_wm)
        connect(m_wm, &EmakiWM::stateChanged, this, &EmakiWMMonitor::update);
    update();
}

void EmakiWMMonitor::update()
{
    const QVariantMap data = m_wm ? m_wm->monitorFor(m_screen) : QVariantMap();
    if (data == m_data)
        return;
    m_data = data;
    emit changed();
}

}  // namespace winq
