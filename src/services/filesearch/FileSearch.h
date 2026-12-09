#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// File and folder names from the Windows Search index (the locations Windows indexes: by
// default the user's folders and the Start menu; see "Indexing Options").
//   FileSearch.search("report 2026")   every word must appear in the name; runs in the background
//   FileSearch.results    [{ path, name, folder, isDir, icon }]   newest first, at most `limit`
//   FileSearch.busy
//   FileSearch.open(path)     open with the default app
//   FileSearch.reveal(path)   open its folder in Explorer with it selected
class FileSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(QString query READ query NOTIFY resultsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int limit READ limit WRITE setLimit NOTIFY limitChanged)
    // Why the last search failed ("" when it did not), e.g. the Windows Search service is off.
    Q_PROPERTY(QString error READ error NOTIFY resultsChanged)

public:
    explicit FileSearch(QObject *parent = nullptr);

    QVariantList results() const { return m_results; }
    QString query() const { return m_query; }
    bool busy() const { return m_busy; }
    int limit() const { return m_limit; }
    void setLimit(int limit);
    QString error() const { return m_error; }

    // A newer search replaces an older one still running (only the newest result is kept).
    // An empty query clears the results.
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE bool open(const QString &path);
    Q_INVOKABLE bool reveal(const QString &path);

    void applyResult(quint64 generation, const QString &query, const QVariantList &results,
                     const QString &error);

signals:
    void resultsChanged();
    void busyChanged();
    void limitChanged();

private:
    QVariantList m_results;
    QString m_query;
    QString m_error;
    quint64 m_generation = 0;
    bool m_busy = false;
    int m_limit = 100;
};

}  // namespace winq
