#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlParserStatus>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Reads and writes a text or JSON file, and follows changes made by others (FR-7.3).
// A relative path is relative to Paths.state (the shell's own data directory).
//   FileView { id: settings; path: "settings.json" }
//   settings.json            // parsed content (undefined if missing or not JSON)
//   settings.writeJson({ theme: "dark" })
class FileView : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString resolvedPath READ resolvedPath NOTIFY pathChanged)
    Q_PROPERTY(bool exists READ exists NOTIFY contentChanged)
    Q_PROPERTY(QString text READ text NOTIFY contentChanged)
    Q_PROPERTY(QVariant json READ json NOTIFY contentChanged)
    Q_PROPERTY(bool watch READ watch WRITE setWatch NOTIFY watchChanged)

public:
    explicit FileView(QObject *parent = nullptr);

    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString resolvedPath() const;
    bool exists() const { return m_exists; }
    QString text() const { return m_text; }
    QVariant json() const { return m_json; }
    bool watch() const { return m_watch; }
    void setWatch(bool on);

    // Replace the file (atomically; creates missing directories). Returns false on failure.
    Q_INVOKABLE bool write(const QString &text);
    Q_INVOKABLE bool writeJson(const QVariant &value);
    Q_INVOKABLE void reload();

    void classBegin() override {}
    void componentComplete() override;

signals:
    void pathChanged();
    void contentChanged();
    void watchChanged();

private:
    void rewatch();

    QFileSystemWatcher m_watcher;
    QString m_path;
    QString m_text;
    QVariant m_json;
    bool m_exists = false;
    bool m_watch = true;
    bool m_complete = false;
};

}  // namespace winq
