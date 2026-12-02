#include "ShellRoot.h"

namespace winq {

ShellRoot::ShellRoot(QObject *parent)
    : QObject(parent)
{
}

QQmlListProperty<QObject> ShellRoot::data()
{
    return QQmlListProperty<QObject>(this, &m_data);
}

}  // namespace winq
