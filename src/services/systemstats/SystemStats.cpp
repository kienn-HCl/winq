#include "SystemStats.h"

namespace winq {

namespace {

ULONGLONG toUInt64(const FILETIME &ft)
{
    return (ULONGLONG(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

}  // namespace

SystemStats::SystemStats(QObject *parent)
    : QObject(parent)
{
    m_timer.setInterval(2000);
    connect(&m_timer, &QTimer::timeout, this, &SystemStats::sample);
    m_timer.start();
    sample();  // primes the CPU counters; the first CPU value comes with the next sample
}

void SystemStats::setInterval(int ms)
{
    ms = qMax(250, ms);
    if (ms == m_timer.interval())
        return;
    m_timer.setInterval(ms);
    emit intervalChanged();
}

void SystemStats::sample()
{
    FILETIME idle, kernel, user;
    if (GetSystemTimes(&idle, &kernel, &user)) {
        const ULONGLONG idleNow = toUInt64(idle);
        const ULONGLONG totalNow = toUInt64(kernel) + toUInt64(user);  // kernel time includes idle
        if (m_lastTotal && totalNow > m_lastTotal) {
            const qreal busy = 1.0 - qreal(idleNow - m_lastIdle) / qreal(totalNow - m_lastTotal);
            m_cpu = qBound(0.0, busy, 1.0);
        }
        m_lastIdle = idleNow;
        m_lastTotal = totalNow;
    }

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        constexpr qreal GiB = 1024.0 * 1024.0 * 1024.0;
        m_totalGiB = qreal(mem.ullTotalPhys) / GiB;
        m_usedGiB = qreal(mem.ullTotalPhys - mem.ullAvailPhys) / GiB;
        m_memory = m_totalGiB > 0 ? m_usedGiB / m_totalGiB : 0;
    }
    emit changed();
}

}  // namespace winq
