#pragma once

#include <QByteArray>
#include <QObject>

#include <string>
#include <thread>

#include <windows.h>

namespace winq {

class ShellRuntime;

// Named pipe server for winqc (FR-6). One request per connection:
//   request:  one line of JSON  {"cmd":"call","target":"launcher","function":"toggle","args":[]}
//                               {"cmd":"list"} / {"cmd":"reload"} / {"cmd":"quit"}
//   response: "OK\n<result>" or "ERR\n<message>"
// The first pipe instance doubles as the single-instance lock for the shell (FR-1.2).
class IpcServer : public QObject
{
    Q_OBJECT

public:
    IpcServer(std::wstring pipeName, ShellRuntime *runtime, QObject *parent = nullptr);
    ~IpcServer() override;

    // False if another winq already serves this shell.
    bool start();

private:
    void serve();
    QByteArray handle(const QByteArray &request);  // GUI thread

    std::wstring m_pipeName;
    ShellRuntime *m_runtime;
    HANDLE m_firstPipe = INVALID_HANDLE_VALUE;
    HANDLE m_stopEvent = nullptr;
    std::thread m_thread;
};

}  // namespace winq
