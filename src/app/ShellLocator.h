#pragma once

#include <QString>
#include <QStringList>
#include <optional>

namespace winq {

// Where the shell (the user's QML) lives. See FR-1.1 in docs/REQUIREMENTS.md.
struct ShellLocation {
    QString directory;  // shell directory (base for relative imports and assets)
    QString entryFile;  // absolute path to shell.qml (or the .qml given by -p)
};

struct ShellRequest {
    std::optional<QString> path;  // -p <dir|file.qml>
    std::optional<QString> name;  // -c <name>
};

// %USERPROFILE%\.config\winq
QString configRoot();

// Resolution order: -p, then -c, then "default".
// On failure returns std::nullopt and writes the reason to *error.
std::optional<ShellLocation> locateShell(const ShellRequest &request, QString *error);

}  // namespace winq
