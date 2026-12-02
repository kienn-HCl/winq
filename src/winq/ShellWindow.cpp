#include "ShellWindow.h"

#include "Screens.h"

#include <QGuiApplication>
#include <QSurfaceFormat>
#include <QTimer>

#include <dwmapi.h>

namespace winq {

bool NativeQuickWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
    if (nativeHandler && eventType == "windows_generic_MSG" && nativeHandler(static_cast<MSG *>(message), result))
        return true;
    return QQuickWindow::nativeEvent(eventType, message, result);
}

ShellWindow::ShellWindow(QObject *parent)
    : QObject(parent)
    , m_window(std::make_unique<NativeQuickWindow>())
{
    // Alpha buffer so `color: "transparent"` and backdrops show through.
    QSurfaceFormat format = m_window->format();
    format.setAlphaBufferSize(8);
    m_window->setFormat(format);
    m_window->setColor(Qt::transparent);
    m_window->nativeHandler = [this](MSG *msg, qintptr *result) { return handleNativeMessage(msg, result); };

    connect(m_window.get(), &QWindow::widthChanged, this, &ShellWindow::widthChanged);
    connect(m_window.get(), &QWindow::heightChanged, this, &ShellWindow::heightChanged);
}

ShellWindow::~ShellWindow() = default;

void ShellWindow::setVisible(bool visible)
{
    if (m_visible == visible)
        return;
    m_visible = visible;
    emit visibleChanged();
    updateVisibility();
}

QColor ShellWindow::color() const { return m_window->color(); }

void ShellWindow::setColor(const QColor &color)
{
    if (m_window->color() == color)
        return;
    m_window->setColor(color);
    emit colorChanged();
}

void ShellWindow::setImplicitWidth(qreal w)
{
    if (qFuzzyCompare(m_implicitWidth, w))
        return;
    m_implicitWidth = w;
    emit implicitWidthChanged();
    scheduleRelayout();
}

void ShellWindow::setImplicitHeight(qreal h)
{
    if (qFuzzyCompare(m_implicitHeight, h))
        return;
    m_implicitHeight = h;
    emit implicitHeightChanged();
    scheduleRelayout();
}

int ShellWindow::width() const { return m_window->width(); }
int ShellWindow::height() const { return m_window->height(); }

void ShellWindow::setScreen(ShellScreen *screen)
{
    if (m_screen == screen)
        return;
    m_screen = screen;
    emit screenChanged();
    scheduleRelayout();
}

void ShellWindow::setBackdrop(Backdrop backdrop)
{
    if (m_backdrop == backdrop)
        return;
    m_backdrop = backdrop;
    emit backdropChanged();
    if (m_complete)
        applyBackdrop();
}

QQuickItem *ShellWindow::contentItem() const { return m_window->contentItem(); }

QQmlListProperty<QObject> ShellWindow::data()
{
    return QQmlListProperty<QObject>(this, nullptr, &ShellWindow::dataAppend, &ShellWindow::dataCount,
                                     &ShellWindow::dataAt, &ShellWindow::dataClear);
}

void ShellWindow::dataAppend(QQmlListProperty<QObject> *list, QObject *obj)
{
    auto *self = static_cast<ShellWindow *>(list->object);
    if (auto *item = qobject_cast<QQuickItem *>(obj))
        item->setParentItem(self->m_window->contentItem());
    else
        obj->setParent(self);
    self->m_data.append(obj);
}

qsizetype ShellWindow::dataCount(QQmlListProperty<QObject> *list)
{
    return static_cast<ShellWindow *>(list->object)->m_data.size();
}

QObject *ShellWindow::dataAt(QQmlListProperty<QObject> *list, qsizetype index)
{
    return static_cast<ShellWindow *>(list->object)->m_data.value(index);
}

void ShellWindow::dataClear(QQmlListProperty<QObject> *list)
{
    static_cast<ShellWindow *>(list->object)->m_data.clear();
}

void ShellWindow::componentComplete()
{
    m_complete = true;
    m_window->setFlags(windowFlags());
    m_window->create();
    applyBackdrop();
    relayout();
    updateVisibility();
}

HWND ShellWindow::hwnd() const
{
    return m_window->handle() ? reinterpret_cast<HWND>(m_window->winId()) : nullptr;
}

QScreen *ShellWindow::targetScreen() const
{
    if (m_screen && m_screen->screen())
        return m_screen->screen();
    return QGuiApplication::primaryScreen();
}

Qt::WindowFlags ShellWindow::windowFlags() const
{
    // Tool: hidden from the taskbar and Alt+Tab.
    return Qt::Tool | Qt::FramelessWindowHint;
}

bool ShellWindow::handleNativeMessage(MSG *msg, qintptr *result)
{
    Q_UNUSED(result);
    if (msg->message == WM_DPICHANGED || msg->message == WM_DISPLAYCHANGE)
        scheduleRelayout();
    return false;
}

void ShellWindow::scheduleRelayout()
{
    if (!m_complete || m_relayoutPending)
        return;
    m_relayoutPending = true;
    // Coalesce bursts of property changes into a single placement.
    QTimer::singleShot(0, this, [this] {
        m_relayoutPending = false;
        watchScreen(targetScreen());
        relayout();
    });
}

void ShellWindow::watchScreen(QScreen *screen)
{
    if (m_watchedScreen == screen)
        return;
    for (const auto &c : std::as_const(m_screenConnections))
        disconnect(c);
    m_screenConnections.clear();
    m_watchedScreen = screen;
    if (!screen)
        return;
    m_screenConnections << connect(screen, &QScreen::geometryChanged, this, &ShellWindow::scheduleRelayout)
                        << connect(screen, &QScreen::logicalDotsPerInchChanged, this, &ShellWindow::scheduleRelayout)
                        << connect(screen, &QScreen::physicalDotsPerInchChanged, this, &ShellWindow::scheduleRelayout);
}

void ShellWindow::updateVisibility()
{
    if (!m_complete)
        return;
    const bool show = shouldShow();
    if (show == m_window->isVisible())
        return;
    if (show) {
        watchScreen(targetScreen());
        relayout();
        m_window->show();
    } else {
        m_window->hide();
    }
}

void ShellWindow::applyBackdrop()
{
    HWND h = hwnd();
    if (!h)
        return;
    // DWMWA_SYSTEMBACKDROP_TYPE values: 1 = none, 2 = Mica, 3 = Acrylic (Windows 11 22H2+).
    int type = 1;
    switch (m_backdrop) {
    case None: type = 1; break;
    case Mica: type = 2; break;
    case Acrylic: type = 3; break;
    }
    if (m_backdrop != None) {
        // The backdrop is drawn in the frame area; extend it over the whole client area.
        const MARGINS margins{-1, -1, -1, -1};
        DwmExtendFrameIntoClientArea(h, &margins);
    }
    DwmSetWindowAttribute(h, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type));
}

}  // namespace winq
