#include "ShellProcess.h"

#include <QJsonDocument>

namespace winq {

Process::Process(QObject *parent)
    : QObject(parent)
{
    resetDecoders();
    connect(&m_process, &QProcess::started, this, [this] {
        emit runningChanged();
        emit started();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this,
            [this] { drain(QProcess::StandardOutput, false); });
    connect(&m_process, &QProcess::readyReadStandardError, this,
            [this] { drain(QProcess::StandardError, false); });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        drain(QProcess::StandardOutput, true);
        drain(QProcess::StandardError, true);
        m_wantRunning = false;
        emit runningChanged();
        emit exited(code, status == QProcess::CrashExit);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        qWarning().noquote() << "Process: failed to start" << m_command.join(QLatin1Char(' ')) << "-"
                             << m_process.errorString();
        m_wantRunning = false;
        emit runningChanged();
        emit exited(-1, true);
    });
}

Process::~Process()
{
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
}

void Process::setCommand(const QStringList &command)
{
    if (m_command == command)
        return;
    m_command = command;
    emit commandChanged();
}

void Process::setWorkingDirectory(const QString &dir)
{
    if (m_workingDirectory == dir)
        return;
    m_workingDirectory = dir;
    emit workingDirectoryChanged();
}

bool Process::isRunning() const
{
    return m_process.state() != QProcess::NotRunning;
}

void Process::setRunning(bool running)
{
    if (m_wantRunning == running && running == isRunning())
        return;
    m_wantRunning = running;
    if (!m_complete)
        return;
    if (running)
        start();
    else if (isRunning())
        m_process.kill();
}

void Process::setJsonLines(bool on)
{
    if (m_jsonLines == on)
        return;
    m_jsonLines = on;
    emit jsonLinesChanged();
}

void Process::setEncoding(Encoding encoding)
{
    if (m_encoding == encoding)
        return;
    m_encoding = encoding;
    resetDecoders();
    emit encodingChanged();
}

void Process::write(const QString &text)
{
    m_process.write(m_encoding == Utf8 ? text.toUtf8() : text.toLocal8Bit());
}

void Process::closeStdin()
{
    m_process.closeWriteChannel();
}

void Process::componentComplete()
{
    m_complete = true;
    if (m_wantRunning)
        start();
}

void Process::start()
{
    if (isRunning())
        return;
    if (m_command.isEmpty()) {
        qWarning() << "Process: command is empty";
        m_wantRunning = false;
        return;
    }
    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();
    resetDecoders();
    m_process.setWorkingDirectory(m_workingDirectory);
    m_process.start(m_command.first(), m_command.mid(1));
}

void Process::drain(QProcess::ProcessChannel channel, bool flushRemainder)
{
    const bool isStdout = channel == QProcess::StandardOutput;
    QByteArray &buffer = isStdout ? m_stdoutBuffer : m_stderrBuffer;
    QStringDecoder &decoder = isStdout ? m_stdoutDecoder : m_stderrDecoder;
    buffer += isStdout ? m_process.readAllStandardOutput() : m_process.readAllStandardError();

    auto emitLine = [&](QByteArray raw) {
        if (raw.endsWith('\r'))
            raw.chop(1);
        const QString text = decoder.decode(raw);
        if (!isStdout) {
            emit errorLine(text);
            return;
        }
        emit line(text);
        if (m_jsonLines) {
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
            if (err.error == QJsonParseError::NoError)
                emit json(doc.toVariant());
        }
    };

    qsizetype nl;
    while ((nl = buffer.indexOf('\n')) >= 0) {
        emitLine(buffer.left(nl));
        buffer.remove(0, nl + 1);
    }
    if (flushRemainder && !buffer.isEmpty()) {
        emitLine(buffer);
        buffer.clear();
    }
}

void Process::resetDecoders()
{
    const auto enc = m_encoding == Utf8 ? QStringConverter::Utf8 : QStringConverter::System;
    m_stdoutDecoder = QStringDecoder(enc);
    m_stderrDecoder = QStringDecoder(enc);
}

}  // namespace winq
