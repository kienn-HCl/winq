#include "SystemClock.h"

namespace winq {

SystemClock::SystemClock(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &SystemClock::tick);
    tick();
}

void SystemClock::setPrecision(Precision precision)
{
    if (m_precision == precision)
        return;
    m_precision = precision;
    emit precisionChanged();
    tick();
}

void SystemClock::tick()
{
    const QDateTime now = QDateTime::currentDateTime();
    QTime t = now.time();
    // Truncate to the precision so bindings only change when the visible value does.
    switch (m_precision) {
    case Hours: t = QTime(t.hour(), 0); break;
    case Minutes: t = QTime(t.hour(), t.minute()); break;
    case Seconds: t = QTime(t.hour(), t.minute(), t.second()); break;
    }
    const QDateTime truncated(now.date(), t);
    if (truncated != m_date) {
        m_date = truncated;
        emit dateChanged();
    }

    const qint64 step = m_precision == Hours ? 3600000 : m_precision == Minutes ? 60000 : 1000;
    const qint64 msIntoStep = now.toMSecsSinceEpoch() % step;
    // A few ms past the boundary so the new value is already current when we wake.
    m_timer.start(int(step - msIntoStep + 5));
}

}  // namespace winq
