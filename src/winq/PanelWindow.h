#pragma once

#include "AppBar.h"
#include "ShellWindow.h"

#include <QStringList>
#include <QTimer>

namespace winq {

class PanelAnchors : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool top MEMBER m_top NOTIFY changed)
    Q_PROPERTY(bool bottom MEMBER m_bottom NOTIFY changed)
    Q_PROPERTY(bool left MEMBER m_left NOTIFY changed)
    Q_PROPERTY(bool right MEMBER m_right NOTIFY changed)

public:
    using QObject::QObject;
    bool top() const { return m_top; }
    bool bottom() const { return m_bottom; }
    bool left() const { return m_left; }
    bool right() const { return m_right; }

signals:
    void changed();

private:
    bool m_top = false;
    bool m_bottom = false;
    bool m_left = false;
    bool m_right = false;
};

class PanelMargins : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int top MEMBER m_top NOTIFY changed)
    Q_PROPERTY(int bottom MEMBER m_bottom NOTIFY changed)
    Q_PROPERTY(int left MEMBER m_left NOTIFY changed)
    Q_PROPERTY(int right MEMBER m_right NOTIFY changed)

public:
    using QObject::QObject;
    int top() const { return m_top; }
    int bottom() const { return m_bottom; }
    int left() const { return m_left; }
    int right() const { return m_right; }

signals:
    void changed();

private:
    int m_top = 0;
    int m_bottom = 0;
    int m_left = 0;
    int m_right = 0;
};

// Window attached to monitor edges. With a positive exclusiveZone it registers as an AppBar
// and reserves that much space (plus its margin) along the edge it is anchored to.
class PanelWindow : public ShellWindow
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(winq::PanelAnchors *anchors READ anchors CONSTANT)
    Q_PROPERTY(winq::PanelMargins *margins READ margins CONSTANT)
    Q_PROPERTY(int exclusiveZone READ exclusiveZone WRITE setExclusiveZone NOTIFY exclusiveZoneChanged)
    Q_PROPERTY(Layer layer READ layer WRITE setLayer NOTIFY layerChanged)
    Q_PROPERTY(bool hideOnFullscreen READ hideOnFullscreen WRITE setHideOnFullscreen NOTIFY hideOnFullscreenChanged)
    // Programs whose full-screen windows are overlays, not apps (screen capture tools by default).
    Q_PROPERTY(QStringList fullscreenIgnore READ fullscreenIgnore WRITE setFullscreenIgnore NOTIFY fullscreenIgnoreChanged)

public:
    enum Layer { Bottom, Normal, Top };
    Q_ENUM(Layer)

    explicit PanelWindow(QObject *parent = nullptr);
    ~PanelWindow() override;

    PanelAnchors *anchors() const { return m_anchors; }
    PanelMargins *margins() const { return m_margins; }
    int exclusiveZone() const { return m_exclusiveZone; }
    void setExclusiveZone(int zone);
    Layer layer() const { return m_layer; }
    void setLayer(Layer layer);
    bool hideOnFullscreen() const { return m_hideOnFullscreen; }
    void setHideOnFullscreen(bool hide);
    QStringList fullscreenIgnore() const { return m_fullscreenIgnore; }
    void setFullscreenIgnore(const QStringList &list);

signals:
    void exclusiveZoneChanged();
    void layerChanged();
    void hideOnFullscreenChanged();
    void fullscreenIgnoreChanged();

protected:
    Qt::WindowFlags windowFlags() const override;
    bool handleNativeMessage(MSG *msg, qintptr *result) override;
    void relayout() override;
    bool shouldShow() const override;
    bool acceptsDonor(const ShellWindow *donor) const override;
    void takeOverFrom(ShellWindow *donor) override;

private:
    // Edge the AppBar attaches to, or -1 when the anchors don't name a single edge.
    int exclusiveEdge() const;
    bool foregroundIsFullscreen() const;

    PanelAnchors *m_anchors;
    PanelMargins *m_margins;
    AppBar m_appBar;
    int m_exclusiveZone = 0;
    Layer m_layer = Top;
    bool m_hideOnFullscreen = true;
    bool m_fullscreenActive = false;
    QTimer m_fullscreenCheck;
    QStringList m_fullscreenIgnore{QStringLiteral("SnippingTool.exe"), QStringLiteral("ScreenClippingHost.exe")};
};

}  // namespace winq
