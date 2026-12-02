#include "PopupWindow.h"

#include <QGuiApplication>

namespace winq {

namespace {

enum : int { kTop = 1, kBottom = 2, kLeft = 4, kRight = 8 };

// Position on one axis. `lo`/`hi`: the item's extent; `edgeLo`/`edgeHi`: which end the anchor
// point is on; `growLo`/`growHi`: which way the popup extends from it.
int place(int lo, int hi, bool edgeLo, bool edgeHi, bool growLo, bool growHi, int size, int margin)
{
    const int anchor = edgeLo ? lo - (growLo ? margin : 0) : edgeHi ? hi + (growHi ? margin : 0) : (lo + hi) / 2;
    if (growLo)
        return anchor - size;
    if (growHi)
        return anchor;
    return anchor - size / 2;
}

}  // namespace

PopupWindow::PopupWindow(QObject *parent)
    : ShellWindow(parent)
    , m_anchor(new PopupAnchor(this))
{
    setVisible(false);
    connect(m_anchor, &PopupAnchor::changed, this, &PopupWindow::scheduleRelayout);
    connect(this, &ShellWindow::visibleChanged, this, &PopupWindow::onVisibleChanged);
}

void PopupWindow::setGrabFocus(bool grab)
{
    if (m_grabFocus == grab)
        return;
    m_grabFocus = grab;
    emit grabFocusChanged();
    if (isComplete() && !isDonated())
        window()->setFlags(windowFlags());
}

Qt::WindowFlags PopupWindow::windowFlags() const
{
    Qt::WindowFlags flags = ShellWindow::windowFlags() | Qt::WindowStaysOnTopHint;
    if (!m_grabFocus)
        flags |= Qt::WindowDoesNotAcceptFocus;
    return flags;
}

QScreen *PopupWindow::targetScreen() const
{
    if (QQuickItem *item = m_anchor->item()) {
        if (QQuickWindow *w = item->window())
            return w->screen();
    }
    return ShellWindow::targetScreen();
}

void PopupWindow::connectWindow()
{
    ShellWindow::connectWindow();
    trackWindowConnection(connect(window(), &QWindow::activeChanged, this, [this] {
        if (m_grabFocus && !window()->isActive() && window()->isVisible())
            emit dismissed();
    }));
}

void PopupWindow::onVisibleChanged()
{
    if (!isVisible() || !m_grabFocus || !isComplete())
        return;
    // Popups opened from a bar click already have the foreground right (the click was the
    // last input); requestActivate is enough.
    window()->requestActivate();
}

void PopupWindow::relayout()
{
    if (!isComplete() || isDonated())
        return;
    QScreen *screen = targetScreen();
    if (!screen)
        return;
    QQuickWindow *win = window();
    if (win->screen() != screen)
        win->setScreen(screen);

    const int w = qMax(1, qRound(implicitWidth()));
    const int h = qMax(1, qRound(implicitHeight()));

    // The anchor item's rectangle in global (logical) coordinates; without one, the screen center.
    QRect target(screen->geometry().center(), QSize(0, 0));
    if (QQuickItem *item = m_anchor->item(); item && item->window()) {
        const QPointF topLeft = item->mapToGlobal(QPointF(0, 0));
        target = QRect(topLeft.toPoint(), QSize(qRound(item->width()), qRound(item->height())));
    }

    int edges = m_anchor->edges();
    int gravity = m_anchor->gravity();
    const int margin = m_anchor->margin();
    QRect bounds = screen->availableGeometry();
    if (QQuickItem *b = m_anchor->bounds(); b && b->window()) {
        const QPointF topLeft = b->mapToGlobal(QPointF(0, 0));
        bounds &= QRect(topLeft.toPoint(), QSize(qRound(b->width()), qRound(b->height())));
    }

    auto compute = [&](int e, int g) {
        return QRect(place(target.left(), target.right() + 1, e & kLeft, e & kRight, g & kLeft, g & kRight, w, margin),
                     place(target.top(), target.bottom() + 1, e & kTop, e & kBottom, g & kTop, g & kBottom, h, margin),
                     w, h);
    };

    QRect rect = compute(edges, gravity);
    // Flip an axis whose growth leaves the screen (e.g. a menu under a bar at the bottom edge).
    auto flipped = [](int flags, int a, int b) {
        const int both = a | b;
        const int sel = flags & both;
        return sel == a ? (flags & ~both) | b : sel == b ? (flags & ~both) | a : flags;
    };
    if ((rect.bottom() > bounds.bottom() && (gravity & kBottom)) || (rect.top() < bounds.top() && (gravity & kTop))) {
        edges = flipped(edges, kTop, kBottom);
        gravity = flipped(gravity, kTop, kBottom);
    }
    if ((rect.right() > bounds.right() && (gravity & kRight)) || (rect.left() < bounds.left() && (gravity & kLeft))) {
        edges = flipped(edges, kLeft, kRight);
        gravity = flipped(gravity, kLeft, kRight);
    }
    rect = compute(edges, gravity);

    // Still outside (popup larger than the space on both sides): clamp.
    rect.moveLeft(qBound(bounds.left(), rect.left(), qMax(bounds.left(), bounds.right() + 1 - w)));
    rect.moveTop(qBound(bounds.top(), rect.top(), qMax(bounds.top(), bounds.bottom() + 1 - h)));

    if (win->geometry() != rect)
        win->setGeometry(rect);
}

}  // namespace winq
