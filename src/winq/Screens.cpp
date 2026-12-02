#include "Screens.h"

#include <QGuiApplication>

namespace winq {

ShellScreen::ShellScreen(QScreen *screen, QObject *parent)
    : QObject(parent)
    , m_screen(screen)
{
    connect(screen, &QScreen::geometryChanged, this, &ShellScreen::geometryChanged);
    connect(screen, &QScreen::availableGeometryChanged, this, &ShellScreen::workAreaChanged);
    connect(screen, &QScreen::physicalDotsPerInchChanged, this, &ShellScreen::devicePixelRatioChanged);
    connect(screen, &QScreen::logicalDotsPerInchChanged, this, &ShellScreen::devicePixelRatioChanged);
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &ShellScreen::primaryChanged);
}

QString ShellScreen::name() const { return m_screen ? m_screen->name() : QString(); }
QString ShellScreen::model() const { return m_screen ? m_screen->model() : QString(); }
QRect ShellScreen::geometry() const { return m_screen ? m_screen->geometry() : QRect(); }
QRect ShellScreen::workArea() const { return m_screen ? m_screen->availableGeometry() : QRect(); }
qreal ShellScreen::devicePixelRatio() const { return m_screen ? m_screen->devicePixelRatio() : 1.0; }
bool ShellScreen::isPrimary() const { return m_screen && m_screen == QGuiApplication::primaryScreen(); }

Screens::Screens(QObject *parent)
    : QObject(parent)
{
    for (QScreen *s : QGuiApplication::screens())
        addScreen(s);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen *s) {
        addScreen(s);
        emit allChanged();
    });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) {
        removeScreen(s);
        emit allChanged();
    });
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &Screens::primaryChanged);
}

ShellScreen *Screens::primary() const
{
    for (ShellScreen *s : m_screens) {
        if (s->isPrimary())
            return s;
    }
    return m_screens.value(0);
}

void Screens::addScreen(QScreen *screen)
{
    m_screens.append(new ShellScreen(screen, this));
}

void Screens::removeScreen(QScreen *screen)
{
    for (qsizetype i = 0; i < m_screens.size(); ++i) {
        if (m_screens[i]->screen() == screen) {
            // Delete later: QML may still hold the pointer until allChanged is processed.
            m_screens.takeAt(i)->deleteLater();
            return;
        }
    }
}

}  // namespace winq
