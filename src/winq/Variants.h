#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlParserStatus>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Creates one delegate instance per model element and destroys it when the element goes away.
// Elements are matched by identity (QObject pointer) or by value, so unchanged elements keep
// their instance. Each instance gets the element as `modelData` if it declares that property.
class Variants : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QVariant model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(QQmlComponent *delegate READ delegate WRITE setDelegate NOTIFY delegateChanged)
    Q_PROPERTY(QList<QObject *> instances READ instances NOTIFY instancesChanged)
    Q_CLASSINFO("DefaultProperty", "delegate")

public:
    explicit Variants(QObject *parent = nullptr);
    ~Variants() override;

    QVariant model() const { return m_model; }
    void setModel(const QVariant &model);
    QQmlComponent *delegate() const { return m_delegate; }
    void setDelegate(QQmlComponent *delegate);
    QList<QObject *> instances() const;

    void classBegin() override {}
    void componentComplete() override;

signals:
    void modelChanged();
    void delegateChanged();
    void instancesChanged();

private:
    struct Entry {
        QVariant value;
        QPointer<QObject> instance;
    };

    void sync();
    void clearInstances();
    QObject *createInstance(const QVariant &value);

    QVariant m_model;
    QPointer<QQmlComponent> m_delegate;
    QList<Entry> m_entries;
    bool m_complete = false;
};

}  // namespace winq
