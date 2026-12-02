#pragma once

#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Current time, updated exactly on hour/minute/second boundaries and no more often (FR-7.2).
class SystemClock : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QDateTime date READ date NOTIFY dateChanged)
    Q_PROPERTY(int hours READ hours NOTIFY dateChanged)
    Q_PROPERTY(int minutes READ minutes NOTIFY dateChanged)
    Q_PROPERTY(int seconds READ seconds NOTIFY dateChanged)
    Q_PROPERTY(Precision precision READ precision WRITE setPrecision NOTIFY precisionChanged)

public:
    enum Precision { Hours, Minutes, Seconds };
    Q_ENUM(Precision)

    explicit SystemClock(QObject *parent = nullptr);

    QDateTime date() const { return m_date; }
    int hours() const { return m_date.time().hour(); }
    int minutes() const { return m_date.time().minute(); }
    int seconds() const { return m_date.time().second(); }
    Precision precision() const { return m_precision; }
    void setPrecision(Precision precision);

signals:
    void dateChanged();
    void precisionChanged();

private:
    void tick();

    QTimer m_timer;
    QDateTime m_date;
    Precision m_precision = Seconds;
};

}  // namespace winq
