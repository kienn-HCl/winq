#include "ShellLocator.h"
#include "IpcServer.h"
#include "Paths.h"
#include "ShellId.h"
#include "ShellRuntime.h"
#include "Taskbar.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QSettings>
#include <QGuiApplication>
#include <QMetaObject>
#include <QtQml/qqmlextensionplugin.h>

#include <cstdio>

#include <windows.h>

Q_IMPORT_QML_PLUGIN(WinqPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_EmakiWMPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_ActiveWindowPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_PowerPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_AudioPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_MediaPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_NetworkPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_SystemThemePlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_AppsPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_FileSearchPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_BluetoothPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_SystemTrayPlugin)
Q_IMPORT_QML_PLUGIN(Winq_Services_SystemStatsPlugin)

namespace {

// Release builds are GUI programs without a console. For one-shot output (--help, --version,
// errors) borrow the console of the terminal that started us, if any.
void attachParentConsole()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    if (GetConsoleWindow())
        return;  // debug build: already a console program
    // Output already goes somewhere (redirected to a pipe or file): keep it.
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN)
        return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE *f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
}

QtMessageHandler g_defaultMessageHandler = nullptr;
QMutex g_logMutex;
QFile *g_logFile = nullptr;  // Paths.state/winq.log once the shell is known (FR-1.4)

void openLogFile()
{
    const QString path = QDir(winq::Paths::stateDirectory()).absoluteFilePath(QStringLiteral("winq.log"));
    // Keep the previous run's log as winq.log.1.
    QFile::remove(path + QStringLiteral(".1"));
    QFile::rename(path, path + QStringLiteral(".1"));
    auto *file = new QFile(path);
    if (file->open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMutexLocker lock(&g_logMutex);
        g_logFile = file;
    } else {
        delete file;
    }
}

// Qt's render loop warns about "invalid geometry" whenever a window lies outside the screen's
// work area. A panel that reserves its own strip as an AppBar always does, so drop that one.
void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (type == QtWarningMsg && message.startsWith(QLatin1String("QSGThreadedRenderLoop: expose event received"))
        && message.contains(QLatin1String("invalid geometry")))
        return;
    g_defaultMessageHandler(type, context, message);

    QMutexLocker lock(&g_logMutex);  // services log from worker threads too
    if (g_logFile) {
        static const char *levels[] = {"debug", "warning", "critical", "fatal", "info"};
        const QByteArray line = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss.zzz")).toUtf8()
                                + ' ' + levels[qBound(0, int(type), 4)] + ' ' + message.toUtf8() + '\n';
        g_logFile->write(line);
        g_logFile->flush();
    }
}

// Ctrl+C / closing the console: quit through the event loop so windows unregister their
// AppBars and the taskbar state is restored.
BOOL WINAPI consoleHandler(DWORD type)
{
    switch (type) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
        return TRUE;
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
        Sleep(3000);  // the process ends when this returns; give the main thread time to clean up
        return TRUE;
    default:
        return FALSE;
    }
}

// HKCU Run entry "winq-<shell id>" (FR-1.5).
int setAutostart(const QString &mode, const QString &shellId, const QString &directory)
{
    QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    const QString name = QStringLiteral("winq-") + shellId;
    if (mode == QLatin1String("on")) {
        const QString command = QStringLiteral("\"%1\" -p \"%2\"").arg(
            QDir::toNativeSeparators(QCoreApplication::applicationFilePath()), QDir::toNativeSeparators(directory));
        run.setValue(name, command);
        attachParentConsole(), std::printf("winq: autostart on: %s\n", qPrintable(command));
        return 0;
    }
    if (mode == QLatin1String("off")) {
        run.remove(name);
        attachParentConsole(), std::printf("winq: autostart off\n");
        return 0;
    }
    attachParentConsole(), std::fprintf(stderr, "winq: --autostart takes on or off\n");
    return 2;
}

}  // namespace

