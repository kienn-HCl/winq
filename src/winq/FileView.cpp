#include "FileView.h"

#include "Paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSValue>
#include <QJsonDocument>
#include <QDebug>
#include <QSaveFile>

namespace winq {

FileView::FileView(QObject *parent)
    : QObject(parent)
{
    // Editors and our own writes replace the file, which drops a file watch; watching the
    // directory too catches that (and the file appearing for the first time).
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &FileView::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &FileView::reload);
}

void FileView::setPath(const QString &path)
{
    if (m_path == path)
        return;
    m_path = path;
    emit pathChanged();
    if (m_complete) {
        reload();
        rewatch();
    }
}

QString FileView::resolvedPath() const
{
    if (m_path.isEmpty())
        return {};
    const QString base = QDir::isAbsolutePath(m_path) ? QString() : Paths::stateDirectory();
    return QDir::toNativeSeparators(QDir(base).absoluteFilePath(m_path));
}

void FileView::setWatch(bool on)
{
    if (m_watch == on)
        return;
    m_watch = on;
    emit watchChanged();
    if (m_complete)
        rewatch();
}

void FileView::componentComplete()
{
    m_complete = true;
    reload();
    rewatch();
}

void FileView::reload()
{
    QFile f(resolvedPath());
    const bool exists = !m_path.isEmpty() && f.open(QIODevice::ReadOnly);
    const QByteArray data = exists ? f.readAll() : QByteArray();
    const QString text = QString::fromUtf8(data);

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    const QVariant json = (exists && err.error == QJsonParseError::NoError) ? doc.toVariant() : QVariant();

    if (exists == m_exists && text == m_text)
        return;
    m_exists = exists;
    m_text = text;
    m_json = json;
    emit contentChanged();
    if (m_watch)
        rewatch();  // the file may have been replaced
}

bool FileView::write(const QString &text)
{
    const QString path = resolvedPath();
    if (path.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit()) {
        qWarning().noquote() << "FileView: cannot write" << path << f.errorString();
        return false;
    }
    reload();
    return true;
}

bool FileView::writeJson(const QVariant &value)
{
    QVariant v = value;
    if (v.metaType() == QMetaType::fromType<QJSValue>())
        v = v.value<QJSValue>().toVariant();
    return write(QString::fromUtf8(QJsonDocument::fromVariant(v).toJson(QJsonDocument::Indented)));
}

void FileView::rewatch()
{
    const QStringList old = m_watcher.files() + m_watcher.directories();
    if (!old.isEmpty())
        m_watcher.removePaths(old);
    const QString path = resolvedPath();
    if (!m_watch || path.isEmpty())
        return;
    const QString dir = QFileInfo(path).absolutePath();
    if (QFileInfo::exists(dir))
        m_watcher.addPath(dir);
    if (QFileInfo::exists(path))
        m_watcher.addPath(path);
}

}  // namespace winq
