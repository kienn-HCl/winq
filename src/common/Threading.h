#pragma once

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>

#include <utility>

namespace winq {

// Run `fn(object)` on the GUI thread if `object` still exists by then.
// Safe to call from OS callback threads (COM/WinRT notifications, pipe readers): the queued
// call is anchored to qApp, and the QPointer is checked on the GUI thread.
template<typename T, typename Fn>
void postToGui(QPointer<T> object, Fn &&fn)
{
    QMetaObject::invokeMethod(
        qApp,
        [object = std::move(object), fn = std::forward<Fn>(fn)]() mutable {
            if (T *p = object.data())
                fn(p);
        },
        Qt::QueuedConnection);
}

}  // namespace winq
