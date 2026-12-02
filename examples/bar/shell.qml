// Minimal bar: one panel per monitor along the top edge, reserving its height as an AppBar.
import QtQuick
import Winq

ShellRoot {
    Taskbar { autoHide: true }

    Variants {
        model: Screens.all

        PanelWindow {
            required property ShellScreen modelData
            screen: modelData
            anchors { top: true; left: true; right: true }
            implicitHeight: 32
            exclusiveZone: implicitHeight
            color: "#e61e1e2e"

            Text {
                anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                color: "#a6adc8"
                font.pixelSize: 13
                text: modelData.name + (modelData.primary ? "  (primary)" : "")
            }

            Text {
                anchors.centerIn: parent
                color: "#cdd6f4"
                font.pixelSize: 14
                font.bold: true
                text: Qt.formatDateTime(clock.now, "MM/dd (ddd)  hh:mm")
            }
        }
    }

    QtObject {
        id: clock
        property date now: new Date()
    }

    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: clock.now = new Date()
    }
}
