#include "Paths.h"

#include <QDir>
#include <QStandardPaths>

namespace winq {

Paths::Paths(QObject *parent)
    : QObject(parent)
{
}

QString Paths::home() const
{
    return QDir::toNativeSeparators(QDir::homePath());
}

void Paths::setShell(const QString &directory, const QString &shellId)
{
    s_config = QDir::toNativeSeparators(directory);
    s_shellId = shellId;
}

QString Paths::stateDirectory()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString dir = QDir(base).absoluteFilePath(QStringLiteral("winq/") + (s_shellId.isEmpty() ? QStringLiteral("default") : s_shellId));
    QDir().mkpath(dir);
    return QDir::toNativeSeparators(dir);
}

}  // namespace winq
