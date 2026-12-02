// Example bar built on winq services. Set `vertical: true` for a bar along the left edge.
import QtQuick
import Winq
import Winq.Services.ActiveWindow
import Winq.Services.Audio
import Winq.Services.EmakiWM
import Winq.Services.Media
import Winq.Services.Network
import Winq.Services.Power
import Winq.Services.SystemTheme

ShellRoot {
    id: root

    property bool vertical: false
    readonly property int thickness: vertical ? 48 : 32
    readonly property color bg: "#e61e1e2e"
    readonly property color fg: "#cdd6f4"
    readonly property color dim: "#7f849c"

    Taskbar { autoHide: true }
    SystemClock { id: clock; precision: SystemClock.Minutes }

    // emakiWM only switches workspaces relatively; step to the clicked one.
    function goToWorkspace(monitor, index) {
        const steps = index - monitor.activeWorkspace;
        for (let i = 0; i < Math.abs(steps); ++i)
            EmakiWM.send(steps > 0 ? "workspace down" : "workspace up");
    }

    Variants {
        model: Screens.all

        PanelWindow {
            id: panel
            required property ShellScreen modelData


            screen: modelData
            anchors { top: true; left: true; right: !root.vertical; bottom: root.vertical }
            implicitWidth: root.thickness
            implicitHeight: root.thickness
            exclusiveZone: root.thickness
            color: root.bg

            EmakiWMMonitor { id: wm; screen: panel.modelData }

            // Start: workspaces and the focused window's title.
            Grid {
                flow: root.vertical ? Grid.TopToBottom : Grid.LeftToRight
                columns: root.vertical ? 1 : 0
                rows: root.vertical ? 0 : 1
                spacing: 8
                x: root.vertical ? (parent.width - width) / 2 : 10
                y: root.vertical ? 10 : (parent.height - height) / 2
                horizontalItemAlignment: Grid.AlignHCenter
                verticalItemAlignment: Grid.AlignVCenter

                Repeater {
                    model: wm.workspaces
                    Rectangle {
                        required property var modelData
                        width: 20; height: 20; radius: 10
                        color: modelData.active ? SystemTheme.accent : "transparent"
                        border.color: modelData.empty ? root.dim : root.fg
                        border.width: modelData.active ? 0 : 1
                        Text {
                            anchors.centerIn: parent
                            text: modelData.index + 1
                            color: modelData.active ? "white" : root.fg
                            font.pixelSize: 11
                            font.bold: modelData.active
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.goToWorkspace(wm, modelData.index)
                        }
                    }
                }

                // Horizontal: elided text. Vertical: the same text turned 90 degrees.
                Item {
                    width: root.vertical ? 20 : Math.min(titleText.implicitWidth, 420)
                    height: root.vertical ? Math.min(titleText.implicitWidth, 320) : 20
                    Text {
                        id: titleText
                        anchors.centerIn: parent
                        width: root.vertical ? parent.height : parent.width
                        rotation: root.vertical ? 90 : 0
                        text: ActiveWindow.title
                        elide: Text.ElideRight
                        color: root.fg
                        font.pixelSize: 12
                    }
                }
            }

            // End: media, volume, network, battery, clock.
            Grid {
                flow: root.vertical ? Grid.TopToBottom : Grid.LeftToRight
                columns: root.vertical ? 1 : 0
                rows: root.vertical ? 0 : 1
                spacing: 12
                x: root.vertical ? (parent.width - width) / 2 : parent.width - width - 10
                y: root.vertical ? parent.height - height - 10 : (parent.height - height) / 2
                horizontalItemAlignment: Grid.AlignHCenter
                verticalItemAlignment: Grid.AlignVCenter

                Text {
                    visible: Media.available && !root.vertical
                    text: (Media.playing ? "▶ " : "⏸ ") + Media.title + (Media.artist ? " — " + Media.artist : "")
                    color: root.fg
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth, 260)
                    MouseArea { anchors.fill: parent; onClicked: Media.playPause() }
                }

                Text {
                    text: (Audio.sink.muted ? "🔇" : "🔊") + (root.vertical ? "\n" : " ") + Math.round(Audio.sink.volume * 100)
                    color: root.fg
                    font.pixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                    MouseArea {
                        anchors.fill: parent
                        onClicked: Audio.sink.muted = !Audio.sink.muted
                        onWheel: wheel => Audio.sink.volume += wheel.angleDelta.y > 0 ? 0.02 : -0.02
                    }
                }

                Text {
                    text: !Network.connected ? "⚠" : Network.type === "wifi" ? "📶" + (root.vertical ? "" : " " + Network.ssid) : "🖧"
                    color: root.fg
                    font.pixelSize: 12
                }

                Text {
                    visible: Power.hasBattery
                    text: (Power.pluggedIn ? "⚡" : "🔋") + (root.vertical ? "\n" : " ") + Power.percent + "%"
                    color: Power.percent >= 0 && Power.percent <= 15 && !Power.pluggedIn ? "#f38ba8" : root.fg
                    font.pixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                }

                // Keep awake: no screen-off or sleep while on (Power.keepAwake).
                Text {
                    text: "☕"
                    opacity: Power.keepAwake ? 1 : 0.35
                    color: root.fg
                    font.pixelSize: 14
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Power.keepAwake = !Power.keepAwake
                    }
                }

                Text {
                    text: Qt.formatDateTime(clock.date, root.vertical ? "hh\nmm" : "MM/dd (ddd) hh:mm")
                    color: root.fg
                    font.pixelSize: root.vertical ? 15 : 13
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
    }
}