int main(int argc, char *argv[])
{
    g_defaultMessageHandler = qInstallMessageHandler(messageHandler);
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("winq"));
    QGuiApplication::setApplicationVersion(QStringLiteral(WINQ_VERSION));
    // Shell windows come and go (popups, overlays); only quit when asked to.
    QGuiApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Declarative shell runtime for Windows"));
    const QCommandLineOption helpOption = parser.addHelpOption();
    const QCommandLineOption versionOption = parser.addVersionOption();
    const QCommandLineOption pathOption({QStringLiteral("p"), QStringLiteral("path")},
                                        QStringLiteral("Shell directory or .qml file to run."),
                                        QStringLiteral("path"));
    const QCommandLineOption nameOption({QStringLiteral("c"), QStringLiteral("config")},
                                        QStringLiteral("Shell name under %USERPROFILE%\\.config\\winq."),
                                        QStringLiteral("name"));
    const QCommandLineOption noWatchOption(QStringLiteral("no-watch"),
                                           QStringLiteral("Do not reload when shell files change."));
    const QCommandLineOption restoreTaskbarOption(
        QStringLiteral("restore-taskbar"),
        QStringLiteral("Restore the taskbar state saved by a previous run (e.g. after a crash) and exit."));
    const QCommandLineOption autostartOption(
        QStringLiteral("autostart"),
        QStringLiteral("Start this shell at sign-in (on) or stop doing so (off), then exit."),
        QStringLiteral("on|off"));
    parser.addOptions({pathOption, nameOption, noWatchOption, restoreTaskbarOption, autostartOption});

    // QCommandLineParser::process() shows help/version/errors in a message box when no
    // console is attached (e.g. launched from WSL or a GUI). winq is a CLI too, so always print.
    if (!parser.parse(QCoreApplication::arguments())) {
        attachParentConsole(), std::fprintf(stderr, "winq: %s\n", qPrintable(parser.errorText()));
        return 2;
    }
    if (parser.isSet(helpOption)) {
        attachParentConsole(), std::fputs(qPrintable(parser.helpText()), stdout);
        return 0;
    }
    if (parser.isSet(versionOption)) {
        attachParentConsole(), std::printf("winq %s\n", WINQ_VERSION);
        return 0;
    }
    if (parser.isSet(restoreTaskbarOption)) {
        const bool restored = winq::TaskbarController::restoreSavedState();
        attachParentConsole(), std::printf("winq: %s\n", restored ? "taskbar state restored" : "no saved taskbar state");
        return 0;
    }

    winq::ShellRequest request;
    if (parser.isSet(pathOption))
        request.path = parser.value(pathOption);
    if (parser.isSet(nameOption))
        request.name = parser.value(nameOption);

    QString error;
    const auto shell = winq::locateShell(request, &error);
    if (!shell) {
        attachParentConsole(), std::fprintf(stderr, "winq: %s\n", qPrintable(error));
        return 1;
    }

    // The id names the IPC pipe and the state directory (shared with winqc).
    const std::wstring shellId = winq::shellIdForDirectory(QDir::toNativeSeparators(shell->directory).toStdWString());
    winq::Paths::setShell(shell->directory, QString::fromStdWString(shellId));

    if (parser.isSet(autostartOption))
        return setAutostart(parser.value(autostartOption), QString::fromStdWString(shellId), shell->directory);


    SetConsoleCtrlHandler(consoleHandler, TRUE);

    int code = 1;
    {
        winq::ShellRuntime runtime(*shell, !parser.isSet(noWatchOption));
        winq::IpcServer ipc(winq::pipeNameForShellId(shellId), &runtime);
        if (!ipc.start()) {
            attachParentConsole(), std::fprintf(stderr, "winq: %ls is already running (control it with winqc)\n", shellId.c_str());
            return 0;
        }
        // Only the instance that owns the shell touches its log (a second instance would rotate it
        // under the running one).
        openLogFile();
        if (runtime.start())
            code = app.exec();
    }  // generations (windows, AppBars, Taskbar requests) are torn down here

    winq::TaskbarController::instance().shutdown();
    return code;
}
