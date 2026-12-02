#include "ShellLocator.h"

#include <QDir>
#include <QFileInfo>

namespace winq {

namespace {

constexpr auto kEntryFileName = "shell.qml";

std::optional<ShellLocation> fromDirectory(const QString &dir, QString *error)
{
    const QDir d(dir);
    const QString entry = d.absoluteFilePath(QString::fromLatin1(kEntryFileName));
    if (!QFileInfo(entry).isFile()) {
        *error = QStringLiteral("shell.qml not found in %1").arg(QDir::toNativeSeparators(d.absolutePath()));
        return std::nullopt;
    }
    return ShellLocation{d.absolutePath(), entry};
}

}  // namespace

QString configRoot()
{
    return QDir(QDir::homePath()).absoluteFilePath(QStringLiteral(".config/winq"));
}

std::optional<ShellLocation> locateShell(const ShellRequest &request, QString *error)
{
    if (request.path) {
        const QFileInfo info(*request.path);
        if (info.isDir())
            return fromDirectory(info.absoluteFilePath(), error);
        if (info.isFile() && info.suffix().compare(QLatin1String("qml"), Qt::CaseInsensitive) == 0)
            return ShellLocation{info.absolutePath(), info.absoluteFilePath()};
        *error = QStringLiteral("not a directory or .qml file: %1").arg(QDir::toNativeSeparators(*request.path));
        return std::nullopt;
    }

    const QString name = request.name.value_or(QStringLiteral("default"));
    if (name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) || name.startsWith(QLatin1Char('.'))) {
        *error = QStringLiteral("invalid shell name: %1").arg(name);
        return std::nullopt;
    }
    return fromDirectory(QDir(configRoot()).absoluteFilePath(name), error);
}

}  // namespace winq
