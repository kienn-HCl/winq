#include "Frecency.h"

#include "Paths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace winq {

namespace {

constexpr int kKeepRecent = 10;

// Weight of one visit by age (the Firefox "frecency" idea with coarser buckets).
qreal visitWeight(qint64 ageMs)
{
    constexpr qint64 hour = 3600 * 1000;
    constexpr qint64 day = 24 * hour;
    if (ageMs < 4 * hour) return 100;
    if (ageMs < day) return 80;
    if (ageMs < 3 * day) return 60;
    if (ageMs < 7 * day) return 40;
    if (ageMs < 30 * day) return 20;
    if (ageMs < 90 * day) return 10;
    return 2;
}

}  // namespace

Frecency::Frecency(QObject *parent)
    : QObject(parent)
{
}

void Frecency::setStore(const QString &store)
{
    if (m_store == store)
        return;
    m_store = store;
    emit storeChanged();
    if (m_complete) {
        load();
        emit changed();
    }
}

void Frecency::componentComplete()
{
    m_complete = true;
    load();
}

void Frecency::record(const QString &key)
{
    Entry &e = m_entries[key];
    ++e.count;
    e.recent.append(QDateTime::currentMSecsSinceEpoch());
    while (e.recent.size() > kKeepRecent)
        e.recent.removeFirst();
    save();
    emit changed();
}

qreal Frecency::score(const QString &key) const
{
    const auto it = m_entries.constFind(key);
    if (it == m_entries.constEnd() || it->recent.isEmpty())
        return 0;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qreal sum = 0;
    for (qint64 t : it->recent)
        sum += visitWeight(now - t);
    // Average weight of the sampled visits, scaled by how many visits there were in total.
    return sum / it->recent.size() * it->count / 100.0;
}

void Frecency::forget(const QString &key)
{
    if (m_entries.remove(key)) {
        save();
        emit changed();
    }
}

void Frecency::clear()
{
    m_entries.clear();
    save();
    emit changed();
}

QString Frecency::filePath() const
{
    QString name = m_store;
    for (QChar &c : name) {
        if (!c.isLetterOrNumber() && c != QLatin1Char('-') && c != QLatin1Char('_'))
            c = QLatin1Char('_');
    }
    return QDir(Paths::stateDirectory()).absoluteFilePath(QStringLiteral("frecency-%1.json").arg(name));
}

void Frecency::load()
{
    m_entries.clear();
    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        Entry e;
        e.count = o.value(QStringLiteral("count")).toInt();
        for (const QJsonValue &v : o.value(QStringLiteral("recent")).toArray())
            e.recent.append(qint64(v.toDouble()));
        m_entries.insert(it.key(), e);
    }
}

void Frecency::save() const
{
    QJsonObject root;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        QJsonArray recent;
        for (qint64 t : it->recent)
            recent.append(double(t));
        root.insert(it.key(), QJsonObject{{QStringLiteral("count"), it->count}, {QStringLiteral("recent"), recent}});
    }
    QSaveFile f(filePath());  // atomic replace
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

}  // namespace winq
