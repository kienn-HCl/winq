#include "Variants.h"

#include <QJSValue>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlListReference>

namespace winq {

namespace {

QVariantList toList(QVariant v)
{
    if (v.metaType() == QMetaType::fromType<QJSValue>())
        v = v.value<QJSValue>().toVariant();

    if (v.metaType() == QMetaType::fromType<QQmlListReference>()) {
        const auto ref = v.value<QQmlListReference>();
        QVariantList out;
        for (qsizetype i = 0; i < ref.count(); ++i)
            out.append(QVariant::fromValue(ref.at(i)));
        return out;
    }

    // An integer model means "this many instances", like Repeater.
    if (v.metaType().id() == QMetaType::Int || v.metaType().id() == QMetaType::Double) {
        QVariantList out;
        for (int i = 0; i < v.toInt(); ++i)
            out.append(i);
        return out;
    }

    // Any registered sequential container (QList<ShellScreen *>, QStringList, ...) converts.
    if (v.canConvert<QVariantList>())
        return v.toList();

    return {};
}

QObject *asObject(const QVariant &v)
{
    return (v.metaType().flags() & QMetaType::PointerToQObject) ? v.value<QObject *>() : nullptr;
}

bool sameElement(const QVariant &a, const QVariant &b)
{
    QObject *oa = asObject(a);
    QObject *ob = asObject(b);
    if (oa || ob)
        return oa == ob;
    return a == b;
}

}  // namespace

Variants::Variants(QObject *parent)
    : QObject(parent)
{
}

Variants::~Variants()
{
    clearInstances();
}

void Variants::setModel(const QVariant &model)
{
    m_model = model;
    emit modelChanged();
    sync();
}

void Variants::setDelegate(QQmlComponent *delegate)
{
    if (m_delegate == delegate)
        return;
    clearInstances();
    m_delegate = delegate;
    emit delegateChanged();
    sync();
}

QList<QObject *> Variants::instances() const
{
    QList<QObject *> out;
    for (const Entry &e : m_entries) {
        if (e.instance)
            out.append(e.instance);
    }
    return out;
}

void Variants::componentComplete()
{
    m_complete = true;
    sync();
}

void Variants::sync()
{
    if (!m_complete || !m_delegate)
        return;

    const QVariantList values = toList(m_model);
    QList<Entry> old = std::move(m_entries);
    m_entries.clear();

    for (const QVariant &value : values) {
        auto it = std::find_if(old.begin(), old.end(), [&](const Entry &e) { return sameElement(e.value, value); });
        if (it != old.end()) {
            m_entries.append(std::move(*it));
            old.erase(it);
        } else {
            m_entries.append({value, createInstance(value)});
        }
    }

    for (Entry &e : old)
        delete e.instance.data();

    emit instancesChanged();
}

void Variants::clearInstances()
{
    for (Entry &e : m_entries)
        delete e.instance.data();
    m_entries.clear();
}

QObject *Variants::createInstance(const QVariant &value)
{
    QQmlContext *context = qmlContext(this);
    QObject *obj = m_delegate->beginCreate(context);
    if (!obj) {
        qWarning().noquote() << "Variants: failed to create delegate:" << m_delegate->errorString();
        return nullptr;
    }
    if (obj->metaObject()->indexOfProperty("modelData") >= 0)
        m_delegate->setInitialProperties(obj, {{QStringLiteral("modelData"), value}});
    obj->setParent(this);
    QQmlEngine::setObjectOwnership(obj, QQmlEngine::CppOwnership);
    m_delegate->completeCreate();
    return obj;
}

}  // namespace winq
