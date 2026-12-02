#pragma once

#include <QObject>
#include <QQmlListProperty>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Root container of a shell. Holds arbitrary objects (windows, Variants, Taskbar, ...).
class ShellRoot : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQmlListProperty<QObject> data READ data)
    Q_CLASSINFO("DefaultProperty", "data")

public:
    explicit ShellRoot(QObject *parent = nullptr);

    QQmlListProperty<QObject> data();

private:
    QList<QObject *> m_data;
};

}  // namespace winq
