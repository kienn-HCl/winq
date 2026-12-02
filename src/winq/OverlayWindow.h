#pragma once

#include "ShellWindow.h"

namespace winq {

// Window brought to the front on demand (launchers, OSDs, menus). Created hidden at load time so
// that showing it is instant (NFR-3). activate() takes the keyboard focus even when called from
// IPC, working around the foreground lock (FR-3.3).
class OverlayWindow : public ShellWindow
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool fill READ fill WRITE setFill NOTIFY fillChanged)
    Q_PROPERTY(bool screenFromCursor READ screenFromCursor WRITE setScreenFromCursor NOTIFY screenFromCursorChanged)
    Q_PROPERTY(bool imeEnabled READ imeEnabled WRITE setImeEnabled NOTIFY imeEnabledChanged)
    Q_PROPERTY(bool clickThrough READ clickThrough WRITE setClickThrough NOTIFY clickThroughChanged)
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)

public:
    explicit OverlayWindow(QObject *parent = nullptr);

    // true (default): cover the whole screen. false: implicitWidth x implicitHeight, centered.
    bool fill() const { return m_fill; }
    void setFill(bool fill);
    // Show on the monitor under the mouse cursor instead of `screen` when activated.
    bool screenFromCursor() const { return m_screenFromCursor; }
    void setScreenFromCursor(bool on);
    bool imeEnabled() const { return m_imeEnabled; }
    void setImeEnabled(bool enabled);
    bool clickThrough() const { return m_clickThrough; }
    void setClickThrough(bool on);
    bool isActive() const;

    Q_INVOKABLE void activate();
    Q_INVOKABLE void hide();
    Q_INVOKABLE void toggle();

signals:
    void fillChanged();
    void screenFromCursorChanged();
    void imeEnabledChanged();
    void clickThroughChanged();
    void activeChanged();
    // Lost the keyboard focus while visible (e.g. the user clicked elsewhere).
    void deactivated();

protected:
    Qt::WindowFlags windowFlags() const override;
    void relayout() override;
    QScreen *targetScreen() const override;
    void connectWindow() override;

private:
    void applyIme();

    QPointer<QScreen> m_cursorScreen;
    bool m_fill = true;
    bool m_screenFromCursor = false;
    bool m_imeEnabled = true;
    bool m_clickThrough = false;
};

}  // namespace winq
