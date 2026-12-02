#pragma once

#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Where things live for the running shell (FR-1.3, FR-7.4).
//   config: the shell directory (git-managed; winq never writes here)
//   state:  %LOCALAPPDATA%\winq\<shell id> for history, caches and other data a shell keeps
class Paths : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString shellId READ shellId CONSTANT)
    Q_PROPERTY(QString config READ config CONSTANT)
    Q_PROPERTY(QUrl configUrl READ configUrl CONSTANT)
    Q_PROPERTY(QString state READ state CONSTANT)
    Q_PROPERTY(QString home READ home CONSTANT)

public:
    explicit Paths(QObject *parent = nullptr);

    QString shellId() const { return s_shellId; }
    QString config() const { return s_config; }
    QUrl configUrl() const { return QUrl::fromLocalFile(s_config); }
    QString state() const { return stateDirectory(); }
    QString home() const;

    // Set once by the runtime before the shell is loaded.
    static void setShell(const QString &directory, const QString &shellId);
    // Created on first use.
    static QString stateDirectory();

private:
    static inline QString s_shellId;
    static inline QString s_config;
};

}  // namespace winq
