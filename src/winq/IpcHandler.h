#pragma once

#include <QObject>
#include <QQmlParserStatus>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Exposes the functions declared inside it to `winqc ipc call <target> <function> [args]`.
//
//   IpcHandler {
//       target: "launcher"
//       function toggle() { ... }
//       function search(text: string): string { ... }
//   }
class IpcHandler : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QString target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)

public:
    explicit IpcHandler(QObject *parent = nullptr);
    ~IpcHandler() override;

    QString target() const { return m_target; }
    void setTarget(const QString &target);
    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    void classBegin() override {}
    void componentComplete() override;

    // Functions declared in QML on this handler, as "name(arg1, arg2)".
    QStringList functionSignatures() const;

    struct Result {
        bool ok = false;
        QString text;  // JSON of the return value, or the error message
    };

    // Registry over every live handler (all generations; the newest wins for a target).
    static Result call(const QString &target, const QString &function, const QStringList &args);
    static QStringList describe();

signals:
    void targetChanged();
    void enabledChanged();

private:
    QString m_target;
    bool m_enabled = true;
};

}  // namespace winq
