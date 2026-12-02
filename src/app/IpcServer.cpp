#include "IpcServer.h"

#include "IpcHandler.h"
#include "ShellRuntime.h"
#include "Threading.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

#include <future>
#include <memory>

namespace winq {

namespace {

constexpr DWORD kBufferSize = 64 * 1024;
constexpr DWORD kIoTimeoutMs = 3000;
constexpr auto kDispatchTimeout = std::chrono::seconds(5);

HANDLE createPipe(const std::wstring &name, bool first)
{
    DWORD openMode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED;
    if (first)
        openMode |= FILE_FLAG_FIRST_PIPE_INSTANCE;
    return CreateNamedPipeW(name.c_str(), openMode,
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                            PIPE_UNLIMITED_INSTANCES, kBufferSize, kBufferSize, 0, nullptr);
}

// Wait for an overlapped operation, giving up on stop or timeout.
bool finishIo(HANDLE pipe, OVERLAPPED &ov, HANDLE stopEvent, DWORD timeoutMs, DWORD *bytes)
{
    HANDLE handles[] = {ov.hEvent, stopEvent};
    if (WaitForMultipleObjects(2, handles, FALSE, timeoutMs) != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &ov);
        DWORD ignored = 0;
        GetOverlappedResult(pipe, &ov, &ignored, TRUE);
        return false;
    }
    return GetOverlappedResult(pipe, &ov, bytes, FALSE) != FALSE;
}

QByteArray reply(bool ok, const QString &text)
{
    return (ok ? QByteArrayLiteral("OK\n") : QByteArrayLiteral("ERR\n")) + text.toUtf8();
}

}  // namespace

IpcServer::IpcServer(std::wstring pipeName, ShellRuntime *runtime, QObject *parent)
    : QObject(parent)
    , m_pipeName(std::move(pipeName))
    , m_runtime(runtime)
    , m_stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr))
{
}

IpcServer::~IpcServer()
{
    SetEvent(m_stopEvent);
    if (m_thread.joinable())
        m_thread.join();
    if (m_firstPipe != INVALID_HANDLE_VALUE)
        CloseHandle(m_firstPipe);
    CloseHandle(m_stopEvent);
}

bool IpcServer::start()
{
    m_firstPipe = createPipe(m_pipeName, true);
    if (m_firstPipe == INVALID_HANDLE_VALUE)
        return false;  // ERROR_ACCESS_DENIED: another instance owns the name
    m_thread = std::thread([this] { serve(); });
    return true;
}

void IpcServer::serve()
{
    QPointer<IpcServer> self(this);
    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE pipe = m_firstPipe;
    m_firstPipe = INVALID_HANDLE_VALUE;

    while (WaitForSingleObject(m_stopEvent, 0) != WAIT_OBJECT_0) {
        if (pipe == INVALID_HANDLE_VALUE) {
            pipe = createPipe(m_pipeName, false);
            if (pipe == INVALID_HANDLE_VALUE) {
                WaitForSingleObject(m_stopEvent, 1000);
                continue;
            }
        }

        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        ResetEvent(ioEvent);
        DWORD bytes = 0;
        bool connected = ConnectNamedPipe(pipe, &ov) != FALSE;
        if (!connected) {
            const DWORD err = GetLastError();
            if (err == ERROR_PIPE_CONNECTED)
                connected = true;
            else if (err == ERROR_IO_PENDING)
                connected = finishIo(pipe, ov, m_stopEvent, INFINITE, &bytes);
        }

        if (connected) {
            // Read until a newline (or the client stops writing).
            QByteArray request;
            char buf[4096];
            while (!request.contains('\n') && request.size() < qsizetype(kBufferSize)) {
                ov = {};
                ov.hEvent = ioEvent;
                ResetEvent(ioEvent);
                if (!ReadFile(pipe, buf, sizeof(buf), nullptr, &ov) && GetLastError() != ERROR_IO_PENDING)
                    break;
                if (!finishIo(pipe, ov, m_stopEvent, kIoTimeoutMs, &bytes) || bytes == 0)
                    break;
                request.append(buf, bytes);
            }

            QByteArray response = reply(false, QStringLiteral("winq did not answer in time"));
            if (!request.isEmpty()) {
                auto promise = std::make_shared<std::promise<QByteArray>>();
                auto future = promise->get_future();
                postToGui(self, [promise, request](IpcServer *s) { promise->set_value(s->handle(request)); });
                if (future.wait_for(kDispatchTimeout) == std::future_status::ready)
                    response = future.get();
            }

            ov = {};
            ov.hEvent = ioEvent;
            ResetEvent(ioEvent);
            if (WriteFile(pipe, response.constData(), DWORD(response.size()), nullptr, &ov)
                || GetLastError() == ERROR_IO_PENDING)
                finishIo(pipe, ov, m_stopEvent, kIoTimeoutMs, &bytes);
            FlushFileBuffers(pipe);
            DisconnectNamedPipe(pipe);
        }
        CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
    }
    if (pipe != INVALID_HANDLE_VALUE)
        CloseHandle(pipe);
    CloseHandle(ioEvent);
}

QByteArray IpcServer::handle(const QByteArray &request)
{
    QJsonParseError err{};
    const QJsonObject obj = QJsonDocument::fromJson(request.trimmed(), &err).object();
    if (err.error != QJsonParseError::NoError)
        return reply(false, QStringLiteral("malformed request"));

    const QString cmd = obj.value(QStringLiteral("cmd")).toString();
    if (cmd == QLatin1String("call")) {
        QStringList args;
        for (const QJsonValue &v : obj.value(QStringLiteral("args")).toArray())
            args << v.toString();
        const auto result = IpcHandler::call(obj.value(QStringLiteral("target")).toString(),
                                             obj.value(QStringLiteral("function")).toString(), args);
        return reply(result.ok, result.text);
    }
    if (cmd == QLatin1String("list"))
        return reply(true, IpcHandler::describe().join(QLatin1Char('\n')));
    if (cmd == QLatin1String("reload")) {
        // Reply first; reloading can take a while and replaces the generation.
        QMetaObject::invokeMethod(m_runtime, &ShellRuntime::reload, Qt::QueuedConnection);
        return reply(true, QString());
    }
    if (cmd == QLatin1String("quit")) {
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
        return reply(true, QString());
    }
    return reply(false, QStringLiteral("unknown command: %1").arg(cmd));
}

}  // namespace winq
