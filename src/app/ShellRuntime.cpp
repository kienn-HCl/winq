#include "ShellRuntime.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>

#include "IconProvider.h"
#include <QUrl>

namespace winq {

namespace {

constexpr int kDebounceMs = 100;
constexpr int kMaxWatchedPaths = 4000;

}  // namespace

struct ShellRuntime::Generation {
    std::unique_ptr<QQmlEngine> engine;
    QObject *root = nullptr;

    ~Generation()
    {
        // Objects first, then the engine that owns their types.
        delete root;
        engine.reset();
    }
};

ShellRuntime::ShellRuntime(ShellLocation shell, bool watch, QObject *parent)
    : QObject(parent)
    , m_shell(std::move(shell))
    , m_watch(watch)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(kDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &ShellRuntime::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &ShellRuntime::onDirectoryChanged);
}

ShellRuntime::~ShellRuntime() = default;

bool ShellRuntime::start()
{
    m_current = load();
    if (m_watch)
        rewatch();
    return m_current != nullptr;
}

void ShellRuntime::reload()
{
    auto next = load();
    if (next) {
        m_current = std::move(next);  // destroys the previous generation
    } else {
        qWarning().noquote() << "winq: reload failed; keeping the previous generation";
    }
    if (m_watch)
        rewatch();
}

std::unique_ptr<ShellRuntime::Generation> ShellRuntime::load()
{
    QElapsedTimer timer;
    timer.start();

    auto gen = std::make_unique<Generation>();
    gen->engine = std::make_unique<QQmlEngine>();
    gen->engine->addImageProvider(QStringLiteral("icon"), new IconProvider);  // engine takes ownership
    connect(gen->engine.get(), &QQmlEngine::quit, qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    connect(gen->engine.get(), &QQmlEngine::exit, qApp, &QCoreApplication::exit, Qt::QueuedConnection);

    QQmlComponent component(gen->engine.get(), QUrl::fromLocalFile(m_shell.entryFile),
                            QQmlComponent::PreferSynchronous);
    if (component.isError()) {
        for (const auto &e : component.errors())
            qWarning().noquote() << e.toString();
        return nullptr;
    }

    gen->root = component.create();
    if (!gen->root) {
        for (const auto &e : component.errors())
            qWarning().noquote() << e.toString();
        return nullptr;
    }
    QQmlEngine::setObjectOwnership(gen->root, QQmlEngine::CppOwnership);

    ++m_generationCount;
    qInfo().noquote() << QStringLiteral("winq: loaded generation %1 in %2 ms").arg(m_generationCount).arg(timer.elapsed());
    return gen;
}

namespace {

// Only these trigger a reload. Logs, caches and other files a shell may write next to its
// QML must not, or writing them would reload the shell in a loop.
bool isSourceFile(const QFileInfo &info)
{
    static const QStringList suffixes{QStringLiteral("qml"), QStringLiteral("js"), QStringLiteral("mjs")};
    return info.fileName() == QLatin1String("qmldir")
        || suffixes.contains(info.suffix(), Qt::CaseInsensitive);
}

bool isHidden(const QString &root, const QString &path)
{
    // Skip hidden trees such as .git.
    return QDir(root).relativeFilePath(path).split(QLatin1Char('/')).first().startsWith(QLatin1Char('.'));
}

}  // namespace

QStringList ShellRuntime::sourceFiles(QStringList *directories) const
{
    QStringList files;
    if (directories)
        *directories = {m_shell.directory};
    QDirIterator it(m_shell.directory, QDir::AllEntries | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && files.size() < kMaxWatchedPaths) {
        const QString path = it.next();
        if (isHidden(m_shell.directory, path))
            continue;
        const QFileInfo info = it.fileInfo();
        if (info.isDir()) {
            if (directories)
                *directories << path;
        } else if (isSourceFile(info)) {
            files << path;
        }
    }
    files.sort();
    return files;
}

void ShellRuntime::onDirectoryChanged()
{
    // A file was added, removed or renamed somewhere. Reload only if the set of source files
    // changed (an editor replacing a file shows up here too, and as fileChanged).
    if (sourceFiles(nullptr) != m_sourceFiles)
        m_debounce.start();
}

void ShellRuntime::rewatch()
{
    // Editors often save by replacing the file, which drops the watch; re-add everything.
    const QStringList old = m_watcher.files() + m_watcher.directories();
    if (!old.isEmpty())
        m_watcher.removePaths(old);

    QStringList directories;
    m_sourceFiles = sourceFiles(&directories);
    m_watcher.addPaths(directories + m_sourceFiles);
}

}  // namespace winq
