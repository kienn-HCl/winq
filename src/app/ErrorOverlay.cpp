#include "ErrorOverlay.h"

#include <QCoreApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QVariant>

namespace winq {

namespace {

constexpr char kQml[] = R"QML(
import QtQuick
import QtQuick.Window

Window {
    id: win
    property string message
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    width: 640
    height: Math.min(box.implicitHeight, 420)
    x: Screen.virtualX + Screen.width - width - 16
    y: Screen.virtualY + 16

    Rectangle {
        id: box
        anchors.fill: parent
        implicitHeight: column.implicitHeight + 24
        radius: 8
        color: "#f02b1d22"
        border.color: "#f38ba8"
        clip: true

        Column {
            id: column
            x: 12; y: 12
            width: parent.width - 24
            spacing: 6
            Text {
                text: "winq: shell failed to load (click to dismiss)"
                color: "#f38ba8"
                font.bold: true
                font.pixelSize: 13
            }
            Text {
                width: parent.width
                text: win.message
                color: "#f5e0dc"
                font.family: "Consolas"
                font.pixelSize: 12
                wrapMode: Text.WrapAnywhere
            }
        }
        MouseArea { anchors.fill: parent; onClicked: win.visible = false }
    }
}
)QML";

}  // namespace

ErrorOverlay::ErrorOverlay() = default;

ErrorOverlay::~ErrorOverlay()
{
    delete m_window;
}

void ErrorOverlay::show(const QString &message)
{
    if (!m_window) {
        m_engine = std::make_unique<QQmlEngine>();
        QQmlComponent component(m_engine.get());
        // A file URL (need not exist) so that imports resolve synchronously like any local QML.
        component.setData(kQml, QUrl::fromLocalFile(QCoreApplication::applicationDirPath() + QStringLiteral("/ErrorOverlay.qml")));
        while (component.isLoading())
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        m_window = component.create();
        if (!m_window) {
            qWarning().noquote() << "winq: error overlay failed:" << component.errorString();
            return;
        }
    }
    m_window->setProperty("message", message);
    m_window->setProperty("visible", true);
}

void ErrorOverlay::hide()
{
    if (m_window)
        m_window->setProperty("visible", false);
}

}  // namespace winq
