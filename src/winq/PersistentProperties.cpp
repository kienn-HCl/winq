#include "PersistentProperties.h"

#include <QHash>
#include <QMetaProperty>
#include <QPointer>

namespace winq {

namespace {

// The newest live instance per id, and the last values of instances already destroyed.
QHash<QString, QPointer<PersistentProperties>> &liveInstances()
{
    static QHash<QString, QPointer<PersistentProperties>> map;
    return map;
}

QHash<QString, QVariantMap> &savedValues()
{
    static QHash<QString, QVariantMap> map;
    return map;
}

}  // namespace

PersistentProperties::PersistentProperties(QObject *parent)
    : QObject(parent)
{
}

PersistentProperties::~PersistentProperties()
{
    if (m_id.isEmpty())
        return;
    if (liveInstances().value(m_id) == this) {
        savedValues().insert(m_id, snapshot());
        liveInstances().remove(m_id);
    }
}

void PersistentProperties::setReloadableId(const QString &id)
{
    if (m_id == id)
        return;
    m_id = id;
    emit reloadableIdChanged();
}

void PersistentProperties::componentComplete()
{
    if (m_id.isEmpty()) {
        qWarning() << "PersistentProperties: set reloadableId to keep values across reloads";
        return;
    }
    // During a reload the previous generation is still alive: read its current values.
    QPointer<PersistentProperties> previous = liveInstances().value(m_id);
    if (previous && previous != this)
        apply(previous->snapshot());
    else if (savedValues().contains(m_id))
        apply(savedValues().value(m_id));
    liveInstances().insert(m_id, this);
}

QVariantMap PersistentProperties::snapshot() const
{
    QVariantMap values;
    const QMetaObject *mo = metaObject();
    // Properties declared in QML come after the C++ ones.
    for (int i = PersistentProperties::staticMetaObject.propertyCount(); i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        const QVariant v = p.read(this);
        if (v.metaType().flags() & QMetaType::PointerToQObject)
            continue;
        values.insert(QString::fromLatin1(p.name()), v);
    }
    return values;
}

void PersistentProperties::apply(const QVariantMap &values)
{
    const QMetaObject *mo = metaObject();
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const int index = mo->indexOfProperty(it.key().toLatin1());
        if (index >= PersistentProperties::staticMetaObject.propertyCount())
            mo->property(index).write(this, it.value());
    }
    emit loaded();
}

}  // namespace winq
