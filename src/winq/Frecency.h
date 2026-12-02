#pragma once

#include <QHash>
#include <QObject>
#include <QQmlParserStatus>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Remembers how often and how recently items were chosen (FR-9.3), persisted per shell in
// Paths.state/frecency-<store>.json. Combine with Fuzzy scores to rank results.
//   Frecency { id: history; store: "launcher" }
//   history.record(app.id); history.score(app.id)
class Frecency : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QString store READ store WRITE setStore NOTIFY storeChanged)

public:
    explicit Frecency(QObject *parent = nullptr);

    QString store() const { return m_store; }
    void setStore(const QString &store);

    Q_INVOKABLE void record(const QString &key);
    // 0 if never chosen; grows with use, fades over weeks.
    Q_INVOKABLE qreal score(const QString &key) const;
    Q_INVOKABLE void forget(const QString &key);
    Q_INVOKABLE void clear();

    void classBegin() override {}
    void componentComplete() override;

signals:
    void storeChanged();
    void changed();

private:
    struct Entry {
        int count = 0;
        QList<qint64> recent;  // ms since epoch, newest last, at most kKeepRecent
    };

    QString filePath() const;
    void load();
    void save() const;

    QString m_store = QStringLiteral("default");
    QHash<QString, Entry> m_entries;
    bool m_complete = false;
};

}  // namespace winq
