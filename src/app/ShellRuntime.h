#pragma once

#include "ErrorOverlay.h"
#include "ShellLocator.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

#include <memory>

class QQmlEngine;

namespace winq {

// Loads the shell and hot-reloads it. Each load is a "generation" with its own QQmlEngine:
// the new generation is created first and the old one is destroyed only if that succeeds,
// so a broken edit leaves the running shell untouched (FR-2.2).
class ShellRuntime : public QObject
{
    Q_OBJECT

public:
    ShellRuntime(ShellLocation shell, bool watch, QObject *parent = nullptr);
    ~ShellRuntime() override;

    // Initial load. Returns false if the shell could not be loaded.
    bool start();
    void reload();

private:
    struct Generation;
    std::unique_ptr<Generation> load();
    void rewatch();
    void onDirectoryChanged();
    QStringList sourceFiles(QStringList *directories) const;

    ShellLocation m_shell;
    std::unique_ptr<Generation> m_current;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QStringList m_sourceFiles;
    ErrorOverlay m_errors;
    bool m_watch;
    int m_generationCount = 0;
};

}  // namespace winq
