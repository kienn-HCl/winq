// Example launcher: apps and emakiWM windows in one list, fuzzy search (romaji finds kana),
// ranked by how often/recently you picked them.
//
// Open it from emakiWM (config.toml):
//   "$mod+d" = "spawn winqcw -p <path to this directory> ipc call launcher toggle"
import QtQuick
import Winq
import Winq.Services.Apps
import Winq.Services.EmakiWM

ShellRoot {
    id: root

    property var windowItems: []
    readonly property color fg: "#cdd6f4"
    readonly property color dim: "#7f849c"
    readonly property color accent: "#89b4fa"

    Frecency { id: history; store: "launcher" }

    function allItems() {
        const apps = Apps.apps.map(a => ({ kind: "app", key: "app:" + a.id, id: a.id, name: a.name, sub: "", icon: a.icon }));
        return windowItems.concat(apps);
    }

    function rank(query) {
        const matches = Fuzzy.filter(query, allItems(), ["name", "sub"]);
        for (const m of matches)
            m.rank = m.score + 25 * Math.log(1 + history.score(m.item.key));
        // Windows first when nothing is typed: switching is the common case.
        if (query.trim() === "")
            for (const m of matches)
                m.rank += m.item.kind === "window" ? 1000 : 0;
        matches.sort((a, b) => b.rank - a.rank);
        return matches.slice(0, 50);
    }

    // Names with the matched characters in bold.
    function highlight(text, positions) {
        const esc = c => c === "&" ? "&amp;" : c === "<" ? "&lt;" : c === ">" ? "&gt;" : c;
        let out = "";
        const set = new Set(positions || []);
        for (let i = 0; i < text.length; ++i)
            out += set.has(i) ? '<b><font color="' + root.accent + '">' + esc(text[i]) + '</font></b>' : esc(text[i]);
        return out;
    }

    function open() {
        input.text = "";
        Apps.refresh();
        EmakiWM.send("windows");
        launcher.activate();
        input.forceActiveFocus();
    }

    function choose(entry) {
        if (!entry)
            return;
        const item = entry.item;
        history.record(item.key);
        launcher.hide();
        if (item.kind === "app")
            Apps.launch(item.id);
        else
            EmakiWM.focusWindow(item.id);
    }

    Connections {
        target: EmakiWM
        function onCommandFinished(command, reply) {
            if (command !== "windows" || !reply || !reply.windows)
                return;
            root.windowItems = reply.windows.filter(w => !w.focused).map(w => {
                const hwnd = "0x" + Number(w.hwnd).toString(16);
                return { kind: "window", key: "win:" + w.exe, id: hwnd, name: w.title, sub: w.exe,
                         icon: "image://icon/hwnd/" + hwnd };
            });
        }
    }

    IpcHandler {
        target: "launcher"
        function toggle() { launcher.visible ? launcher.hide() : root.open() }
        function show() { root.open() }
        function hide() { launcher.hide() }
    }

    OverlayWindow {
        id: launcher
        screenFromCursor: true
        imeEnabled: false  // type romaji; Fuzzy matches it against kana
        color: "#66000000"
        onDeactivated: hide()

        MouseArea {
            anchors.fill: parent
            onClicked: launcher.hide()
        }

        Rectangle {
            id: box
            width: 640
            height: 460
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height * 0.18
            radius: 12
            color: "#f01e1e2e"
            border.color: "#45475a"

            MouseArea { anchors.fill: parent }  // keep clicks inside from closing

            TextInput {
                id: input
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                height: 32
                color: root.fg
                font.pixelSize: 20
                verticalAlignment: TextInput.AlignVCenter
                focus: true
                onTextChanged: { results.model = root.rank(text); results.currentIndex = 0 }

                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    visible: input.text === ""
                    text: "アプリ・ウィンドウを検索 (ローマ字でも可)"
                    color: root.dim
                    font.pixelSize: 20
                }

                Keys.onEscapePressed: launcher.hide()
                Keys.onReturnPressed: root.choose(results.model[results.currentIndex])
                Keys.onEnterPressed: root.choose(results.model[results.currentIndex])
                Keys.onUpPressed: results.decrementCurrentIndex()
                Keys.onDownPressed: results.incrementCurrentIndex()
                Keys.onTabPressed: results.incrementCurrentIndex()
                Keys.onBacktabPressed: results.decrementCurrentIndex()
                Keys.onPressed: event => {
                    if (event.modifiers & Qt.ControlModifier && event.key === Qt.Key_N) { results.incrementCurrentIndex(); event.accepted = true }
                    if (event.modifiers & Qt.ControlModifier && event.key === Qt.Key_P) { results.decrementCurrentIndex(); event.accepted = true }
                }
            }

            ListView {
                id: results
                anchors { left: parent.left; right: parent.right; top: input.bottom; bottom: parent.bottom; margins: 8; topMargin: 12 }
                clip: true
                highlightMoveDuration: 0
                highlight: Rectangle { color: "#313244"; radius: 8 }

                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 44

                    Image {
                        id: icon
                        anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                        width: 28; height: 28
                        sourceSize: Qt.size(32, 32)
                        asynchronous: true
                        source: row.modelData.item.icon
                    }
                    Column {
                        anchors { left: icon.right; leftMargin: 12; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        Text {
                            width: parent.width
                            textFormat: Text.StyledText
                            text: root.highlight(row.modelData.item.name, row.modelData.key === "name" ? row.modelData.positions : [])
                            color: root.fg
                            font.pixelSize: 14
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            visible: text !== ""
                            text: row.modelData.item.kind === "window" ? "ウィンドウ · " + row.modelData.item.sub : ""
                            color: root.dim
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: results.currentIndex = row.index
                        onClicked: root.choose(row.modelData)
                    }
                }
            }
        }
    }

    // Refresh the list when data arrives while the launcher is open.
    Connections {
        target: Apps
        function onAppsChanged() { if (launcher.visible) results.model = root.rank(input.text) }
    }
    onWindowItemsChanged: if (launcher.visible) results.model = root.rank(input.text)
}
