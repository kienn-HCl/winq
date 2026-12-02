#include "ShellLocator.h"

#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>

#include <cstdio>

int main(int argc, char *argv[])
{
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
    parser.addOption(pathOption);
    parser.addOption(nameOption);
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

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl::fromLocalFile(shell->entryFile));

    return app.exec();
}
