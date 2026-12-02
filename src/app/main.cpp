#include "ShellLocator.h"
#include "IpcServer.h"
#include "Paths.h"
#include "ShellId.h"
#include "ShellRuntime.h"
#include "Taskbar.h"

#include <QCommandLineParser>
#include <QDir>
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

namespace {

QtMessageHandler g_defaultMessageHandler = nullptr;

// Qt's render loop warns about "invalid geometry" whenever a window lies outside the screen's
// work area. A panel that reserves its own strip as an AppBar always does, so drop that one.
void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (type == QtWarningMsg && message.startsWith(QLatin1String("QSGThreadedRenderLoop: expose event received"))
        && message.contains(QLatin1String("invalid geometry")))
        return;
    g_defaultMessageHandler(type, context, message);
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
    parser.addOptions({pathOption, nameOption, noWatchOption, restoreTaskbarOption});

    // QCommandLineParser::process() shows help/version/errors in a message box when no
    // console is attached (e.g. launched from WSL or a GUI). winq is a CLI too, so always print.
    if (!parser.parse(QCoreApplication::arguments())) {
        std::fprintf(stderr, "winq: %s\n", qPrintable(parser.errorText()));
        return 2;
    }
    if (parser.isSet(helpOption)) {
        std::fputs(qPrintable(parser.helpText()), stdout);
        return 0;
    }
    if (parser.isSet(versionOption)) {
        std::printf("winq %s\n", WINQ_VERSION);
        return 0;
    }
    if (parser.isSet(restoreTaskbarOption)) {
        const bool restored = winq::TaskbarController::restoreSavedState();
        std::printf("winq: %s\n", restored ? "taskbar state restored" : "no saved taskbar state");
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
        std::fprintf(stderr, "winq: %s\n", qPrintable(error));
        return 1;
    }

    // The id names the IPC pipe and the state directory (shared with winqc).
    const std::wstring shellId = winq::shellIdForDirectory(QDir::toNativeSeparators(shell->directory).toStdWString());
    winq::Paths::setShell(shell->directory, QString::fromStdWString(shellId));

    SetConsoleCtrlHandler(consoleHandler, TRUE);

    int code = 1;
    {
        winq::ShellRuntime runtime(*shell, !parser.isSet(noWatchOption));
        winq::IpcServer ipc(winq::pipeNameForShellId(shellId), &runtime);
        if (!ipc.start()) {
            std::fprintf(stderr, "winq: %ls is already running (control it with winqc)\n", shellId.c_str());
            return 0;
        }
        if (runtime.start())
            code = app.exec();
    }  // generations (windows, AppBars, Taskbar requests) are torn down here

    winq::TaskbarController::instance().shutdown();
    return code;
}
