#pragma once

#include <QString>

#include <memory>

class QObject;
class QQmlEngine;

namespace winq {

// Small always-on-top box in the top-right corner of the primary screen showing why the shell
// failed to load (FR-2.2). Runs in its own engine so it works even when no generation exists.
class ErrorOverlay
{
public:
    ErrorOverlay();
    ~ErrorOverlay();

    void show(const QString &message);
    void hide();

private:
    std::unique_ptr<QQmlEngine> m_engine;
    QObject *m_window = nullptr;
};

}  // namespace winq
