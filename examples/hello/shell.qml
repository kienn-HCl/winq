// Phase 0 smoke test: an ordinary window. Shell-specific window types arrive in Phase 1.
import QtQuick
import QtQuick.Window

Window {
    width: 360
    height: 120
    visible: true
    title: "winq hello"
    color: "#1e1e2e"

    Text {
        anchors.centerIn: parent
        color: "#cdd6f4"
        font.pixelSize: 28
        text: Qt.formatTime(clock.now, "hh:mm:ss")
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
