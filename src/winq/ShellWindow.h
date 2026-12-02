#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQmlListProperty>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

#include "Screens.h"

#include <functional>
#include <memory>

#include <windows.h>

namespace winq {



// QQuickWindow that hands Win32 messages to its owner before Qt processes them.
class NativeQuickWindow : public QQuickWindow
{
    Q_OBJECT

public:
    std::function<bool(MSG *, qintptr *)> nativeHandler;
    // Whether the window had a translucent color when its native surface was created. Qt picks
    // an opaque or a translucent swap chain then, and keeps it.
    bool createdTranslucent = false;

protected:
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
};

// Common base of winq's window types. Wraps a QQuickWindow rather than being one, so winq
// controls visibility, flags and placement (and can reuse windows across reloads later).
class ShellWindow : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ShellWindow is abstract")
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(bool visible READ isVisible WRITE setVisible NOTIFY visibleChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(qreal implicitWidth READ implicitWidth WRITE setImplicitWidth NOTIFY implicitWidthChanged)
    Q_PROPERTY(qreal implicitHeight READ implicitHeight WRITE setImplicitHeight NOTIFY implicitHeightChanged)
    Q_PROPERTY(int width READ width NOTIFY widthChanged)
    Q_PROPERTY(int height READ height NOTIFY heightChanged)
    Q_PROPERTY(winq::ShellScreen *screen READ screen WRITE setScreen NOTIFY screenChanged)
    Q_PROPERTY(Backdrop backdrop READ backdrop WRITE setBackdrop NOTIFY backdropChanged)
    Q_PROPERTY(QQuickItem *contentItem READ contentItem CONSTANT)
    Q_PROPERTY(QQmlListProperty<QObject> data READ data)
    Q_CLASSINFO("DefaultProperty", "data")

public:
    enum Backdrop { None, Mica, Acrylic };
    Q_ENUM(Backdrop)

    explicit ShellWindow(QObject *parent = nullptr);
    ~ShellWindow() override;

    bool isVisible() const { return m_visible; }
    void setVisible(bool visible);
    QColor color() const;
    void setColor(const QColor &color);
    qreal implicitWidth() const { return m_implicitWidth; }
    void setImplicitWidth(qreal w);
    qreal implicitHeight() const { return m_implicitHeight; }
    void setImplicitHeight(qreal h);
    int width() const;
    int height() const;
    ShellScreen *screen() const { return m_screen; }
    void setScreen(ShellScreen *screen);
    Backdrop backdrop() const { return m_backdrop; }
    void setBackdrop(Backdrop backdrop);
    QQuickItem *contentItem() const;
    QQmlListProperty<QObject> data();

    QQuickWindow *window() const { return m_window.get(); }

    // Set by the runtime before creating a generation, so windows know which one they belong to.
    static void setCreatingGeneration(int generation) { s_creatingGeneration = generation; }

    void classBegin() override {}
    void componentComplete() override;

signals:
    void visibleChanged();
    void colorChanged();
    void implicitWidthChanged();
    void implicitHeightChanged();
    void widthChanged();
    void heightChanged();
    void screenChanged();
    void backdropChanged();

protected:
    bool isComplete() const { return m_complete; }
    HWND hwnd() const;
    virtual QScreen *targetScreen() const;

    // Set Qt window flags before the native window is created.
    virtual Qt::WindowFlags windowFlags() const;
    // Win32 messages for this window. Return true to stop Qt from handling the message.
    virtual bool handleNativeMessage(MSG *msg, qintptr *result);
    // Place the window. Called when something affecting geometry changes.
    virtual void relayout() {}
    // Whether the window should currently be shown (the user asked for it and nothing hides it).
    virtual bool shouldShow() const { return m_visible; }

    // Window reuse across reloads (FR-2.4): a new window takes over the native window of a
    // matching window from an older generation, so bars don't flicker and AppBars stay put.
    virtual bool acceptsDonor(const ShellWindow *donor) const { Q_UNUSED(donor); return true; }
    // Move native state that belongs to the HWND (e.g. the AppBar registration).
    virtual void takeOverFrom(ShellWindow *donor) { Q_UNUSED(donor); }
    // (Re)connect to the current native window. Overrides must call the base.
    virtual void connectWindow();
    void trackWindowConnection(const QMetaObject::Connection &c) { m_windowConnections << c; }
    bool isDonated() const { return m_donated; }
    ShellWindow *donor() const { return m_donor; }
    // If this generation is discarded while the donor still exists, hand the window back.
    void returnToDonor();

    void scheduleRelayout();
    void updateVisibility();
    void applyBackdrop();

private:
    static void dataAppend(QQmlListProperty<QObject> *list, QObject *obj);
    static qsizetype dataCount(QQmlListProperty<QObject> *list);
    static QObject *dataAt(QQmlListProperty<QObject> *list, qsizetype index);
    static void dataClear(QQmlListProperty<QObject> *list);
    void watchScreen(QScreen *screen);
    ShellWindow *findDonor() const;
    void swapWindowWith(ShellWindow *other);

    static inline int s_creatingGeneration = 0;

    std::unique_ptr<NativeQuickWindow> m_window;
    QList<QMetaObject::Connection> m_windowConnections;
    QPointer<ShellWindow> m_donor;
    QColor m_color = Qt::transparent;
    int m_generation = 0;
    bool m_donated = false;
    QList<QObject *> m_data;
    QPointer<ShellScreen> m_screen;
    QPointer<QScreen> m_watchedScreen;
    QList<QMetaObject::Connection> m_screenConnections;
    qreal m_implicitWidth = 0;
    qreal m_implicitHeight = 0;
    Backdrop m_backdrop = None;
    bool m_visible = true;
    bool m_complete = false;
    bool m_relayoutPending = false;
};

}  // namespace winq
