#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <windows.h>

namespace winq {

// CPU and memory usage (FR-8 `SystemStats`). Windows has no change notification for these, so
// they are sampled every `interval` ms while the service exists (only shells that use it pay).
class SystemStats : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(qreal cpu READ cpu NOTIFY changed)
    Q_PROPERTY(qreal memory READ memory NOTIFY changed)
    Q_PROPERTY(qreal memoryUsedGiB READ memoryUsedGiB NOTIFY changed)
    Q_PROPERTY(qreal memoryTotalGiB READ memoryTotalGiB NOTIFY changed)
    Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY intervalChanged)

public:
    explicit SystemStats(QObject *parent = nullptr);

    qreal cpu() const { return m_cpu; }        // 0.0 .. 1.0, all cores
    qreal memory() const { return m_memory; }  // 0.0 .. 1.0 of physical memory in use
    qreal memoryUsedGiB() const { return m_usedGiB; }
    qreal memoryTotalGiB() const { return m_totalGiB; }
    int interval() const { return m_timer.interval(); }
    void setInterval(int ms);

signals:
    void changed();
    void intervalChanged();

private:
    void sample();

    QTimer m_timer;
    ULONGLONG m_lastIdle = 0;
    ULONGLONG m_lastTotal = 0;
    qreal m_cpu = 0;
    qreal m_memory = 0;
    qreal m_usedGiB = 0;
    qreal m_totalGiB = 0;
};

}  // namespace winq
