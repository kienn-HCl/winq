#pragma once

#include <QObject>
#include <QProcess>
#include <QQmlParserStatus>
#include <QStringDecoder>
#include <QStringList>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Runs an external command and hands its output to QML line by line (FR-7.1).
// The escape hatch for anything winq has no service for yet.
class Process : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT  // file is ShellProcess.h: "Process.h" would shadow the CRT <process.h> on Windows
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QStringList command READ command WRITE setCommand NOTIFY commandChanged)
    Q_PROPERTY(QString workingDirectory READ workingDirectory WRITE setWorkingDirectory NOTIFY workingDirectoryChanged)
    Q_PROPERTY(bool running READ isRunning WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool jsonLines READ jsonLines WRITE setJsonLines NOTIFY jsonLinesChanged)
    Q_PROPERTY(Encoding encoding READ encoding WRITE setEncoding NOTIFY encodingChanged)
    Q_PROPERTY(qint64 pid READ pid NOTIFY runningChanged)

public:
    // Utf8 for modern tools; System for console tools that print in the ANSI code page
    // (e.g. Shift_JIS on Japanese Windows).
    enum Encoding { Utf8, System };
    Q_ENUM(Encoding)

    explicit Process(QObject *parent = nullptr);
    ~Process() override;

    QStringList command() const { return m_command; }
    void setCommand(const QStringList &command);
    QString workingDirectory() const { return m_workingDirectory; }
    void setWorkingDirectory(const QString &dir);
    bool isRunning() const;
    void setRunning(bool running);
    bool jsonLines() const { return m_jsonLines; }
    void setJsonLines(bool on);
    Encoding encoding() const { return m_encoding; }
    void setEncoding(Encoding encoding);
    qint64 pid() const { return m_process.processId(); }

    Q_INVOKABLE void write(const QString &text);
    Q_INVOKABLE void closeStdin();

    void classBegin() override {}
    void componentComplete() override;

signals:
    void commandChanged();
    void workingDirectoryChanged();
    void runningChanged();
    void jsonLinesChanged();
    void encodingChanged();
    void started();
    void line(const QString &text);
    void errorLine(const QString &text);
    void json(const QVariant &value);
    void exited(int exitCode, bool crashed);

private:
    void start();
    void drain(QProcess::ProcessChannel channel, bool flushRemainder);
    void resetDecoders();

    QProcess m_process;
    QStringList m_command;
    QString m_workingDirectory;
    QByteArray m_stdoutBuffer;
    QByteArray m_stderrBuffer;
    QStringDecoder m_stdoutDecoder;
    QStringDecoder m_stderrDecoder;
    Encoding m_encoding = Utf8;
    bool m_wantRunning = false;
    bool m_jsonLines = false;
    bool m_complete = false;
};

}  // namespace winq
