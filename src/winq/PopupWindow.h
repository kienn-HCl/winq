#pragma once

#include "ShellWindow.h"

namespace winq {

// Where a PopupWindow attaches: a point on `item` (chosen by `edges`) from which the popup
// grows in the `gravity` direction. Edges left unset mean "center" on that axis.
class PopupAnchor : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QQuickItem *item READ item WRITE setItem NOTIFY changed)
    Q_PROPERTY(int edges READ edges WRITE setEdges NOTIFY changed)
    Q_PROPERTY(int gravity READ gravity WRITE setGravity NOTIFY changed)
    Q_PROPERTY(int margin READ margin WRITE setMargin NOTIFY changed)
    // Keep the popup inside this item's area (in addition to the screen), e.g. along the straight
    // part of a bar's edge for panels that join the bar.
    Q_PROPERTY(QQuickItem *bounds READ bounds WRITE setBounds NOTIFY changed)

public:
    using QObject::QObject;
    QQuickItem *item() const { return m_item; }
    void setItem(QQuickItem *item) { if (m_item != item) { m_item = item; emit changed(); } }
    int edges() const { return m_edges; }
    void setEdges(int edges) { if (m_edges != edges) { m_edges = edges; emit changed(); } }
    int gravity() const { return m_gravity; }
    void setGravity(int gravity) { if (m_gravity != gravity) { m_gravity = gravity; emit changed(); } }
    int margin() const { return m_margin; }
    void setMargin(int margin) { if (m_margin != margin) { m_margin = margin; emit changed(); } }
    QQuickItem *bounds() const { return m_bounds; }
    void setBounds(QQuickItem *bounds) { if (m_bounds != bounds) { m_bounds = bounds; emit changed(); } }

signals:
    void changed();

private:
    QPointer<QQuickItem> m_item;
    int m_edges = 2;    // Edges.Bottom
    int m_gravity = 2;  // Edges.Bottom
    int m_margin = 4;
    QPointer<QQuickItem> m_bounds;
};

// Popup attached to an item of another window, e.g. a menu under a bar button (FR-3.2).
// Flips to the other side when it would leave the screen, then clamps to it.
//   PopupWindow {
//       anchor.item: button
//       anchor.edges: Edges.Bottom | Edges.Left
//       anchor.gravity: Edges.Bottom | Edges.Right
//       implicitWidth: 240; implicitHeight: 160
//       grabFocus: true
//       onDismissed: visible = false
//   }
class PopupWindow : public ShellWindow
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(winq::PopupAnchor *anchor READ anchor CONSTANT)
    Q_PROPERTY(bool grabFocus READ grabFocus WRITE setGrabFocus NOTIFY grabFocusChanged)

public:
    explicit PopupWindow(QObject *parent = nullptr);

    PopupAnchor *anchor() const { return m_anchor; }
    bool grabFocus() const { return m_grabFocus; }
    void setGrabFocus(bool grab);

signals:
    void grabFocusChanged();
    // grabFocus: the popup lost the keyboard focus (clicked elsewhere). Hide it if you like.
    void dismissed();

protected:
    Qt::WindowFlags windowFlags() const override;
    void relayout() override;
    QScreen *targetScreen() const override;
    void connectWindow() override;

private:
    void onVisibleChanged();

    PopupAnchor *m_anchor;
    bool m_grabFocus = false;
};

// Edge flags for PopupAnchor.edges / gravity.
class Edges : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    enum Edge { None = 0, Top = 1, Bottom = 2, Left = 4, Right = 8 };
    Q_ENUM(Edge)
    using QObject::QObject;
};

}  // namespace winq
